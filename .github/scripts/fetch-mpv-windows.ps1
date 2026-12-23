# SPDX-FileCopyrightText: 2026 Baris Altuncay
# SPDX-License-Identifier: GPL-3.0-or-later
# Downloads the libmpv dev package for Windows and makes an import library
# for MSVC. Needs gh (GH_TOKEN), 7z and the MSVC tools (dumpbin, lib).
$ErrorActionPreference = 'Stop'
$dest = Join-Path $env:RUNNER_TEMP 'mpv'
New-Item -ItemType Directory -Force $dest | Out-Null

gh release download --repo shinchiro/mpv-winbuild-cmake --pattern 'mpv-dev-x86_64-2*.7z' --dir $env:RUNNER_TEMP --clobber
$archive = Get-ChildItem $env:RUNNER_TEMP -Filter 'mpv-dev-x86_64-2*.7z' | Select-Object -First 1
Write-Host "Using $($archive.Name)"
7z x $archive.FullName "-o$dest" -y | Out-Null

$dll = Get-ChildItem $dest -Filter 'libmpv-2.dll' -Recurse | Select-Object -First 1
if (-not $dll) { throw 'libmpv-2.dll not in the package' }
$names = dumpbin /exports $dll.FullName | ForEach-Object {
    if ($_ -match '^\s+\d+\s+[0-9A-F]+\s+[0-9A-F]{8}\s+(\S+)') { $Matches[1] }
}
if ($names.Count -eq 0) { throw 'no exports found in libmpv-2.dll' }
"LIBRARY libmpv-2.dll`r`nEXPORTS`r`n" + ($names -join "`r`n") | Set-Content (Join-Path $dest 'mpv.def')
lib /nologo /def:"$dest\mpv.def" /name:libmpv-2.dll /out:"$dest\mpv.lib" /machine:x64
if ($LASTEXITCODE -ne 0) { throw 'lib failed' }

"MPV_DIR=$dest" | Out-File -Append -Encoding utf8 $env:GITHUB_ENV
$dll.DirectoryName | Out-File -Append -Encoding utf8 $env:GITHUB_PATH
