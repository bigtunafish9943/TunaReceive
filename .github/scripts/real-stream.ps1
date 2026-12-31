# A real stream on the build machine: the latest TunaStream release streams this machine's own
# screen to the TunaReceive that was just built. Checks pairing, the games, the desktop, the quick
# menu and leaving, with small pictures of each step in the log.
param([string]$Dir)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Win {
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    public struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect r);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint x, uint y, uint data, UIntPtr extra);
    public static void Key(byte vk, bool down) { keybd_event(vk, (byte)MapVirtualKey(vk, 0), (uint)((down ? 0 : 2) | (vk >= 0x25 && vk <= 0x28 ? 1 : 0)), UIntPtr.Zero); }
}
'@
$exe = Join-Path (Resolve-Path $Dir) 'TunaReceive.exe'
$work = Join-Path $env:TEMP 'real-stream'
New-Item -ItemType Directory -Force $work | Out-Null
$script:failed = 0

function Check([string]$what, [bool]$ok) {
    Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }): $what"
    if (!$ok) { $script:failed++ }
}
function Picture([string]$name) {
    $area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $full = New-Object System.Drawing.Bitmap $area.Width, $area.Height
    [System.Drawing.Graphics]::FromImage($full).CopyFromScreen($area.Location, [System.Drawing.Point]::Empty, $area.Size)
    $w = [Math]::Min(1024, $area.Width); $h = [int]($w * $area.Height / $area.Width)
    $small = New-Object System.Drawing.Bitmap $full, $w, $h
    $stream = New-Object System.IO.MemoryStream
    $codec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object MimeType -eq 'image/jpeg'
    $set = New-Object System.Drawing.Imaging.EncoderParameters 1
    $set.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter ([System.Drawing.Imaging.Encoder]::Quality), 60L
    $small.Save($stream, $codec, $set)
    Write-Host "PICTURE $name $([Convert]::ToBase64String($stream.ToArray()))"
}
function Press([byte[]]$keys) {
    foreach ($k in $keys) { [Win]::Key($k, $true); Start-Sleep -Milliseconds 30 }
    [array]::Reverse($keys)
    foreach ($k in $keys) { [Win]::Key($k, $false); Start-Sleep -Milliseconds 30 }
    Start-Sleep -Milliseconds 700
}
function Click([int]$x, [int]$y) {
    [Win]::SetCursorPos($x, $y) | Out-Null; Start-Sleep -Milliseconds 200
    [Win]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep -Milliseconds 60; [Win]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
    Start-Sleep 1
}
function Down([int]$times) { foreach ($i in 1..$times) { Press @(0x28) } }
function Front($process) {
    # Windows doesn't always let a script bring a window forward; a click on its title always does
    foreach ($i in 1..5) {
        $process.Refresh()
        [Win]::Key(0x12, $true); [Win]::SetForegroundWindow($process.MainWindowHandle) | Out-Null; [Win]::Key(0x12, $false)
        Start-Sleep -Milliseconds 500
        if ([Win]::GetForegroundWindow() -eq $process.MainWindowHandle) { return }
        $r = New-Object Win+Rect
        [Win]::GetWindowRect($process.MainWindowHandle, [ref]$r) | Out-Null
        Click ($r.Left + 250) ($r.Top + 14)
        [Win]::SetCursorPos(400, 700) | Out-Null
        if ([Win]::GetForegroundWindow() -eq $process.MainWindowHandle) { return }
    }
    Write-Host 'The window would not come to the front'
}
function Said([string]$file) { Get-Content $file, "$file.out" -ErrorAction SilentlyContinue }
function Tail($title, $lines, $count = 60) { Write-Host "--- $title"; $lines | Select-Object -Last $count | ForEach-Object { "$_".Substring(0, [Math]::Min(220, "$_".Length)) } | Write-Host }

# TunaStream, streaming this machine's own screen with the processor
gh release download --repo bigtunafish9943/TunaStream --pattern '*portable.zip' --dir $work
Expand-Archive (Get-ChildItem $work -Filter *.zip).FullName "$work\host"
$hostExe = (Get-ChildItem "$work\host" -Recurse -Filter tunastream.exe | Select-Object -First 1).FullName
$config = Join-Path (Split-Path $hostExe) 'config'
New-Item -ItemType Directory -Force $config | Out-Null
@('encoder = software', 'headless_mode = disabled', 'min_log_level = info', 'dd_configuration_option = disabled', 'system_tray = disabled',
  # Both ends share one keyboard here, so what TunaReceive sends on must not come back to it
  'keyboard = disabled', 'mouse = disabled') |
    Set-Content -Encoding ascii "$config\tunastream.conf"
$name = 'ci'; $word = [guid]::NewGuid().ToString('N')
Push-Location (Split-Path $hostExe)
& $hostExe --creds $name $word 2>&1 | Select-Object -Last 3 | Out-Null
$tuna = Start-Process $hostExe -PassThru -RedirectStandardOutput "$work\host.txt.out" -RedirectStandardError "$work\host.txt"
Pop-Location
$up = $false
foreach ($i in 1..60) {
    Start-Sleep 1
    try { $info = (Invoke-WebRequest -UseBasicParsing "http://127.0.0.1:47989/serverinfo" -TimeoutSec 3).Content; $up = $true; break } catch { }
}
Check 'TunaStream is running' $up
if (!$up) { Tail 'TunaStream' (Said "$work\host.txt"); exit 1 }

# Pairing
$pair = Start-Process $exe -ArgumentList 'pair', '127.0.0.1', '--pin', '4711' -PassThru -RedirectStandardError "$work\pair.txt" -RedirectStandardOutput "$work\pair.txt.out"
$web = 'https://127.0.0.1:47990'
@{ username = $name; password = $word } | ConvertTo-Json -Compress | Set-Content -Encoding ascii "$work\login.json"
'{"pin":"4711","name":"Build machine"}' | Set-Content -Encoding ascii "$work\pin.json"
curl.exe -sk -c "$work\jar" -H 'Content-Type: application/json' -d "@$work\login.json" "$web/api/login" | Out-Null
$paired = $false
foreach ($i in 1..30) {
    Start-Sleep 1
    $answer = curl.exe -sk -b "$work\jar" -H 'Content-Type: application/json' -d "@$work\pin.json" "$web/api/pin"
    if ("$answer" -match 'true') { $paired = $true; break }
}
Check 'the PIN was taken' $paired
Start-Sleep 4
if (!$pair.HasExited) { Picture 'pairing'; Stop-Process -Id $pair.Id -Force }
$list = Start-Process $exe -ArgumentList 'list', '127.0.0.1' -PassThru -RedirectStandardError "$work\list.txt" -RedirectStandardOutput "$work\list.txt.out"
if (!$list.WaitForExit(30000)) { Stop-Process -Id $list.Id -Force }
$games = Said "$work\list.txt"
Check 'the games are listed' (($games -match '^Desktop').Count -gt 0)
if ($script:failed) { Tail 'pairing' (Said "$work\pair.txt"); Tail 'games' $games; Tail 'TunaStream' (Said "$work\host.txt") }

$env:TUNA_SAY_FOCUS = '1'
# The app itself: the PC, then its games with the desktop on top
$app = Start-Process $exe -PassThru -RedirectStandardError "$work\app.txt" -RedirectStandardOutput "$work\app.txt.out"
Start-Sleep 12
Front $app
Press @(0x0D)          # away with "no hardware decoder"
Start-Sleep 2
Picture 'pcs'
Press @(0x28); Press @(0x0D)
Start-Sleep 5
Picture 'games'
Press @(0x28); Picture 'games-down'
Press @(0x26); Picture 'games-up'
Press @(0x0D); Start-Sleep 3; Picture 'week'
Press @(0x0D); Press @(0x27); Press @(0x0D); Start-Sleep 7; Picture 'connection-test'
Press @(0x1B); Press @(0x26); Picture 'desktop-button'
Click 1002 61; Start-Sleep 5; Picture 'settings'
[Win]::SetCursorPos(700, 700) | Out-Null
Stop-Process -Id $app.Id -Force
Tail 'the app' ((Said "$work\app.txt") | Where-Object { $_ -notmatch 'FFmpeg:|WoL|SDL ' }) 40
[Win]::SetCursorPos(400, 700) | Out-Null
$wrong = (Said "$work\app.txt") | Select-String -Pattern 'qrc:/gui.*(Error|is not|Unable|undefined|Cannot)'
Check 'the screens have no complaints' (!$wrong)
if ($wrong) { Tail 'complaints' $wrong }

# The desktop, streamed
$stream = Start-Process $exe -ArgumentList 'stream', '127.0.0.1', 'Desktop', '--resolution', '1280x720', '--fps', '30', '--bitrate', '10000',
    '--display-mode', 'windowed', '--video-codec', 'H.264', '--video-decoder', 'software', '--no-hdr' `
    -PassThru -RedirectStandardError "$work\stream.txt" -RedirectStandardOutput "$work\stream.txt.out"
Start-Sleep 25
Picture 'stream'
$going = !$stream.HasExited -and [bool]((Said "$work\stream.txt") -match 'Received first video packet|IDR frame|First frame|Using.*renderer')
Check 'the stream is running' $going
if ($going) {
    Front $stream
    $menu = @([byte]0x11, [byte]0x12, [byte]0x10, [byte]0x54)
    Press $menu; Picture 'menu'
    Press @(0x28); Press @(0x28); Picture 'menu-down'
    Press @(0x0D); Start-Sleep 1; Picture 'quality'
    Press @(0x28); Press @(0x0D); Start-Sleep 2; Picture 'quality-chosen'
    Check 'the PC was asked for another bitrate' ([bool]((Said "$work\stream.txt") -match 'Asking the PC for'))
    Press $menu; Press @(0x28); Press @(0x0D); Start-Sleep 3; Picture 'details'
    Press $menu; Press @(0x28); Press @(0x28); Press @(0x28); Press @(0x0D); Start-Sleep 3; Picture 'screenshot'
    $shots = @(Get-ChildItem "$([Environment]::GetFolderPath('MyPictures'))\TunaReceive" -ErrorAction SilentlyContinue)
    Check 'the screenshot is in Pictures' ($shots.Count -eq 1 -and $shots[0].Length -gt 5000)
    $shots | ForEach-Object { Write-Host "$($_.Name) $($_.Length)" }
    Press $menu; Click 428 260; Start-Sleep 2; Picture 'by-mouse'; Press $menu; Click 428 260
    Press $menu; Down 5; Press @(0x0D); Start-Sleep 3; Picture 'invite'; Press @(0x0D)
    Set-Clipboard 'from here to there'
    Press $menu; Down 6; Press @(0x0D); Start-Sleep 2; Picture 'copied'
    Press $menu; Down 8; Press @(0x0D); Picture 'commands'; Press @(0x1B); Picture 'back-to-menu'
    Press @(0x26); Press @(0x0D); Picture 'more'; Press @(0x0D); Start-Sleep 3; Picture 'full-screen'
    Press $menu; Press @(0x26); Press @(0x0D); Press @(0x0D); Start-Sleep 3; Picture 'window-again'
    Check 'the stream is still running' (!$stream.HasExited)
    Press $menu; Press @(0x0D)
    Check 'Leave ends the stream' ($stream.WaitForExit(20000))
}
if (!$stream.HasExited) { Stop-Process -Id $stream.Id -Force }

# A controller, pretended by TunaReceive itself
$env:TUNA_TEST_PAD = '1'
$pad = Start-Process $exe -ArgumentList 'stream', '127.0.0.1', 'Desktop', '--resolution', '1280x720', '--fps', '30',
    '--display-mode', 'windowed', '--video-codec', 'H.264', '--video-decoder', 'software', '--no-hdr' `
    -PassThru -RedirectStandardError "$work\pad.txt" -RedirectStandardOutput "$work\pad.txt.out"
$left = $pad.WaitForExit(60000)
Remove-Item env:TUNA_TEST_PAD
$pad_said = @((Said "$work\pad.txt") | Select-String 'Pad test:' | ForEach-Object { "$_" })
$pad_said | Write-Host
Check 'the controller does what it should' ($left -and $pad_said.Count -eq 12 -and !($pad_said -match 'FAIL'))
if (!$left) { Picture 'pad'; Stop-Process -Id $pad.Id -Force }

# The PC goes away in the middle of a stream
$cut = Start-Process $exe -ArgumentList 'stream', '127.0.0.1', 'Desktop', '--resolution', '1280x720', '--fps', '30',
    '--display-mode', 'windowed', '--video-codec', 'H.264', '--video-decoder', 'software', '--no-hdr' `
    -PassThru -RedirectStandardError "$work\cut.txt" -RedirectStandardOutput "$work\cut.txt.out"
Start-Sleep 20
$running = !$cut.HasExited
Stop-Process -Id $tuna.Id -Force
Start-Sleep 20
Picture 'pc-gone'
Check 'it copes when the PC goes away' ($running -and (!$cut.HasExited -or $cut.ExitCode -eq 0))
Tail 'the PC going away' ((Said "$work\cut.txt") | Where-Object { $_ -notmatch 'FFmpeg:|WoL' }) 15
if (!$cut.HasExited) { Stop-Process -Id $cut.Id -Force }

$host_said = Said "$work\host.txt"
if (Test-Path "$config\tunastream.log") { $host_said = Get-Content "$config\tunastream.log" }
Tail 'the stream' ((Said "$work\stream.txt") | Where-Object { $_ -notmatch 'FFmpeg:' }) 90
Tail 'TunaStream' ($host_said | Where-Object { $_ -notmatch 'libx264' }) 70
Write-Host "$($script:failed) failed"
if ($script:failed) { exit 1 }
