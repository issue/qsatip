# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Installs, updates and removes QSatIP without questions. Only for a machine
# that can be thrown away.
#
# packaging/windows/test-installer.ps1 build\qsatip-1.2.0-windows-x64.exe
param([Parameter(Mandatory)][string]$Installer)
$ErrorActionPreference = 'Stop'

$folder = 'C:\Other folder\QSatIP'
$exe = "$folder\bin\qsatip.exe"
$desktop = 'C:\Users\Public\Desktop\QSatIP.lnk'
$key = 'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\qsatip'

function Check($what, $ok) {
    if (-not $ok) { throw "Failed: $what" }
    Write-Host "ok: $what"
}

$path = [Environment]::GetEnvironmentVariable('Path', 'Machine')
# NSIS wants /D last and without quotes.
$setup = Start-Process $Installer "/S /D=$folder" -PassThru -Wait
Check 'installs' ($setup.ExitCode -eq 0 -and (Test-Path $exe))
Check 'does not start by itself' (-not (Get-Process qsatip -ErrorAction SilentlyContinue))
Check 'no desktop icon by default' (-not (Test-Path $desktop))

# As if the desktop icon had been picked.
Set-ItemProperty $key InstallToDesktop 1
Remove-Item "$folder\bin\sigupdate.dll"
$app = Start-Process $exe -PassThru
Start-Sleep 5
Check 'QSatIP runs' (-not $app.HasExited)

$setup = Start-Process $Installer '/S /RESTART' -PassThru
Start-Sleep 5
Check 'waits for QSatIP' (-not $setup.HasExited -and (Test-Path $exe))
Stop-Process $app
Check 'ends' ($setup.WaitForExit(120000) -and $setup.ExitCode -eq 0)
Check 'keeps the folder' ((Test-Path $exe) -and (Test-Path "$folder\bin\sigupdate.dll"))
Check 'only there' (-not (Test-Path 'C:\Program Files\QSatIP'))
Check 'keeps the desktop icon' (Test-Path $desktop)
Check 'keeps the start menu' (Test-Path 'C:\ProgramData\Microsoft\Windows\Start Menu\Programs\QSatIP\QSatIP.lnk')
Check 'leaves PATH alone' ($path -eq [Environment]::GetEnvironmentVariable('Path', 'Machine'))

$again = $null
for ($i = 0; $i -lt 30 -and -not $again; $i++) {
    Start-Sleep 1
    $again = Get-Process qsatip -ErrorAction SilentlyContinue
}
Check 'starts again' $again
Check 'from the same folder' ($again.Path -eq $exe)
Stop-Process $again
Start-Sleep 2

Start-Process "$folder\Uninstall.exe" "/S _?=$folder" -Wait
Check 'uninstalls' (-not (Test-Path $exe) -and -not (Test-Path $desktop))
