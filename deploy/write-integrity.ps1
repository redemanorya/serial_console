[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidatePattern('\A[0-9]+\.[0-9]+\.[0-9]+(-rc[1-9][0-9]*)?\z')]
    [string]$Version,
    [Parameter(Mandatory)][string]$Directory
)
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSEdition -eq 'Desktop') {
    Import-Module (Join-Path $PSHOME 'Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1')
}
. (Join-Path $PSScriptRoot 'release-key.ps1')
$root = (Get-Item -LiteralPath $Directory).FullName.TrimEnd('\')
$files = [ordered]@{}
foreach ($file in (Get-ChildItem -LiteralPath $root -Recurse -Force -File | Sort-Object FullName)) {
    $path = $file.FullName.Substring($root.Length + 1).Replace('\','/')
    if ($path -in @('integrity.json', 'integrity.json.sig')) { continue }
    if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $files.Contains($path)) {
        throw "Unexpected payload path: $path"
    }
    $files[$path] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
}
foreach ($expected in @('serial-monitor.exe','serial-monitor-cli.exe','serial-update.exe','qt.conf','platforms/qwindows.dll')) {
    if (!$files.Contains($expected)) { throw "Missing file: $expected" }
}
$manifest = [ordered]@{ schema = 1; version = "v$Version"; files = $files }
$bytes = [Text.Encoding]::UTF8.GetBytes((ConvertTo-Json -InputObject $manifest -Depth 4 -Compress))
if ($bytes.Length -gt 2MB) { throw 'Integrity manifest exceeds 2 MiB.' }
$key = Open-SerialReleaseKey
try {
    $sig = $key.SignData($bytes, [Security.Cryptography.CryptoConfig]::MapNameToOID('SHA256'))
    $path = Join-Path $root 'integrity.json'
    [IO.File]::WriteAllBytes($path, $bytes)
    [IO.File]::WriteAllBytes("$path.sig", $sig)
    Write-Output "Signed integrity manifest for $($files.Count) files."
} finally {
    $key.Dispose()
}
