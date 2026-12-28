# Install the unmodified static tree from the pinned PyPI wheel.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$target = Join-Path $PSScriptRoot '..\target'
$dest = Join-Path $target 'comfyui_frontend_v1.62.4'
$wheel = Join-Path $target 'comfyui_frontend_package-1.62.4-py3-none-any.whl'
$url = 'https://files.pythonhosted.org/packages/e1/31/09ed834f9a17be87a83fa9cb7c8bf3d0f85cfb4f1f9704d9dbd419969106/comfyui_frontend_package-1.62.4-py3-none-any.whl'
$sha256 = '1443289248527d0ae69784f4b454c43dfd0a095e608007ee1bcf4436ab556c77'
New-Item -ItemType Directory -Force -Path $target | Out-Null
if (!(Test-Path -LiteralPath $wheel) -or (Get-FileHash -LiteralPath $wheel).Hash -ne $sha256) {
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $wheel
}
if ((Get-FileHash -LiteralPath $wheel).Hash -ne $sha256) { throw 'Frontend wheel SHA-256 mismatch' }
$prefix = 'comfyui_frontend_package/static/'
$zip = [IO.Compression.ZipFile]::OpenRead($wheel)
try {
    $count = 0
    foreach ($entry in $zip.Entries) {
        if (!$entry.FullName.StartsWith($prefix) -or $entry.Name -eq '') { continue }
        $file = Join-Path $dest $entry.FullName.Substring($prefix.Length)
        [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file)) | Out-Null
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $file, $true)
        $count++
    }
} finally { $zip.Dispose() }
if (!$count -or !(Test-Path "$dest\index.html" -PathType Leaf) -or !(Test-Path "$dest\assets\*.js" -PathType Leaf)) {
    throw 'Incomplete ComfyUI frontend bundle'
}
Write-Output "Verified ComfyUI_frontend v1.62.4 ($count files) in $dest"
