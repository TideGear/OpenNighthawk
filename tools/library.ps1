# Add to or refresh OpenNighthawk's library after setup (setup-library.ps1): run library.cmd in the install folder.
#   library.cmd                         shows what the library holds and what each missing part costs
#   library.cmd -MacSource PATH         imports the Mac sounds and graphics files from your Mac copy (a .sit archive, a folder holding it, or an
#                                       unpacked copy)
#   library.cmd -Mt32Roms FOLDER        copies the MT-32 ROM files and turns on Roland music through Munt
#   library.cmd -Game FOLDER            copies the DOS game again from a GOG or Steam install (checked like setup's copy), and its
#                                       manual if the library has none
#   library.cmd -Manual FILE.pdf        copies this PDF as the manual of the menu's Manual tab
# The settings file beside the game (f117a.ini) is pointed at the library's parts; relative paths in a portable install.
# Installed by setup in <install>\setup\tools; it also runs from the source tree with -InstallDir.
[CmdletBinding()]
param([string]$InstallDir,[string]$Library,[string]$Game,[string]$MacSource,[string]$Mt32Roms,[string]$Manual,[string]$ArchiveFolder)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
. (Join-Path $PSScriptRoot 'setup-paths.ps1')
. (Join-Path $PSScriptRoot 'setup-python.ps1')
. (Join-Path $PSScriptRoot 'setup-mac.ps1')
. (Join-Path $PSScriptRoot 'setup-library.ps1')
$code = 1
$work = $null
try {
    if (-not $InstallDir) { $InstallDir = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\..')).TrimEnd('\') }
    if (-not (Test-Path -LiteralPath (Join-Path $InstallDir 'f117a.exe'))) { throw "No OpenNighthawk install in $InstallDir (give -InstallDir)." }
    if (-not $Library) { $Library = Join-Path $InstallDir 'library' }
    $Library = [IO.Path]::GetFullPath($Library).TrimEnd('\')
    Write-Host "OpenNighthawk library: $Library" -ForegroundColor Cyan
    $changed = $false
    if ($Game -or $MacSource) {
        # Python, for the game files' check and the Mac import: a private copy, fetched now and removed at the end (as setup does).
        $work = Join-Path $env:LOCALAPPDATA ('OpenNighthawk\library-work-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
        $pyArgs = @{ Destination = Join-Path $work 'python' }
        if ($ArchiveFolder) { $pyArgs.Archive = Join-Path $ArchiveFolder 'python-3.12.10-embed-amd64.zip' }
        Write-Host 'Fetching a private Python (11 MB) for the import...'
        $python = Initialize-F117Python @pyArgs
    }
    if ($Game) {
        $Game = [IO.Path]::GetFullPath($Game.Trim('"')).TrimEnd('\')
        if (-not (Test-Path -LiteralPath (Join-Path $Game 'VGAME.EXE')) -and (Test-Path -LiteralPath (Join-Path $Game 'F-117A\VGAME.EXE'))) { $Game = Join-Path $Game 'F-117A' }   # Steam
        $n = Import-F117GameToLibrary -Game $Game -Library $Library -Python $python
        Write-Host "Game files copied and checked: $n files." -ForegroundColor Cyan
        $changed = $true
        if (-not $Manual -and -not (Test-Path -LiteralPath (Join-Path (Get-F117LibraryParts $Library).Manual 'Manual.pdf'))) { $Manual = Find-F117Manual $Game }
    }
    if ($MacSource) {
        $to = Get-F117LibraryParts $Library
        $mac = Import-F117MacCopy -Source $MacSource -Python $python -Work $work -SoundsOut $to.Mac -GraphicsOut $to.MacGraphics -ArchiveFolder $ArchiveFolder
        foreach ($line in Get-F117MacCopyText $mac) { Write-Host "$line" -ForegroundColor Cyan }
        $changed = $true
    }
    if ($Manual) {
        $null = Import-F117ManualToLibrary -File ([IO.Path]::GetFullPath($Manual.Trim('"'))) -Library $Library
        Write-Host 'Manual copied: it is in the menu''s Manual tab.' -ForegroundColor Cyan
    }
    $roland = $false
    if ($Mt32Roms) {
        $n = Import-F117Mt32ToLibrary -Source ([IO.Path]::GetFullPath($Mt32Roms.Trim('"'))) -Library $Library
        Write-Host "MT-32 ROMs copied: $n files." -ForegroundColor Cyan
        $changed = $roland = $true
    }
    if ($changed) {
        # f117a.ini: the library's parts, merged into the settings as setup-wizard.ps1 does ('key = value' lines, the last of a key replaced).
        $ini = Join-Path $InstallDir 'f117a.ini'
        $set = Get-F117LibrarySettings -Library $Library -InstallDir $InstallDir -Relative:(Test-Path -LiteralPath (Join-Path $InstallDir 'portable.txt'))
        if ($roland) { $set['sound'] = 'roland'; $set['roland'] = 'munt' }
        $lines = [Collections.Generic.List[string]]::new()
        if (Test-Path -LiteralPath $ini) { $lines.AddRange([string[]][IO.File]::ReadAllLines($ini)) }
        else { $lines.Add('; OpenNighthawk settings. Change them in the game with the ` key.') }
        foreach ($k in $set.Keys) {
            $i = -1
            for ($j = 0; $j -lt $lines.Count; $j++) { if ($lines[$j] -match ('^\s*' + [regex]::Escape($k) + '\s*=')) { $i = $j } }
            if ($i -ge 0) { $lines[$i] = "$k = $($set[$k])" } else { $lines.Add("$k = $($set[$k])") }
        }
        [IO.File]::WriteAllLines($ini, $lines)
        Write-Host "Settings updated: $ini" -ForegroundColor Gray
    }
    foreach ($r in Get-F117LibraryReport $Library) { Write-Host ('  {0}: {1}' -f $r.Part, $r.Text) -ForegroundColor $(if ($r.Present) { 'White' } else { 'Gray' }) }
    $code = 0
} catch {
    Write-Host ('Library not changed: ' + $_.Exception.Message) -ForegroundColor Magenta
} finally {
    if ($work -and (Test-Path -LiteralPath $work)) { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
exit $code
