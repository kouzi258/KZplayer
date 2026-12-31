# Run only on the Windows PC designated to manage this server.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Security
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$private=Join-Path $root '.local-admin/device.dpapi'
$public=Join-Path $PSScriptRoot 'admin-device.pub'
if ((Test-Path -LiteralPath $private) -or (Test-Path -LiteralPath $public)) {
    throw 'A key already exists. Back up and move both files before rotating this device.'
}
$pair=(& node -e "const {publicKey,privateKey}=require('node:crypto').generateKeyPairSync('ed25519');console.log(JSON.stringify({public:publicKey.export({format:'der',type:'spki'}).toString('base64'),private:privateKey.export({format:'der',type:'pkcs8'}).toString('base64')}))") | ConvertFrom-Json
if (!$pair.private) { throw 'Key generation failed' }
$bytes=[Convert]::FromBase64String($pair.private)
try {
    $sealed=[Security.Cryptography.ProtectedData]::Protect($bytes,$null,[Security.Cryptography.DataProtectionScope]::CurrentUser)
    New-Item -ItemType Directory -Path "$root/.local-admin" -Force | Out-Null
    [IO.File]::WriteAllBytes($private,$sealed)
    [IO.File]::WriteAllText($public,$pair.public,[Text.Encoding]::ASCII)
} finally { [Array]::Clear($bytes,0,$bytes.Length); $pair=$null }
Write-Host 'Device registered. Only deployment/admin-device.pub belongs on the server.'
