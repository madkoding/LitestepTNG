# Manual check of the installer's update mode (/LSUPDATE=1, what nUpdate runs), without touching
# the LiteStep in use: builds installer\LiteStepTNG.iss twice around a stand-in litestep.exe
# (fake-litestep.cpp, which only logs what it is asked and its version, v1 or v2), installs v1
# into a folder under %TEMP% with no task (no Run value, no shell), and then, with the stand-in
# running (its litestep.exe in use, so it cannot be overwritten):
#   1. updates to v2:                    start v1 / bang: !Quit keepshell / quit / start v2
#   2. updates back to v1 while a job imitates Windows restarting the session's shell after it
#      exits (Winlogon's AutoRestartShell: about a second there; at once here, -RespawnMs, so that the
#      restart comes before the copy, as it can with the real, larger files). The setup waits for
#      that restart (/LSRESPAWNWAIT) instead of starting a second copy:
#                                        bang: !Quit keepshell / quit / start v1, one copy running
#  2b. tries to update to v2 while version.txt is held open: Setup gives up and rolls back, the
#      moved files come back, the running stand-in is not touched
#   3. uninstalls:                       bang: !Quit / quit
# and checks that no ".update-old" folder is left and the user's Winlogon Shell and Run values are
# unchanged. The setups are built with /DTestBuild: their own registration and Start menu entry,
# so a real LiteStep TNG installed on the account is not touched.
# Against the installer of 0.26.6 (-Script with that .iss, given the test identity) step 2 fails as
# users saw it: the restarted old litestep.exe holds its file, Setup logs "The existing file appears
# to be in use", gives up ("Defaulting to Abort") and the old version runs twice.
#     .\tools\tests\manual\update-installer.ps1 [-Script <another .iss, e.g. an older one to compare>] [-RespawnMs <n>]
param([string]$Script = '', [int]$RespawnMs = 0)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..\..')
if (-not $Script) { $Script = Join-Path $root 'installer\LiteStepTNG.iss' }
$uninstallKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{0B6E2D41-7C3A-4F58-9E12-5A4D3C2B1F09}_is1'
if (Test-Path $uninstallKey) { throw "A test install is still registered ($((Get-ItemProperty $uninstallKey).InstallLocation)); uninstall it first." }

$iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 not found.' }
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

$work = Join-Path $env:TEMP 'ls-update-installer'
if (Test-Path $work) { Remove-Item $work -Recurse -Force }
$app = Join-Path $work 'app'; $out = Join-Path $work 'out'
New-Item -ItemType Directory -Force $out | Out-Null

# One setup per stand-in version, each with the two files the installer script names.
$setups = @{}
foreach ($v in 1, 2) {
    $stage = Join-Path $work "stage$v"
    New-Item -ItemType Directory -Force $stage | Out-Null
    $ErrorActionPreference = 'Continue'
    cmd /c "(`"$vcvars`" >nul && cl /nologo /EHsc /O2 /DUNICODE /D_UNICODE /DFAKE_V=$v `"$PSScriptRoot\fake-litestep.cpp`" /Fo`"$work\\`" /Fe`"$stage\litestep.exe`" /link /SUBSYSTEM:WINDOWS user32.lib) 2>&1" |
        Where-Object { $_ -match ': (error|warning)' }
    $ErrorActionPreference = 'Stop'
    if (-not (Test-Path "$stage\litestep.exe")) { throw "The stand-in v$v did not build." }
    Set-Content "$stage\theme-select.rc" 'ThemeName "Test"'
    Set-Content "$stage\version.txt" "version=0.0.$v-test"
    & $iscc /Qp /DTestBuild "/DAppVersion=0.0.$v-test" "/DAppNumericVersion=0.0.$v" "/DStageDir=$stage" "/DOutputDir=$out" $Script | Out-Null
    $setups[$v] = Join-Path $out "LiteStepTNG-0.0.$v-test-x64-setup.exe"
    if (-not (Test-Path $setups[$v])) { throw "The installer v$v did not build." }
}

function Get-Values {
    [pscustomobject]@{
        Shell = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Winlogon' -Name Shell -ErrorAction SilentlyContinue).Shell
        Run   = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name LiteStep -ErrorAction SilentlyContinue).LiteStep
    }
}
# Stand-ins running from the test folder, moved aside or not.
function Get-Fakes { @(Get-Process litestep -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$app\", 'OrdinalIgnoreCase') }) }
function Wait-Fake([int]$count, [int]$seconds = 20) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $seconds) {
        if ((Get-Fakes).Count -eq $count) { return $true }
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
function Get-LogSince([int]$from) { $lines = @(Get-Content $log); ($lines[$from..($lines.Count - 1)]) -join '|' }
$update = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/NOCANCEL', '/LSUPDATE=1'
$respawner = $null
try {
    # 0. A plain install of v1, no task.
    Invoke-Setup $setups[1] '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$app`"", '/MERGETASKS="!autostart,!shell"', "/LOG=`"$work\install.log`""
    Check (Test-Path "$app\litestep.exe") 'installed'
    Check (-not (Wait-Fake 1 2)) 'a silent install starts nothing'

    # 1. v1 runs; the update to v2 replaces its file in use, closes it and starts v2.
    Start-Process "$app\litestep.exe"
    Check (Wait-Fake 1) 'the stand-in runs'
    Invoke-Setup $setups[2] ($update + "/LOG=`"$work\update1.log`"")
    Check (Wait-Fake 1) 'one copy running after the update'
    Start-Sleep 1
    Check ((Get-LogSince 0) -eq 'start v1|bang: !Quit keepshell|quit|start v2') "update sequence: $(Get-LogSince 0)"
    Check ((Get-ItemProperty $uninstallKey).DisplayVersion -eq '0.0.2-test') 'registered version 0.0.2'
    Check (-not (Test-Path "$app\.update-old")) 'nothing left aside'

    # 2. The same with Windows restarting the shell: a job starts litestep.exe RespawnMs after no
    #    copy runs, as Winlogon does for the session's shell. A job takes a second or two to
    #    start: the setup runs only once it watches (a first version ran before, and so tested
    #    nothing).
    $mark = @(Get-Content $log).Count
    $ready = Join-Path $work 'respawner.ready'
    $respawner = Start-Job -ArgumentList $app, $ready, $RespawnMs {
        param($app, $ready, $delay)
        while ($true) {
            if (-not (Test-Path $ready)) { Set-Content $ready 'watching' }
            $n = @(Get-Process litestep -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$app\", 'OrdinalIgnoreCase') }).Count
            if ($n -eq 0) { Start-Sleep -Milliseconds $delay; Start-Process "$app\litestep.exe" }
            Start-Sleep -Milliseconds 100
        }
    }
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while (-not (Test-Path $ready) -and $sw.Elapsed.TotalSeconds -lt 30) { Start-Sleep -Milliseconds 100 }
    Check (Test-Path $ready) 'the restart imitation watches'
    Invoke-Setup $setups[1] ($update + '/LSRESPAWNWAIT=10', "/LOG=`"$work\update2.log`"")
    Start-Sleep 3
    Check ((Get-Fakes).Count -eq 1) "one copy running with the restart ($((Get-Fakes).Count))"
    Check ((Get-LogSince $mark) -eq 'bang: !Quit keepshell|quit|start v1') "update sequence with the restart: $(Get-LogSince $mark)"
    Check (-not (Test-Path "$app\.update-old")) 'nothing left aside'
    Stop-Job $respawner; Remove-Job $respawner; $respawner = $null

    # 2b. An update that fails: version.txt is held open, so Setup cannot replace it, gives up
    #     and rolls back. The moved files must come back and the running copy stay untouched.
    $mark = @(Get-Content $log).Count
    $hash = (Get-FileHash "$app\litestep.exe").Hash
    $running = (Get-Fakes).Id
    $held = [IO.File]::Open("$app\version.txt", 'Open', 'Read', 'None')
    try { Invoke-Setup $setups[2] ($update + "/LOG=`"$work\update3.log`"") } finally { $held.Dispose() }
    Check ((Test-Path "$app\litestep.exe") -and (Get-FileHash "$app\litestep.exe").Hash -eq $hash) 'a failed update puts the old litestep.exe back'
    Check (((Get-Fakes).Id -join ',') -eq ($running -join ',')) 'a failed update leaves LiteStep running'
    Check (@(Get-Content $log).Count -eq $mark) 'a failed update sends nothing to LiteStep'
    Check (-not (Test-Path "$app\.update-old")) 'nothing left aside after a failed update'
    Check ((Get-ItemProperty $uninstallKey).DisplayVersion -eq '0.0.1-test') 'registered version still 0.0.1'

    # 3. Uninstall: a plain "!Quit".
    $mark = @(Get-Content $log).Count
    $uninstaller = Get-ChildItem $app -Filter 'unins*.exe' | Select-Object -First 1
    Invoke-Setup $uninstaller.FullName '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ((Test-Path $uninstallKey) -and $sw.Elapsed.TotalSeconds -lt 30) { Start-Sleep -Milliseconds 500 }
    Check (-not (Test-Path $uninstallKey)) 'uninstalled'
    Check (Wait-Fake 0) 'the stand-in is gone'
    if (Test-Path $log) { Check ((Get-LogSince $mark) -eq 'bang: !Quit|quit') "uninstall sequence: $(Get-LogSince $mark)" }
} finally {
    if ($respawner) { Stop-Job $respawner; Remove-Job $respawner }
    Get-Fakes | Stop-Process -Force -ErrorAction SilentlyContinue
}
$after = Get-Values
Check ($after.Shell -eq $before.Shell -and $after.Run -eq $before.Run) "Shell and Run values unchanged ($($after.Shell) / $($after.Run))"
if (Test-Path $log) { "log: $((Get-Content $log) -join ' / ')" }
exit $failures
