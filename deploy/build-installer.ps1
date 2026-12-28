[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidatePattern('\A[0-9]+\.[0-9]+\.[0-9]+(-rc[1-9][0-9]*)?\z')]
    [string]$Version,

    [Parameter(Mandatory)]
    [string]$PortableDirectory,

    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\dist'),

    [string]$Iscc = 'ISCC.exe'
)

$ErrorActionPreference = 'Stop'

$compiler = (Get-Command -Name $Iscc -CommandType Application -ErrorAction Stop |
    Select-Object -First 1).Source
$payload = Get-Item -LiteralPath $PortableDirectory
if (-not $payload.PSIsContainer) {
    throw "Expected a portable package directory: $PortableDirectory"
}

foreach ($requiredFile in @('serial-monitor.exe', 'serial-monitor-cli.exe', 'serial-update.exe', 'qt.conf', 'Qt6Core.dll', 'platforms\qwindows.dll', 'LICENSE')) {
    if (-not (Test-Path -LiteralPath (Join-Path $payload.FullName $requiredFile) -PathType Leaf)) {
        throw "Portable package is missing $requiredFile."
    }
}

$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
$payloadPrefix = $payload.FullName.TrimEnd('\') + '\'
if (($outputPath.TrimEnd('\') + '\').StartsWith($payloadPrefix, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw 'The output directory must be outside the portable package directory.'
}
[void][System.IO.Directory]::CreateDirectory($outputPath)

$scriptPath = Join-Path $PSScriptRoot 'emberInter.iss'
& $compiler /Q "/O$outputPath" "/DReleaseVersion=$Version" "/DPayloadDir=$($payload.FullName)" $scriptPath
if ($LASTEXITCODE -ne 0) {
    throw "Inno Setup failed with exit code $LASTEXITCODE."
}

$setupName = "SerialDebugPlatform-v$Version-Windows-x64-Setup.exe"
$setupPath = Join-Path $outputPath $setupName
$sha256 = (Get-FileHash -LiteralPath $setupPath -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -LiteralPath "$setupPath.sha256" -Value "$sha256 *$setupName" -Encoding Ascii
& (Join-Path $PSScriptRoot 'write-update-manifest.ps1') -Version $Version -Directory $outputPath
Write-Output "Installer: $setupPath"
Write-Output "SHA-256: $setupPath.sha256"
