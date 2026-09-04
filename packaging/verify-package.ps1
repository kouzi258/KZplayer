#requires -Version 5.1
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$PackageDir)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$root = (Resolve-Path -LiteralPath $PackageDir).Path.TrimEnd('\', '/')
$manifest = Get-Content -Raw -LiteralPath (Join-Path $root 'manifest.json') | ConvertFrom-Json
if ($manifest.schema -ne 1 -or $manifest.product -ne 'QtMusic' -or
    $manifest.configuration -ne 'Release' -or $manifest.architecture -ne 'x64') { throw 'Unsupported package manifest' }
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
$required = @('QtMusic.exe', 'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Network.dll', 'Qt6Sql.dll',
    'platforms/qwindows.dll', 'sqldrivers/qsqlite.dll', 'tls/qschannelbackend.dll', 'libvlc.dll', 'libvlccore.dll',
    'mylog.dll', 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll', 'ACCEPTANCE.md', 'config.example.ini')
foreach ($name in @('LanLibrary', 'Playlist', 'ThemeSwitcher', 'OnlineMusic', 'Upload', 'Mailbox')) { $required += "app_plugins/QtMusic${name}Plugin.dll" }
foreach ($path in $required) { if (!$seen.ContainsKey($path)) { throw "Required runtime missing: $path" } }
foreach ($category in @('codec', 'demux', 'audio_output', 'access')) {
    if (!@($seen.Keys | Where-Object { $_ -like "plugins/$category/*.dll" }).Count) { throw "VLC category missing: $category" }
}
Write-Output "Verified $($seen.Count) files; revision $($manifest.sourceRevision); sourceDirty=$($manifest.sourceDirty)"
