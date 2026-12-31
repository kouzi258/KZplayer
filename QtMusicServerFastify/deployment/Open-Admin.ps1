param(
    [ValidateRange(1,65535)][int]$Port=19002,
    [ValidateRange(1,65535)][int]$UpstreamPort=9002,
    [switch]$NoBrowser
)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Security
$private=(Resolve-Path "$PSScriptRoot/../../.local-admin/device.dpapi").Path
$bytes=[Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($private),$null,[Security.Cryptography.DataProtectionScope]::CurrentUser)
try {
    $mode=if ($NoBrowser) { "console" } else { "open" }
    [Convert]::ToBase64String($bytes) | & node "$PSScriptRoot/admin-local.mjs" $Port $UpstreamPort $mode
    if ($LASTEXITCODE) {throw "QtMusic local admin failed to start."}
} finally { [Array]::Clear($bytes,0,$bytes.Length) }
