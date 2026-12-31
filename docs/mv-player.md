# MV 播放器

已加入服务端 MV 目录和鉴权在线流，客户端优先本地，仅在歌曲有可用来源时显示入口，点击后才读取视频。完整配置、接口和验证见[在线 MV](online-mv-streaming.md)。

`qt_music.mv_player` 是默认启用的业务插件。歌曲有可用 MV 时，在歌曲行的操作区显示 **MV 视频图标**，与收藏、下载按钮并列，点击直接播放；没有可用 MV 时隐藏。需要管理视频库时，可在插件管理中打开“MV 播放器”。插件直接使用项目自带的 libVLC，为视频单独创建播放器，支持本地视频和服务器视频直链，无需另外安装 VLC-Qt 或下载播放器依赖。

## 自动视频库与音频绑定

启动后自动创建并扫描 **QtMusic.exe 同目录的 `MV_Video`**，包含子目录。支持 mp4、mkv、avi、mov、flv、webm、wmv、ts、m4v、mpeg、mpg、m3u8；忽略符号链接。新增、删除或重命名文件会触发后台扫描，也可以点“重新扫描”；每分钟会补充扫描一次。音频库导入/扫描完成后会再次匹配。目录无写入权限时可自行创建文件夹，程序会显示错误原因。

匹配依次使用音频完整文件名（去扩展名）、`歌手 - 歌名` / `歌名 - 歌手`、歌曲标题。忽略大小写、空格、连接号，统一 Unicode，并去除结尾的 `[MV]` 等 MV 标记。同级匹配到多首不同音频时保持未绑定；未匹配的文件仍保存在视频库里。

在 **MV 视频库** 搜索视频名、已绑定的歌名、歌手或来源，多个关键词之间用空格隔开。列表标明本地、服务器、在线和文件缺失四种状态。双击或按回车播放。重新扫描会保留当前选中的视频。等待服务器响应时可以点“取消打开”，切换选择或筛掉当前项也会取消旧请求。

点 **添加 MV** 可以添加本地视频或网络直链。点 **编辑绑定** 可以更改已有条目。输入歌名或歌手后，从匹配结果中选择曲目。暂时不关联歌曲时选“暂不绑定歌曲”。每首歌对应一条 MV 记录，可以同时保存本地文件和在线地址。播放先检查本地文件，再尝试服务器或保存的在线地址。重新扫描会保留手动绑定。删除本地视频不会删除已保存的在线地址。

数据存储在现有 LibraryCore 数据库的 `mv_videos` 表（schema 6），不是旧 `QtMusic.db` 的 `MusicInfo` 表：

| 字段 | 含义 |
| --- | --- |
| `mv_id` | MV 记录 ID |
| `audio_asset_id` | 绑定 `media_assets.asset_id`，可空，唯一 |
| `title` | MV 名称 |
| `local_url` | 本地 `file:///` URL；非空时唯一 |
| `web_url` | 网络视频直链或媒体流 URL |
| `manual_binding` | 手动绑定标记，扫描保留 |
| `updated_at` | 更新时间 |

旧 schema 5 自动升级，原音频和歌单数据保留。只读恢复模式可读取已有绑定，禁用扫描写入和编辑。

## 使用

1. 在 **播放视频** 页点击画面或“打开本地视频”，也可拖入一个视频文件。在地址栏粘贴本地路径、`file:///` 地址或视频流地址后按回车即可播放。
2. 点按进度条可以直接定位。悬停可查看时间，拖动时显示目标时间，松手后跳转一次。直播和不可定位的视频会禁用进度条和前后跳转。
3. 播放时切到视频库会暂停。切回后点播放继续。停止或播完后点击画面可以从头重播。全屏播放静置约 2.6 秒会收起控件，移动鼠标或暂停即可恢复。

快捷键只在视频播放区内生效，输入地址或搜索时不占用按键。

| 按键 | 操作 |
| --- | --- |
| 空格 | 播放或暂停 |
| ← 或 → | 后退或前进 5 秒 |
| ↑ 或 ↓ | 音量增加或减少 5 个百分点 |
| M | 静音或恢复 |
| F11 | 切换全屏 |
| Esc | 退出全屏 |

服务器地址示例：`https://media.example.com/mv/sample.mp4`、`https://media.example.com/live/index.m3u8`、`rtsp://192.0.2.10/live`。这些地址仅用于说明格式，需要替换成实际可访问的地址。

允许输入 HTTP/HTTPS、RTSP/RTSPS、RTMP/RTMPS、UDP/RTP、SRT 和 TCP 地址，具体协议、封装格式与编解码支持由随包 libVLC 及其解码插件决定。HLS 使用 `.m3u8` 播放列表 URL。服务器应提供 VLC 能直接读取的视频文件或媒体流；网页播放器页面、登录页面及 JSON API 响应不能作为视频源。

QtMusic 服务器通过 `/catalog/mvs` 公布已关联的视频，宿主负责鉴权、证书指纹校验和流缓存，插件只播放宿主返回的本地文件或本机流，不读取登录凭据。普通手动 Web 地址仍需能够直接播放；网页链接不能替代媒体流。直接输入地址不写入配置或播放历史；显式保存的 Local/Web 绑定仍存入 `mv_videos`，服务器元数据不覆盖这些绑定。

## 桌宠白话控制与接口

双击桌宠打开聊天框，沿用已有 AI 聊天配置即可输入：

- `打开本地视频`：打开文件选择框，选择后播放。
- `播放视频 https://你的服务器/mv/sample.mp4`：播放可访问的直链或媒体流。
- `播放视频 "D:/MV/我的视频.mp4"`：播放本地文件；带空格的路径请加引号。
- `暂停视频`、`继续视频`、`停止视频`、`视频现在是什么状态`。

播放或继续会自动显示 MV 页面。视频操作使用独立播放器，不修改音乐队列。只提供视频名称时，桌宠会提示补充链接或路径；当前没有按名称搜索 MV 的服务器接口。自然语言复用桌宠现有模型服务，需要配置聊天 API。手动命令无需模型，例如 `/video.open`、`/video.play {"source":"D:/MV/demo.mp4"}`、`/video.pause`、`/video.resume`、`/video.stop`、`/video.status`。

插件通过 `media.mv-player@1.0.0` 暴露 `interface/IMvPlayerService.h`：

- `videoState()` 返回实际状态、标题、播放进度、音量、控制版本和播放会话标识，不含文件路径或播放 URL。
- `executeVideoCommand(command, arguments, error)` 提交视频操作，返回 `true` 仅表示接收命令。`video.play` 必须传 `source`，可带显示名称 `title`；`video.seek` 接收 `positionMs`，其余控制无参数。
- `observeVideo(context, callback)` 订阅状态变化；调用和回调均在 GUI 线程执行，销毁 context 会断开订阅。

宿主 `VideoCommandExecutor` 每次调用重新解析正在运行的插件，通过状态变化确认播放、暂停或停止，再由助手在回复前读取 `video.status` 核对会话与控制版本。文件选择框仅报告已打开；播放失败、超时、插件停用或重新加载会返回相应错误。取消聊天会停止等待结果，不会撤销已经提交的播放器操作。

模型只能用本条消息明确提供的来源发起 `video.play`，不会从历史消息或工具结果补出地址。聊天本身沿用现有模型请求和聊天历史：直接粘贴的 URL/路径会作为用户消息发送给配置的模型并可能保存到聊天历史；如需避免此项，请用 `打开本地视频` 选择文件。

## 生命周期

MV 使用独立的 libVLC instance 和 media player，与音乐播放队列分开。暂停仅暂停当前 MV；停止后可以从头重播，禁用及卸载会释放播放器和 VLC 实例。离开 MV 页面时自动暂停；重新进入后点击播放继续。插件参与宿主 quiesce、恢复和热重载流程，原生视频窗口移交或销毁前先停止 VLC 对旧窗口的输出。热重载回滚后恢复页面操作，播放需手动重新打开。

全屏切换需要重新绑定原生视频窗口。可定位媒体会恢复原播放位置；直播和不可定位媒体会重新连接到媒体当前可播放的位置。

## 构建与部署

构建目标为 `QtMusicMvPlayerPlugin`，使用项目既有 Qt Core/Gui/Widgets 与 `VLC/` SDK。Windows 构建需要与宿主一致的 Qt/MSVC 架构，以及 `VLC/lib/libvlc.lib`、`VLC/lib/libvlccore.lib` 和 `VLC/vlc/` 头文件。

在已配置完成的构建目录执行：

```powershell
cmake --build build --config Release --parallel 4 --target QtMusic
```

构建宿主会同时构建 MV 插件，并将 DLL 复制到宿主旁的 `app_plugins/`。单独开发插件可使用 `--target QtMusicMvPlayerPlugin`；首次运行仍需先构建宿主以部署共用运行时。

部署布局：

```text
QtMusic.exe
libvlc.dll
libvlccore.dll
app_plugins/QtMusicMvPlayerPlugin.dll
plugins/                         # VLC 解码、流协议等运行时插件
```

业务插件放入 `app_plugins/`，VLC 自身插件保留在 `plugins/`。CMake install、完整包和拆分包的插件清单已包含 MV 插件，复用宿主部署的 Qt/VLC 运行时。将与宿主同批构建的 DLL 复制到 `app_plugins/` 后，可在插件管理中启用或重新加载。

## 验证

启用 `BUILD_TESTING` 且找到 Qt Test、libVLC 后，可构建并运行 `QtMusicMvPlayerTest`：

```powershell
cmake --build build --config Release --parallel 4 --target QtMusicMvPlayerTest
ctest --test-dir build -C Release -R '^QtMusicMvPlayerTest$' --output-on-failure
```

测试进程需要能找到匹配版本的 Qt、libVLC DLL 和 VLC 解码插件。视频实际输出验证需要原生窗口环境；无图形环境只能验证不依赖原生输出的部分。人工验收可分别播放本地视频和服务器直链，确认暂停恢复、停止、可定位媒体的拖动、音量、静音、全屏，以及播放中禁用/重新加载插件时的视频资源释放。

CTest 的逐项测试报告位于构建目录中的 `QtMusicMvPlayerTest-result.txt`。测试生成临时小视频，并启动本地 HTTP 服务验证拉流，不依赖外部服务器。

桌宠接入的回归测试包括 `QtMusicVideoCommandExecutorTest`、`QtMusicMusicCommandParserTest`、`QtMusicMusicCommandRuntimeTest`、`QtMusicAssistantChatTest`、`QtMusicMusicCommandCapabilityTest` 和 `QtMusicPluginManagerTransactionTest`。覆盖真实 DLL 接口、文件选择器、实际状态确认、超时取消、插件停启与热重载、白话来源校验及音乐/视频指令隔离。助手自动测试使用模拟模型回复；真实模型理解和真实服务器访问仍取决于当前配置及服务可用性。`QtMusicDesktopPetTest` 的 `videoPhrasesReachHostAssistantUnchanged` 验证聊天框将白话请求原样交给宿主助手。
