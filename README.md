# QtMusic / Kzplayer

QtMusic 是一个基于 Qt 6 Widgets 和 LibVLC 的本地优先音乐播放器。宿主负责播放、
资料库、下载与缓存；歌单、主题、在线音乐等可拆卸功能通过动态插件接入。

当前项目仍处于第一版开发阶段。建议先以本地播放器使用，再按需要启用插件或部署
局域网服务。公共互联网音乐平台、云同步和远程管理尚未达到生产可用状态。

## 当前支持状态

| 能力 | 状态 | 说明 |
| --- | --- | --- |
| 本地导入、目录扫描、播放、收藏、历史 | 可用 | 使用新的 `LibraryCore` 和宿主播放链路 |
| 歌单 | 可用 | `qt_music.playlist` 插件，默认启用 |
| 主题切换 | 可用 | `qt_music.theme_switcher` 插件，默认启用 |
| 音乐馆 | 可用 | `qt_music.online_music` 默认禁用；浏览已配对服务器并复用宿主播放、缓存、下载能力 |
| HTTP 分片缓存、离线回退、下一首预取 | 可用 | 由宿主统一持有，插件不会创建第二套缓存 |
| 局域网目录、配对、证书固定、Range 流媒体 | 自动验收通过 | `qt_music.lan_library` 默认启用；宿主持有连接、曲库、播放和缓存 |
| 局域网 AAC 音质表征 | 可用 | 服务端按需生成 256/96 kbps M4A；未就绪时明确回退原文件 |
| 上传、审核、站内信 | 可用 | 宿主负责流式上传与同步；三个 UI 插件默认禁用 |
| 公网生产部署 | 实验性 | 可部署测试服务，不建议直接对公众开放 |

架构范围和实施顺序以 [执行基线](docs/execution-baseline.md) 为准。

服务器一键部署：参见 [Docker + MySQL 部署指南](QtMusicServerFastify/deployment/README.md)。
提供 Linux/Windows 启动脚本、持久化数据卷和命令行配对管理；Docker 容器实际运行验收待完成。

## 目录概览

```text
QtMusic/
|- CMakeLists.txt                 Qt 客户端和内置插件构建入口
|- config.example.ini            客户端运行配置模板
|- app_plugins/                  应用插件投放目录说明
|- interface/                    插件和宿主能力接口
|- plugins/                      内置插件源码
|- playback*, media_cache/       播放协调与统一媒体缓存
|- library_core/                 本地资料库
|- lan_connection/               局域网发现、配对和鉴权 Core
|- QtMusicServerFastify/         Fastify + TypeScript 服务端
`- docs/                         设计、接口和阶段文档
```

## 构建客户端

### 依赖

- Windows 10/11，当前主要开发平台
- Qt 6.5 或更高版本，MSVC 2022 64 位套件
- CMake 3.19 或更高版本
- Visual Studio 2022 C++ 工具链
- 项目自带的 `VLC/` 开发与运行文件
- 可选：Qt Multimedia、Qt Test

最省事的方式是用 Qt Creator 打开根目录的 `CMakeLists.txt`，选择 MSVC 2022 64 位
Kit，然后构建 `Release`。命令行示例：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.9.3\msvc2022_64"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

将 `CMAKE_PREFIX_PATH` 改成自己的 Qt 安装目录。构建会同时生成客户端和五个内置
插件，并把插件复制到可执行文件附近的 `app_plugins` 目录。VLC DLL 和 VLC 的
`plugins` 目录也由 CMake 复制；不要把 QtMusic 插件放进 VLC 的 `plugins` 目录。

## 本地使用

1. 启动 `QtMusic.exe`。
2. 点击左下角“导入”，选择单个文件或目录。
3. 单文件导入默认复制到受管音乐目录；目录导入由资料库任务在后台核对。
4. 双击歌曲或点击“播放全部”开始播放。
5. 点击底部封面或“词”进入宿主级沉浸播放页；有同名或关联的 LRC 时会同步歌词。
6. 删除资料库项目时，可选择只删除索引或同时删除实际文件。

本地播放不依赖服务器、网络插件或媒体缓存。网络不可用时，已完整缓存的在线媒体
仍可离线回退播放。

## 客户端配置

复制模板：

```powershell
Copy-Item config.example.ini config.ini
```

`config.ini` 已被 Git 忽略。客户端按以下顺序查找它：

1. 当前工作目录；
2. `QtMusic.exe` 所在目录；
3. 可执行文件目录的上一级。

默认配置关闭网络功能：

```ini
[Features]
NetworkEnabled=false

[MediaCache]
Enabled=true
DiskLimitMiB=2048
MemoryLimitMiB=64
ChunkSizeKiB=512
MaxMergedFetchMiB=4
PartialTtlDays=7
CompleteTtlDays=30
CleanupIntervalMinutes=30
RootPath=
```

`RootPath` 留空时使用操作系统缓存目录。关闭缓存只会让 HTTP 播放回到直连路径，
不会删除已有缓存。

## 部署 Fastify 服务端

服务端位于 `QtMusicServerFastify/`。它提供 HTTPS、设备配对、媒体目录、搜索、
HTTP Range、上传、同步收藏、标签、歌单和站内信路由。

媒体目录和设备安全库使用 SQLite；用户、收藏、歌单、标签等业务数据默认使用
MySQL。服务端启动时会创建需要的表。

### 安装与构建

需要 Node.js 20 或更高版本，以及 `pnpm`：

```powershell
cd QtMusicServerFastify
corepack enable
pnpm install
pnpm typecheck
pnpm test
pnpm build
```

本地快速试运行可以不用 MySQL：

```powershell
$env:QTMUSIC_STORAGE_DRIVER="json"
$env:QTMUSIC_SERVER_HOST="127.0.0.1"
$env:QTMUSIC_PUBLIC_BASE_URL="https://127.0.0.1:9001"
pnpm start
```

首次启动会在 `data/tls/` 自动生成自签名证书，并创建稳定的服务器 ID。不要在更新
程序时删除 `data/server-id`、`data/tls/` 或 `data/devices.db`，否则客户端会把它视为
新服务器或报告证书指纹变化。

### MySQL 初始化

生产或长期运行建议使用 MySQL 8。数据库可以位于同机，也可以位于私有网络中的
独立数据库主机。不要把 3306 端口直接开放到公网。

```sql
CREATE DATABASE qtmusic CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
CREATE USER 'qtmusic'@'127.0.0.1' IDENTIFIED BY 'replace-with-a-long-password';
GRANT ALL PRIVILEGES ON qtmusic.* TO 'qtmusic'@'127.0.0.1';
FLUSH PRIVILEGES;
```

数据库不在本机时，把 `127.0.0.1` 改成服务端的私网地址，并同时限制防火墙来源。
配置账号需要具有创建、修改项目表的权限。

复制环境变量模板：

```powershell
Copy-Item .env.example .env
```

关键变量：

```dotenv
QTMUSIC_SERVER_HOST=0.0.0.0
QTMUSIC_SERVER_PORT=9001
QTMUSIC_PUBLIC_BASE_URL=https://192.168.1.20:9001
QTMUSIC_SERVER_NAME=Home Music Library
QTMUSIC_DATA_DIR=data
QTMUSIC_ADMIN_PORT=9002
QTMUSIC_MDNS_ENABLED=true

QTMUSIC_STORAGE_DRIVER=mysql
QTMUSIC_MYSQL_HOST=127.0.0.1
QTMUSIC_MYSQL_PORT=3306
QTMUSIC_MYSQL_USER=qtmusic
QTMUSIC_MYSQL_PASSWORD=replace-with-a-long-password
QTMUSIC_MYSQL_DATABASE=qtmusic
```

服务端不会自动读取 `.env`。构建后使用 Node 的环境文件参数启动：

```powershell
node --env-file=.env dist/main.js
```

将音频放入 `data/music/`。扫描器会递归发现 `.aac`、`.flac`、`.m4a`、`.mp3`、
`.mpga`、`.ogg`、`.wav` 和 `.wma`。默认每 30 秒核对一次；`歌手 - 歌名.mp3`
会提取出歌手和歌名，父目录名作为专辑名。

### 服务检查与配对

公开的健康和连接信息接口不需要设备令牌：

```powershell
curl.exe -k https://127.0.0.1:9001/health
curl.exe -k https://127.0.0.1:9001/connection/info
```

管理页只监听服务端本机回环地址：

```text
http://127.0.0.1:9002/
```

在管理页生成六位配对码。配对码有效期五分钟且只能使用一次。客户端完成配对后，
服务端会签发设备令牌；除健康、连接信息和配对接口外，其余接口都要求：

```http
Authorization: Bearer <device-token>
```

需要脱离客户端诊断配对接口时，也可以用 API 调试工具调用
`POST /connection/pair`，请求体为：

```json
{
  "code": "123456",
  "deviceId": "my-desktop",
  "displayName": "My Desktop",
  "protocolVersion": 1
}
```

### 局域网部署

局域网服务器推荐配置：

```dotenv
QTMUSIC_SERVER_HOST=0.0.0.0
QTMUSIC_PUBLIC_BASE_URL=https://192.168.1.20:9001
QTMUSIC_MDNS_ENABLED=true
QTMUSIC_ADMIN_PORT=9002
```

只开放 `9001/TCP` 给可信局域网。`9002/TCP` 不需要开放，因为管理页始终只监听
`127.0.0.1`。mDNS 用于自动发现；发现不可用时，客户端 Core 支持手动地址。

客户端 `config.ini` 中启用 LAN；mDNS 不可用时可填写固定地址：

```ini
[Lan]
Enabled=true
ProtocolVersion=1
ManualAddress=https://192.168.1.20:9001
PreferredQualityProfile=original
```

启动客户端后，“在线音乐”区域会出现“局域网音乐”。选择服务器并连接；首次连接时，
在服务端本机管理页生成六位配对码，核对客户端显示的 SHA-256 指纹后输入配对码并
确认指纹。配对成功后客户端会同步目录，歌曲仍交给宿主唯一的 Playback Coordinator、
分片缓存、下载任务和收藏投影处理。

Windows 设备凭据使用 DPAPI 加密后保存在用户数据目录；插件本身不接触设备令牌、
宿主数据库、VLC 或媒体缓存。忘记服务器会删除本机信任凭据并把对应远端投影标记为
离线，不会误删本地歌曲。

### 按需 AAC 转码与缓存

转码默认关闭。服务器安装 `ffmpeg` 和 `ffprobe` 后，可在 `.env` 中启用：

```dotenv
QTMUSIC_TRANSCODING_ENABLED=true
QTMUSIC_FFMPEG_PATH=C:\tools\ffmpeg\bin\ffmpeg.exe
QTMUSIC_FFPROBE_PATH=C:\tools\ffmpeg\bin\ffprobe.exe
QTMUSIC_REPRESENTATIONS_DIR=data\representations
QTMUSIC_REPRESENTATIONS_DB=data\representations.db
QTMUSIC_REPRESENTATIONS_MAX_BYTES=21474836480
QTMUSIC_REPRESENTATIONS_MIN_FREE_BYTES=2147483648
QTMUSIC_TRANSCODING_WORKERS=1
QTMUSIC_TRANSCODING_MAX_ATTEMPTS=2
QTMUSIC_REPRESENTATIONS_CLEANUP_SECONDS=1800
```

客户端局域网页可选“原始音质”“高音质 AAC（256 kbps）”或“省流量 AAC
（96 kbps）”。AAC 尚未生成、生成失败或工具不可用时，服务器只返回原始媒体的
独立回退描述；客户端继续播放原文件，并保留其 MP3/FLAC 等真实缓存身份。下载接口
始终下载原文件。转码成品通过临时文件验证后原子发布，支持 HEAD 与单段 Range。

转码缓存默认上限 20 GiB、最低空闲空间 2 GiB，按最近访问时间清理；正在生成和在
管理页固定的成品不会被清除。本机管理页 `http://127.0.0.1:9002/` 可查看并固定成品。
真实工具验收命令：

```powershell
cd QtMusicServerFastify
pnpm smoke:transcoding
```

如果工具不在 PATH，烟测会明确跳过；常规测试仍使用假适配器验证队列、回退和
Range 契约。

在服务器本机管理页可以撤销已配对设备。撤销后该设备必须在客户端忘记服务器并重新
配对，不能复用旧令牌。服务器证书确实发生轮换时，也必须先核对新证书来源，再执行
“忘记服务器 -> 重新配对”；客户端不会静默接受变化后的证书指纹。

部署后可运行独立进程验收脚本，检查 HTTPS 配对、证书指纹、目录、HEAD 和 Range：

```powershell
cd QtMusicServerFastify
pnpm build
pnpm smoke:lan
```

该脚本使用临时数据目录和随机本机端口，不会修改正式服务器数据。

### 远端服务器部署

服务器和 MySQL 的一键 Docker 部署、首次 owner 创建、设备配对与撤销、备份以及
MySQL 中断验收见 [部署指南](QtMusicServerFastify/deployment/README.md)。服务健康接口
区分 `alive`、`ready` 和 `degraded`；数据库不可用时客户端继续本地播放并保留待同步操作。

远端部署目前适合个人测试、VPN 或受控私网，不建议直接面向公网用户。推荐做法：

1. 使用固定域名或固定 VPN 地址。
2. 设置 `QTMUSIC_MDNS_ENABLED=false`。
3. 只开放 HTTPS 服务端口，保持管理端口和 MySQL 不对外。
4. 使用真实 TLS 证书，并把证书和私钥路径写入环境变量。
5. 持久化整个数据目录和 MySQL，并定期备份。

```dotenv
QTMUSIC_SERVER_HOST=0.0.0.0
QTMUSIC_SERVER_PORT=9001
QTMUSIC_PUBLIC_BASE_URL=https://music.example.com:9001
QTMUSIC_MDNS_ENABLED=false
QTMUSIC_TLS_CERT_PATH=/etc/qtmusic/tls/fullchain.pem
QTMUSIC_TLS_KEY_PATH=/etc/qtmusic/tls/privkey.pem
QTMUSIC_DATA_DIR=/var/lib/qtmusic
```

Linux 上可以交给 systemd：

```ini
[Unit]
Description=QtMusic Server
After=network-online.target mysql.service

[Service]
Type=simple
User=qtmusic
WorkingDirectory=/opt/qtmusic/server
EnvironmentFile=/etc/qtmusic/server.env
ExecStart=/usr/bin/node /opt/qtmusic/server/dist/main.js
Restart=on-failure
RestartSec=3

[Install]
WantedBy=multi-user.target
```

如果前面放反向代理，必须保证客户端看到的证书与服务端公布并固定的证书一致。
当前更适合直接提供 TLS，或使用四层 TCP/TLS 透传；不要直接在普通 HTTP 反代层终止
TLS，否则证书指纹固定会失配。
当前版本不提供不安全 HTTP 开关，局域网连接同样需要显式核对证书指纹。

需要持久化和备份的内容：

- `QTMUSIC_DATA_DIR/music/`、`uploads/`、`covers/`、`lyrics/`；
- `catalog.db`、`devices.db`、`server-id` 和 `tls/`；
- MySQL 的 `qtmusic` 数据库。

## 使用在线播放插件

在线音乐插件是可拆卸的目录与 UI Adapter。实际播放、Range 请求、缓存、下载落盘和
收藏投影仍由宿主执行，插件不会持有独立播放器或缓存。

对兼容的在线 API，编辑客户端 `config.ini`：

```ini
[Features]
NetworkEnabled=true

[Network]
MediaBaseUrl=https://music.example.com/media
UploadUrl=https://music.example.com/upload
MailboxBaseUrl=https://music.example.com
```

然后启动客户端，点击右上角齿轮进入插件管理，启用
`qt_music.online_music`。启用后“音乐馆”会出现在“在线音乐”区域，支持目录、搜索、
播放、下载、收藏和添加到歌单。

在线 API 至少需要提供：

- `GET <MediaBaseUrl>/list`
- `GET <MediaBaseUrl>/search?keyword=...&limit=...&offset=...`
- 返回项目中的 `stream_url`、`download_url`、`cover_url`、`lyric_url`
- 流媒体最好支持 `HEAD`、`Range`、`ETag` 和 `Last-Modified`

详细响应结构见 [网络 API 说明](docs/network-api-spec.md)。

自托管 Fastify 服务应通过局域网连接完成设备配对，再登录账户。宿主统一附加设备或
账户请求上下文；在线、上传、站内信和管理插件都不会读取或保存令牌。

### 上传审核与站内信

上传、站内信和服务器管理插件默认禁用。账户登录后，在插件管理中按需启用
`qt_music.upload` 与 `qt_music.mailbox`；owner/admin 账户再启用 `qt_music.admin`。
上传文件先流式写入服务器隔离目录，成功接收后状态为 `pending_review`，不会立即出现在
音乐馆。管理员可试听、批准、驳回或重试失败操作；批准后文件移动到音乐目录的
`approved/` 子目录并进入在线目录，驳回会删除隔离文件。接收、批准、驳回和处理失败
都会产生幂等站内信，未读消息由标题栏红点提示。

服务端限制由以下环境变量控制，客户端显示值只作提示：

```dotenv
QTMUSIC_UPLOAD_MAX_BYTES=209715200
QTMUSIC_UPLOADS_PER_DAY=5
QTMUSIC_UPLOAD_EXTENSIONS=.mp3,.flac,.wav,.m4a,.ogg,.aac,.wma
```

`publishing_failed` 和 `rejecting_failed` 会保留可恢复状态供管理员重试。执行恢复前先检查
服务器日志、隔离目录和音乐目录权限，不要直接改数据库状态。

## 使用插件

### 管理现有插件

点击标题栏右上角的齿轮打开插件管理。可执行以下操作：

- 扫描并手动加载插件；
- 启动、停止和重载；
- 启用或禁用，并在下次启动时保留选择；
- 查看插件 ID、版本、依赖、状态和文件路径。

主题入口是齿轮右侧的衣服图标。主题切换本身由
`qt_music.theme_switcher` 插件提供，但不占用侧栏位置。

内置插件：

| 插件 ID | 默认状态 | 位置 |
| --- | --- | --- |
| `qt_music.playlist` | 启用 | 我的音乐 |
| `qt_music.theme_switcher` | 启用 | 标题栏入口 |
| `qt_music.lan_library` | 启用 | 在线音乐 |
| `qt_music.online_music` | 禁用 | 在线音乐 |
| `qt_music.upload` | 禁用 | 隐藏，需登录 |
| `qt_music.mailbox` | 禁用 | 隐藏，需登录 |
| `qt_music.admin` | 禁用 | 我的音乐，仅 owner/admin |

插件启用状态写入可执行文件目录的 `plugin_state.ini`，插件私有配置写入
`plugin_config.ini`。热重载使用 `.plugin_cache` 的影子副本。排查插件行为时可以删除
这些运行文件重置状态，但不要把它们提交到版本库。

### 安装第三方插件

1. 确认插件使用与当前客户端相同的 Qt、编译器、架构和插件接口版本。
2. 将 Windows `.dll`、Linux `.so` 或 macOS `.dylib` 放进 `app_plugins/`。
3. 在插件管理页刷新或手动加载，也可以重启客户端让它自动发现。
4. 插件替换后使用“重载”；运行时会先卸载页面，再从影子副本重新装载。

宿主会扫描当前工作目录、应用目录和应用目录上一级中的 `app_plugins`。第三方插件
是与宿主同权限运行的本机代码，没有进程沙箱，只安装可信来源的 DLL。

### 开发插件

插件至少实现 [`IBasePlugin`](interface/IBasePlugin.h)，有页面时再实现
[`IPluginWidget`](interface/IPluginWidget.h) 和
[`IPluginWidgetPresentation`](interface/IPluginWidgetPresentation.h)：

```cpp
class ExamplePlugin final : public QObject,
                            public IBasePlugin,
                            public IPluginWidget
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "exampleplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget)
    // 实现生命周期、宿主能力访问和 widget() 等接口。
};
```

元数据示例：

```json
{
  "id": "example.plugin",
  "name": "Example Plugin",
  "version": "0.1.0",
  "dependencies": [],
  "capabilities": ["example.capability"],
  "defaultEnabled": false,
  "navigationPlacement": "my_music",
  "requiresSession": false
}
```

插件必须通过宿主接口提交播放、下载、收藏、主题和资料库操作。不要直接创建 VLC
播放器、媒体缓存、下载分片器或宿主数据库连接。完整示例可参考 `plugins/playlist/`、
`plugins/online_music/` 和 [插件目录说明](app_plugins/README.md)。

插件 ABI 在 1.0 前仍可能调整，升级客户端时应同时重新构建插件。

## 常见问题

### 配置了服务器但在线页面仍为空

确认 `NetworkEnabled=true`，URL 使用正确的 `http/https/ws/wss` 协议，且在线插件已
启用。若目标是新的 Fastify LAN 服务，还要注意上文的设备令牌与用户令牌限制；
当前不能把它当成普通公共在线 API 直接使用。

### 服务端启动后客户端报告证书变化

不要重新生成 `server-id` 和 `data/tls/`。证书确实更换时，应在客户端删除旧配对并
重新确认新指纹，而不是忽略校验。

### 插件 DLL 已复制但没有出现

检查 Qt 版本、MSVC 运行库、x64/x86 架构、插件 IID 和依赖是否一致。QtMusic 业务
插件必须位于 `app_plugins`，不能放进 VLC 的 `plugins`。

### 如何完全离线运行

保持 `NetworkEnabled=false`，不启用在线、上传和站内信插件即可。本地资料库、歌单、
主题、本地播放、歌词和播放历史不需要服务器。

### LAN 插件生命周期接口更新

LAN 插件现已接入暂停接收请求、在途目录/配对请求清理和回滚恢复。
升级等待期间不会取消已经交给宿主的音乐播放和下载。
`ILanLibraryService`、`ILanConnectionService` 的 IID 已升级到 `/2.0`，
更新时必须一起重新构建客户端与依赖这些接口的插件，不能混用旧 DLL。
LAN 元数据保留旧 `capabilities` 数组作为过渡，并增加版本化 `provides/requires`；
旧数组产生的弃用警告暂属预期。`QtMusicLanPluginUpgradeTest` 使用生产插件、页面、
模型源码构建两代 DLL，覆盖文件替换升级、启动失败回滚、依赖拒绝、请求排空/取消和
重复文件通知。测试夹具独立输出到 `build/plugin_runtime_fixtures/lan`，不部署到
`app_plugins`；版本差异和故障注入仅用于测试构建，当前仍不承诺稳定 ABI。

插件管理页选中一行即可查看代次、生命周期、提供能力、当前依赖解析、失败摘要与
回滚原因。升级期间操作按钮暂停，结束后恢复；后台升级失败不会反复弹窗。
“自动重试抑制摘要”表示同一失败内容不自动重复加载，改换 DLL 内容或手动重载可重试。

插件作者可声明结构化契约，例如：

```json
{
  "provides": [{ "capability": "music.lan-source", "version": "1.0.0" }],
  "requires": [
    { "capability": "network.lan-connection", "version": ">=2.0.0 <3.0.0", "required": true },
    { "capability": "host.media-actions", "version": ">=1.0.0 <2.0.0", "required": true }
  ]
}
```

支持精确版本、`>=最低版本`、`>=最低版本 <最高版本` 和 `*`，不支持 `^`、`~`、
`||` 或预发布版本。热升级插件须实现 `IPluginLifecycleParticipant`，在排空期间拒绝
新任务、追踪并协作取消已有任务、清理页面和回调、支持回滚恢复。未接入的旧插件
需要重启替换；停止失败或任务未结束时不会强制卸载。完整限制见
[插件 ABI 就绪度](docs/plugin-abi-readiness.md)。

## 更多文档

- [执行基线](docs/execution-baseline.md)
- [产品工作计划](docs/product-work-plan.md)
- [网络 API 说明](docs/network-api-spec.md)
- [Fastify 服务端说明](QtMusicServerFastify/README.md)
- [插件目录说明](app_plugins/README.md)
- [打包说明](packaging/README.md)
