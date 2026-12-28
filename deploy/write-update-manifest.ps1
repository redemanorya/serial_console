[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidatePattern('\A[0-9]+\.[0-9]+\.[0-9]+(-rc[1-9][0-9]*)?\z')]
    [string]$Version,
    [Parameter(Mandatory)][string]$Directory,
    [switch]$PortableOnly
)

$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSEdition -eq 'Desktop') {
    # A child of pwsh or MSYS2 can inherit a module path for a different PowerShell.
    Import-Module (Join-Path $PSHOME 'Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1')
}
$directoryPath = (Get-Item -LiteralPath $Directory).FullName
$tag = "v$Version"
$baseName = "SerialDebugPlatform-$tag-Windows-x64"

function Get-UpdatePackageInfo([string]$Name) {
    $file = Get-Item -LiteralPath (Join-Path $directoryPath $Name)
    if ($file.Length -le 0 -or $file.Length -gt 512MB) { throw "Invalid package size: $Name" }
    $digest = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $checksum = [IO.File]::ReadAllText($file.FullName + '.sha256').Trim()
    if ($checksum -cne "$digest *$Name" -and $checksum -cne "$digest  $Name") {
        throw "Checksum mismatch: $Name"
    }
    return [ordered]@{ name = $Name; size = $file.Length; sha256 = $digest }
}

# Do not include a stale Setup from a previous run when only the ZIP was rebuilt.
$packages = [ordered]@{}
if ($PortableOnly -or (Test-Path -LiteralPath (Join-Path $directoryPath "$baseName.zip"))) {
    $packages.portable = Get-UpdatePackageInfo "$baseName.zip"
}
if (-not $PortableOnly) {
    $packages.installer = Get-UpdatePackageInfo "$baseName-Setup.exe"
}

# ReleaseNotes.js contains a JSON object after "var notes =". Never execute the JS.
$source = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\src\gui\qml\ReleaseNotes.js'))
$match = [regex]::Match($source, '(?ms)^var notes\s*=\s*(\{.*\})\s*;?\s*\z')
if (-not $match.Success) { throw 'Cannot read bundled release notes.' }
$notes = ConvertFrom-Json -InputObject $match.Groups[1].Value
$lines = foreach ($row in $notes.$tag) {
    if ($row.Count -ne 2) { throw "Invalid release notes for $tag" }
    "[$($row[0])] $($row[1])"
}
$manifest = [ordered]@{
    schema = 1
    version = $tag
    generatedAt = [DateTime]::UtcNow.ToString("yyyy-MM-dd'T'HH:mm:ss'Z'")
    notes = [string]::Join([char]10, [string[]]@($lines))
    packages = $packages
}
$json = ConvertTo-Json -InputObject $manifest -Depth 5
$encoding = [Text.UTF8Encoding]::new($false)
if ($encoding.GetByteCount($json) -gt 256KB) { throw 'Update manifest exceeds 256 KiB.' }
$target = Join-Path $directoryPath 'latest.json'
$temp = Join-Path $directoryPath ('.latest-' + [Guid]::NewGuid().ToString('N') + '.tmp')
[IO.File]::WriteAllText($temp, $json, $encoding)
if ([IO.File]::Exists($target)) {
    [IO.File]::Replace($temp, $target, [System.Management.Automation.Language.NullString]::Value)
} else {
    [IO.File]::Move($temp, $target)
}
Write-Output "Update manifest: $target"
