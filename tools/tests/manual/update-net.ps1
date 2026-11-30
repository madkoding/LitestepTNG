# Manual check of nUpdate's network side, without LiteStep: builds update-net-harness.cpp with
# modules\Update\Net.cpp and UpdateLogic.cpp (cl.exe of Visual Studio 2022 or its Build Tools),
# asks GitHub for the latest release, downloads its installer into a folder under %TEMP% and
# compares the SHA-256 nUpdate computed with Get-FileHash (and with SHA256SUMS.txt when the
# release has one). Downloads a few MB; touches nothing else.
#     .\tools\tests\manual\update-net.ps1 [-Repo owner/name]
param([string]$Repo = 'madkoding/LitestepTNG')
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
$work = Join-Path $env:TEMP 'ls-update-net'
New-Item -ItemType Directory -Force $work | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'No Visual Studio with the C++ tools.' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$exe = Join-Path $work 'update-net-harness.exe'
$sources = @("$PSScriptRoot\update-net-harness.cpp", "$root\modules\Update\Net.cpp", "$root\modules\Update\UpdateLogic.cpp") | ForEach-Object { "`"$_`"" }
$build = "`"$vcvars`" >nul && cl /nologo /EHsc /O2 /std:c++17 /DUNICODE /D_UNICODE /I`"$root\modules\Update`" $($sources -join ' ') /Fo`"$work\\`" /Fe`"$exe`""
# vcvars writes to stderr (a vswhere it cannot find on PATH), which PowerShell 5 would stop on.
$ErrorActionPreference = 'Continue'
cmd /c "($build) 2>&1" | Where-Object { $_ -match ': (error|warning)' }
$ErrorActionPreference = 'Stop'
if (-not (Test-Path $exe)) { throw 'The harness did not build.' }

$output = & $exe $Repo $work
$output
$code = $LASTEXITCODE
$file = ($output | Where-Object { $_ -like 'file=*' }) -replace '^file=', ''
$computed = ($output | Where-Object { $_ -like 'sha256=*' }) -replace '^sha256=', ''
$listed = ($output | Where-Object { $_ -like 'listed=*' }) -replace '^listed=', ''
if ($file -and (Test-Path $file)) {
    $actual = (Get-FileHash $file -Algorithm SHA256).Hash.ToLowerInvariant()
    "Get-FileHash: $actual"
    if ($actual -ne $computed) { 'FAIL: nUpdate computed another hash'; $code = 1 } else { 'ok: the hashes are equal' }
    if ($listed) { if ($listed -ne $actual) { 'FAIL: SHA256SUMS.txt lists another hash'; $code = 1 } else { 'ok: SHA256SUMS.txt lists it' } }
    else { 'note: the release has no SHA256SUMS.txt (published before nUpdate): nUpdate would not install it' }
    Remove-Item $file -Force
}
exit $code
