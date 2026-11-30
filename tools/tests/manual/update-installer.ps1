# Manual check of the installer's update mode (/LSUPDATE=1, what nUpdate runs), without touching
# the LiteStep in use: builds installer\LiteStepTNG.iss around a stand-in litestep.exe
# (fake-litestep.cpp, which only logs what it is asked), installs it into a folder under %TEMP%
# with no task (no Run value, no shell), starts the stand-in, runs the same setup again as an
# update, then uninstalls it. Expected in the stand-in's log:
#     start / bang: !Quit keepshell / quit / start      (the update)
#     bang: !Quit / quit                                 (the uninstall)
# and the user's Winlogon Shell and Run values unchanged. Refuses to run when LiteStep TNG is
# installed on this account (the test install would take its registration).
#     .\tools\tests\manual\update-installer.ps1
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6F0B3C2E-8D41-4E7A-9C55-2B7A1E4D9F30}_is1'
if (Test-Path $uninstallKey) { throw "LiteStep TNG is installed on this account ($((Get-ItemProperty $uninstallKey).InstallLocation)); not testing over it." }

$iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 not found.' }
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

$work = Join-Path $env:TEMP 'ls-update-installer'
if (Test-Path $work) { Remove-Item $work -Recurse -Force }
$stage = Join-Path $work 'stage'; $app = Join-Path $work 'app'; $out = Join-Path $work 'out'
New-Item -ItemType Directory -Force $stage, $out | Out-Null

# The stand-in, as litestep.exe, plus the two files the installer script names.
$ErrorActionPreference = 'Continue'
cmd /c "(`"$vcvars`" >nul && cl /nologo /EHsc /O2 /DUNICODE /D_UNICODE `"$PSScriptRoot\fake-litestep.cpp`" /Fo`"$work\\`" /Fe`"$stage\litestep.exe`" /link /SUBSYSTEM:WINDOWS user32.lib) 2>&1" |
    Where-Object { $_ -match ': (error|warning)' }
$ErrorActionPreference = 'Stop'
if (-not (Test-Path "$stage\litestep.exe")) { throw 'The stand-in did not build.' }
Set-Content "$stage\theme-select.rc" 'ThemeName "Test"'
Set-Content "$stage\version.txt" 'version=0.0.2-test'
& $iscc /Qp '/DAppVersion=0.0.2-test' '/DAppNumericVersion=0.0.2' "/DStageDir=$stage" "/DOutputDir=$out" (Join-Path $root 'installer\LiteStepTNG.iss') | Out-Null
$setup = Join-Path $out 'LiteStepTNG-0.0.2-test-x64-setup.exe'
if (-not (Test-Path $setup)) { throw 'The installer did not build.' }

function Get-Values {
    [pscustomobject]@{
        Shell = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -Name Shell -ErrorAction SilentlyContinue).Shell
        Run   = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name LiteStep -ErrorAction SilentlyContinue).LiteStep
    }
}
function Wait-Fake([int]$count, [int]$seconds = 20) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $seconds) {
        $n = @(Get-Process litestep -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$app\litestep.exe" }).Count
        if ($n -eq $count) { return $true }
        Start-Sleep -Milliseconds 250
    }
    return $false
}
$before = Get-Values
$log = Join-Path $app 'fake-litestep.log'
$failures = 0
# Not Start-Process -Wait: in PowerShell 5 it also waits for the setup's children, and the update
# starts LiteStep as one (the first version of this test waited for the stand-in for minutes).
function Invoke-Setup([string]$file, [string[]]$arguments) { (Start-Process $file -ArgumentList $arguments -PassThru).WaitForExit() }
function Check([bool]$ok, [string]$what) { if ($ok) { "ok: $what" } else { "FAIL: $what"; $script:failures++ } }

# 1. A plain install, no task.
Invoke-Setup $setup '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$app`"", '/MERGETASKS="!autostart,!shell"', "/LOG=`"$work\install.log`""
Check (Test-Path "$app\litestep.exe") 'installed'
Check (-not (Wait-Fake 1 2)) 'a silent install starts nothing'

# 2. The stand-in runs; the update closes it with "!Quit keepshell" and starts it again.
Start-Process "$app\litestep.exe"
Check (Wait-Fake 1) 'the stand-in runs'
Invoke-Setup $setup '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/NOCANCEL', '/LSUPDATE=1', "/LOG=`"$work\update.log`""
Check (Wait-Fake 1) 'running again after the update'
Start-Sleep 1
$lines = @(Get-Content $log)
Check (($lines -join '|') -eq 'start|bang: !Quit keepshell|quit|start') "update sequence: $($lines -join ' / ')"
Check ((Get-ItemProperty $uninstallKey).DisplayVersion -eq '0.0.2-test') 'registered version'

# 3. Uninstall: a plain "!Quit".
$uninstaller = Get-ChildItem $app -Filter 'unins*.exe' | Select-Object -First 1
Invoke-Setup $uninstaller.FullName '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'
$sw = [Diagnostics.Stopwatch]::StartNew()
while ((Test-Path $uninstallKey) -and $sw.Elapsed.TotalSeconds -lt 30) { Start-Sleep -Milliseconds 500 }
Check (-not (Test-Path $uninstallKey)) 'uninstalled'
Check (Wait-Fake 0) 'the stand-in is gone'
$after = Get-Values
Check ($after.Shell -eq $before.Shell -and $after.Run -eq $before.Run) "Shell and Run values unchanged ($($after.Shell) / $($after.Run))"
if (Test-Path $log) { "log: $((Get-Content $log) -join ' / ')" }
exit $failures
