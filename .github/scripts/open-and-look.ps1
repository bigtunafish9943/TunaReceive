# Opens the app that was just built, checks it stays up without complaints from its screens, and
# puts a small picture of it in the log.
param([string]$Dir)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing, System.Windows.Forms
$exe = Join-Path (Resolve-Path $Dir) 'TunaReceive.exe'
$log = Join-Path $env:TEMP 'tunareceive.txt'

function Picture([string]$name) {
    $area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $full = New-Object System.Drawing.Bitmap $area.Width, $area.Height
    [System.Drawing.Graphics]::FromImage($full).CopyFromScreen($area.Location, [System.Drawing.Point]::Empty, $area.Size)
    $w = 960; $h = [int](960 * $area.Height / $area.Width)
    $small = New-Object System.Drawing.Bitmap $full, $w, $h
    $stream = New-Object System.IO.MemoryStream
    $codec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object MimeType -eq 'image/jpeg'
    $set = New-Object System.Drawing.Imaging.EncoderParameters 1
    $set.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter ([System.Drawing.Imaging.Encoder]::Quality), 60L
    $small.Save($stream, $codec, $set)
    Write-Host "PICTURE $name $([Convert]::ToBase64String($stream.ToArray()))"
}

$app = Start-Process $exe -PassThru -RedirectStandardError $log -RedirectStandardOutput "$log.out"
Start-Sleep 15
if ($app.HasExited) {
    Get-Content $log, "$log.out" -ErrorAction SilentlyContinue | Select-Object -Last 60
    throw "TunaReceive closed by itself (code $($app.ExitCode))"
}
Picture 'first-screen'
Stop-Process -Id $app.Id -Force
Start-Sleep 1
$said = Get-Content $log, "$log.out" -ErrorAction SilentlyContinue
$said | Select-Object -Last 60
$wrong = $said | Select-String -Pattern 'qrc:/gui.*(Error|is not|Unable|undefined|Cannot)'
if ($wrong) { throw "Its screens complained: $($wrong -join "`n")" }
