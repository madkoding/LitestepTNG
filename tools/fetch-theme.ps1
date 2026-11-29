# ==============================================================================
#  fetch-theme.ps1  -  Downloads what a theme's plan lists as missing
#
#     .\tools\fetch-theme.ps1 "<Theme>"            # modules
#     .\tools\fetch-theme.ps1 "<Theme>" -Fonts     # and fonts (installed for this user)
#     .\tools\fetch-theme.ps1 "<Theme>" -Recycle   # then ask the running shell to reload
#
#  It reads only the plan, <run folder>\plans\<Theme>.json (written by install-theme,
#  switch-theme and deploy; written here first when there is none), and acts on the
#  items whose status is "missing" and that carry a url. The url and the sha256 come
#  from the theme's manifest (theme.json, requires.modules[] / requires.fonts[]).
#
#  What it accepts:
#    - https only (-AllowInsecure also takes http and file, for a local mirror or a test);
#    - a module needs a sha256 and the download must match it; a font without one is
#      refused too;
#    - a module is a 64-bit DLL, or a zip that holds exactly one <name>.dll (only that
#      entry is taken out); a font is a .ttf / .otf / .ttc file, or a zip of them;
#    - nothing that exists is overwritten, and a module's file name is the plan's name
#      (letters, digits, dot, dash, underscore, space) + ".dll" in the run folder.
#  A download is kept under %TEMP% until it has passed every check.
#
#  Afterwards the plan is written again and printed. Exit code: 0 = nothing was refused
#  (also when there was nothing to fetch), 1 = at least one item was refused or failed.
#  It does not select the theme and, without -Recycle, does not touch the running shell.
# ==============================================================================
param(
    [Parameter(Mandatory = $true, Position = 0)][string]$Theme,
    [string]$LiteStepDir,
    [switch]$Fonts,
    [switch]$Recycle,
    [switch]$AllowInsecure,
    # Fonts go to this folder instead of the user's font folder and are not registered
    # with Windows (to prepare a folder by hand; the tests use it).
    [string]$FontDir
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'theme-plan.ps1')
$LiteStepDir = Resolve-LiteStepDir $LiteStepDir
$themeDir = Join-Path (Join-Path $LiteStepDir 'themes') $Theme
if (-not (Test-Path -LiteralPath (Join-Path $themeDir 'theme.rc'))) { throw "No theme '$Theme' in $(Join-Path $LiteStepDir 'themes')." }

$MaxBytes = 100MB
$planPath = Join-Path (Join-Path $LiteStepDir 'plans') ($Theme + '.json')
if (-not (Test-Path -LiteralPath $planPath)) {
    $null = Write-ThemePlan (Get-ThemePlan -ThemeDir $themeDir -LiteStepDir $LiteStepDir) $LiteStepDir
}
$plan = [IO.File]::ReadAllText($planPath) | ConvertFrom-Json

function Get-Field($Item, [string]$Name) {
    $p = $Item.PSObject.Properties[$Name]
    if ($p -and $null -ne $p.Value) { return [string]$p.Value }
    return ''
}

# Downloads (or, for a file url, copies) Url to Path. Throws with the reason.
function Save-Url([string]$Url, [string]$Path) {
    $uri = $null
    if (-not [Uri]::TryCreate($Url, [UriKind]::Absolute, [ref]$uri)) { throw 'the url is not valid' }
    if ($uri.Scheme -ne 'https' -and -not ($AllowInsecure -and $uri.Scheme -in 'http', 'file')) {
        throw "the url is not https ($($uri.Scheme))"
    }
    if ($uri.Scheme -eq 'file') {
        if ((Get-Item -LiteralPath $uri.LocalPath).Length -gt $MaxBytes) { throw 'the file is larger than 100 MB' }
        Copy-Item -LiteralPath $uri.LocalPath -Destination $Path
        return
    }
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -Uri $uri -OutFile $Path -UseBasicParsing -MaximumRedirection 5 -TimeoutSec 180
    if ((Get-Item -LiteralPath $Path).Length -gt $MaxBytes) { throw 'the download is larger than 100 MB' }
}

function Test-Sha256([string]$Path, [string]$Expected) {
    if ($Expected -notmatch '^[0-9a-fA-F]{64}$') { throw 'the plan gives no sha256 for it (64 hex digits)' }
    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    if ($actual -ne $Expected.ToUpperInvariant()) { throw "the download does not match its sha256 (got $($actual.ToLowerInvariant()))" }
}

function Get-Magic([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    try { $b = New-Object byte[] 4; $n = $stream.Read($b, 0, 4) } finally { $stream.Dispose() }
    if ($n -lt 4) { return '' }
    return -join ($b | ForEach-Object { [char]$_ })
}

function Test-FontFile([string]$Path) {
    $magic = Get-Magic $Path
    # TrueType 00 01 00 00, OpenType "OTTO", collections "ttcf", old Mac "true".
    return $magic -in 'OTTO', 'ttcf', 'true' -or $magic -eq ([string][char]0 + [char]1 + [char]0 + [char]0)
}

# Copies one zip entry to Path through a stream (never to a path the zip chooses).
function Export-ZipEntry($Entry, [string]$Path) {
    if ($Entry.Length -gt $MaxBytes) { throw 'an entry of the zip is larger than 100 MB' }
    $in = $Entry.Open()
    try {
        $out = [IO.File]::Create($Path)
        try { $in.CopyTo($out) } finally { $out.Dispose() }
    }
    finally { $in.Dispose() }
}

function Install-Module([string]$Name, [string]$Download, [string]$Staging) {
    $leaf = ($Name -split '[\\/$]')[-1]
    if ($leaf.EndsWith('.dll', [StringComparison]::OrdinalIgnoreCase)) { $leaf = $leaf.Substring(0, $leaf.Length - 4) }
    if ($leaf -notmatch '^[A-Za-z0-9][A-Za-z0-9._ -]*$') { throw "'$Name' is not a file name this tool writes" }
    $target = Join-Path $LiteStepDir ($leaf + '.dll')
    if (Test-Path -LiteralPath $target) { throw "$($leaf).dll is already in the run folder" }

    $dll = $Download
    if ((Get-Magic $Download).StartsWith('PK')) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip = [IO.Compression.ZipFile]::OpenRead($Download)
        try {
            $entries = @($zip.Entries | Where-Object { $_.Name -eq ($leaf + '.dll') })
            if ($entries.Count -ne 1) { throw "the zip holds $($entries.Count) files named $($leaf).dll (one is needed)" }
            $dll = Join-Path $Staging 'module.dll'
            Export-ZipEntry $entries[0] $dll
        }
        finally { $zip.Dispose() }
    }
    $bits = Get-DllArchitecture $dll
    if ($bits -ne 64) { throw $(if ($bits -eq 32) { 'it is a 32-bit module; LiteStepTNG is 64-bit' } else { 'it is not a DLL' }) }
    Copy-Item -LiteralPath $dll -Destination $target
    return "$($leaf).dll"
}

function Install-Font([string]$Name, [string]$Download, [string]$Staging, [string]$Url) {
    $files = @()
    if ((Get-Magic $Download).StartsWith('PK')) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $zip = [IO.Compression.ZipFile]::OpenRead($Download)
        try {
            $n = 0
            foreach ($entry in $zip.Entries) {
                if ($entry.Name -notmatch '\.(ttf|otf|ttc)$' -or $entry.Name -notmatch '^[A-Za-z0-9][A-Za-z0-9._ -]*$') { continue }
                $out = Join-Path $Staging ('font{0}-{1}' -f ($n++), $entry.Name)
                Export-ZipEntry $entry $out
                $files += [pscustomobject]@{ Path = $out; Name = $entry.Name }
            }
        }
        finally { $zip.Dispose() }
        if (-not $files.Count) { throw 'the zip holds no .ttf, .otf or .ttc file' }
    }
    else {
        $leaf = [IO.Path]::GetFileName(([Uri]$Url).LocalPath)
        if ($leaf -notmatch '\.(ttf|otf|ttc)$' -or $leaf -notmatch '^[A-Za-z0-9][A-Za-z0-9._ -]*$') {
            $leaf = (($Name -replace '[^A-Za-z0-9._ -]', '_').Trim() + '.ttf')
        }
        $files += [pscustomobject]@{ Path = $Download; Name = $leaf }
    }
    foreach ($f in $files) { if (-not (Test-FontFile $f.Path)) { throw "$($f.Name) is not a font file" } }

    $dir = if ($FontDir) { $FontDir } else { Join-Path $env:LOCALAPPDATA 'Microsoft\Windows\Fonts' }
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Path $dir -Force | Out-Null }
    $done = @()
    foreach ($f in $files) {
        $target = Join-Path $dir $f.Name
        if (Test-Path -LiteralPath $target) { throw "$($f.Name) is already in $dir" }
        Copy-Item -LiteralPath $f.Path -Destination $target
        if (-not $FontDir) {
            # The per-user registration Windows itself writes when a font is installed
            # "for me": the family name as the theme gives it, the file's full path.
            $key = 'HKCU:\Software\Microsoft\Windows NT\CurrentVersion\Fonts'
            if (-not (Test-Path $key)) { New-Item -Path $key -Force | Out-Null }
            $value = if ($files.Count -eq 1) { "$Name (TrueType)" } else { "$Name - $([IO.Path]::GetFileNameWithoutExtension($f.Name)) (TrueType)" }
            New-ItemProperty -Path $key -Name $value -Value $target -PropertyType String -Force | Out-Null
        }
        $done += $f.Name
    }
    return ($done -join ', ')
}

$missing = @($plan.items | Where-Object { $_.status -eq 'missing' })
$refused = 0; $fetched = 0
if (-not $missing.Count) { Write-Host "Theme '$Theme': nothing is missing." }

$staging = Join-Path ([IO.Path]::GetTempPath()) ('ls-fetch-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $staging | Out-Null
try {
    $index = 0
    foreach ($item in $missing) {
        $label = "$($item.kind) $($item.name)"
        $url = Get-Field $item 'url'
        if (-not $url) { Write-Host "  no url   $label (the theme's manifest gives none)"; continue }
        if ($item.kind -eq 'font' -and -not $Fonts) { Write-Host "  skipped  $label (fonts are installed with -Fonts)"; continue }
        if ($item.kind -notin 'module', 'font') { continue }
        try {
            $itemDir = Join-Path $staging ('item' + ($index++))
            New-Item -ItemType Directory -Path $itemDir | Out-Null
            $download = Join-Path $itemDir 'download'
            Save-Url $url $download
            Test-Sha256 $download (Get-Field $item 'sha256')
            $what = if ($item.kind -eq 'module') { Install-Module $item.name $download $itemDir }
                    else { Install-Font $item.name $download $itemDir $url }
            Write-Host "  fetched  $label -> $what" -ForegroundColor Green
            $fetched++
        }
        catch {
            Write-Host "  refused  $label`: $($_.Exception.Message)" -ForegroundColor Red
            $refused++
        }
    }
}
finally { Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue }

# The plan again, now that the run folder may have changed.
$after = Get-ThemePlan -ThemeDir $themeDir -LiteStepDir $LiteStepDir
$null = Write-ThemePlan $after $LiteStepDir
Show-ThemePlan $after

if ($Recycle -and $fetched -gt 0 -and (Get-Process litestep -ErrorAction SilentlyContinue)) {
    Start-Process (Join-Path $LiteStepDir 'litestep.exe') -ArgumentList '!Recycle'
    Write-Host 'Asked LiteStep to reload.'
}
exit $(if ($refused) { 1 } else { 0 })
