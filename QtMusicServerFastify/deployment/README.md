# Docker 一键部署

Linux 正式部署只上传 `output/release/server/QtMusicServer-Linux.tar.gz` 及其 `.sha256` 校验文件，解压及升级步骤见[包内 README](release.md)。
下文也包含源码开发和故障演练步骤。中断脚本仅保留在源码中。测试网页使用 `output/test/server` 的独立预览包。

Linux 主机从安装 Docker、准备目录到客户端验收的完整步骤，请先阅读
[Linux 服务器部署手册](../../docs/linux-server-deployment.md)。

播放器服务无需在宿主机安装 Node、pnpm、MySQL。使用 Docker 管理桥时宿主机还需 Node.js 22。
请先看[仅在登记电脑上打开管理网页](../docs/管理员网页与性能.md)。
需 Docker Engine + Compose v2（支持 `up --wait`），或 Windows Docker Desktop 的
Linux 容器模式。首次构建需要联网下载镜像及锁定版本的依赖。建议预留 2 GB 可用内存，
音乐、数据库和转码另计磁盘空间；这不是已经测量的最低硬件要求。

## 启动

解压服务端部署包，在 `QtMusicServerFastify/deployment` 目录执行：

Linux / NAS 首次部署可先生成配置。已有部署保留原来的 `.env` 和数据卷，直接检查配置并启动。

```sh
./start.sh --init
# 在这里检查 .env 中的音乐目录、绑定地址和对外 URL
./start.sh --check
./start.sh
```

从源码在 Windows 开发机试用时可运行以下命令。Linux 发布包仅保留 Shell 启动脚本。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\start.ps1
```

启动器首次生成随机数据库密码到 `.env`，不会覆盖已有文件。Linux 上该文件仅当前用户
可读；Windows 请把目录放在自己的受保护账户目录，不要放公共共享盘。
启动前检查 Docker 是否可用；失败会退出，不自动安装软件、放行防火墙或删除数据。
等待健康状态最多 300 秒（镜像构建时间不包含在内）。超时后容器和数据保留，查看日志排查。

默认 `deployment/music` 是音乐目录，把文件放进去后，服务器约每 30 秒扫描一次。
首次显示空库是正常的。也可在 `.env` 添加：

```ini
MUSIC_DIR=/srv/music
PUBLIC_BASE_URL=https://192.168.1.10:9001
SERVER_NAME=My Music Library
SERVER_PORT=9001
SERVER_BIND_IP=0.0.0.0
TRANSCODING_ENABLED=false
```

Windows 路径使用 `MUSIC_DIR=D:/Music`。目录必须提前存在，文件/目录必须允许容器
UID 1000 读取/遍历。Docker Desktop 还需要允许目录共享；SELinux 主机需管理员设置
适当的容器访问标签，不要用关闭 SELinux 或 `chmod -R 777` 解决。
默认目录由 Linux 启动器以 755 创建，后来添加的文件仍需可读。
音乐目录必须可写：上传先进入数据卷中的 `uploads` 隔离区，只有 owner/admin 批准后才会
移动到音乐目录的 `approved/` 子目录。若只读挂载，批准会进入 `publishing_failed`，修复
权限后可由管理员重试。不要用 `chmod -R 777`；只授予容器 UID 1000 所需的读写权限。

可在 `.env` 设置服务端上传限制：

```ini
UPLOAD_MAX_BYTES=209715200
UPLOADS_PER_DAY=5
UPLOAD_EXTENSIONS=.mp3,.flac,.wav,.m4a,.ogg,.aac,.wma
```

`PUBLIC_BASE_URL` 应填写客户端可达的宿主机地址，不能填容器 IP，也不能给其他设备填
localhost。未设置时的 localhost 默认值仅适合同机访问；外部连接/资源地址需按上面配置。
修改 `.env` 后重新运行启动器即可。不要把 `.env` 提交 Git 或发给别人。

## 客户端连接

首次启动后，在登记电脑按[管理页指南](../docs/管理员网页与性能.md)连接服务。
在“设备管理”中点击“查看初始化码”，只领取一次。随后在服务器的 deployment 目录执行以下命令，
按提示输入至少 10 位的管理员密码。

```sh
docker compose exec server node deployment/admin-cli.mjs bootstrap-owner \
  --server https://127.0.0.1:9001 --code 上一步的8位代码 --username owner
```

1. 在客户端启用“局域网音乐”插件，手动添加 `https://服务器局域网IP:9001`。
2. 在管理页的“设备管理”中生成配对码。可以在服务器执行 `docker compose exec server node deployment/admin.mjs identity` 核对指纹。
3. 对照服务器证书指纹，再在客户端输入配对码。配对码 5 分钟有效、一次使用；重启失效。
4. 配对同步完成后，可继续使用“局域网音乐”，或启用“音乐馆”插件浏览、搜索、播放和下载。
   两个页面使用同一份宿主连接状态；Range 分片读取、证书固定和缓存不会重复创建。

## 上传审核

客户端中的上传、站内信和服务器管理插件默认启用。普通账户可使用上传和站内信；
跨机管理请使用登记电脑的管理网页。原服务端管理接口仅接受服务器回环请求，仍执行原有角色校验。
上传成功只表示进入 `pending_review`。管理员批准后
歌曲进入在线目录并可 Range 播放或下载；驳回会删除隔离文件，并把原因发送给上传者。
上传接收和最终审核结果各发送一次站内信，客户端标题栏红点表示存在未读消息。

`publishing_failed` 通常表示音乐目录不可写或目录索引失败；`rejecting_failed` 通常表示
隔离文件无法删除。保留 `server-data` 和音乐目录原状，修复权限/空间后从网页的“上传审核”重试。
不要直接删除数据库行，否则会失去幂等操作和结果通知记录。

音乐馆中的收藏按钮先写入客户端“我喜欢”投影；登录后由宿主同步能力上传，并在同一账户
的其他设备取并集。离线操作保存在本地 SQLite，恢复连接后重放。

证书为服务器自动生成的自签名证书，保存在持久卷。**不要在客户端关闭证书验证**。
容器内部健康探测只对固定回环地址跳过 CA 检查，不会改变客户端 TLS 行为。
当前版本没有不安全 HTTP 模式；受控局域网也必须显式核对并固定证书指纹。公网部署应
使用真实证书或四层 TLS 透传，不能在会替换客户端所见证书的普通 HTTP 反代层终止 TLS。
默认 Docker 网桥不启用 mDNS，不能保证自动发现；无需开放 UDP 5353。

网页支持撤销设备及其绑定的会话。只会让选中的设备退出。
也可以在登记的 Windows 电脑启动签名入口后，在 QtMusicServerFastify 目录执行以下命令。

```powershell
node deployment/admin.mjs devices
node deployment/admin.mjs revoke DEVICE_ID
```

远端 Linux 服务器先用 SSH 登录，再执行上述命令。仅向可信网络开放 TCP 9001；
MySQL 3306、管理页 9002 均未映射。默认服务端口绑定所有宿主接口，因此不要直接将此
部署当作公网加固方案；公网访问需另行配置 VPN/访问控制及安全审查。

## 日常维护

以下命令均在本目录执行：

```sh
docker compose ps
docker compose logs --tail=100 server mysql
docker compose stop
docker compose start
```

更新 Linux 服务端后重新执行 `./start.sh --check` 和 `./start.sh`，会重新构建并保留数据。
MySQL 镜像使用 8.4 系列；需要更新补丁镜像时先备份，再执行
`docker compose pull mysql` 并重新启动。不要未经验证切换 MySQL 大版本。
Node 基础镜像更新可使用 `docker compose build --pull server` 后 `docker compose up -d --wait`。

- `qtmusic_mysql-data`：账户、喜好、歌单关系等 MySQL 数据。
- `qtmusic_server-data`：服务器 ID、TLS 私钥、配对设备、SQLite 曲库索引、上传、转码缓存。
- `MUSIC_DIR`：宿主音乐目录及 `approved/` 发布内容，必须可写并单独备份。
- `.env`：数据库密码和部署设置，单独安全备份。

默认 Compose 项目名为 qtmusic。不要随意改项目名，否则会使用另一组数据卷。
普通 `docker compose down` 保留命名卷；**不要使用 `down -v` 或清理这些卷**。
已有 MySQL 卷初始化后，修改 `.env` 密码不会自动修改数据库内密码，需先执行正式密码轮换。

备份建议：先 `docker compose stop`，使用 Docker/NAS 的卷备份功能同时备份以上两个卷、
音乐目录和 `.env`，完成后 `docker compose start`。恢复到空环境时恢复同名卷及配置。
这是停机一致性备份，不承诺复制正在写入的 MySQL 文件可用；升级前备份，回滚必须同时考虑数据兼容性。

日志单个文件限制 10 MB、保留 3 个。镜像包含 FFmpeg/ffprobe，转码默认开启，支持客户端
“自动（流畅优先）”音质。已有 `.env` 若为 `TRANSCODING_ENABLED=false`，升级时需改为 `true`。
转码仍由现有模块管理配额、并发和缓存清理；设为 `false` 可显式关闭。
`/health/live` 只报告进程 `alive`，不等待数据库；`/health` 检查存储连接和曲库首次成功扫描状态，返回
`ready` 或 `degraded`，HTTP 状态仍为 200，以兼容已有客户端和容器探针。
`/health/ready` 使用相同检查结果，正常返回 HTTP 200，依赖不可用返回 HTTP 503，适合只检查 HTTP 状态的部署平台。
存储探测最多等待 2.5 秒，异常与超时统一报告 `unavailable`，不返回连接信息或数据库错误正文。
并发探测共享一次存储请求；即使探测超时，也会等底层请求实际结束后再发下一次，避免数据库暂停时不断积压查询。
所有健康响应禁用 HTTP 缓存。曲库健康沿用“存在成功扫描快照”的定义，不等同于重新扫描全部文件。
Compose 仅把 `ready` 视为健康。MySQL 暂停时曲库 SQLite
快照仍可用，但账户相关操作暂不可用；客户端会保留待同步队列，数据库恢复后重新同步。

## 验证与限制

在线 MV 放在宿主 `MUSIC_DIR/MV_Video/` 下（可建子目录），沿用已有音乐目录挂载，无需公开额外端口。
服务端按同名文件、歌手和歌名进行无歧义匹配；只有实际存在且成功关联的文件才进入客户端 MV 目录。
特殊文件名可由 owner/admin 通过 `/v1/admin/mvs` 管理绑定。`mv-bindings.json` 存在 server-data 卷内，
视频文件随音乐目录备份。客户端优先播放本地 MV，点击 MV 后才拉视频流。详见 [在线 MV](../../docs/online-mv-streaming.md)。

```sh
docker compose config --quiet
docker compose exec server node deployment/healthcheck.mjs
node mysql-interruption.mjs
```

`mysql-interruption.mjs` 会暂停并恢复 MySQL，验证 `degraded -> ready`、曲库可读状态及
容器日志脱敏；应在临时或维护窗口执行。

提交时已提供管理命令、双设备同步、SQLite 重启恢复、HTTPS 健康探测和部署约束测试。
当前开发环境未安装 Docker，**尚未实际执行容器镜像构建、MySQL 中断脚本及跨机播放验收**。
部署后需验收：首次启动、配对与播放、重启身份不变、音乐增删扫描、MySQL/服务器重启恢复。
不要将静态检查通过理解为已经完成 Docker 运行验收。

配置依据：[Compose 启动依赖](https://docs.docker.com/compose/how-tos/startup-order/)、
[MySQL 官方镜像初始化](https://hub.docker.com/_/mysql)。
