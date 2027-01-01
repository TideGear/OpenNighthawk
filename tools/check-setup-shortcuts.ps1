# Developer check (GitHub issue #10): setup's shortcuts in a plain folder, in a folder behind a junction, and in one that cannot be written. Creates only
# a fresh private scratch tree; never removes it. Nothing on the Desktop or in the Start menu is touched.
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Scratch)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'setup-paths.ps1')
$Scratch=Assert-F117OutputPath -Path $Scratch
if(Test-Path -LiteralPath $Scratch){throw 'Choose an unused check folder'}
New-Item -ItemType Directory -Path $Scratch | Out-Null
function Pass([string]$What,[bool]$Ok){if(-not $Ok){throw "FAIL: $What"};Write-Host "PASS: $What"}
$exe=Join-Path $env:SystemRoot 'System32\cmd.exe'
$plain=Join-Path $Scratch 'Desktop'; New-Item -ItemType Directory -Path $plain | Out-Null
$real=Join-Path $Scratch 'real'; New-Item -ItemType Directory -Path $real | Out-Null
$link=Join-Path $Scratch 'linked'; New-Item -ItemType Junction -Path $link -Target $real | Out-Null
foreach($d in $plain,$link){
    $at=Join-Path $d 'OpenNighthawk.lnk'
    Pass "shortcut made in $(Split-Path $d -Leaf)" (New-F117Shortcut -Path $at -Target $exe -Arguments '--data "C:\Games\F-117A"' -WorkingDirectory $Scratch)
    $s=(New-Object -ComObject WScript.Shell).CreateShortcut($at)
    Pass 'it starts the program with its arguments' ($s.TargetPath -ieq $exe -and $s.Arguments -eq '--data "C:\Games\F-117A"' -and $s.WorkingDirectory -ieq $Scratch)
}
Pass 'the linked folder''s own folder holds it' (Test-Path -LiteralPath (Join-Path $real 'OpenNighthawk.lnk'))
Pass 'a missing folder is told, not fatal' (-not (New-F117Shortcut -Path (Join-Path $Scratch 'nowhere\OpenNighthawk.lnk') -Target $exe))
$game=Join-Path $Scratch 'game'; New-Item -ItemType Directory -Path $game | Out-Null; Set-Content (Join-Path $game 'VGAME.EXE') 'path guard fixture only'
Pass 'none inside a game installation' (-not (New-F117Shortcut -Path (Join-Path $game 'OpenNighthawk.lnk') -Target $exe -GameDirectory $game) -and -not (Test-Path (Join-Path $game 'OpenNighthawk.lnk')))
# The other outputs still refuse real links, and take a folder in OneDrive: that one has the links' mark but no kind of link.
$said=''; try { $null=Assert-F117OutputPath -Path (Join-Path $link 'install') } catch { $said=$_.Exception.Message }
Pass 'an install folder behind a junction is refused' ($said -like 'Output paths through links*')
$mark=[IO.FileAttributes]::Directory -bor [IO.FileAttributes]::ReparsePoint
Pass 'a OneDrive folder is not a link' (-not (Test-F117Link ([pscustomobject]@{Attributes=$mark;LinkType=$null})))
Pass 'a junction is' (Test-F117Link (Get-Item -LiteralPath $link -Force))
Pass 'a mark of unknown kind is, where PowerShell cannot tell' (Test-F117Link ([pscustomobject]@{Attributes=$mark}))
Write-Host 'All setup shortcut checks passed.'
