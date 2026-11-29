# Builds modules\Wallpaper\VideoPlayer with its harness (cl.exe of Visual Studio's Build
# Tools) and plays a video in a small window for a few seconds, outside LiteStep. The window
# does not take the keyboard. Needs a video file: -Video <file>, or ffmpeg on PATH to make a
# four second test pattern.
#
#   .\tools\tests\manual\video-player.ps1 [-Video <file>] [-Seconds 6] [-Shot <png>]
#
# -Shot saves a picture of the window two seconds in. Exit code = the harness's (0 = played).
param([string]$Video, [int]$Seconds = 6, [string]$Shot)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$work = Join-Path ([IO.Path]::GetTempPath()) 'ls-video-harness'
New-Item -ItemType Directory -Force $work | Out-Null

$vcvars = Get-ChildItem "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\*\VC\Auxiliary\Build\vcvars64.bat",
                        "$env:ProgramFiles\Microsoft Visual Studio\2022\*\VC\Auxiliary\Build\vcvars64.bat" -ErrorAction SilentlyContinue |
          Select-Object -First 1
if (-not $vcvars) { throw 'vcvars64.bat not found: Visual Studio 2022 (or its Build Tools) with C++ is needed.' }

if (-not $Video) {
    if (-not (Get-Command ffmpeg -ErrorAction SilentlyContinue)) { throw 'Pass -Video <file>, or install ffmpeg to make a test pattern.' }
    $Video = Join-Path $work 'pattern.mp4'
    if (-not (Test-Path $Video)) {
        & ffmpeg -hide_banner -loglevel error -y -f lavfi -i 'testsrc2=size=640x360:rate=30' -t 4 -pix_fmt yuv420p -c:v libx264 $Video
    }
}
$Video = (Resolve-Path $Video).Path

$src = Join-Path $root 'modules\Wallpaper'
$exe = Join-Path $work 'video-player-harness.exe'
$build = "`"$($vcvars.FullName)`" >nul && cl /nologo /EHsc /std:c++17 /W3 /DUNICODE /D_UNICODE /I`"$src`" " +
         "`"$PSScriptRoot\video-player-harness.cpp`" `"$src\VideoPlayer.cpp`" `"$src\VideoLogic.cpp`" " +
         "/Fo`"$work\\`" /Fe`"$exe`" /link user32.lib gdi32.lib ole32.lib"
# vcvars writes a harmless warning to stderr when vswhere.exe is not on PATH; with
# $ErrorActionPreference = 'Stop' that would end the script, so stderr is joined inside cmd.
$out = cmd /c "$build 2>&1"
if ($LASTEXITCODE -ne 0) { $out; throw 'The harness did not build.' }

$log = Join-Path $work 'harness.log'
$p = Start-Process $exe -ArgumentList "`"$Video`"", $Seconds -RedirectStandardOutput $log -PassThru -WindowStyle Hidden
if ($Shot) {
    Start-Sleep -Seconds 2
    Add-Type -AssemblyName System.Drawing
    $bmp = New-Object System.Drawing.Bitmap 480, 480
    $g = [System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen(60, 120, 0, 0, $bmp.Size); $g.Dispose()
    $bmp.Save($Shot); $bmp.Dispose()
}
if (-not $p.WaitForExit(($Seconds + 20) * 1000)) { $p.Kill(); Get-Content $log; throw 'The harness did not end.' }
Get-Content $log
exit $p.ExitCode
