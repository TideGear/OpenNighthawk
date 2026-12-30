# The library: one folder holding the copies of everything OpenNighthawk takes from the player's own files (owner, 30 Oct and 16 Dec 2026).
#   library\dos          the DOS game's files, copied from the GOG or Steam install and checked against tools/verify_install.py
#   library\mac-sounds   the Mac release's recordings as WAV files, made from the player's Mac copy (setup-mac.ps1)
#   library\mac-graphics the three files of the Mac release 2.1 that Mac graphics are drawn with (setup-mac.ps1, src/host/maclook.h)
#   library\mt32-roms    the MT-32 ROM files, recognised by SHA-1 (docs/mt32-roms.md)
#   library\manual       the game's manual, Manual.pdf, for the Manual tab of the game's menu (src/host/manualview.c)
# After setup the game and its build read only the library; the original install is not read again. Every part but the DOS game is optional.
# Used by setup.ps1, setup-wizard.ps1 and library.ps1 (re-runnable on its own). Nothing of the game is in this file.
. (Join-Path $PSScriptRoot 'setup-paths.ps1')

# The game's own file types; anything else in the install (GOG's DOSBox, installer, launcher) is not the game's and is not copied; the manual has a part of its own.
$script:F117GameTypes = @('.pic','.pal','.pan','.3dg','.3dt','.3dx','.wld','.exe','.com','.117','.log','.fil','.eps','.ss')

# MT-32 ROMs by SHA-1 (the same lists as setup-wizard.ps1's Test-Mt32Folder).
$script:F117Mt32Control = @('b083518fffb7f66b03c23b7eb4f868e62dc5a987','a553481f4e2794c10cfe597fef154eef0d8257de','e17a3a6d265bf1fa150312061134293d2b58288c',
    '5a5cb5a77d7d55ee69657c2f870416daed52dea7','7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92','47b52adefedaec475c925e54340e37673c11707c',
    '2869cf4c235d671668cfcb62415e2ce8323ad4ed','2c16432b6c73dd2a3947cba950a0f4c19d6180eb','5837064c9df4741a55f7c4d8787ac158dff2d3ce',
    'a439fbb390da38cada95a7cbb1d6ca199cd66ef8','73683d585cd6948cc19547942ca0e14a0319456d','dc1c5b1b90a4646d00f7daf3679733c7badc7077')
$script:F117Mt32Pcm = @('f6b1eebc4b2d200ec6d3d21d51325d5b48c60252','289cc298ad532b702461bfc738009d9ebe8025ea')

function Get-F117LibraryParts([Parameter(Mandatory=$true)][string]$Library) {
    [pscustomobject]@{ Dos = Join-Path $Library 'dos'; Mac = Join-Path $Library 'mac-sounds'; MacGraphics = Join-Path $Library 'mac-graphics'; Mt32 = Join-Path $Library 'mt32-roms'; Manual = Join-Path $Library 'manual' }
}

# Replace a library part with a freshly filled folder: built beside it, then swapped in, so a failure leaves the old copy as it was.
function Set-F117LibraryPart([string]$Part, [scriptblock]$Fill) {
    $new = $Part + '.new'
    $old = $Part + '.old'
    foreach ($p in $new, $old) { if (Test-Path -LiteralPath $p) { Remove-Item -LiteralPath $p -Recurse -Force } }
    New-Item -ItemType Directory -Force -Path $new | Out-Null
    try { & $Fill $new } catch { Remove-Item -LiteralPath $new -Recurse -Force -ErrorAction SilentlyContinue; throw }
    if (Test-Path -LiteralPath $Part) { Rename-Item -LiteralPath $Part -NewName (Split-Path $old -Leaf) }
    Rename-Item -LiteralPath $new -NewName (Split-Path $Part -Leaf)
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old -Recurse -Force }
}

# Copy the DOS game into library\dos and check the copy. $Python runs verify_install.py; the copy must pass it as the install did.
function Import-F117GameToLibrary {
    [CmdletBinding()]
    param([Parameter(Mandatory=$true)][string]$Game,[Parameter(Mandatory=$true)][string]$Library,[Parameter(Mandatory=$true)][string]$Python)
    $ErrorActionPreference = 'Stop'
    $parts = Get-F117LibraryParts $Library
    $null = Assert-F117OutputPath -Path $Library -GameDirectory $Game
    $verify = Join-Path $PSScriptRoot 'verify_install.py'
    Set-F117LibraryPart $parts.Dos {
        param($into)
        $files = @(Get-ChildItem -LiteralPath $Game -File | Where-Object { $_.Extension.ToLowerInvariant() -in $script:F117GameTypes -and $_.Name -notlike 'unins*' })
        if (-not $files) { throw "No game files in $Game" }
        foreach ($f in $files) { Copy-Item -LiteralPath $f.FullName -Destination (Join-Path $into $f.Name) }
        & $Python $verify --data $into | Out-Host
        if ($LASTEXITCODE -ne 0) { throw 'The copy of the game files does not match the verified version.' }
    }
    return @(Get-ChildItem -LiteralPath $parts.Dos -File).Count
}

# Copy the recognised MT-32 ROM files (a control ROM and a PCM ROM at least) into library\mt32-roms.
function Import-F117Mt32ToLibrary {
    [CmdletBinding()]
    param([Parameter(Mandatory=$true)][string]$Source,[Parameter(Mandatory=$true)][string]$Library)
    $ErrorActionPreference = 'Stop'
    $parts = Get-F117LibraryParts $Library
    $null = Assert-F117OutputPath -Path $Library
    $roms = @(Get-ChildItem -LiteralPath $Source -File | Where-Object { $_.Length -le 2MB } | ForEach-Object {
        $h = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA1).Hash.ToLowerInvariant()
        if ($h -in $script:F117Mt32Control -or $h -in $script:F117Mt32Pcm) { [pscustomobject]@{ File = $_; Control = $h -in $script:F117Mt32Control } } })
    if (-not @($roms | Where-Object Control).Count) { throw 'No MT-32 control ROM recognised there.' }
    if (-not @($roms | Where-Object { -not $_.Control }).Count) { throw 'No MT-32 PCM ROM recognised there.' }
    Set-F117LibraryPart $parts.Mt32 { param($into) foreach ($r in $roms) { Copy-Item -LiteralPath $r.File.FullName -Destination (Join-Path $into $r.File.Name) } }
    return $roms.Count
}

# A PDF file by its first bytes (some have a few bytes before the mark, as readers allow), of a sensible size.
function Test-F117Pdf([string]$Path) {
    try {
        $f = Get-Item -LiteralPath $Path -ErrorAction Stop
        if ($f.PSIsContainer -or $f.Length -lt 1KB -or $f.Length -gt 200MB) { return $false }
        $in = [IO.File]::OpenRead($f.FullName)
        try { $b = New-Object byte[] 1024; $n = $in.Read($b, 0, $b.Length) } finally { $in.Dispose() }
        return [Text.Encoding]::ASCII.GetString($b, 0, $n).Contains('%PDF-')
    } catch { return $false }
}

# The game's manual in a GOG or Steam install: Manual.pdf, else a PDF with "manual" in its name, in the game folder; for Steam, whose game files
# are in the folder F-117A of the install, also in the install itself. The first of $Folders that has one decides. $null when none has.
function Find-F117Manual([string[]]$Folders) {
    foreach ($folder in $Folders) {
        if (-not $folder) { continue }
        $look = @($folder)
        if ($folder -match '[\\/]common[\\/][^\\/]+[\\/]F-117A[\\/]?$') { $look += Split-Path $folder -Parent }
        foreach ($d in $look) {
            if (-not (Test-Path -LiteralPath $d -PathType Container)) { continue }
            $found = @(Get-ChildItem -LiteralPath $d -File -Filter '*.pdf' -ErrorAction SilentlyContinue | Where-Object { $_.BaseName -match 'manual' } |
                Sort-Object @{ Expression = { $_.Name -ine 'Manual.pdf' } }, Name | Where-Object { Test-F117Pdf $_.FullName })
            if ($found) { return $found[0].FullName }
        }
    }
    return $null
}

# Copy one PDF into library\manual as Manual.pdf, in place of an earlier one.
function Import-F117ManualToLibrary {
    [CmdletBinding()]
    param([Parameter(Mandatory=$true)][string]$File,[Parameter(Mandatory=$true)][string]$Library)
    $ErrorActionPreference = 'Stop'
    $parts = Get-F117LibraryParts $Library
    $null = Assert-F117OutputPath -Path $Library
    if (-not (Test-F117Pdf $File)) { throw "Not a PDF file: $File" }
    $File = (Get-Item -LiteralPath $File).FullName
    $to = Join-Path $parts.Manual 'Manual.pdf'
    if ($File -ieq [IO.Path]::GetFullPath($to)) { return $to }                 # it is the library's own copy already
    Set-F117LibraryPart $parts.Manual { param($into) Copy-Item -LiteralPath $File -Destination (Join-Path $into 'Manual.pdf') }
    return $to
}

# What the library holds, and what each missing part costs. One line per part: @{ Part; Present; Text }.
function Get-F117LibraryReport([Parameter(Mandatory=$true)][string]$Library) {
    $parts = Get-F117LibraryParts $Library
    $dos = (Test-Path -LiteralPath (Join-Path $parts.Dos 'VGAME.EXE'))
    $mac = if (Test-Path -LiteralPath $parts.Mac) { @(Get-ChildItem -LiteralPath $parts.Mac -Filter '*.wav').Count } else { 0 }   # how many recordings
    $mt32 = $false
    if (Test-Path -LiteralPath $parts.Mt32) {
        $h = @(Get-ChildItem -LiteralPath $parts.Mt32 -File | ForEach-Object { (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA1).Hash.ToLowerInvariant() })
        $mt32 = @($h | Where-Object { $_ -in $script:F117Mt32Control }).Count -and @($h | Where-Object { $_ -in $script:F117Mt32Pcm }).Count
    }
    $macGraphics = -not @('program.rsrc','art.rsrc','worlds.rsrc' | Where-Object { -not (Test-Path -LiteralPath (Join-Path $parts.MacGraphics $_)) }).Count
    $manual = (Test-Path -LiteralPath $parts.Manual) -and @(Get-ChildItem -LiteralPath $parts.Manual -File -Filter '*.pdf').Count
    @(
        [pscustomobject]@{ Part = 'DOS game'; Present = [bool]$dos; Text = $(if ($dos) { 'present: the game plays from this copy' } else { 'MISSING: the game cannot start without it' }) }
        [pscustomobject]@{ Part = 'Mac sounds'; Present = [bool]$mac; Text = $(if ($mac) { "present: $mac recordings" } else { 'not present: the DOS sound plays instead (AdLib, or Roland with the ROMs); no Mac-only sounds' }) }
        [pscustomobject]@{ Part = 'MT-32 ROMs'; Present = [bool]$mt32; Text = $(if ($mt32) { 'present: Roland music through Munt' } else { 'not present: no Roland music unless a real MT-32 is connected; AdLib music plays instead' }) }
        [pscustomobject]@{ Part = 'Manual'; Present = [bool]$manual; Text = $(if ($manual) { 'present: read it in the game, in the menu''s Manual tab' } else { 'not present: the menu''s Manual tab stays empty' }) }
        [pscustomobject]@{ Part = 'Mac graphics'; Present = [bool]$macGraphics; Text = $(if ($macGraphics) { 'present: turn on Mac graphics in the game''s Display settings' } else { 'not present: the setting Mac graphics changes nothing' }) }
    )
}

# The settings that point the game at the library: data always, mt32-roms, mac-sounds and mac-graphics-files when present. Relative to f117a.ini when $Relative
# (a portable install, which may be moved), else absolute.
function Get-F117LibrarySettings([Parameter(Mandatory=$true)][string]$Library,[string]$InstallDir,[switch]$Relative) {
    $parts = Get-F117LibraryParts $Library
    $name = { param($p) if ($Relative -and $InstallDir -and $p.StartsWith($InstallDir.TrimEnd('\') + '\', [StringComparison]::OrdinalIgnoreCase)) { $p.Substring($InstallDir.TrimEnd('\').Length + 1) } else { $p } }
    $s = [ordered]@{}
    $report = Get-F117LibraryReport $Library
    if ($report[0].Present) { $s['data'] = & $name $parts.Dos }
    if ($report[1].Present) { $s['mac-sounds'] = & $name $parts.Mac }
    if ($report[2].Present) { $s['mt32-roms'] = & $name $parts.Mt32 }
    if ($report[4].Present) { $s['mac-graphics-files'] = & $name $parts.MacGraphics }
    return $s
}
