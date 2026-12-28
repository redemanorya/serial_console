# Use only the existing user key corresponding to the public key shipped in the app.
function Open-SerialReleaseKey {
    $cp = [Security.Cryptography.CspParameters]::new(24)
    $cp.KeyContainerName = 'serial_console.release.v1'
    $cp.Flags = [Security.Cryptography.CspProviderFlags]::UseExistingKey
    $publicKey = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'update-public.xml')).Trim()
    $key = [Security.Cryptography.RSACryptoServiceProvider]::new($cp)
    if ($publicKey -cne $key.ToXmlString($false)) {
        $key.Dispose()
        throw 'Wrong release key.'
    }
    return $key
}
