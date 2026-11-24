param([string]$Python = 'python')
$ErrorActionPreference = 'Stop'
$repo = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Push-Location -LiteralPath $repo
try {
    & $Python (Join-Path $PSScriptRoot 'style_catalog.py')
    if ($LASTEXITCODE -ne 0) { throw 'Failed to inventory active artwork.' }
    & $Python (Join-Path $PSScriptRoot 'package_cute_v2.py')
    if ($LASTEXITCODE -ne 0) { throw 'Failed to package design review.' }
} finally { Pop-Location }
