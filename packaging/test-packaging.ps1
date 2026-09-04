#requires -Version 5.1
param([Parameter(Mandatory=$true)][string]$PackageDir)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $PackageDir).Path
$verify = Join-Path $PSScriptRoot 'verify-package.ps1'
function ExpectFailure([scriptblock]$action, [string]$pattern) {
    $message = ''
    try { & $action | Out-Null } catch { $message = $_.Exception.Message }
    if ($message -notmatch $pattern) { throw "Expected '$pattern', got '$message'" }
}
& $verify -PackageDir $root
ExpectFailure { & (Join-Path $PSScriptRoot 'package.ps1') -BuildDir (Join-Path $root 'missing-build') -OutputZip (Join-Path $root 'absent.zip') } 'Required file missing'
$unexpected = Join-Path $root 'config.ini'
if (Test-Path -LiteralPath $unexpected) { throw 'Test requires a pristine package' }
try {
    [IO.File]::WriteAllText($unexpected, 'test-only')
    ExpectFailure { & $verify -PackageDir $root } 'Unlisted package file'
} finally { if (Test-Path -LiteralPath $unexpected) { Remove-Item -LiteralPath $unexpected } }
$readme = Join-Path $root 'README.md'
$original = [IO.File]::ReadAllBytes($readme)
try {
    [IO.File]::AppendAllText($readme, 'corrupt')
    ExpectFailure { & $verify -PackageDir $root } 'Hash/size mismatch'
} finally { [IO.File]::WriteAllBytes($readme, $original) }
$manifestPath = Join-Path $root 'manifest.json'
$original = [IO.File]::ReadAllBytes($manifestPath)
try {
    $manifest = Get-Content -Raw -LiteralPath $manifestPath | ConvertFrom-Json
    $manifest.files[0].path = '../escape.dll'
    $manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $manifestPath -Encoding UTF8
    ExpectFailure { & $verify -PackageDir $root } 'Invalid/duplicate manifest path'
} finally { [IO.File]::WriteAllBytes($manifestPath, $original) }
$collision = Join-Path $root 'existing.zip'
if (Test-Path -LiteralPath $collision) { throw 'Test output already exists' }
try {
    [IO.File]::WriteAllText($collision, 'keep')
    ExpectFailure { & (Join-Path $PSScriptRoot 'package.ps1') -OutputZip $collision } 'Output already exists'
    if ([IO.File]::ReadAllText($collision) -ne 'keep') { throw 'Existing output changed' }
} finally { if (Test-Path -LiteralPath $collision) { Remove-Item -LiteralPath $collision } }
& $verify -PackageDir $root
Write-Output 'PASS: valid package, missing input, unexpected content, corruption, traversal and output collision'
