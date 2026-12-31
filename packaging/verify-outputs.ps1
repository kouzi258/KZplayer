#requires -Version 5.1
[CmdletBinding()]
param([string]$OutputDir)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (!$OutputDir) { $OutputDir = Join-Path $PSScriptRoot '../output' }
$root=(Resolve-Path -LiteralPath $OutputDir).Path

function Test-Artifact([string]$Relative) {
    $file=Join-Path $root $Relative
    $name=Split-Path -Leaf $file
    $hash=(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
    if ((Get-Content -LiteralPath "$file.sha256" -Raw).Trim() -ne "$hash  $name") {
        throw "Checksum mismatch: $Relative"
    }
    if ($Relative.EndsWith('.tar.gz')) {
        $python = if ($env:OS -eq 'Windows_NT') { 'python.exe' } else { 'python3' }
        & $python "$PSScriptRoot/../QtMusicServerFastify/deployment/linux_release.py" $file
        if ($LASTEXITCODE) { throw "Bad Linux archive: $Relative" }
        Write-Output "OK  $Relative"
        return
    }
    $release=$Relative.StartsWith('release/')
    $archive=[IO.Compression.ZipFile]::OpenRead($file)
    try {
        $paths=@($archive.Entries | ForEach-Object { $_.FullName.Replace('\','/') })
        if ($paths -match '(^|/)\.\.(/|$)|^/|(^|/)(\.local-admin|\.smoke-data|node_modules|\.env)(/|$)|\.(key|pem|p12|jks|dpapi|log|sqlite|db|pdb|obj)$') {
            throw "Unsafe or private archive contents: $Relative"
        }
        if ($Relative.Contains('/server/')) {
            if ($archive.Entries.FullName -match '\\' -or $paths -match '/(src|scripts|music|data)/|\.test\.|benchmark|mysql-interruption') {
                throw "Unexpected development files or paths: $Relative"
            }
            $base='QtMusicServerFastify/'
            $required=@('dist/main.js','dist/admin/adminApp.js','package.json','README.md')
            if ($release) {
                $required+=@('Dockerfile','deployment/compose.yaml','deployment/admin-device.pub','deployment/admin-bridge.mjs')
                if ($paths -match 'preview|/tests/|admin-gateway|admin-local') {throw 'Preview in release archive'}
            } else {
                $required+=@('tests/preview.mjs','Preview-Admin.cmd','deployment/admin-gateway.mjs')
                if ($paths -match '\.pub$|admin-bridge|admin-local|compose\.yaml|Dockerfile') {throw 'Deployment assets in test archive'}
            }
            foreach ($item in $required) {
                if (($base+$item) -notin $paths) {throw "Missing $item in $Relative"}
            }
        } elseif ($Relative.Contains('/windows/')) {
            $reader=[IO.StreamReader]::new($archive.GetEntry('manifest.json').Open())
            try { $manifest=$reader.ReadToEnd() | ConvertFrom-Json } finally { $reader.Dispose() }
            $expected=if($release){'Release'}else{'Test'}
            if ($manifest.channel -ne $expected -or 'QtMusic.exe' -notin $paths -or
                ('portable.flag' -in $paths) -eq $release -or ('ACCEPTANCE.md' -in $paths) -eq $release) {
                throw "Wrong Windows package channel: $Relative"
            }
        } elseif ('AndroidManifest.xml' -notin $paths -or 'classes.dex' -notin $paths) {
            throw "Invalid APK: $Relative"
        }
        Write-Output "OK  $Relative  $($paths.Count) entries"
    } finally { $archive.Dispose() }
}

Test-Artifact 'release/server/QtMusicServer-Linux.tar.gz'
Test-Artifact 'test/server/QtMusicServer-test.zip'
Test-Artifact 'release/windows/QtMusic-Windows-x64.zip'
Test-Artifact 'test/windows/QtMusic-Windows-x64-test.zip'
Test-Artifact 'test/android/QtMusic-Link-test.apk'
if (Test-Path -LiteralPath (Join-Path $root 'release/android/QtMusic-Link.apk')) {
    Test-Artifact 'release/android/QtMusic-Link.apk'
}
