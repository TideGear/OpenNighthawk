# Optional RetroArch shader support: the official prebuilt librashader.dll (MPL-2.0) and Microsoft's DXC DLLs beside the game.
# Not fatal: without them the game runs as before and says why a --shader preset is off.
function Install-F117ShaderRuntime {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory=$true)][string]$InstallDir,
        [Parameter(Mandatory=$true)][string]$Work,
        [Parameter(Mandatory=$true)][string]$DxcExe,
        [string]$ArchiveFolder
    )
    $name = 'librashader-x86_64-windows-v0.12.0-optimized.zip'
    $url = 'https://github.com/SnowflakePowered/librashader/releases/download/librashader-v0.12.0/' + $name
    $hash = '521fe0f364bfa705883f9e99fb1733a3a24f0f403bcc5591b6b78f6cff289183'
    New-Item -ItemType Directory -Force -Path $Work | Out-Null
    $zip = Join-Path $Work $name
    if ($ArchiveFolder) { Copy-Item -LiteralPath (Join-Path $ArchiveFolder $name) -Destination $zip }
    else { Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $zip }
    try {
        if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $hash) { throw "Dependency checksum mismatch: $name." }
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $archive = [IO.Compression.ZipFile]::OpenRead($zip)
        try {
            $entry = $archive.GetEntry('librashader.dll')
            if (-not $entry) { throw 'librashader.dll is not in the archive.' }
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $InstallDir 'librashader.dll'), $true)
        } finally { $archive.Dispose() }
    } finally { Remove-Item -LiteralPath $zip -ErrorAction SilentlyContinue }
    $dxcBin = Split-Path $DxcExe
    foreach ($dll in 'dxcompiler.dll','dxil.dll') {
        $from = Join-Path $dxcBin $dll
        if (-not (Test-Path -LiteralPath $from)) { throw "$dll is not in the shader compiler package." }
        Copy-Item -LiteralPath $from -Destination (Join-Path $InstallDir $dll) -Force
    }
}
