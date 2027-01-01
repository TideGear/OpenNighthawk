# Build locally from the verified owner-supplied game installation.
# Run by tools/setup-wizard.ps1 (what setup.cmd starts), which asks the questions and shows the lines that begin with '## ';
# everything else this prints goes only to the log. It can also be run directly with -AcceptLicences.
[CmdletBinding()]
param([string]$Data,[string]$Work,[string]$ArchiveFolder,[ValidateSet('Zig','VisualStudio')][string]$Compiler='Zig',[string]$ShortcutPath,
      [string]$InstallDir,[switch]$NoDesktopShortcut,[switch]$StartMenu,[string]$MacSource,[switch]$NoSystemEntries,[switch]$AcceptLicences,[switch]$LauncherInstall,
      [string]$Library,[string]$Mt32Roms)
# -Library (the wizard passes InstallDir\library): the game is copied there, checked, and built and played from the copy; the Mac sounds and
# the MT-32 ROMs (-Mt32Roms) go there too, and the manual, when the install has it (setup-library.ps1). Without it the game is built and played from the install, as before.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'     # Windows PowerShell's download progress bar slows Invoke-WebRequest many times over
. (Join-Path $PSScriptRoot 'setup-paths.ps1')
. (Join-Path $PSScriptRoot 'find-f117-install.ps1')
. (Join-Path $PSScriptRoot 'setup-retry.ps1')
. (Join-Path $PSScriptRoot 'setup-python.ps1')
. (Join-Path $PSScriptRoot 'setup-sources.ps1')
. (Join-Path $PSScriptRoot 'setup-shaders.ps1')
. (Join-Path $PSScriptRoot 'setup-build-tools.ps1')
. (Join-Path $PSScriptRoot 'setup-licences.ps1')
. (Join-Path $PSScriptRoot 'setup-mac.ps1')
. (Join-Path $PSScriptRoot 'setup-library.ps1')
if (-not $Work) { $Work = Join-Path $env:LOCALAPPDATA 'OpenNighthawk/setup-work' }
$global:F117LauncherInstall = [bool]$LauncherInstall
$Work = Assert-F117OutputPath -Path $Work -GameDirectory $Data
if ($ShortcutPath) { $ShortcutPath = Assert-F117OutputPath -Path $ShortcutPath -GameDirectory $Data -AllowLinks }
if ($InstallDir) { $InstallDir = Assert-F117OutputPath -Path $InstallDir -GameDirectory $Data -LauncherInstall:$LauncherInstall }
if ($Library) { $Library = Assert-F117OutputPath -Path $Library -GameDirectory $Data -LauncherInstall:$LauncherInstall }

Confirm-F117Licences -Compiler $Compiler -Accept:$AcceptLicences
$workHandle = Open-F117SetupWork -Path $Work -GameDirectory $Data
try {
Write-Host '## Downloading Python (11 MB)'
$pythonArgs = @{ Destination=Join-Path $Work 'python' }
if ($ArchiveFolder) { $pythonArgs.Archive = Join-Path $ArchiveFolder 'python-3.12.10-embed-amd64.zip' }
$python = Initialize-F117Python @pythonArgs
Write-Host '## Checking your game files'
$accepted = $null
foreach ($candidate in Get-F117InstallCandidates -SelectedFolder $Data) {
    & $python (Join-Path $PSScriptRoot 'verify_install.py') --data $candidate
    if ($LASTEXITCODE -eq 0) { $accepted = $candidate; break }
}
if ($Data -and $accepted) {
    # A folder the user named is the only one to use: a mistyped or wrong -Data must not quietly build from another install that discovery found.
    $named = [IO.Path]::GetFullPath($Data).TrimEnd('\')
    if (-not ($accepted -ieq $named -or $accepted -ieq (Join-Path $named 'F-117A'))) { $accepted = $null }
}
if (-not $accepted -and $Data) { throw "The folder given with -Data does not hold a verified F-117A installation: $Data" }
if (-not $accepted) { throw 'No verified F-117A installation found. Supply -Data with your GOG or Steam game folder.' }
Write-Host "## Game files verified: $accepted"
if ($Library) {
    # The manual, for the menu's Manual tab. A copy already in the library stays. An update builds from the library's own game files, which have no
    # manual beside them, so the installs found on this PC are looked at as well. Not fatal: only the Manual tab is empty without it.
    if (-not (Test-Path -LiteralPath (Join-Path (Get-F117LibraryParts $Library).Manual 'Manual.pdf'))) {
        try {
            $manual = Find-F117Manual (@($accepted) + @(Get-F117InstallCandidates))
            if ($manual) { $null = Import-F117ManualToLibrary -File $manual -Library $Library; Write-Host "## Manual copied to the library: $manual" }
            else { Write-Host '## No manual (Manual.pdf) in the game folder: the Manual tab stays empty' }
        } catch { Write-Host "## Manual not copied: $($_.Exception.Message)" }
    }
    # From here on only the library's copy is read: the build translates it and the shortcut plays it.
    $libraryDos = (Get-F117LibraryParts $Library).Dos
    if ([IO.Path]::GetFullPath($accepted).TrimEnd('\') -ieq [IO.Path]::GetFullPath($libraryDos).TrimEnd('\')) {
        Write-Host "## The game files are already in the library: $accepted"   # a rerun (RecompLauncher keeps_copy): verified above, not copied again
    } else {
        $n = Import-F117GameToLibrary -Game $accepted -Library $Library -Python $python
        $accepted = $libraryDos
        Write-Host "## Game files copied to the library and checked: $n files in $accepted"
    }
    if ($Mt32Roms) {
        try { $r = Import-F117Mt32ToLibrary -Source $Mt32Roms -Library $Library; Write-Host "## MT-32 ROMs copied to the library: $r files" }
        catch { Write-Host "## MT-32 ROMs not copied: $($_.Exception.Message)" }
    }
}
Write-Host '## Downloading build tools: CMake, Ninja, shader compiler (75 MB)'
$tools = Initialize-F117BuildTools -Destination (Join-Path $Work 'tools') -ArchiveFolder $ArchiveFolder
Write-Host '## Downloading SDL and Munt source code (18 MB)'
$sources = Initialize-F117SourceDependencies -Destination (Join-Path $Work 'sources') -ArchiveFolder $ArchiveFolder
$buildArgs = @{
    Compiler=$Compiler; Data=$accepted; Work=Join-Path $Work 'game'; Python=$python
    Cmake=$tools.Cmake; Ninja=$tools.Ninja; Dxc=$tools.Dxc
    SdlSource=$sources.SdlSource; MuntSource=$sources.MuntSource
}
if ($ArchiveFolder) { $buildArgs.ZigArchive = Join-Path $ArchiveFolder 'zig.zip' }
& (Join-Path $PSScriptRoot 'build-zig.ps1') @buildArgs
$build = Join-Path $Work 'game/build'
$exe = Join-Path $build 'f117a.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw 'Build did not produce the game executable.' }

if ($InstallDir) {
    # Only what the game needs to run goes to the install folder (about 35 MB); the build workspace stays in Work for the caller to remove.
    Write-Host "## Installing to $InstallDir"
    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
    $files = @(Get-ChildItem -LiteralPath $build -File | Where-Object { $_.Name -eq 'f117a.exe' -or $_.Extension -in '.dll','.dxil' })
    foreach ($file in $files) { Copy-Item -LiteralPath $file.FullName -Destination (Join-Path $InstallDir $file.Name) -Force }
    $exe = Join-Path $InstallDir 'f117a.exe'
    if (-not (Test-Path -LiteralPath $exe)) { throw 'Installing the game executable failed.' }
    try {
        Install-F117ShaderRuntime -InstallDir $InstallDir -Work $Work -DxcExe $tools.Dxc -ArchiveFolder $ArchiveFolder
        Write-Host '## RetroArch shader support installed (librashader.dll; use --shader PRESET.slangp)'
    } catch {
        Write-Host "## RetroArch shader support not installed: $($_.Exception.Message) The game runs without it."
    }
    if (-not $LauncherInstall) {
        # Which version this install was built from (tools/play.ps1 compares it with a newly unpacked release).
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'source-version.txt') -Destination (Join-Path $InstallDir 'source-version.txt') -Force
        # The marker the uninstaller requires before it deletes anything, and the uninstaller itself.
        [IO.File]::WriteAllText((Join-Path $InstallDir '.opennighthawk-install'), "OpenNighthawk install made by setup`r`n")
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'uninstall.ps1') -Destination (Join-Path $InstallDir 'uninstall.ps1') -Force
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'uninstall.cmd') -Destination (Join-Path $InstallDir 'uninstall.cmd') -Force
    }
    if ($Library) {
        # library.cmd, to add or refresh a part of the library later (tools/library.ps1), with the scripts it needs in setup\tools (one folder
        # down, so that setup-paths.ps1's source-folder guard sees setup\, not the install folder that holds the library).
        $kit = Join-Path $InstallDir 'setup\tools'
        New-Item -ItemType Directory -Force -Path $kit | Out-Null
        foreach ($f in 'library.ps1','setup-library.ps1','setup-paths.ps1','setup-python.ps1','setup-mac.ps1','mac_sounds.py','mac_graphics.py','verify_install.py') {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot $f) -Destination (Join-Path $kit $f) -Force
        }
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'library.cmd') -Destination (Join-Path $InstallDir 'library.cmd') -Force
    }
}

if ($MacSource) {
    # Not fatal: without the Mac's files the game plays its AdLib sound and shows the DOS graphics, which are the defaults anyway.
    Write-Host '## Importing the Mac sounds and graphics'
    $beside = Split-Path $exe
    $macOut = if ($Library) { Get-F117LibraryParts $Library } else { [pscustomobject]@{ Mac = Join-Path $beside 'mac-sounds'; MacGraphics = Join-Path $beside 'mac-graphics' } }
    try {
        $mac = Import-F117MacCopy -Source $MacSource -Python $python -Work $Work -SoundsOut $macOut.Mac -GraphicsOut $macOut.MacGraphics -ArchiveFolder $ArchiveFolder
        foreach ($line in Get-F117MacCopyText $mac) { Write-Host "## $line" }
    } catch {
        Write-Host "## Mac sounds and graphics not imported: $($_.Exception.Message) The game will use its AdLib sound and the DOS graphics."
    }
}

# Windows names no folder (an empty text) when a Desktop or Start menu folder is gone: then there is nowhere to put the shortcut.
$targets = @()
$desktop = [Environment]::GetFolderPath('Desktop'); $programs = [Environment]::GetFolderPath('Programs')
if ($ShortcutPath) { $targets += $ShortcutPath }
elseif (-not $NoDesktopShortcut) { if ($desktop) { $targets += Join-Path $desktop 'OpenNighthawk.lnk' } else { Write-Host '## Shortcut not made: this account has no Desktop folder' } }
$menu = if ($programs) { Join-Path $programs 'OpenNighthawk' }
$menuWanted = $StartMenu -and -not $NoSystemEntries
if ($menuWanted) {
    try { if (-not $menu) { throw 'this account has no Start menu folder' }; New-Item -ItemType Directory -Force -Path $menu | Out-Null; $targets += Join-Path $menu 'OpenNighthawk.lnk' }
    catch { $menuWanted = $false; Write-Host "## Shortcut not made: Start menu ($($_.Exception.Message))" }
}
foreach ($target in $targets) { $null = New-F117Shortcut -Path $target -Target $exe -Arguments ('--data "' + $accepted + '"') -WorkingDirectory (Split-Path $exe) -GameDirectory $accepted }
if ($InstallDir) {
    $uninstall = Join-Path $InstallDir 'uninstall.ps1'
    $uninstallCommand = 'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "' + $uninstall + '"'
    if ($menuWanted) {
        $null = New-F117Shortcut -Path (Join-Path $menu 'Uninstall OpenNighthawk.lnk') -Target 'powershell.exe' `
            -Arguments ('-NoProfile -ExecutionPolicy Bypass -File "' + $uninstall + '"') -WorkingDirectory $env:TEMP
    }
    # Apps & features (per user, no administrator rights): name, size and the uninstaller.
    if (-not $NoSystemEntries) { try {
    $key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenNighthawk'
    New-Item -Path $key -Force | Out-Null
    $kb = [int]((Get-ChildItem -LiteralPath $InstallDir -Recurse -File | Measure-Object Length -Sum).Sum / 1KB)
    $values = @{ DisplayName='OpenNighthawk'; DisplayVersion=(Get-Date -Format 'yyyy.MM.dd'); Publisher='OpenNighthawk (built on this PC)';
                 InstallLocation=$InstallDir; DisplayIcon=$exe; UninstallString=$uninstallCommand }
    foreach ($k in $values.Keys) { New-ItemProperty -Path $key -Name $k -Value $values[$k] -PropertyType String -Force | Out-Null }
    foreach ($k in 'NoModify','NoRepair') { New-ItemProperty -Path $key -Name $k -Value 1 -PropertyType DWord -Force | Out-Null }
    New-ItemProperty -Path $key -Name 'EstimatedSize' -Value $kb -PropertyType DWord -Force | Out-Null
    Write-Host '## Listed in Windows Apps & features (uninstall from there or the Start menu)'
    } catch { Write-Host "## Not listed in Windows Apps & features ($($_.Exception.Message)). To uninstall, run uninstall.cmd in the install folder." } }
}
[IO.File]::WriteAllText((Join-Path $Work '.f117-setup-complete'),$exe)
Write-Host "## Build complete: $exe"
} finally { $workHandle.Dispose() }
