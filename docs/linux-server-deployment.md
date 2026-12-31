# KZplayer Linux 服务器部署手册

本文用于在 Linux 主机、家用服务器或 NAS 上部署 KZplayer 服务端。标准部署由
Docker Compose 同时启动 Fastify 服务和 MySQL，不要求宿主机安装 Node.js、pnpm、
MySQL 或 FFmpeg。使用 Docker 管理桥时另需在宿主机安装 Node.js 22。

部署完成后可提供：

- 局域网或可信远程网络中的音乐目录、搜索、在线播放和分片下载
- 账户、设备配对、收藏与歌单同步
- 音乐上传、管理员审核和站内信通知
- SQLite 媒体目录索引与 MySQL 用户数据存储
- 可选的 AAC 音质表征和转码缓存

> 当前公网部署仍属于实验能力。推荐通过家庭局域网、企业内网或 VPN 使用，不要把
> TCP 9001 无限制暴露到公共互联网。MySQL 3306 和管理端口 9002 不应对外开放。

## 1. 部署架构

```text
QtMusic 客户端
      |
      | HTTPS :9001（自签名证书 + 客户端指纹固定）
      v
Fastify 服务容器
      |-- /app/data             server-data 持久卷
      |-- /app/data/music       宿主音乐目录绑定挂载
      `-- MySQL :3306           仅 Compose 内部网络
```

服务端公开端口只有 TCP 9001。管理接口只监听容器内部的 `127.0.0.1:9002`，通过
[登记电脑的管理网页](../QtMusicServerFastify/docs/管理员网页与性能.md)访问，无需发布容器管理端口。

## 2. 主机要求

建议配置：

- 64 位 Linux，优先 Ubuntu Server 22.04/24.04、Debian 12/13 或主流 NAS Linux
- Docker Engine 和 Docker Compose v2
- 至少 2 GB 可用内存；启用转码时建议更多
- 至少 2 GB 系统可用空间，音乐、数据库、上传隔离区和转码缓存另计
- 一个固定局域网 IP、内网 DNS 名称，或可稳定访问的 VPN 地址
- 从源码部署时需要 Git，使用正式包可以直接解压

项目主要在 x86-64 环境使用。ARM64 镜像依赖通常可以构建，但发布前应在目标设备上
单独验证 `argon2`、`better-sqlite3` 和 FFmpeg。

## 3. 安装 Docker

请按 Docker 官方文档为当前发行版安装 Docker Engine、Buildx 和 Compose 插件：

- [Docker Engine 安装](https://docs.docker.com/engine/install/)
- [Linux Compose 插件安装](https://docs.docker.com/compose/install/linux/)

不要使用旧的 `docker-compose` 独立程序。本项目使用 Compose v2 的
`docker compose` 命令以及 `up --wait`。

安装完成后启用服务并检查：

```bash
sudo systemctl enable --now docker
docker --version
docker compose version
docker info
```

如果普通用户没有 Docker 权限，可将专用部署用户加入 `docker` 组，然后重新登录：

```bash
sudo usermod -aG docker "$USER"
```

`docker` 组具有接近 root 的宿主机权限，只应加入可信管理员账户。也可以始终使用
root 管理 Docker，但不要在多个用户之间共享生成的 `.env`。

## 4. 上传正式包

将 `output/release/server/` 中的 `QtMusicServer-Linux.tar.gz` 和同名的
`.sha256` 文件上传到 Linux 主机。以下示例假设两个文件都在当前目录，将程序放到
`/opt/kzplayer`。已有部署请先看第 12 节。

```bash
sudo mkdir -p /opt/kzplayer
sudo chown "$USER":"$USER" /opt/kzplayer
sha256sum -c QtMusicServer-Linux.tar.gz.sha256
tar -xzf QtMusicServer-Linux.tar.gz -C /opt/kzplayer
cd /opt/kzplayer/QtMusicServerFastify/deployment
```

后续命令除非特别说明，都在该 `deployment` 目录执行。

## 5. 准备音乐目录

推荐将音乐放在独立数据盘，例如 `/srv/qtmusic/music`。服务容器以 UID 1000 运行，
该目录需要允许 UID 1000 遍历、读取，并允许写入 `approved/` 发布目录：

```bash
sudo install -d -o 1000 -g 1000 -m 0750 /srv/qtmusic/music
```

将已有音乐复制到该目录后，保持文件至少对 UID 1000 可读。不要使用
`chmod -R 777`。SELinux 主机应为绑定目录配置适当的容器访问标签。

若只打算快速体验，也可以不设置外部目录。启动脚本会创建
`QtMusicServerFastify/deployment/music`。

## 6. 首次配置

首次部署先生成配置。脚本会以权限 `600` 创建 `.env`，并生成随机 MySQL 用户密码
和 root 密码。这一步不会启动容器。

```bash
./start.sh --init
```

第一次构建需要联网下载 Node、MySQL 和 Debian 基础镜像，耗时取决于网络和主机性能。
脚本不会覆盖已经存在的 `.env`，也不会删除容器、数据卷或音乐文件。

启动前编辑配置。

```bash
nano .env
```

保留脚本生成的 `MYSQL_PASSWORD` 和 `MYSQL_ROOT_PASSWORD`，在文件末尾添加实际设置：

```ini
MUSIC_DIR=/srv/qtmusic/music
PUBLIC_BASE_URL=https://192.168.1.20:9001
SERVER_NAME=My KZplayer Library
SERVER_BIND_IP=0.0.0.0
SERVER_PORT=9001

UPLOAD_MAX_BYTES=209715200
UPLOADS_PER_DAY=5
UPLOAD_EXTENSIONS=.mp3,.flac,.wav,.m4a,.ogg,.aac,.wma

TRANSCODING_ENABLED=false
```

配置说明：

| 配置 | 作用 |
| --- | --- |
| `MUSIC_DIR` | 宿主机音乐目录，必须提前创建且允许容器 UID 1000 读写 |
| `PUBLIC_BASE_URL` | 客户端实际可访问的 HTTPS 地址，不能填写容器 IP |
| `SERVER_NAME` | 客户端显示的服务器名称 |
| `SERVER_BIND_IP` | 宿主监听地址；局域网服务通常为 `0.0.0.0` |
| `SERVER_PORT` | 宿主公开端口，默认 9001 |
| `UPLOAD_MAX_BYTES` | 单个上传文件上限，默认 200 MiB |
| `UPLOADS_PER_DAY` | 每个账户每天可接受的上传数量 |
| `UPLOAD_EXTENSIONS` | 允许上传的扩展名白名单 |
| `TRANSCODING_ENABLED` | 是否启用服务端 AAC 转码，Compose 默认开启，上面的示例将其关闭 |

`PUBLIC_BASE_URL` 必须使用客户端能访问的宿主地址。例如服务端 IP 是
`192.168.1.20`，就填写 `https://192.168.1.20:9001`。不要为其他设备填写
`localhost` 或 Docker 容器地址。

应用配置并等待健康检查：

```bash
./start.sh --check
./start.sh
docker compose ps
docker compose exec server node deployment/healthcheck.mjs ready \
  && echo "KZplayer server is ready"
```

两个容器都应处于运行状态。健康检查成功时退出码为 0，并输出上面的确认文字。

## 7. 创建唯一管理员

首次部署需要创建唯一 owner。先按[管理页指南](../QtMusicServerFastify/docs/管理员网页与性能.md)
在登记电脑连接服务器，进入“设备管理”并点击“查看初始化码”。记下只显示一次的 8 位代码，
随后在服务器 deployment 目录执行以下命令。

```bash
docker compose exec server node deployment/admin-cli.mjs bootstrap-owner \
  --server https://127.0.0.1:9001 \
  --code 替换为8位代码 \
  --username owner \
  --display-name 管理员
```

命令会隐藏输入管理员密码。密码至少 10 位，建议使用密码管理器生成。引导码只能使用
一次；owner 创建后，不能再通过该流程创建第二个 owner。

查看服务器身份和 TLS 指纹：

```bash
docker compose exec server node deployment/admin.mjs identity
```

请保存输出的服务器 ID 和证书 SHA-256 指纹。恢复服务器时必须保留 `server-data`
卷，否则证书和服务器身份会变化，所有客户端都需要重新核对并配对。

## 8. 客户端连接与配对

1. 构建或安装 KZplayer 客户端。
2. 在插件管理中启用“局域网音乐”；需要完整在线目录时再启用“音乐馆”。
3. 手动添加服务器地址，例如 `https://192.168.1.20:9001`。
4. 在登记电脑的管理网页进入“设备管理”，点击“生成配对码”。
5. 在客户端核对服务器证书指纹，再输入配对码。
6. 使用前面创建的 owner 账户登录。

配对码 5 分钟有效、只能使用一次，服务器重启后失效。Docker 网桥默认没有启用 mDNS，
自动发现失败并不表示服务器异常，直接手动添加地址即可。

连接成功后，“局域网音乐”和“音乐馆”共享宿主的连接、播放器、Range 分片缓存和下载
能力，不会为插件重复创建播放器或缓存系统。

## 9. 防火墙与远程访问

局域网部署只允许所在网段访问 TCP 9001。例如 UFW：

```bash
sudo ufw allow from 192.168.1.0/24 to any port 9001 proto tcp
sudo ufw status
```

不要开放以下端口：

- TCP 3306：MySQL，仅供 Compose 内部网络访问
- TCP 9002：管理接口，仅供容器回环地址访问
- UDP 5353：当前 Docker 部署不依赖 mDNS

远程访问推荐先建立 VPN，再让客户端使用服务器的 VPN 地址。当前客户端会固定服务器
证书指纹，因此不能随意使用会替换客户端所见证书的普通 HTTPS 反向代理。确需公网部署
时，应先完成真实证书、访问控制、限流、备份和安全审查。

## 10. 音乐、上传和审核

服务器约每 30 秒扫描一次 `MUSIC_DIR`。新增文件后短暂显示空目录或旧目录属于正常现象。

普通用户上传的文件先进入 `server-data` 卷中的隔离区，状态为 `pending_review`。管理员
在客户端启用“服务器管理”插件后可以试听、批准、驳回或重试：

- 批准：文件移动到 `MUSIC_DIR/approved/`，随后进入在线目录
- 驳回：删除隔离文件，并向上传者发送结果站内信
- 发布失败：通常是音乐目录不可写或磁盘空间不足
- 驳回失败：通常是隔离文件无法删除

上传接收和最终审核结果都会发送站内信。客户端标题栏红点表示存在未读消息。不要直接
删除数据库中的上传记录，否则会破坏幂等审核和结果通知。

## 11. 日常管理

```bash
# 查看容器状态
docker compose ps

# 查看最近日志
docker compose logs --tail=200 server mysql

# 持续跟踪服务端日志
docker compose logs -f server

# 停止但保留容器和数据
docker compose stop

# 重新启动
docker compose start

# 重启单个服务
docker compose restart server
```

进入登记电脑管理网页的“设备管理”查看或撤销已配对设备。

撤销设备只会终止该设备及其绑定账户会话，不会强制其他设备退出。

## 12. 更新服务器

先按第 13 节备份音乐、数据卷和原有配置。正式包更新时，先在空目录核对新包。
如果改过 compose.yaml、Dockerfile、启动脚本或者管理公钥，请先合并这些改动。
保持原来的 `deployment/.env`、目录结构、Compose 项目名和数据卷。以下命令假设
正式包和校验文件已上传至当前目录，原安装路径为 `/opt/kzplayer`。

```bash
sha256sum -c QtMusicServer-Linux.tar.gz.sha256
tar -xzf QtMusicServer-Linux.tar.gz -C /opt/kzplayer
cd /opt/kzplayer/QtMusicServerFastify/deployment
./start.sh --check
./start.sh
docker compose ps
```

若原先从源码部署，请继续使用原来的 Git 工作目录，确认没有本地修改后再执行以下命令。

```bash
cd /opt/kzplayer
git pull --ff-only
cd QtMusicServerFastify/deployment
sh start.sh
```

`start.sh` 会重新构建服务镜像并保留命名卷、音乐目录和 `.env`。更新 MySQL 8.4 补丁
镜像前也应先备份：

```bash
docker compose pull mysql
docker compose up -d --wait --wait-timeout 300
```

不要未经迁移验证切换 MySQL 大版本。MySQL 数据卷初始化后，只修改 `.env` 中的密码
不会自动修改数据库账户密码。

## 13. 备份与恢复

必须一起备份：

- `qtmusic_mysql-data`：账户、收藏、歌单、标签、上传和站内信
- `qtmusic_server-data`：服务器身份、TLS 私钥、设备、SQLite 目录和转码缓存
- `MUSIC_DIR`：原始音乐和批准发布的文件
- `deployment/.env`：数据库密码和部署配置

推荐在维护窗口执行停机一致性备份：

```bash
cd /opt/kzplayer/QtMusicServerFastify/deployment
docker compose stop

BACKUP_DIR="$HOME/qtmusic-backup-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$BACKUP_DIR"
cp -p .env "$BACKUP_DIR/deployment.env"

docker run --rm \
  -v qtmusic_mysql-data:/source:ro \
  -v "$BACKUP_DIR":/backup \
  node:22-bookworm-slim \
  tar -C /source -czf /backup/mysql-data.tar.gz .

docker run --rm \
  -v qtmusic_server-data:/source:ro \
  -v "$BACKUP_DIR":/backup \
  node:22-bookworm-slim \
  tar -C /source -czf /backup/server-data.tar.gz .

# 将下面路径替换成实际 MUSIC_DIR
rsync -a /srv/qtmusic/music/ "$BACKUP_DIR/music/"

docker compose start
```

确认备份目录包含两个压缩包、`.env` 和音乐文件，再将备份复制到另一块磁盘或受保护的
远端存储。

恢复时应使用空主机或空数据卷，并同时恢复两个卷、音乐目录和 `.env`。不要把旧代码与
更高版本数据库结构随意混用。恢复完成后检查 `identity` 输出的服务器 ID 和证书指纹与
备份前一致，再启动客户端。

普通 `docker compose down` 会保留命名卷，但不要执行：

```text
docker compose down -v
docker volume prune
```

这些命令可能删除数据库和服务器身份数据。

## 14. 健康检查与故障排查

### 服务端不健康

```bash
docker compose ps
docker compose logs --tail=200 server mysql
docker compose exec server node deployment/healthcheck.mjs ready \
  && echo "KZplayer server is ready"
```

`/health/live` 只表示进程存活；`/health` 同时检查 MySQL 和 SQLite 目录。MySQL 暂停时
服务会进入 `degraded`，曲库快照仍可能可读，但账户和同步功能暂不可用。

### 客户端无法连接

依次检查：

1. 客户端填写的是宿主机 IP，不是容器 IP 或 `localhost`。
2. `.env` 中 `PUBLIC_BASE_URL` 与客户端实际访问地址一致。
3. TCP 9001 已允许可信网段访问。
4. 服务端 `docker compose ps` 显示健康。
5. 客户端重新核对 `identity` 输出的证书指纹。

### 音乐目录为空

```bash
docker compose exec server sh -lc 'ls -la /app/data/music | head'
```

若容器内看不到文件，检查 `MUSIC_DIR` 是否存在、路径是否拼写正确，以及 UID 1000 是否
具有目录遍历和文件读取权限。修复后等待约 30 秒重新扫描。

### 上传批准失败

检查音乐目录和磁盘：

```bash
docker compose exec server sh -lc 'test -w /app/data/music && echo writable'
df -h
docker compose logs --tail=200 server
```

修复权限或空间后，从管理员插件重试，不要直接修改数据库。

### MySQL 无法启动

```bash
docker compose logs --tail=200 mysql
docker compose restart mysql
docker compose ps
```

不要删除 `qtmusic_mysql-data`。如果问题发生在升级后，停止服务并从同一版本的一致性备份
恢复。

## 15. 上线验收清单

- [ ] `docker compose ps` 中 MySQL 和 server 均健康
- [ ] 健康检查返回 `ready`
- [ ] 已创建唯一 owner，并安全保存密码
- [ ] 已记录服务器 ID 与证书指纹
- [ ] 客户端完成指纹核对和一次性配对
- [ ] 可以浏览、搜索和在线播放完整歌曲
- [ ] Range 跳转和下载可用
- [ ] 收藏与歌单可在两个设备间同步
- [ ] 上传、批准、驳回和站内信通知可用
- [ ] 服务重启后服务器身份、账户和目录保持不变
- [ ] 已完成一次可恢复的离线备份

更多服务端接口和架构说明见：

- [Docker 部署说明](../QtMusicServerFastify/deployment/README.md)
- [Fastify 服务端说明](../QtMusicServerFastify/README.md)
- [服务端架构](../QtMusicServerFastify/docs/architecture.md)
