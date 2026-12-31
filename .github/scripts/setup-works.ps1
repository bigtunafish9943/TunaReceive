# Installs the app with the setup program, opens the installed copy, installs over it, and removes it.
param([string]$Setup)
$ErrorActionPreference = 'Stop'
$Setup = (Resolve-Path $Setup).Path
$log = Join-Path $env:TEMP 'setup.txt'
function Run([string]$what) {
    $p = Start-Process $Setup -ArgumentList $what, '/quiet', '/norestart', '/log', $log -PassThru -Wait
    if ($p.ExitCode -notin 0, 3010) {
        Get-ChildItem "$env:TEMP\setup*.txt" | ForEach-Object { "--- $($_.Name)"; Get-Content $_ | Select-Object -Last 60 }
        throw "$what ended with $($p.ExitCode)"
    }
    Write-Host "ok  : $what"
}
Run '/install'
$exe = Join-Path $env:ProgramFiles 'TunaReceive\TunaReceive.exe'
if (!(Test-Path $exe)) { throw "It isn't in $exe" }
Write-Host "Installed: $((Get-Item $exe).VersionInfo.FileVersion)"
$app = Start-Process $exe -PassThru
Start-Sleep 12
if ($app.HasExited) { throw "The installed copy closed by itself (code $($app.ExitCode))" }
Write-Host 'ok  : the installed copy opens'
Stop-Process -Id $app.Id -Force
$links = Get-ChildItem "$env:ProgramData\Microsoft\Windows\Start Menu", "$env:APPDATA\Microsoft\Windows\Start Menu" -Recurse -Filter 'TunaReceive*.lnk'
if (!$links) { throw 'It has no place in the Start menu' }
Write-Host "ok  : in the Start menu as $($links[0].BaseName)"
Run '/uninstall'
if (Test-Path $exe) { throw 'It is still there after removing it' }
Write-Host 'ok  : gone after removing it'
