# Validate before any output is created. Only launcher setup can install at the
# root of its extracted source package. The game folder is always protected.
function Assert-F117OutputPath {
    [CmdletBinding()]
    param([Parameter(Mandatory=$true)][string]$Path,[string]$GameDirectory,[switch]$LauncherInstall)
    $absolute = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path).TrimEnd('\','/')
    $repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')).TrimEnd('\')
    # RecompLauncher's install is its extracted source package (no .git): the package root, and its library folder (setup-library.ps1),
    # which every step of a launcher install writes to ($global:F117LauncherInstall, set by setup.ps1).
    $launcher = $LauncherInstall -or $global:F117LauncherInstall
    $lib = Join-Path $repo 'library'
    $allowPackageRoot = $launcher -and -not (Test-Path -LiteralPath (Join-Path $repo '.git')) -and
        ($absolute -ieq $repo -or $absolute -ieq $lib -or $absolute.StartsWith($lib + '\', [StringComparison]::OrdinalIgnoreCase))
    $source = if (-not $allowPackageRoot) { $repo }
    foreach ($protected in @($source,$GameDirectory)) {
        if (-not $protected) { continue }
        $root = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($protected).TrimEnd('\','/')
        if ($absolute -ieq $root -or $absolute.StartsWith($root+'\',[StringComparison]::OrdinalIgnoreCase)) {
            throw 'Choose an output folder outside the source and game installation.'
        }
    }
    $ancestor = $absolute
    while ($ancestor) {
        if (Test-Path -LiteralPath $ancestor) {
            $item = Get-Item -LiteralPath $ancestor -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw 'Output paths through links or junctions are not supported. Choose a direct folder.'
            }
            if ($item.PSIsContainer -and ((Test-Path -LiteralPath (Join-Path $ancestor 'VGAME.EXE')) -or (Test-Path -LiteralPath (Join-Path $ancestor 'F117.COM')) -or (Test-Path -LiteralPath (Join-Path $ancestor 'F-117A/VGAME.EXE')))) {
                throw 'Output inside a game installation is forbidden. Choose another folder.'
            }
        }
        $parent = Split-Path $ancestor -Parent
        if ($parent -eq $ancestor) { break }
        $ancestor = $parent
    }
    return $absolute
}
