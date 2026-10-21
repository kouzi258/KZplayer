[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
function Invoke-Docker {
    & docker @args
    if ($LASTEXITCODE -ne 0) { throw "Docker failed (exit $LASTEXITCODE)." }
}
if (-not (Get-Command docker -ErrorAction SilentlyContinue)) {
    throw 'Install Docker Desktop (Linux containers) and Compose v2 first.'
}
Push-Location $PSScriptRoot
try {
    Invoke-Docker compose version
    Invoke-Docker info
    if (-not (Test-Path -LiteralPath '.env')) {
        $rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
        try {
            $bytes = New-Object byte[] 32
            $rng.GetBytes($bytes)
            $password = [BitConverter]::ToString($bytes).Replace('-', '').ToLowerInvariant()
            $rng.GetBytes($bytes)
            $rootPassword = [BitConverter]::ToString($bytes).Replace('-', '').ToLowerInvariant()
        } finally { $rng.Dispose() }
        $content = "MYSQL_PASSWORD=$password`nMYSQL_ROOT_PASSWORD=$rootPassword`n"
        $stream = [System.IO.File]::Open((Join-Path $PSScriptRoot '.env'), [System.IO.FileMode]::CreateNew)
        try {
            $encoded = [System.Text.Encoding]::UTF8.GetBytes($content)
            $stream.Write($encoded, 0, $encoded.Length)
        } finally { $stream.Dispose() }
        Write-Host 'Created .env with random passwords. Keep this file private and backed up.'
    }
    New-Item -ItemType Directory -Path music -Force | Out-Null
    Invoke-Docker compose --env-file .env -f compose.yaml config --quiet
    Invoke-Docker compose --env-file .env -f compose.yaml up -d --build --wait --wait-timeout 300
    Invoke-Docker compose --env-file .env -f compose.yaml exec -T server node deployment/admin.mjs identity
    Write-Host 'Ready. Add https://<Docker-host-LAN-IP>:9001 in the LAN plugin (or your configured port).'
    Write-Host 'Pairing code: docker compose exec server node deployment/admin.mjs pairing-code'
} finally { Pop-Location }
