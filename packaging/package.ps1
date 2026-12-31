#requires -Version 5.1
[CmdletBinding()]
param([string]$BuildDir = 'build', [string]$OutputZip,
      [string]$QtBinDir, [string]$VCRuntimeDir,
      [ValidateSet('Release','Test')][string]$Channel = 'Release')
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = Split-Path $PSScriptRoot -Parent
function AbsolutePath([string]$path) {
    if (![IO.Path]::IsPathRooted($path)) { $path = Join-Path $repo $path }
    [IO.Path]::GetFullPath($path)
}
function RequiredFile([string]$path) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required file missing: $path" }
    if ((Get-Item -LiteralPath $path).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Reparse point: $path" }
}
function CopyRuntimeFile([string]$source, [string]$relative) {
    RequiredFile $source
    $target = Join-Path $stage $relative
    [IO.Directory]::CreateDirectory((Split-Path $target -Parent)) | Out-Null
    Copy-Item -LiteralPath $source -Destination $target
}
function AssertX64([string]$path) {
    $stream = [IO.File]::OpenRead($path)
    $reader = New-Object IO.BinaryReader($stream)
    try {
        if ($reader.ReadUInt16() -ne 0x5a4d) { throw "Not a PE binary: $path" }
        $stream.Position = 0x3c
        $offset = $reader.ReadInt32()
        if ($offset -lt 64 -or $offset -gt $stream.Length - 6) { throw "Invalid PE header: $path" }
        $stream.Position = $offset
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) { throw "Expected Windows x64: $path" }
    } finally { $reader.Dispose() }
}
if (!$OutputZip) {
    $OutputZip = if ($Channel -eq 'Test') { 'output/test/windows/QtMusic-Windows-x64-test.zip' }
                 else { 'output/release/windows/QtMusic-Windows-x64.zip' }
}
$build = AbsolutePath $BuildDir
$output = AbsolutePath $OutputZip
$other = if ($Channel -eq 'Test') { 'release' } else { 'test' }
$excluded = (AbsolutePath "output/$other") + [IO.Path]::DirectorySeparatorChar
if ($output.StartsWith($excluded, [StringComparison]::OrdinalIgnoreCase)) { throw 'Wrong output channel' }
if ([IO.Path]::GetExtension($output) -ne '.zip') { throw 'OutputZip must end in .zip' }
foreach ($path in @($output, "$output.sha256")) {
    if (Test-Path -LiteralPath $path) { throw "Output already exists; choose a new name: $path" }
}
$cachePath = Join-Path $build 'CMakeCache.txt'
RequiredFile $cachePath
$cache = @{}
foreach ($line in Get-Content -LiteralPath $cachePath) {
    if ($line -match '^([^#/:][^:]*):[^=]+=(.*)$') { $cache[$matches[1]] = $matches[2] }
}
$binaryDir = Join-Path $build 'Release'
if (!(Test-Path -LiteralPath (Join-Path $binaryDir 'QtMusic.exe'))) {
    if (!$cache.ContainsKey('CMAKE_BUILD_TYPE') -or $cache['CMAKE_BUILD_TYPE'] -ne 'Release') {
        throw 'No Release/QtMusic.exe; single-config builds require CMAKE_BUILD_TYPE=Release'
    }
    $binaryDir = $build
}
$exe = Join-Path $binaryDir 'QtMusic.exe'
RequiredFile $exe
AssertX64 $exe
if (!$QtBinDir) {
    if (!$cache.ContainsKey('Qt6_DIR')) { throw 'Qt6_DIR missing; specify -QtBinDir' }
    $QtBinDir = [IO.Path]::GetFullPath((Join-Path $cache['Qt6_DIR'] '../../../bin'))
}
$QtBinDir = AbsolutePath $QtBinDir
$deploy = Join-Path $QtBinDir 'windeployqt.exe'
RequiredFile $deploy
RequiredFile (Join-Path $QtBinDir 'qtpaths.exe')
AssertX64 (Join-Path $QtBinDir 'Qt6Core.dll')
if (!$VCRuntimeDir) {
    $vs = $cache['CMAKE_GENERATOR_INSTANCE']
    if (!$vs -and $cache['CMAKE_CXX_COMPILER'] -match '^(.*)[\\/]VC[\\/]Tools[\\/]MSVC[\\/]') {
        $vs = $matches[1]
    }
    if (!$vs) { throw 'Specify -VCRuntimeDir (x64 Microsoft.VC*.CRT)' }
    $redist = Join-Path $vs 'VC/Redist/MSVC'
    $versions = @(Get-ChildItem -LiteralPath $redist -Directory | Where-Object Name -Match '^\d' | Sort-Object Name -Descending)
    foreach ($version in $versions) {
        $crt = @(Get-ChildItem -LiteralPath (Join-Path $version.FullName 'x64') -Directory -ErrorAction SilentlyContinue |
            Where-Object Name -Match '^Microsoft\.VC\d+\.CRT$')
        if ($crt.Count) { $VCRuntimeDir = $crt[0].FullName; break }
    }
}
if (!$VCRuntimeDir) { throw 'MSVC x64 redistributable not found; specify -VCRuntimeDir' }
$VCRuntimeDir = AbsolutePath $VCRuntimeDir
foreach ($name in @('msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll')) { RequiredFile (Join-Path $VCRuntimeDir $name) }
$pluginNames = @('QtMusicMusicAssistantPlugin', 'QtMusicLanLibraryPlugin', 'QtMusicPlaylistPlugin', 'QtMusicThemeSwitcherPlugin',
    'QtMusicOnlineMusicPlugin', 'QtMusicUploadPlugin', 'QtMusicMailboxPlugin', 'QtMusicDesktopPetPlugin', 'QtMusicVisualizerPlugin',
    'QtMusicAdminPlugin', 'QtMusicMvPlayerPlugin', 'QtMusicPlaybackSpeedPlugin', 'QtMusicSleepTimerPlugin', 'QtMusicVolumeControlPlugin', 'QtMusicPhoneLinkPlugin')
if (Test-Path -LiteralPath (Join-Path $binaryDir 'app_plugins/QtMusicBoardLinkPlugin.dll')) {
    $pluginNames += 'QtMusicBoardLinkPlugin'
}
if (Test-Path -LiteralPath (Join-Path $binaryDir 'app_plugins/QtMusicDeepSeekVoicePlugin.dll')) {
    $pluginNames += 'QtMusicDeepSeekVoicePlugin'
}
foreach ($name in $pluginNames) { RequiredFile (Join-Path $binaryDir "app_plugins/$name.dll") }
foreach ($name in @('libvlc.dll', 'libvlccore.dll', 'mylog.dll')) { RequiredFile (Join-Path $binaryDir $name) }
$vlcRoot = Join-Path $binaryDir 'plugins'
if (!(Test-Path -LiteralPath $vlcRoot -PathType Container)) { throw 'VLC plugins directory missing' }
$vlcFiles = @(Get-ChildItem -LiteralPath $vlcRoot -Recurse -File -Filter '*.dll')
if (!$vlcFiles.Count) { throw 'VLC runtime plugins are empty' }
if (@(Get-ChildItem -LiteralPath $vlcRoot -Recurse -Force |
        Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }).Count) { throw 'VLC runtime tree contains a reparse point' }
[IO.Directory]::CreateDirectory((Split-Path $output -Parent)) | Out-Null
$work = Join-Path (Split-Path $output -Parent) ('.qtmusic-package-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $work 'payload'
$archive = Join-Path $work 'package.zip'
$oldPath = $env:PATH
try {
    [IO.Directory]::CreateDirectory($stage) | Out-Null
    CopyRuntimeFile $exe 'QtMusic.exe'
    foreach ($name in $pluginNames) { CopyRuntimeFile (Join-Path $binaryDir "app_plugins/$name.dll") "app_plugins/$name.dll" }
    foreach ($name in @('libvlc.dll', 'libvlccore.dll', 'mylog.dll')) { CopyRuntimeFile (Join-Path $binaryDir $name) $name }
    foreach ($file in $vlcFiles) {
        $relative = $file.FullName.Substring($vlcRoot.Length).TrimStart('\', '/')
        CopyRuntimeFile $file.FullName "plugins/$relative"
    }
    foreach ($file in Get-ChildItem -LiteralPath $VCRuntimeDir -File -Filter '*.dll') { CopyRuntimeFile $file.FullName $file.Name }
    # Scan the application and business DLLs, including plugin-only Qt dependencies.
    $env:PATH = "$QtBinDir;$oldPath"
    $targets = @((Join-Path $stage 'QtMusic.exe')) + @($pluginNames | ForEach-Object { Join-Path $stage "app_plugins/$_.dll" })
    & $deploy --release --no-compiler-runtime --no-translations --no-system-d3d-compiler --no-system-dxc-compiler `
        --qtpaths (Join-Path $QtBinDir 'qtpaths.exe') --dir $stage @targets
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed: $LASTEXITCODE" }
    CopyRuntimeFile (Join-Path $repo 'config.example.ini') 'config.example.ini'
    CopyRuntimeFile (Join-Path $PSScriptRoot 'windows-runtime.md') 'README.md'
    if ($pluginNames -contains 'QtMusicBoardLinkPlugin') {
        CopyRuntimeFile (Join-Path $repo 'firmware/lingxi/README.md') 'docs/lingxi.md'
    }
    if ($pluginNames -contains 'QtMusicDeepSeekVoicePlugin') {
        CopyRuntimeFile (Join-Path $repo 'docs/deepseek-voice.md') 'docs/deepseek-voice.md'
    }
    CopyRuntimeFile (Join-Path $repo 'plugins/desktop_pet/assets/LICENSE-WHALE-GIRL') 'licenses/desktop_pet/LICENSE-WHALE-GIRL'
    CopyRuntimeFile (Join-Path $repo 'plugins/desktop_pet/assets/NOTICE.md') 'licenses/desktop_pet/NOTICE.md'
    if ($Channel -eq 'Test') {
        CopyRuntimeFile (Join-Path $PSScriptRoot 'ACCEPTANCE.md') 'ACCEPTANCE.md'
        [IO.File]::WriteAllText((Join-Path $stage 'portable.flag'), 'QtMusic local test')
    }
    CopyRuntimeFile (Join-Path $PSScriptRoot 'verify-package.ps1') 'verify-package.ps1'
    foreach ($file in Get-ChildItem -LiteralPath $stage -Recurse -File -Filter '*.dll') { AssertX64 $file.FullName }
    $files = @(Get-ChildItem -LiteralPath $stage -Recurse -File | Sort-Object FullName | ForEach-Object {
        [ordered]@{ path = $_.FullName.Substring($stage.Length + 1).Replace('\', '/'); bytes = $_.Length
            sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant(); version = $_.VersionInfo.FileVersion }
    })
    $revision = (& git -C $repo rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0) { throw 'Cannot read Git revision' }
    $dirty = [bool](& git -C $repo status --porcelain)
    $manifest = [ordered]@{
        schema = 1; product = 'QtMusic'; configuration = 'Release'; architecture = 'x64'; channel = $Channel
        sourceRevision = $revision; sourceDirty = $dirty; createdUtc = [DateTime]::UtcNow.ToString('o')
        qtVersion = (Get-Item -LiteralPath (Join-Path $stage 'Qt6Core.dll')).VersionInfo.FileVersion
        businessPlugins = $pluginNames; files = $files
    }
    $manifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $stage 'manifest.json') -Encoding UTF8
    & (Join-Path $PSScriptRoot 'verify-package.ps1') -PackageDir $stage
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [IO.Compression.ZipFile]::CreateFromDirectory($stage, $archive, [IO.Compression.CompressionLevel]::Optimal, $false)
    $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::Move($archive, $output)
    "$hash  $([IO.Path]::GetFileName($output))" | Set-Content -LiteralPath "$output.sha256" -Encoding ASCII
    Write-Output "Package: $output"
    Write-Output "SHA256: $hash"
} finally {
    $env:PATH = $oldPath
    $resolved = [IO.Path]::GetFullPath($work)
    $parent = [IO.Path]::GetFullPath((Split-Path $output -Parent)).TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    if (!$resolved.StartsWith($parent, [StringComparison]::OrdinalIgnoreCase) -or
        !(Split-Path $resolved -Leaf).StartsWith('.qtmusic-package-')) { throw 'Unsafe cleanup target' }
    if (Test-Path -LiteralPath $resolved) { Remove-Item -LiteralPath $resolved -Recurse -Force }
}
