# What setup.cmd runs. Asks the questions (install folder, shortcuts, optional presets and sound), runs tools/setup.ps1 as a child process,
# shows only its stage lines ('## ...') and a live progress line, writes everything to a log, installs the settings, and removes the build
# workspace. A Windows PowerShell 5.1 pipeline inside one process would turn any tool's warning on standard error into a fatal error, so the
# build runs in a child whose combined output is read line by line.
# Scripted use: -AcceptLicences asks nothing and takes the defaults (or -InstallDir, -NoDesktopShortcut, -StartMenu, -KeepBuildFiles, -Portable, -PlayStyle original,
# -TerrainMasking original). Terrain masking is then realistic for a new install, original with -PlayStyle original; kept settings that
# never chose it are left alone, and the game asks once on its first start.
# -LauncherProgress (used through prepare.cmd by RecompLauncher and Quiver Launcher) also prints lines like 'progress 0.40 Compiling the game' on standard output as
# the stages pass, and takes the defaults. Without -AcceptLicences (Quiver does not pass it) it asks about the licences in a window.
[CmdletBinding()]
param([string]$Data,[string]$Work,[string]$ArchiveFolder,[ValidateSet('Zig','VisualStudio')][string]$Compiler='Zig',
      [string]$InstallDir,[switch]$NoDesktopShortcut,[switch]$StartMenu,[switch]$KeepBuildFiles,[switch]$NoSystemEntries,[switch]$Portable,[string]$MacSource,[string]$Mt32Roms,
      [ValidateSet('original','enhanced','remastered')][string]$Presentation,[ValidateSet('wide','4:3')][string]$RemasterView,
      [ValidateSet('original','near','far','maximum')][string]$DrawDistance,[ValidateSet('recommended','original')][string]$PlayStyle,[ValidateSet('realistic','original')][string]$TerrainMasking,[switch]$AcceptLicences,[switch]$LauncherProgress)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'setup-paths.ps1')
. (Join-Path $PSScriptRoot 'setup-licences.ps1')
. (Join-Path $PSScriptRoot 'setup-library.ps1')
. (Join-Path $PSScriptRoot 'launcher-starter.ps1')

# Console QuickEdit: a click in the window starts a text selection, which pauses a running program's output until Enter or Esc (a white box and a
# frozen setup). Switched off for this window while the wizard runs, and put back as it was at the end. Not applicable when output is redirected.
$quickEditWas = $null
try {
    Add-Type -Namespace F117 -Name Con -MemberDefinition @'
[System.Runtime.InteropServices.DllImport("kernel32.dll")] public static extern System.IntPtr GetStdHandle(int h);
[System.Runtime.InteropServices.DllImport("kernel32.dll")] public static extern bool GetConsoleMode(System.IntPtr h, out uint m);
[System.Runtime.InteropServices.DllImport("kernel32.dll")] public static extern bool SetConsoleMode(System.IntPtr h, uint m);
'@
    $hIn = [F117.Con]::GetStdHandle(-10)
    $mode = 0
    if ([F117.Con]::GetConsoleMode($hIn, [ref]$mode)) {
        $quickEditWas = $mode
        [void][F117.Con]::SetConsoleMode($hIn, (($mode -band (-bnot 0x40)) -bor 0x80))     # clear ENABLE_QUICK_EDIT_MODE, set ENABLE_EXTENDED_FLAGS
    }
} catch { $quickEditWas = $null }

$interactive = -not $AcceptLicences -and -not $LauncherProgress      # a launcher runs this without a console that can answer
$started = [Diagnostics.Stopwatch]::StartNew()
$logLines = [Collections.Generic.List[string]]::new()      # kept in memory until the log's folder is known
$logPath = $null
$writer = $null
function Log([string]$line) {
    if ($writer) { $writer.WriteLine($line) } else { $logLines.Add($line) }
}
# Colours: the CGA's palette 1 (cyan, magenta, white): headings and success cyan, questions and anything to notice magenta, text white,
# hints light grey. Text is wrapped at word boundaries to the window (Write-F117Text, setup-licences.ps1).
function Say([string]$line, [string]$color = 'White') { Write-F117Text $line $color; Log $line }
function Open-Log([string]$folder) {
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $script:logPath = Join-Path $folder ('setup-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.log')
    $script:writer = New-Object IO.StreamWriter($script:logPath, $false, (New-Object Text.UTF8Encoding($false)))
    $script:writer.AutoFlush = $true
    foreach ($l in $logLines) { $script:writer.WriteLine($l) }
    $logLines.Clear()
}
# A question with a free answer: the question in magenta, what Enter does in grey, the answer typed after '>'.
function Ask([string]$question, [string]$default, [string]$enter) {
    Write-F117Text $question 'Magenta'
    if ($enter) { Write-F117Text "  $enter" 'Gray' }
    Write-Host '  > ' -ForegroundColor Magenta -NoNewline
    $answer = Read-Host
    Log "$question -> $answer"
    if ([string]::IsNullOrWhiteSpace($answer)) { return $default }
    return $answer.Trim()
}
# A short question answered on the same line: [y/n, Enter = yes].
function Ask-Inline([string]$question, [string]$hint) {
    Write-Host "$question " -ForegroundColor Magenta -NoNewline
    Write-Host "[$hint] " -ForegroundColor Gray -NoNewline
    $answer = Read-Host
    Log "$question [$hint] -> $answer"
    return $answer.Trim()
}
function Ask-YesNo([string]$question, [bool]$default) {
    while ($true) {
        $a = Ask-Inline $question $(if ($default) { 'y/n, Enter = yes' } else { 'y/n, Enter = no' })
        if (-not $a) { return $default }
        if ($a -match '^(y|yes)$') { return $true }
        if ($a -match '^(n|no)$') { return $false }
        Write-Host '  Please answer y or n.' -ForegroundColor Magenta
    }
}
function Ask-Pick([string]$question, [string[]]$labels, [int]$default) {
    Write-F117Text $question 'Magenta'
    for ($i = 0; $i -lt $labels.Count; $i++) { Write-F117Text ("  {0}. {1}" -f ($i + 1), $labels[$i]) }
    while ($true) {
        $a = Ask-Inline '  Your choice' ("1-$($labels.Count), Enter = $($default + 1)")
        if (-not $a) { return $default }
        $n = 0
        if ([int]::TryParse($a, [ref]$n) -and $n -ge 1 -and $n -le $labels.Count) { return $n - 1 }
        Write-Host "  Please type a number from 1 to $($labels.Count)." -ForegroundColor Magenta
    }
}
# Delete a folder in a background job, showing a moving line meanwhile (deleting about 1.4 GB takes several seconds).
function Remove-FolderVisibly([string]$folder, [string]$what) {
    Write-Host ("[{0:mm\:ss}] " -f $started.Elapsed) -ForegroundColor Cyan -NoNewline
    Write-Host $what -ForegroundColor White
    Log "$what ($folder)"
    $job = Start-Job -ScriptBlock { param($p) Remove-Item -LiteralPath $p -Recurse -Force } -ArgumentList $folder
    $spin = '|/-\'; $k = 0; $clock = [Diagnostics.Stopwatch]::StartNew(); $live = $true
    try { $null = [Console]::WindowWidth; if ([Console]::IsOutputRedirected) { $live = $false } } catch { $live = $false }
    while ($job.State -eq 'Running' -or $job.State -eq 'NotStarted') {
        if ($live) { [Console]::Write(("`r  {0} deleting  {1:mm\:ss}   " -f $spin[$k % 4], $clock.Elapsed)) }
        $k++; Start-Sleep -Milliseconds 250
    }
    if ($live) { [Console]::Write("`r" + (' ' * 30) + "`r") }
    Receive-Job -Job $job -ErrorAction Stop | Out-Null
    Remove-Job -Job $job
}
# A typed or pasted path: surrounding quotes and spaces removed, made absolute, and a trailing \ or / dropped (except a drive's root).
function Normalize-Path([string]$p) {
    $p = $p.Trim().Trim('"').Trim()
    if (-not $p) { return $null }
    try { $full = [IO.Path]::GetFullPath($p) } catch { return $null }        # characters a path cannot hold: $null, so the question is asked again
    if ($full.Length -gt 3) { $full = $full.TrimEnd('\', '/') }
    return $full
}
# MT-32 ROMs are recognised by SHA-1 (docs/mt32-roms.md): a usable folder holds at least one control ROM and one PCM ROM.
$mt32Control = @('b083518fffb7f66b03c23b7eb4f868e62dc5a987','a553481f4e2794c10cfe597fef154eef0d8257de','e17a3a6d265bf1fa150312061134293d2b58288c',
    '5a5cb5a77d7d55ee69657c2f870416daed52dea7','7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92','47b52adefedaec475c925e54340e37673c11707c',
    '2869cf4c235d671668cfcb62415e2ce8323ad4ed','2c16432b6c73dd2a3947cba950a0f4c19d6180eb','5837064c9df4741a55f7c4d8787ac158dff2d3ce',
    'a439fbb390da38cada95a7cbb1d6ca199cd66ef8','73683d585cd6948cc19547942ca0e14a0319456d','dc1c5b1b90a4646d00f7daf3679733c7badc7077')
$mt32Pcm = @('f6b1eebc4b2d200ec6d3d21d51325d5b48c60252','289cc298ad532b702461bfc738009d9ebe8025ea')
function Test-Mt32Folder([string]$folder) {
    if (-not (Test-Path -LiteralPath $folder -PathType Container)) { return 'not a folder' }
    $hashes = @(Get-ChildItem -LiteralPath $folder -File | Where-Object { $_.Length -le 2MB } |
        ForEach-Object { (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA1).Hash.ToLowerInvariant() })
    $control = @($hashes | Where-Object { $_ -in $mt32Control }).Count
    $pcm = @($hashes | Where-Object { $_ -in $mt32Pcm }).Count
    if ($control -and $pcm) { return $null }
    if (-not $control -and -not $pcm) { return 'no MT-32 ROM files recognised there' }
    if (-not $control) { return 'the control ROM is missing (the PCM ROM was found)' }
    return 'the PCM ROM is missing (the control ROM was found)'
}

$exitCode = 1
$portableAsked = $false
try {
    $repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')).TrimEnd('\')
    $global:F117LauncherInstall = [bool]$LauncherProgress      # setup-paths.ps1: a launcher install writes its library inside its package
    if ($LauncherProgress) {
        if (-not $InstallDir) { $InstallDir = $repo }
        # keeps_copy (recomplauncher.json): a rerun for a new release without the player's copy builds from the library's copy of it.
        if (-not $Data -and (Test-Path -LiteralPath (Join-Path $InstallDir 'library\dos\VGAME.EXE'))) { $Data = Join-Path $InstallDir 'library\dos' }
        if (-not $Data) { throw 'Select the folder holding VGAME.EXE in Easy Setup.' }
        # RecompLauncher's temporary folder for this run, inside the game's folder and emptied afterwards, unless the build's longest path
        # (133 characters below the work folder) would pass Windows' 259 there. Any other launcher: as before.
        $temp = Join-Path $repo '.recomplauncher-tmp'
        if (-not $Work -and "$env:TEMP".TrimEnd('\') -ieq $temp -and $temp.Length -le 120) { $Work = Join-Path $temp 'work' }
        if (-not $Work) { $Work = Join-Path $env:LOCALAPPDATA 'OpenNighthawk\launcher-work' }
    }
    Say 'OpenNighthawk Setup Wizard' 'Cyan'
    Say 'This builds OpenNighthawk on this PC from your own copy of F-117A (GOG or Steam). It takes about 5 to 15 minutes.'
    Log ('Started ' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss') + '; Windows ' + [Environment]::OSVersion.Version + ', PowerShell ' + $PSVersionTable.PSVersion)

    # Where things go. The build workspace is temporary; the install folder holds only what the game needs.
    if (-not $Work) { $Work = Join-Path $env:LOCALAPPDATA 'OpenNighthawk\setup-work' }
    if ($Data) {      # "C:\Games\F-117A\" typed with its closing backslash arrives with a stray quote (the backslash escapes it): clean it up first
        $q = $Data.IndexOf('"')
        if ($q -ge 0 -and $Data.Substring($q + 1).Trim()) {   # the backslash also swallowed the arguments that followed; do not guess them
            throw "The folder given with -Data ends in a backslash inside quotes, which Windows reads as part of the next arguments. Give the folder without its final backslash (for example -Data `"C:\Games\F-117A`")."
        }
        $cleaned = Normalize-Path ($Data -replace '"', '')
        if (-not $cleaned) { throw "The folder given with -Data is not a valid path: $Data" }
        $Data = $cleaned
    }
    $Work = Assert-F117OutputPath -Path $Work -GameDirectory $Data
    $defaultInstall = Join-Path $env:LOCALAPPDATA 'Programs\OpenNighthawk'

    # The game, found now so that someone without a GOG or Steam copy gets a plain message here and not a failed check minutes later.
    . (Join-Path $PSScriptRoot 'find-f117-install.ps1')
    $games = @(Get-F117InstallCandidates -SelectedFolder $Data)
    if ($Data) {      # a folder the user named is the only one that counts, whatever else is found on this PC
        $named = Normalize-Path $Data
        $games = @($games | Where-Object { $named -and ($_ -ieq $named -or $_ -ieq (Join-Path $named 'F-117A')) })
    }
    if ($Data -and -not $games) {
        throw "The folder given with -Data does not hold F-117A (no VGAME.EXE found in it or in its F-117A folder): $Data"
    }
    while (-not $games) {
        if (-not $interactive) { throw 'No GOG or Steam copy of F-117A was found. Install the game, or pass its folder with -Data.' }
        Write-F117Text 'Setup could not find F-117A on this PC (GOG or Steam). OpenNighthawk is built from your own copy of the game, so it is needed.' 'Magenta'
        $typed = Ask 'Folder holding your F-117A game files' 'quit' 'Type or paste the folder that contains VGAME.EXE, or press Enter to stop.'
        if ($typed -eq 'quit') { throw 'Setup stopped: no F-117A game folder. Install the game from GOG or Steam and run setup again.' }
        $typed = Normalize-Path $typed
        $games = if ($typed) { @(Get-F117InstallCandidates -SelectedFolder $typed | Where-Object { $_ -ieq $typed -or $_ -ieq (Join-Path $typed 'F-117A') }) } else { @() }
        if ($games) { $Data = $typed } else { Write-F117Text '  No VGAME.EXE there.' 'Magenta' }
    }
    Log "Game folder: $($games[0])"

    # An earlier install: one setup made (listed in Apps & features) is updated in place; a build left in the workspace by the
    # first version of setup (no install folder) is replaced, and its settings carried over.
    $existing = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenNighthawk' -ErrorAction SilentlyContinue).InstallLocation
    if ($existing -and (Test-Path -LiteralPath (Join-Path $existing 'f117a.exe'))) {
        $defaultInstall = $existing
        Say "OpenNighthawk is already installed in $existing; setup will update it. Saved pilots are kept."
    }
    $oldIni = $null
    $oldBuild = Join-Path $Work 'game\build'
    if ((Test-Path -LiteralPath (Join-Path $Work '.f117-setup-complete')) -and (Test-Path -LiteralPath (Join-Path $oldBuild 'f117a.exe'))) {
        if (Test-Path -LiteralPath (Join-Path $oldBuild 'f117a.ini')) { $oldIni = [IO.File]::ReadAllLines((Join-Path $oldBuild 'f117a.ini')) }
        Say "An earlier OpenNighthawk build was found in $oldBuild; setup replaces it with an installed copy$(if ($oldIni) { ' and keeps its settings' })."
    }

    # Disk space: the build needs room for its tools and its intermediate files, most of which are removed at the end.
    $drive = [IO.Path]::GetPathRoot($Work)
    $free = (New-Object IO.DriveInfo($drive)).AvailableFreeSpace
    Log ("Free space on {0}: {1:N1} GB" -f $drive, ($free / 1GB))
    if ($free -lt 2GB) {
        throw ("Setup needs about 1.5 GB free on {0} while it builds, and {1:N1} GB is free. The build tools (about 250 MB) and the compiler's intermediate files for the translated game and its libraries (about 1.2 GB) are kept until the build finishes, then removed; the installed game is about 35 MB." -f $drive, ($free / 1GB))
    }

    if ($LauncherProgress -and -not $AcceptLicences) {
        [Console]::Out.WriteLine('progress 0.00 Waiting for your answer in the licence window')
        [Console]::Out.Flush()
        Confirm-F117LicencesInWindow -Compiler $Compiler -Folder $repo
        Log 'Licence terms accepted in the window.'
    }
    if ($interactive) {
        Confirm-F117Licences -Compiler $Compiler
        Log 'Licence terms accepted.'
        Write-F117Heading 'Install location'
        Write-F117Text 'While it builds, setup needs about 1.5 GB of free space for the build tools and the compiler''s intermediate files. It deletes them at the end; the installed game is about 35 MB.'
        Write-F117Text 'The default is the folder Windows provides for programs installed for your user only: no administrator rights are needed, and the game can keep its settings file beside itself. Any folder you can write to works too, for example D:\Games\OpenNighthawk (not inside your F-117A game folder).' 'Gray'
        $given = $InstallDir
        while ($true) {
            $typed = if ($given) { $given } else { Ask 'Install folder' $defaultInstall "Press Enter to use $defaultInstall, or type another folder." }
            $given = $null
            $candidate = Normalize-Path $typed
            $why = $null
            if (-not $candidate) { $why = 'that is not a valid folder path' }
            elseif ($candidate -ieq $repo -or $candidate.StartsWith($repo + '\', [StringComparison]::OrdinalIgnoreCase)) { $why = 'it is inside this source folder' }
            elseif ($candidate -ieq $Work -or $candidate.StartsWith($Work + '\', [StringComparison]::OrdinalIgnoreCase)) { $why = 'it is inside the temporary build workspace' }
            else { try { $null = Assert-F117OutputPath -Path $candidate -GameDirectory $Data } catch { $why = $_.Exception.Message } }
            if (-not $why) { $InstallDir = $candidate; break }
            Write-F117Text "  That folder cannot be used: $why. Please choose another." 'Magenta'
        }
        if (-not $NoDesktopShortcut) { $NoDesktopShortcut = -not (Ask-YesNo 'Add a desktop shortcut?' $true) }
        if (-not $StartMenu) { $StartMenu = Ask-YesNo 'Add OpenNighthawk to the Start menu?' $true }
        if (-not $Portable) {
            Write-F117Text 'A portable install keeps your pilots, recorded flights, screenshots and logs in the install folder instead of your user profile, so the folder can be moved or copied with them.'
            $Portable = Ask-YesNo 'Make it a portable install?' (Test-Path -LiteralPath (Join-Path $InstallDir 'portable.txt'))
            $portableAsked = $true
        }
    } elseif (-not $InstallDir) { $InstallDir = $defaultInstall }
    $InstallDir = Assert-F117OutputPath -Path $InstallDir -GameDirectory $Data -LauncherInstall:$LauncherProgress
    if ($InstallDir -ieq $Work -or $InstallDir.StartsWith($Work + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Choose an install folder outside the build workspace.' }
    Open-Log (Join-Path $InstallDir 'logs')
    Log "Install folder: $InstallDir"

    # Sound and optional settings. Whatever is chosen, the in-game menu (the ` key) changes all of it later.
    $ini = Join-Path $InstallDir 'f117a.ini'
    $settings = [ordered]@{}
    $keep = $false
    if (-not $interactive) {
        # Scripted: keep any existing settings; the options given are merged in.
        $keep = [bool]((Test-Path -LiteralPath $ini) -or $oldIni)
        if ($Mt32Roms) {
            $problem = Test-Mt32Folder $Mt32Roms
            if ($problem) {
                if ($LauncherProgress) { [Console]::Out.WriteLine("wrong-input mt32 Not usable as MT-32 ROMs: $problem.") }   # Easy Setup reopens that row
                throw "-Mt32Roms: $problem."
            }
            $settings['sound'] = 'roland'; $settings['roland'] = 'munt'; $Mt32Roms = Normalize-Path $Mt32Roms   # copied to the library by the build
        }
        if ($MacSource) {
            if (-not (Test-Path -LiteralPath $MacSource)) {
                if ($LauncherProgress) { [Console]::Out.WriteLine("wrong-input mac Not found: $MacSource") }
                throw "-MacSource: not found: $MacSource"
            }
            $MacSource = Normalize-Path $MacSource
        }
        if ($Presentation) { $settings['presentation'] = $Presentation }
        if ($RemasterView) { $settings['remaster-view'] = $RemasterView }
        if ($DrawDistance) { $settings['draw-distance'] = $DrawDistance }
        if ($PlayStyle -eq 'original') { $settings['fixes'] = 'original'; $settings['mac-palette'] = 'no' }
        if (-not $keep) { $settings['era-pc'] = '486DX-33' }   # a new install has chosen: no one-time offer in the game
        if ($TerrainMasking) { $settings['terrain-masking'] = $TerrainMasking }
        elseif (-not $keep) { $settings['terrain-masking'] = $(if ($PlayStyle -eq 'original') { 'original' } else { 'realistic' }) }
    }
    if ($interactive) {
        # An existing install's settings come first: keeping them also keeps the sound setup they hold, so it is not asked for again.
        $existingLines = @()
        if (Test-Path -LiteralPath $ini) { $existingLines = @([IO.File]::ReadAllLines($ini)) } elseif ($oldIni) { $existingLines = @($oldIni) }
        $hasSound = [bool]($existingLines | Where-Object { $_ -match '^\s*(sound|mt32-roms|mac-sounds)\s*=' })
        if ($existingLines.Count) {
            Write-F117Heading 'Your current settings'
            foreach ($l in $existingLines) { if ($l.Trim() -and $l -notmatch '^\s*;') { Write-F117Text ('  ' + $l.Trim()) 'Gray' } }
            $keep = Ask-YesNo 'Keep your current OpenNighthawk settings?' $true
        }
        $skipSound = $keep -and $hasSound
        Write-F117Heading 'Sound'
        if ($skipSound) { Say 'Keeping the sound setup in your settings (MT-32 ROM folder and Mac sounds as listed above).' }
        else {
        Write-F117Text 'The game plays its AdLib music, effects and speech, the sound most players know. Two optional extras come from your own files: the music as a Roland MT-32 played it (needs the two MT-32 ROM files), and the Macintosh version''s recorded sounds, music and speech (needs your Mac copy of F-117A). The Mac copy also brings its flight graphics, a choice in the game''s Display settings. You can skip both if you are happy with AdLib.'
        if (Ask-YesNo 'Do you have MT-32 ROM files to use?' $false) {
            while ($true) {
                $folder = Ask 'Folder holding the two ROM files' 'skip' 'Type or paste the folder, or press Enter to skip.'
                if ($folder -eq 'skip') { break }
                $folder = Normalize-Path $folder
                $problem = if ($folder) { Test-Mt32Folder $folder } else { 'that is not a valid folder path' }
                if (-not $problem) {
                    $settings['sound'] = 'roland'; $settings['roland'] = 'munt'; $Mt32Roms = $folder
                    Say '  MT-32 ROMs recognised; setup copies them to its library.' 'Cyan'
                    break
                }
                Write-F117Text "  Not usable: $problem." 'Magenta'
            }
        }
        if (Ask-YesNo 'Do you have the Mac version of F-117A?' $false) {
            while ($true) {
                $m = Ask 'Your Mac copy: its StuffIt archive (.sit), a folder holding it, or an unpacked copy' 'skip' 'Type or paste the path, or press Enter to skip.'
                if ($m -eq 'skip') { break }
                $m = Normalize-Path $m
                if ($m -and (Test-Path -LiteralPath $m)) { $MacSource = $m; Say '  The Mac sounds and graphics will be imported during setup.' 'Cyan'; break }
                Write-F117Text '  That file or folder does not exist.' 'Magenta'
            }
        }
        }
        if (-not $keep) {
            # How to play (owner, 18 Dec 2026): the one question every new install answers. The PC of the era is saved either way, so the
            # game's one-time offer (for settings from before it existed) never appears; 486DX-33 is the pace without the real-time fixes.
            Write-F117Heading 'How do you want to play?'
            $f = Ask-Pick 'How do you want to play?' @('Recommended - smooth, steady play with the original''s bugs fixed',
                'Original - the 1991 game as it was, bugs and all, at the pace of the best PC of its day') 0
            if ($f -eq 1) { $settings['fixes'] = 'original'; $settings['mac-palette'] = 'no' }     # the 1991 game's own night colours too
            $settings['era-pc'] = '486DX-33'
            Write-F117Text 'This only sets the starting point. Press the ` key (left of 1) at any time in the game to open the settings: switch between these, pick which fixes to use, choose the PC the game runs on, and set the picture and sound the way you like.'
        }
        # Terrain masking (owner, 24 Dec 2026): explained and asked once, also when older settings that never chose it are kept.
        if (-not $keep -or -not ($existingLines | Where-Object { $_ -match '^\s*terrain-masking\s*=' })) {
            Write-F117Heading 'Terrain masking'
            Write-F117Text 'In the original game radars, pilots and missiles see straight through mountains. With realistic terrain masking, mountains and hills block the view for both sides. Fly low behind a ridge and the enemy loses you, but you cannot lock, guide a laser bomb or photograph what you cannot see either.'
            Write-F117Text 'Not sure? Press Enter: on is recommended. You can change it at any time in the game: press the ` key and choose Terrain masking.' 'Gray'
            $settings['terrain-masking'] = $(if (Ask-YesNo 'Turn on realistic terrain masking?' $true) { 'realistic' } else { 'original' })
        }
        if (-not $keep) {
            Write-F117Heading 'Settings'
            Write-F117Text 'Choose your settings now, or take the defaults. Either way you can change everything later in the game: press the ` key (left of 1) for the settings menu.'
            if (Ask-YesNo 'Choose settings now?' $false) {
                $v = Ask-Pick 'Visuals' @('Original - the 1991 picture, pixel for pixel',
                    'Enhanced - the original picture, smoother and sharper at higher resolutions',
                    'Remastered - the 3-D world redrawn at your screen''s resolution, widescreen, longer draw distance') 0
                $settings['presentation'] = @('original','enhanced','remastered')[$v]
                if ($v -eq 2) {
                    $rv = Ask-Pick 'Remastered view: how much of the world the 3-D picture shows' @('Wide - fills a widescreen window with extra view at the sides (the default)',
                        'Standard 4:3 - the original game''s framing, with black bars in a widescreen window') 0
                    if ($rv -eq 1) { $settings['remaster-view'] = '4:3' }
                    $dd = Ask-Pick 'Draw distance: how far away buildings, lights and scenery are drawn. Farther looks better but costs frame rate.' @('Original - the game''s own distance, fastest',
                        'Near - a little farther, almost free',
                        'Far - much farther, costs some frame rate',
                        'Maximum - the whole map, costs the most frame rate') 0
                    if ($dd -gt 0) { $settings['draw-distance'] = @('original','near','far','maximum')[$dd] }
                }
                if (Ask-YesNo 'Start in full screen?' $false) { $settings['fullscreen'] = 'yes' }
            }
        }
    }

    # The build, in a child process: its stage lines are shown, everything goes to the log.
    # Windows command-line quoting: backslashes before a quote (including the closing one) are doubled, so "C:\folder\" stays one argument.
    $quote = { param($v) '"' + (($v -replace '(\\*)"', '$1$1\"') -replace '(\\+)$', '$1$1') + '"' }
    $argsList = @('-NoProfile','-ExecutionPolicy','Bypass','-File',(& $quote (Join-Path $PSScriptRoot 'setup.ps1')),'-AcceptLicences',
        '-Compiler',$Compiler,'-InstallDir',(& $quote $InstallDir),'-Work',(& $quote $Work))
    if ($Data) { $argsList += @('-Data',(& $quote $Data)) }
    if ($ArchiveFolder) { $argsList += @('-ArchiveFolder',(& $quote $ArchiveFolder)) }
    if ($NoDesktopShortcut) { $argsList += '-NoDesktopShortcut' }
    if ($StartMenu) { $argsList += '-StartMenu' }
    if ($NoSystemEntries) { $argsList += '-NoSystemEntries' }
    if ($LauncherProgress) { $argsList += '-LauncherInstall' }
    if ($MacSource) { $argsList += @('-MacSource',(& $quote $MacSource)) }
    # The library (setup-library.ps1): the game's files, the Mac sounds and the MT-32 ROMs, copied once into the install folder; the game reads
    # only these copies. Not for RecompLauncher's install, which is its own source package.
    $library = Join-Path $InstallDir 'library'     # RecompLauncher's too: its start line plays {install}/library/dos
    if ($library) {
        $argsList += @('-Library',(& $quote $library))
        if ($Mt32Roms) { $argsList += @('-Mt32Roms',(& $quote $Mt32Roms)) }
    }

    # A finished workspace from an earlier run is removed first, so a rerun (an update) builds fresh. Only a folder setup made is touched.
    $marker = Join-Path $Work '.f117-setup-work'
    Write-F117Heading 'Building'
    Write-F117Text 'Setup uses its own private copies of these tools, kept in its build folder and deleted at the end. Any Python, CMake, compiler or other tools you already have installed are not used and not changed.' 'Gray'
    if ((Test-Path -LiteralPath (Join-Path $Work '.f117-setup-complete')) -and (Test-Path -LiteralPath $marker) -and
        [IO.File]::ReadAllText($marker) -eq 'OpenNighthawk setup work v1') {
        Remove-FolderVisibly $Work 'Removing the earlier build (its files, about 1.4 GB)'
    }

    $psi = New-Object Diagnostics.ProcessStartInfo
    $psi.FileName = $env:ComSpec
    $psi.Arguments = '/d /s /c "powershell.exe ' + ($argsList -join ' ') + ' 2>&1"'
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.CreateNoWindow = $true
    if ($LauncherProgress) {
        $psi.FileName = Join-Path $PSHOME 'powershell.exe'
        $psi.Arguments = '-NonInteractive ' + ($argsList -join ' ')
        $psi.RedirectStandardError = $true
    }
    $child = [Diagnostics.Process]::Start($psi)
    if ($LauncherProgress) { $childErrors = $child.StandardError.ReadToEndAsync() }
    $spin = '|/-\'; $tick = 0; $status = ''; $recent = [Collections.Generic.Queue[string]]::new()
    $stage = ''; $stageClock = [Diagnostics.Stopwatch]::StartNew(); $progress = $null; $script:shortcutMade = $false
    $hasConsole = -not $LauncherProgress
    try { $null = [Console]::WindowWidth; if ([Console]::IsOutputRedirected) { $hasConsole = $false } } catch { $hasConsole = $false }
    function Line-Width { if ($hasConsole) { [Math]::Max(20, [Console]::WindowWidth - 1) } else { 79 } }
    function Show-Status([string]$text) {
        if (-not $hasConsole) { return }       # redirected output (a scripted run): no moving line, the stage lines suffice
        $width = Line-Width
        if ($text.Length -gt $width) { $text = $text.Substring(0, $width) }
        [Console]::Write("`r" + $text.PadRight($width))
        $script:status = $text
    }
    function Clear-Status { if ($script:status) { [Console]::Write("`r" + (' ' * (Line-Width)) + "`r"); $script:status = '' } }
    # RecompLauncher's progress lines ('progress 0.4 Text', the number from 0 to 1). Only with -LauncherProgress; the stage lines of tools/setup.ps1 map to fixed
    # points. Only the main build's '[n/m]' lines fill 0.25 to 0.90: the
    # translator first runs a separate, much shorter build.
    $script:lastProgress = -1.0
    function Emit-Progress([double]$fraction, [string]$text) {
        if (-not $LauncherProgress) { return }
        $fraction = [Math]::Round($fraction, 2)
        if ($fraction -le $script:lastProgress) { return }
        $script:lastProgress = $fraction
        [Console]::Out.WriteLine(('progress {0} {1}' -f $fraction.ToString('0.00', [Globalization.CultureInfo]::InvariantCulture), $text))
        [Console]::Out.Flush()
    }
    function Stage-Progress([string]$stage) {
        if     ($stage -like 'Downloading Python*')        { Emit-Progress 0.03 'Downloading Python' }
        elseif ($stage -like 'Checking your game files*')  { Emit-Progress 0.08 'Checking your game files' }
        elseif ($stage -like 'Game files verified*')       { Emit-Progress 0.12 'Game files verified' }
        elseif ($stage -like 'Downloading build tools*')   { Emit-Progress 0.15 'Downloading build tools' }
        elseif ($stage -like 'Downloading SDL*')           { Emit-Progress 0.22 'Downloading SDL and Munt' }
        elseif ($stage -like 'Compiling OpenNighthawk*')    { Emit-Progress 0.25 'Compiling OpenNighthawk' }
        elseif ($stage -like 'Installing to*')             { Emit-Progress 0.92 'Installing the game' }
        elseif ($stage -like 'Importing the Mac sounds*')  { Emit-Progress 0.95 'Importing the Mac sounds and graphics' }
        elseif ($stage -like 'Build complete*')            { Emit-Progress 0.97 'Cleaning up' }
    }
    Emit-Progress 0.01 'Starting setup'
    $reader = $child.StandardOutput
    $task = $reader.ReadLineAsync()
    while ($true) {
        if (-not $task.Wait(250)) {
            # Still working: keep a moving line so the window never looks stalled.
            $tick++
            $elapsed = $stageClock.Elapsed
            Show-Status ("  {0} {1}  {2:mm\:ss}" -f $spin[$tick % 4], $(if ($progress) { $progress } else { 'working' }), $elapsed)
            continue
        }
        $line = $task.Result
        if ($null -eq $line) { break }
        $task = $reader.ReadLineAsync()
        Log $line
        $recent.Enqueue($line); if ($recent.Count -gt 40) { [void]$recent.Dequeue() }
        if ($line.StartsWith('## ')) {
            Clear-Status
            $progress = $null
            $stage = $line.Substring(3)
            $stageClock.Restart()
            Write-Host ("[{0:mm\:ss}] " -f $started.Elapsed) -ForegroundColor Cyan -NoNewline
            Write-Host $stage -ForegroundColor $(if ($stage -like '*not imported*' -or $stage -like 'Shortcut not made*') { 'Magenta' } else { 'White' })
            if ($stage -like 'Shortcut: *' -and $stage -notlike '*\Uninstall OpenNighthawk.lnk') { $script:shortcutMade = $true }
            Stage-Progress $stage
        } elseif ($line -match '^\[(\d+)/(\d+)\]') {
            $progress = "compiled $($Matches[1]) of $($Matches[2]) files"
            if ($stage -like 'Compiling OpenNighthawk*' -and [int]$Matches[2] -gt 0) {
                Emit-Progress (0.25 + 0.65 * [double][int]$Matches[1] / [double][int]$Matches[2]) "Compiling the game: $($Matches[1]) of $($Matches[2]) files"
            }
        }
    }
    $child.WaitForExit()
    if ($LauncherProgress -and $childErrors.Result) {
        Log $childErrors.Result
        [Console]::Error.WriteLine($childErrors.Result)
    }
    Clear-Status
    $exitCode = $child.ExitCode
    Log "Build exit code $exitCode"
    if ($exitCode -ne 0) {
        Write-Host ''
        Write-Host 'Setup stopped. The last lines of the build output:' -ForegroundColor Magenta
        foreach ($l in $recent) { if ($l.Trim()) { Write-Host "  $l" -ForegroundColor Gray } }
        throw "The build failed (exit code $exitCode)."
    }

    if ($library) {
        # An earlier install's sound files join the library: the Mac sounds it imported into the install folder, and the MT-32 ROM folder its
        # settings named (read where it is until now).
        $parts = Get-F117LibraryParts $library
        $oldMac = Join-Path $InstallDir 'mac-sounds'
        if (-not (Test-Path -LiteralPath $parts.Mac) -and (Test-Path -LiteralPath $oldMac) -and @(Get-ChildItem -LiteralPath $oldMac -Filter '*.wav').Count) {
            Move-Item -LiteralPath $oldMac -Destination $parts.Mac
            Say 'The Mac sounds of the earlier install were moved into the library.'
        }
        $iniNow = @(); if (Test-Path -LiteralPath $ini) { $iniNow = @([IO.File]::ReadAllLines($ini)) } elseif ($oldIni) { $iniNow = @($oldIni) }
        $romLine = @($iniNow | Where-Object { $_ -match '^\s*mt32-roms\s*=\s*(.+)$' } | Select-Object -Last 1)
        if ($keep -and $romLine -and -not $Mt32Roms -and -not (Test-Path -LiteralPath $parts.Mt32)) {
            $was = ($romLine[0] -replace '^\s*mt32-roms\s*=\s*', '').Trim()
            if (-not [IO.Path]::IsPathRooted($was)) { $was = Join-Path $InstallDir $was }
            try { $null = Import-F117Mt32ToLibrary -Source $was -Library $library; Say 'The MT-32 ROMs named in your settings were copied into the library.' }
            catch { Log "MT-32 ROMs in $was not copied: $($_.Exception.Message)" }
        }
        # The settings point at the library (relative to f117a.ini in a portable install, which may be moved).
        $libSettings = Get-F117LibrarySettings -Library $library -InstallDir $InstallDir -Relative:($Portable -or $LauncherProgress)   # a launcher package may move too
        foreach ($k in $libSettings.Keys) { $settings[$k] = $libSettings[$k] }
    }

    # Settings: kept (this install's f117a.ini, or the earlier build's) when the user said so, with the sound choices merged in;
    # otherwise written from the choices. Lines are 'key = value'.
    $lines = [Collections.Generic.List[string]]::new()
    if ($keep -and (Test-Path -LiteralPath $ini)) { $lines.AddRange([string[]][IO.File]::ReadAllLines($ini)) }
    elseif ($keep -and $oldIni) { $lines.AddRange([string[]]$oldIni) }
    else { $lines.Add('; OpenNighthawk settings, written by setup. Change them in the game with the ` key.') }
    foreach ($k in $settings.Keys) {
        $set = "$k = $($settings[$k])"
        $i = -1
        for ($j = 0; $j -lt $lines.Count; $j++) { if ($lines[$j] -match ('^\s*' + [regex]::Escape($k) + '\s*=')) { $i = $j } }
        if ($i -ge 0) { $lines[$i] = $set } else { $lines.Add($set) }
    }
    if ($settings.Count -or -not $keep -or -not (Test-Path -LiteralPath $ini)) {
        [IO.File]::WriteAllLines($ini, $lines)
        Log ('Settings written: ' + (($lines | Where-Object { $_ -notmatch '^\s*;' }) -join ', '))
    }
    # -Portable: portable.txt beside f117a.exe keeps pilots, recorded flights, screenshots and logs in the install folder
    # (src/host/hostfiles.h), so it can be moved or copied with its data.
    if ($Portable) {
        [IO.File]::WriteAllLines((Join-Path $InstallDir 'portable.txt'), [string[]]@(
            'OpenNighthawk portable mode: while this file is here, pilots, recorded flights and the watch copy are kept in',
            'userdata\, screenshots in screenshots\ and logs in logs\, all in this folder. Delete it to use your user profile.'))
        Log 'Portable mode: portable.txt written'
    } elseif ($portableAsked -and (Test-Path -LiteralPath (Join-Path $InstallDir 'portable.txt'))) {
        Remove-Item -LiteralPath (Join-Path $InstallDir 'portable.txt') -Force
        Log 'Portable mode: off (portable.txt removed); the data folder is in the user profile again'
    }

    # A desktop shortcut left by the earlier build points into the workspace being removed: drop it unless setup just replaced it.
    $desk = [Environment]::GetFolderPath('Desktop')      # empty when the account has none
    if ($desk) { $desk = Join-Path $desk 'OpenNighthawk.lnk' }
    if ($desk -and (Test-Path -LiteralPath $desk)) {
        $t = (New-Object -ComObject WScript.Shell).CreateShortcut($desk).TargetPath
        if ($t -and $t.StartsWith($Work + '\', [StringComparison]::OrdinalIgnoreCase)) { Remove-Item -LiteralPath $desk -Force; Log 'Removed the earlier build''s desktop shortcut.' }
    }

    # Decomp Buddy unpacked this package into its own folder for the game: its Play button needs a program there (launcher-starter.ps1).
    if (-not $LauncherProgress -and (Test-Path -LiteralPath (Join-Path $repo 'decomp-buddy.json'))) {
        try { New-F117LauncherStarter -Package $repo; Say 'Decomp Buddy can now start the game: press Play there.' }
        catch { Log "The starter for Decomp Buddy was not made: $($_.Exception.Message)" }
    }

    # Clean up the build workspace (about 1.4 GB) unless asked to keep it.
    if ($KeepBuildFiles) { Say "Build files kept in $Work" }
    else {
        if ((Test-Path -LiteralPath $marker) -and [IO.File]::ReadAllText($marker) -eq 'OpenNighthawk setup work v1') {
            Remove-FolderVisibly $Work 'Removing the build files (about 1.4 GB)'
            $parent = Split-Path $Work -Parent
            if ((Split-Path $parent -Leaf) -eq 'OpenNighthawk' -and -not (Get-ChildItem -LiteralPath $parent -Force)) { Remove-Item -LiteralPath $parent -Force }
        }
        Log 'Build workspace removed.'
    }

    if ($library) {
        Write-F117Heading 'Library'
        Say "Your game files and sound files are copied into $library; the game reads only these copies."
        foreach ($r in Get-F117LibraryReport $library) { Say ('  {0}: {1}' -f $r.Part, $r.Text) $(if ($r.Present) { 'White' } else { 'Gray' }) }
        Say 'To add or replace a part later, run library.cmd in the install folder (for example library.cmd -MacSource <your Mac copy>).' 'Gray'
    }
    Write-Host ''
    Emit-Progress 1.0 'Done'
    Say ("OpenNighthawk is installed in {0} ({1:mm\:ss})." -f $InstallDir, $started.Elapsed) 'Cyan'
    if (-not $script:shortcutMade) { Say ('Start it with ' + (Join-Path $InstallDir 'f117a.exe') + '. Press the ` key in the game for settings.') }
    else { Say 'Start it from the shortcut. Press the ` key in the game for settings.' }
    if (-not $LauncherProgress) { Say 'To uninstall: Windows Settings, Apps, OpenNighthawk, or double-click uninstall.cmd in the install folder.' 'Gray' }
    Say "Setup log: $logPath" 'Gray'
    $exitCode = 0
} catch {
    Write-Host ''
    Say ('Setup did not finish: ' + $_.Exception.Message) 'Magenta'
    # Quiver Launcher gives the step a temporary folder of its own and deletes it afterwards: a launcher install's log goes where its others are.
    if (-not $writer) { Open-Log $(if ($LauncherProgress -and $InstallDir) { Join-Path $InstallDir 'logs' } else { Join-Path $env:TEMP 'OpenNighthawk-setup' }) }
    Say "Setup log: $logPath" 'Gray'
    $exitCode = 1
} finally {
    if ($writer) { $writer.Dispose() }
    if ($null -ne $quickEditWas) { try { [void][F117.Con]::SetConsoleMode([F117.Con]::GetStdHandle(-10), [uint32]$quickEditWas) } catch {} }
}
exit $exitCode
