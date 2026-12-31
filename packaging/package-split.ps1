#requires -Version 5.1
[CmdletBinding()]
param([string]$BuildDir = 'build', [string]$OutputDirectory = 'output/release/windows-split',
      [string]$QtBinDir, [string]$VCRuntimeDir)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$repo = Split-Path $PSScriptRoot -Parent
if (![IO.Path]::IsPathRooted($OutputDirectory)) { $OutputDirectory = Join-Path $repo $OutputDirectory }
$output = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $output) { throw "Output already exists; choose a new directory: $output" }
$parent = Split-Path $output -Parent
[IO.Directory]::CreateDirectory($parent) | Out-Null
$work = Join-Path $parent ('.qtmusic-split-' + [guid]::NewGuid().ToString('N'))
Add-Type -AssemblyName System.IO.Compression.FileSystem
$report = New-Object System.Collections.Generic.List[object]
function WriteManifest([string]$root, [string]$kind, [string[]]$plugins) {
    $files = @(Get-ChildItem -LiteralPath $root -Recurse -File | Where-Object Name -ne 'manifest.json' | Sort-Object FullName | ForEach-Object {
        [ordered]@{ path=$_.FullName.Substring($root.Length+1).Replace('\','/'); bytes=$_.Length
            sha256=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant(); version=$_.VersionInfo.FileVersion }
    })
    [ordered]@{ schema=1; product='QtMusic'; configuration='Release'; channel='Release'; architecture='x64'; packageKind=$kind
        sourceRevision=$original.sourceRevision; sourceDirty=$original.sourceDirty; createdUtc=[DateTime]::UtcNow.ToString('o')
        qtVersion=$original.qtVersion; businessPlugins=@($plugins); files=$files } |
        ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $root 'manifest.json') -Encoding UTF8
}
function Archive([string]$root, [string]$relative, [string]$kind) {
    & (Join-Path $PSScriptRoot 'verify-package.ps1') -PackageDir $root
    $destination = Join-Path $output $relative
    [IO.Directory]::CreateDirectory((Split-Path $destination -Parent)) | Out-Null
    [IO.Compression.ZipFile]::CreateFromDirectory($root,$destination,[IO.Compression.CompressionLevel]::Optimal,$false)
    $hash=(Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash  $([IO.Path]::GetFileName($destination))" | Set-Content -LiteralPath "$destination.sha256" -Encoding ASCII
    $bytes=(Get-ChildItem -LiteralPath $root -Recurse -File | Measure-Object Length -Sum).Sum
    $report.Add([ordered]@{ file=$relative.Replace('\','/'); kind=$kind; zipBytes=(Get-Item -LiteralPath $destination).Length; unpackedBytes=$bytes; sha256=$hash })
}
try {
    [IO.Directory]::CreateDirectory($work) | Out-Null
    $fullZip=Join-Path $work 'full.zip'
    # Reuse the established allowlist, x64 checks and Qt dependency deployment.
    & (Join-Path $PSScriptRoot 'package.ps1') -BuildDir $BuildDir -OutputZip $fullZip -QtBinDir $QtBinDir -VCRuntimeDir $VCRuntimeDir
    $core=Join-Path $work 'core'
    [IO.Compression.ZipFile]::ExtractToDirectory($fullZip,$core)
    $original=Get-Content -LiteralPath (Join-Path $core 'manifest.json') -Raw | ConvertFrom-Json
    [IO.Directory]::CreateDirectory($output) | Out-Null
    $catalog=@()
    $sourceMap=@{ VolumeControl='volume_control/volumecontrolplugin'; SleepTimer='sleep_timer/sleeptimerplugin'; PlaybackSpeed='playback_speed/playbackspeedplugin'; MusicAssistant='music_assistant/musicassistantplugin'; LanLibrary='lan_library/lanlibraryplugin';
        Playlist='playlist/playlistplugin'; ThemeSwitcher='theme_switcher/themeswitcherplugin'; OnlineMusic='online_music/onlinemusicplugin';
        Upload='upload/uploadplugin'; Mailbox='mailbox/mailboxplugin'; DesktopPet='desktop_pet/desktoppetplugin';
        Visualizer='visualizer/visualizerplugin'; Admin='admin/adminplugin'; DeepSeekVoice='deepseek_voice/deepseekvoiceplugin';
        PhoneLink='phone_link/phonelinkplugin'; BoardLink='board_link/boardlinkplugin'; MvPlayer='mv_player/mvplayerplugin' }
    foreach ($name in $original.businessPlugins) {
        $short=$name.Replace('QtMusic','').Replace('Plugin','')
        $stage=Join-Path $work $short
        [IO.Directory]::CreateDirectory((Join-Path $stage 'app_plugins')) | Out-Null
        Copy-Item -LiteralPath (Join-Path $core "app_plugins/$name.dll") -Destination (Join-Path $stage "app_plugins/$name.dll")
        $metadataPath=Join-Path $repo ("plugins/"+$sourceMap[$short]+'.json')
        $metadata=Get-Content -LiteralPath $metadataPath -Raw -Encoding UTF8 | ConvertFrom-Json
        Copy-Item -LiteralPath $metadataPath -Destination (Join-Path $stage 'plugin-info.json')
        if ($short -eq 'DesktopPet') {
            [IO.Directory]::CreateDirectory((Join-Path $stage 'licenses')) | Out-Null
            Copy-Item -LiteralPath (Join-Path $core 'licenses/desktop_pet') -Destination (Join-Path $stage 'licenses/desktop_pet') -Recurse
        }
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'verify-package.ps1') -Destination $stage
        if ($short -eq 'DeepSeekVoice') {
            [IO.Directory]::CreateDirectory((Join-Path $stage 'docs')) | Out-Null
            Copy-Item -LiteralPath (Join-Path $repo 'docs/deepseek-voice.md') -Destination (Join-Path $stage 'docs/deepseek-voice.md')
        }
        @"
# $($metadata.name) / $($metadata.id)

Windows x64 Release，版本 $($metadata.version)。配合同一批 QtMusic-Core-Windows-x64.zip 使用。

1. 解压本插件 ZIP 到单独目录，可先执行 ./verify-package.ps1 -PackageDir . 校验。
2. 关闭测试用播放器，将本包 app_plugins 中的 $name.dll 复制到本体的 app_plugins 目录。
3. 重新打开本体；设置/插件管理中检查此插件。默认启用：$($metadata.defaultEnabled)。
4. 临时动态加载测试：保持本体打开，点插件管理的“手动加载”，选择本 DLL，然后按需“启用”/“启动”。
   “手动加载”不会将外部 DLL 复制安装；要在重启后保留，请使用步骤 2。

不要把业务插件复制到 plugins（它是 VLC 解码运行库）。不要选择 ZIP，当前界面只接受 DLL。
需要登录/服务器的插件要配置并登录后再测试对应功能。未启用不代表安装失败。
只含本插件；Qt/VLC/MSVC 公共运行库由本体提供。桌宠许可随本插件附带。
"@ | Set-Content -LiteralPath (Join-Path $stage 'README.md') -Encoding UTF8
        WriteManifest $stage 'plugin' @($name)
        Archive $stage "plugins/QtMusic-Plugin-$short-Windows-x64.zip" 'plugin'
        $catalog += [ordered]@{ id=$metadata.id; name=$metadata.name; version=$metadata.version; defaultEnabled=$metadata.defaultEnabled; dll="$name.dll"; zip="plugins/QtMusic-Plugin-$short-Windows-x64.zip" }
        Remove-Item -LiteralPath (Join-Path $core "app_plugins/$name.dll")
    }
    'Copy one business plugin DLL here. VLC runtime plugins belong in ../plugins.' |
        Set-Content -LiteralPath (Join-Path $core 'app_plugins/README.txt') -Encoding UTF8
    foreach ($license in @('LICENSE-WHALE-GIRL','NOTICE.md')) {
        Remove-Item -LiteralPath (Join-Path $core "licenses/desktop_pet/$license")
    }
    @'
@echo off
cd /d "%~dp0"
start "" "%~dp0QtMusic.exe" --portable
'@ | Set-Content -LiteralPath (Join-Path $core 'Start-Portable.cmd') -Encoding ASCII
    @'
# QtMusic Windows x64 Release — 本体（无业务插件）

解压到一个新的、可写的独立目录，运行 Start-Portable.cmd。便携数据保存在本体旁的 data 目录。
首次运行前：powershell -ExecutionPolicy Bypass -File .\verify-package.ps1 -PackageDir .
校验针对未运行、未安装插件的初始包；运行产生数据后请用原始 ZIP 重新解压校验。

本体 app_plugins 目录初始没有任何业务 DLL。Qt 的 platforms/imageformats 等目录，以及
VLC 的 plugins 目录属于本体运行依赖，必须保留，它们不是可卸载的业务插件。
公共运行库已包含本批插件需要的 Qt 组件，因此插件包可逐个独立添加。

逐个测试：先确认纯本体启动和本地播放；关闭测试播放器，把选定插件 ZIP 内 app_plugins
目录中的单个 DLL 复制到本体 app_plugins，再启动。每次只加一个，检查插件管理的状态。
临时热加载可在插件管理中点“手动加载”选择解压后的 DLL，再按需“启用”/“启动”。
该入口不是 ZIP 安装器，也不会复制外部 DLL；持久安装仍需放入 app_plugins。
管理员、音乐助手、音乐馆、上传和站内信默认禁用。上传/站内信功能另需登录服务器。

测试时请关闭其他 QtMusic 实例，勿覆盖日常使用目录。本包没有个人音乐、数据库、API 密钥、
真实配置或缓存。无安装器/自动更新/数字签名；视频音频提取用的 ffmpeg.exe 不随包提供。
'@ | Set-Content -LiteralPath (Join-Path $core 'README.md') -Encoding UTF8
    WriteManifest $core 'core' @()
    Archive $core 'QtMusic-Core-Windows-x64.zip' 'core'
    $catalog | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'plugins.json') -Encoding UTF8
    $report | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $output 'package-sizes.json') -Encoding UTF8
    Copy-Item -LiteralPath (Join-Path $core 'README.md') -Destination (Join-Path $output 'README.md')
    Write-Output "Split Release: $output"
} finally {
    $resolved=[IO.Path]::GetFullPath($work)
    $boundary=[IO.Path]::GetFullPath($parent).TrimEnd('\','/')+[IO.Path]::DirectorySeparatorChar
    if (!$resolved.StartsWith($boundary,[StringComparison]::OrdinalIgnoreCase) -or
        !(Split-Path $resolved -Leaf).StartsWith('.qtmusic-split-')) { throw 'Unsafe cleanup target' }
    if (Test-Path -LiteralPath $resolved) { Remove-Item -LiteralPath $resolved -Recurse -Force }
}
