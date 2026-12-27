# Starts the installed game if it is this version or a newer one, else opens setup in a normal window of its own, where the player can answer its
# questions (this script's own input may be closed and its output a file). The starter that setup leaves in a Decomp Buddy folder runs it
# (launcher-starter.ps1). Words given to it are passed on to the game.
$ErrorActionPreference = 'Stop'
$package = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')).TrimEnd('\')
# source-version.txt: the commit's time (seconds since 1970) and id. git archive fills it in, setup copies it into the install folder.
function Get-SourceTime([string]$folder) {
    $file = Join-Path $folder 'source-version.txt'
    if ((Test-Path -LiteralPath $file) -and [IO.File]::ReadAllText($file) -match '^(\d+) ') { return [long]$Matches[1] }
    return [long]0
}
function Test-Game([string]$folder) {
    return (Test-Path -LiteralPath (Join-Path $folder 'f117a.exe')) -and (Test-Path -LiteralPath (Join-Path $folder 'library\dos\VGAME.EXE'))
}
try {
    $folder = $null
    if (Test-Game $package) { $folder = $package }          # built in this very folder (RecompLauncher, Quiver Launcher)
    else {
        $listed = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenNighthawk' -ErrorAction SilentlyContinue).InstallLocation
        foreach ($place in @($listed, (Join-Path $env:LOCALAPPDATA 'Programs\OpenNighthawk'))) {
            if ($place -and (Test-Game $place) -and (Get-SourceTime $place) -ge (Get-SourceTime $PSScriptRoot)) { $folder = $place; break }
        }
    }
    if (-not $folder) {
        Write-Host 'This version of OpenNighthawk is not installed yet: opening its setup.'
        Start-Process -FilePath (Join-Path $package 'setup.cmd') -WorkingDirectory $package
        exit 0
    }
    Write-Host "Starting $folder\f117a.exe"
    $words = @('--data', (Join-Path $folder 'library\dos')) + $args | ForEach-Object { '"' + (($_ -replace '(\\*)"', '$1$1\"') -replace '(\\+)$', '$1$1') + '"' }
    $game = Start-Process -FilePath (Join-Path $folder 'f117a.exe') -ArgumentList $words -WorkingDirectory $folder -PassThru -Wait
    exit $game.ExitCode
} catch {
    Write-Host ('OpenNighthawk could not be started: ' + $_.Exception.Message)
    exit 1
}
