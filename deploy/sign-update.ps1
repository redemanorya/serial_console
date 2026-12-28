[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version,
    [string]$Directory = (Join-Path $PSScriptRoot '..\dist')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'release-key.ps1')
$key = Open-SerialReleaseKey
try {
    foreach ($suffix in @('.zip', '-Setup.exe')) {
        $name = "SerialDebugPlatform-v$Version-Windows-x64$suffix"
        $path = (Resolve-Path -LiteralPath (Join-Path $Directory $name)).Path
        $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
        $manifest = [IO.File]::ReadAllText("$path.sha256").Trim()
        if ($manifest -cne "$hash *$name" -and $manifest -cne "$hash  $name") { throw "Checksum mismatch: $name" }
        $bytes = [Text.Encoding]::ASCII.GetBytes($manifest+[char]10)
        $signature = $key.SignData($bytes,[Security.Cryptography.CryptoConfig]::MapNameToOID('SHA256'))
        [IO.File]::WriteAllBytes("$path.sha256.sig",$signature)
        Write-Output "Signed $name"
    }
} finally { $key.Dispose() }
