. (Join-Path $PSScriptRoot 'setup-paths.ps1')
# What OpenNighthawk takes from the user's own Mac copy (docs/setup-user-guide.md): the recorded sounds and music as WAV files
# (mac_sounds.py), and the three files the Mac graphics are drawn with (mac_graphics.py).
# SOURCE may be a StuffIt archive (.sit, as the Mac version is usually kept; other formats The Unarchiver reads also work), a folder holding an unpacked
# copy (or such archives), or the 'F117a Sound' file itself. Archives are unpacked with The Unarchiver's command-line
# tool, downloaded at run time from its publisher and checked like every other tool (LGPL-2.1, not redistributed).
# Returns @{ Sounds = how many recordings; Graphics = $true or $false; Problem = why the search ended early, if it did }: either part
# may be missing from a copy. Throws when neither was found.
function Import-F117MacCopy {
    [CmdletBinding()]
    param([Parameter(Mandatory=$true)][string]$Source,[Parameter(Mandatory=$true)][string]$Python,
          [Parameter(Mandatory=$true)][string]$Work,[Parameter(Mandatory=$true)][string]$SoundsOut,
          [Parameter(Mandatory=$true)][string]$GraphicsOut,[string]$ArchiveFolder)
    $ErrorActionPreference = 'Stop'
    $Source = $Source.Trim('"')
    if (-not (Test-Path -LiteralPath $Source)) { throw "Not found: $Source" }
    $SoundsOut = Assert-F117OutputPath -Path $SoundsOut
    $GraphicsOut = Assert-F117OutputPath -Path $GraphicsOut
    $got = @{ Sounds = $false; Graphics = $false }
    # Take what is still missing from one place; true once both parts are in.
    function Try-Import([string]$from) {
        if (-not $got.Sounds) { & $Python (Join-Path $PSScriptRoot 'mac_sounds.py') $from --out $SoundsOut | Out-Host; $got.Sounds = $LASTEXITCODE -eq 0 }
        if (-not $got.Graphics) { & $Python (Join-Path $PSScriptRoot 'mac_graphics.py') $from --out $GraphicsOut | Out-Host; $got.Graphics = $LASTEXITCODE -eq 0 }
        return $got.Sounds -and $got.Graphics
    }
    function Import-FromArchives([IO.FileInfo[]]$archives) {
        $tools = Assert-F117OutputPath -Path (Join-Path $Work 'unar')
        if (-not (Test-Path -LiteralPath (Join-Path $tools 'unar.exe'))) {
            New-Item -ItemType Directory -Force -Path $tools | Out-Null
            $zip = Join-Path $tools 'unarWindows.zip'
            if ($ArchiveFolder -and (Test-Path -LiteralPath (Join-Path $ArchiveFolder 'unarWindows.zip'))) { Copy-Item -LiteralPath (Join-Path $ArchiveFolder 'unarWindows.zip') -Destination $zip }
            else { Invoke-WebRequest -UseBasicParsing -Uri 'https://cdn.theunarchiver.com/downloads/unarWindows.zip' -OutFile $zip }
            if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne '61A6B299606282F72F51C278801EAC11D3DCCFAC83E2D68BCCCE33539912E0DD') {
                throw 'The Unarchiver download checksum mismatch.'
            }
            Expand-Archive -LiteralPath $zip -DestinationPath $tools
            Remove-Item -LiteralPath $zip
        }
        $unar = Join-Path $tools 'unar.exe'
        $n = 0
        foreach ($archive in $archives) {
            $n++
            $unpacked = Assert-F117OutputPath -Path (Join-Path $Work "mac-unpacked-$n")
            if (Test-Path -LiteralPath $unpacked) { Remove-Item -LiteralPath $unpacked -Recurse -Force }
            & $unar -q -o $unpacked -k visible $archive.FullName | Out-Host
            if ($LASTEXITCODE -ne 0) { continue }
            if (Try-Import $unpacked) { return }
            # An archive inside an archive: one more level. (Disk images are not read: The Unarchiver 1.8.1 does not open the
            # DiskCopy 4.2 floppy images the Mac updates came as, and the updates hold no sound file anyway.)
            foreach ($inner in Get-ChildItem -LiteralPath $unpacked -Recurse -File | Where-Object { $_.Extension -in '.sit','.sea','.hqx','.bin' }) {
                $n++
                $deeper = Assert-F117OutputPath -Path (Join-Path $Work "mac-unpacked-$n")
                if (Test-Path -LiteralPath $deeper) { Remove-Item -LiteralPath $deeper -Recurse -Force }
                & $unar -q -o $deeper -k visible $inner.FullName | Out-Host
                if ($LASTEXITCODE -eq 0 -and (Try-Import $deeper)) { return }
            }
        }
    }

    $problem = $null
    # An unpacked copy or the sound file itself needs nothing more. Otherwise unpack: the source itself if it is an archive, or the
    # archives inside a folder.
    if (-not (Try-Import $Source)) {
        $archives = @()
        if (Test-Path -LiteralPath $Source -PathType Leaf) { if (-not $got.Sounds) { $archives = @(Get-Item -LiteralPath $Source) } }
        else { $archives = @(Get-ChildItem -LiteralPath $Source -Recurse -File | Where-Object { $_.Extension -in '.sit','.sitx','.sea','.hqx','.bin','.cpt','.zip' }) }
        if ($archives) { try { Import-FromArchives $archives } catch { $problem = $_.Exception.Message } }
        if (-not $got.Sounds -and -not $got.Graphics) {
            if ($problem) { throw $problem }
            if (-not $archives) { throw 'No Mac sound file, program file or Mac archive was found there.' }
            throw 'The Mac archives were unpacked but none holds the game''s files (F117a Sound, or the program, art and worlds of release 2.1).'
        }
    }
    $count = if ($got.Sounds) { @(Get-ChildItem -LiteralPath $SoundsOut -Filter '*.wav').Count } else { 0 }
    return [pscustomobject]@{ Sounds = $count; Graphics = $got.Graphics; Problem = $problem }
}

# The two lines both callers print: what came in, and what the missing part costs.
function Get-F117MacCopyText([Parameter(Mandatory=$true)]$Result) {
    $why = if ($Result.Problem) { " ($($Result.Problem))" } else { '' }
    if ($Result.Sounds) { "Mac sounds imported: $($Result.Sounds) recordings" } else { "Mac sounds not imported: no F117a Sound file there$why. The DOS sound plays." }
    if ($Result.Graphics) { 'Mac graphics files imported: turn on Mac graphics in the game''s Display settings' }
    else { "Mac graphics files not imported: they need the program, art and worlds files of the Mac release 2.1$why. The DOS graphics are shown." }
}
