#requires -Version 5.1
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$PackageDir)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$root = (Resolve-Path -LiteralPath $PackageDir).Path.TrimEnd('\', '/')
$manifest = Get-Content -Raw -LiteralPath (Join-Path $root 'manifest.json') | ConvertFrom-Json
if ($manifest.schema -ne 1 -or $manifest.product -ne 'QtMusic' -or
    $manifest.configuration -ne 'Release' -or $manifest.architecture -ne 'x64') { throw 'Unsupported package manifest' }
$kind = if ($manifest.PSObject.Properties.Name -contains 'packageKind') { $manifest.packageKind } else { 'full' }
if ($kind -notin @('full', 'core', 'plugin')) { throw 'Unsupported package kind' }
$knownPlugins = @('MusicAssistant', 'LanLibrary', 'Playlist', 'ThemeSwitcher', 'OnlineMusic', 'Upload', 'Mailbox', 'DesktopPet', 'Visualizer', 'Admin', 'DeepSeekVoice', 'MvPlayer', 'PlaybackSpeed', 'SleepTimer', 'VolumeControl', 'PhoneLink', 'BoardLink') |
    ForEach-Object { "QtMusic${_}Plugin" }
$declared = @($manifest.businessPlugins)
$missingBasePlugins = @($knownPlugins | Where-Object { $_ -notin @('QtMusicDeepSeekVoicePlugin', 'QtMusicPlaybackSpeedPlugin', 'QtMusicSleepTimerPlugin', 'QtMusicVolumeControlPlugin', 'QtMusicPhoneLinkPlugin', 'QtMusicBoardLinkPlugin') -and $_ -notin $declared })
if (@($declared | Where-Object { $_ -notin $knownPlugins }).Count -or
    @($declared | Select-Object -Unique).Count -ne $declared.Count) { throw 'Invalid businessPlugins declaration' }
if (($kind -eq 'core' -and $declared.Count -ne 0) -or
    ($kind -eq 'plugin' -and $declared.Count -ne 1) -or
    ($kind -eq 'full' -and $missingBasePlugins.Count -ne 0)) { throw 'Wrong plugin count for package kind' }
$actual = @(Get-ChildItem -LiteralPath $root -Recurse -Force)
if (@($actual | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }).Count) { throw 'Package contains reparse points' }
$seen = @{}
foreach ($entry in $manifest.files) {
    $relative = [string]$entry.path
    if ([IO.Path]::IsPathRooted($relative) -or $relative -match '(^|[\\/])\.\.([\\/]|$)|:|^$' -or $seen.ContainsKey($relative)) {
        throw "Invalid/duplicate manifest path: $relative"
    }
    if ($relative -match '(^|/)(Music|musics|Cache|\.plugin_cache|node_modules)(/|$)|(^|/)(config\.ini|\.env.*)$|\.(db|log|pdb|lib|exp|obj)$|QtMusic.*(Test|Fixture|V1|V2).*\.(exe|dll)$|Qt[56].*d\.dll$') {
        throw "Forbidden package content: $relative"
    }
    $path = [IO.Path]::GetFullPath((Join-Path $root $relative))
    if (!$path.StartsWith($root + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Path escapes package' }
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing package file: $relative" }
    if ((Get-Item -LiteralPath $path).Length -ne $entry.bytes -or
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ne $entry.sha256) { throw "Hash/size mismatch: $relative" }
    $seen[$relative] = $true
}
foreach ($file in $actual | Where-Object { !$_.PSIsContainer }) {
    $relative = $file.FullName.Substring($root.Length + 1).Replace('\', '/')
    if ($relative -ne 'manifest.json' -and !$seen.ContainsKey($relative)) { throw "Unlisted package file: $relative" }
}
$required = @('README.md', 'verify-package.ps1')
if ($kind -ne 'plugin') {
$required += @('QtMusic.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Network.dll', 'Qt6Sql.dll',
    'platforms/qwindows.dll', 'sqldrivers/qsqlite.dll', 'tls/qschannelbackend.dll', 'libvlc.dll', 'libvlccore.dll',
    'mylog.dll', 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll', 'config.example.ini')
if ($manifest.PSObject.Properties.Name -contains 'channel') {
    if ($manifest.channel -eq 'Test') {
        $required += @('ACCEPTANCE.md', 'portable.flag')
    } elseif ($manifest.channel -ne 'Release' -or $seen['ACCEPTANCE.md'] -or $seen['portable.flag']) {
        throw 'Invalid release contents or channel'
    }
}
$required += @('imageformats/qgif.dll', 'imageformats/qwebp.dll', 'imageformats/qico.dll')
if ('QtMusicBoardLinkPlugin' -in $declared) {
    $required += @('Qt6SerialPort.dll', 'Qt6Multimedia.dll', 'docs/lingxi.md')
}
}
foreach ($name in $declared) { $required += "app_plugins/$name.dll" }
if ('QtMusicDesktopPetPlugin' -in $declared) {
    $required += @('licenses/desktop_pet/LICENSE-WHALE-GIRL', 'licenses/desktop_pet/NOTICE.md')
}
foreach ($path in $seen.Keys) {
    if ($path -like 'app_plugins/*.dll' -and $path -notin @($declared | ForEach-Object { "app_plugins/$_.dll" })) {
        throw "Undeclared business plugin: $path"
    }
    if ($kind -eq 'plugin' -and $path -match '\.(dll|exe)$' -and $path -ne "app_plugins/$($declared[0]).dll") {
        throw "Unexpected binary in individual plugin package: $path"
    }
}
foreach ($path in $required) { if (!$seen.ContainsKey($path)) { throw "Required runtime missing: $path" } }
if ($kind -ne 'plugin') {
foreach ($category in @('codec', 'demux', 'audio_output', 'access')) {
    if (!@($seen.Keys | Where-Object { $_ -like "plugins/$category/*.dll" }).Count) { throw "VLC category missing: $category" }
}
}
Write-Output "Verified $kind package: $($seen.Count) files; revision $($manifest.sourceRevision); sourceDirty=$($manifest.sourceDirty)"
