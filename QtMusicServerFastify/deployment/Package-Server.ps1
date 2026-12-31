#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Destination,
    [ValidateSet('Release','Test')][string]$Channel='Release'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = (Resolve-Path -LiteralPath "$PSScriptRoot/..").Path
$repo = Split-Path -Parent $root
$release = $Channel -eq 'Release'
$name = if ($release) { 'QtMusicServer-Linux.tar.gz' } else { 'QtMusicServer-test.zip' }
if (!$Destination) { $Destination = Join-Path $repo "output/$($Channel.ToLowerInvariant())/server/$name" }
$target = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
$other = if ($release) { 'test' } else { 'release' }
$excluded = (Join-Path $repo "output/$other") + [IO.Path]::DirectorySeparatorChar
if ($target.StartsWith($excluded, [StringComparison]::OrdinalIgnoreCase)) { throw 'Wrong output channel' }
$linuxRelease = $release -and $target.EndsWith('.tar.gz', [StringComparison]::OrdinalIgnoreCase)
if (!$linuxRelease -and [IO.Path]::GetExtension($target) -ne '.zip') {
    throw 'Linux releases use .tar.gz, local previews use .zip'
}
if ((Test-Path -LiteralPath $target) -or (Test-Path -LiteralPath "$target.sha256")) {
    throw 'Output already exists. Supply a new -Destination or archive the current files first.'
}
$parent = Split-Path -Parent $target
[void][IO.Directory]::CreateDirectory($parent)
$work = Join-Path $parent ('.qtmusic-server-' + [guid]::NewGuid().ToString('N'))
$payload = Join-Path $work 'QtMusicServerFastify'
$archive = if ($linuxRelease) { Join-Path $work 'payload.tar.gz' } else { Join-Path $work 'payload.zip' }
$utf8 = [Text.UTF8Encoding]::new($false)

function Copy-ServerAsset([string]$Name, [string]$As = $Name) {
    $item = Get-Item -LiteralPath (Join-Path $root $Name) -Force
    if ($item.PSIsContainer -or ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Unexpected input: $Name"
    }
    $dest = Join-Path $payload $As
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $dest))
    [IO.File]::Copy($item.FullName, $dest)
}
function Write-ServerText([string]$Name, [string]$Text) {
    [IO.File]::WriteAllText((Join-Path $payload $Name), $Text.Replace([string][char]13,''), $utf8)
}

Push-Location -LiteralPath $root
try {
    [void][IO.Directory]::CreateDirectory($payload)
    # Compile to a new directory so removed modules or dev fixtures in dist cannot leak into an archive.
    & pnpm exec tsc -p tsconfig.json --outDir "$payload/dist"
    if ($LASTEXITCODE) { throw 'Server build failed' }
    foreach ($file in Get-ChildItem -LiteralPath "$payload/dist" -Recurse -File -Force) {
        if ($file.Name -notmatch '\.js$' -or $file.Name -match '\.(test|spec)\.js$') {
            throw "Unexpected compiler output: $($file.Name)"
        }
    }
    Copy-ServerAsset 'pnpm-lock.yaml'
    Copy-ServerAsset 'pnpm-workspace.yaml'
    $package = Get-Content -LiteralPath package.json -Raw -Encoding UTF8 | ConvertFrom-Json
    $entry = if ($release) { 'node dist/main.js' } else { 'node tests/preview.mjs' }
    $package.scripts = [ordered]@{start=$entry}
    Write-ServerText 'package.json' ($package | ConvertTo-Json -Depth 8)
    Copy-ServerAsset 'deployment/admin-proof.mjs'
    if ($release) {
        foreach ($file in @('healthcheck.mjs','admin-device.pub','admin.mjs','admin-cli.mjs','admin-bridge.mjs')) {
            Copy-ServerAsset "deployment/$file"
        }
        Write-ServerText 'deployment/start.sh' ([IO.File]::ReadAllText("$root/deployment/start.sh"))
        $compose = [IO.File]::ReadAllText("$root/deployment/compose.yaml")
        $example = [IO.File]::ReadAllText("$root/deployment/.env.example")
        if ($linuxRelease) {
            $compose = $compose.Replace('Run start.sh or start.ps1 first', 'Run ./start.sh --init first')
            $example = $example.Replace('Windows accepts D:/Music. ', '')
        } else {
            Copy-ServerAsset 'deployment/start.ps1'
        }
        Write-ServerText 'deployment/compose.yaml' $compose
        Write-ServerText 'deployment/.env.example' $example
        Copy-ServerAsset '.env.example'
        Copy-ServerAsset 'deployment/release.md' 'README.md'
        # Share the native dependency and runtime stages with the source build.
        $docker = [IO.File]::ReadAllText("$root/Dockerfile")
        $first = $docker.IndexOf('FROM dependencies AS build')
        $last = $docker.IndexOf('FROM node:22-bookworm-slim AS runtime')
        if ($first -lt 0 -or $last -le $first) { throw 'Unexpected Docker build stages' }
        $docker = $docker.Substring(0,$first).Replace('pnpm install --frozen-lockfile','pnpm install --prod --frozen-lockfile') +
                  "FROM dependencies AS build" + [char]10 + "COPY dist ./dist" + [char]10 + $docker.Substring($last)
        Write-ServerText 'Dockerfile' $docker
        $ignore = [IO.File]::ReadAllText("$root/.dockerignore").Replace('!tsconfig.json','').Replace('!src/','!dist/')
        Write-ServerText '.dockerignore' $ignore
    } else {
        Copy-ServerAsset 'deployment/admin-gateway.mjs'
        Copy-ServerAsset 'tests/preview.mjs'
        Copy-ServerAsset 'tests/Preview-Admin.cmd' 'Preview-Admin.cmd'
        Copy-ServerAsset 'tests/preview.md' 'README.md'
    }
    if ($linuxRelease) {
        $python = if ($env:OS -eq 'Windows_NT') { 'python.exe' } else { 'python3' }
        & $python "$PSScriptRoot/linux_release.py" $archive --pack $payload
        if ($LASTEXITCODE) { throw 'Linux server archive failed validation' }
        $names = @(Get-ChildItem -LiteralPath $payload -Recurse -File -Force)
    } else {
        # Keep the Windows preview and explicitly requested legacy ZIP format.
        $zip = [IO.Compression.ZipFile]::Open($archive,[IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($file in Get-ChildItem -LiteralPath $payload -Recurse -File -Force) {
                $relative = $file.FullName.Substring($work.Length+1).Replace('\','/')
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,$file.FullName,$relative)
            }
        } finally { $zip.Dispose() }
        $check = [IO.Compression.ZipFile]::OpenRead($archive)
        try {
            $names = @($check.Entries.FullName)
            if ($names -match '\\|(^|/)\.\.(/|$)|^/') { throw 'Unsafe archive path' }
            $forbidden = '\.(dpapi|p12|pem|key|log|db|ts|map)$|/\.env$|/(node_modules|\.local-admin|src|scripts|data|music|\.smoke-data)/'
            if ($release) {
                $forbidden += '|/tests/|preview|mysql-interruption|admin-local|admin-gateway|benchmark'
                $required = @('deployment/admin-device.pub','deployment/compose.yaml','deployment/start.sh','Dockerfile')
            } else {
                $forbidden += '|\.pub$|compose\.yaml|admin-local|admin-bridge|/start\.(sh|ps1)$'
                $required = @('Preview-Admin.cmd','tests/preview.mjs','deployment/admin-gateway.mjs')
            }
            if ($names -match $forbidden) { throw "Forbidden $Channel content: $($names -match $forbidden)" }
            foreach ($item in ($required + @('dist/main.js','dist/admin/adminApp.js','package.json'))) {
                if ("QtMusicServerFastify/$item" -notin $names) { throw "Missing $item" }
            }
        } finally { $check.Dispose() }
    }
    $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::Move($archive, $target)
    [IO.File]::WriteAllText("$target.sha256", "$hash  $([IO.Path]::GetFileName($target))" + [char]10, [Text.Encoding]::ASCII)
    Write-Output "$Channel ($($names.Count) files) $target"
} finally {
    Pop-Location
    $resolved = [IO.Path]::GetFullPath($work)
    if ((Split-Path -Parent $resolved) -ne $parent -or (Split-Path -Leaf $resolved) -notmatch '^\.qtmusic-server-[a-f0-9]{32}$') {
        throw 'Invalid staging path'
    }
    if (Test-Path -LiteralPath $resolved) { Remove-Item -LiteralPath $resolved -Recurse -Force }
}
