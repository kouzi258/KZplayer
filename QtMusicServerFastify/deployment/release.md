# QtMusic Linux 服务端

使用 Docker Engine 和 Docker Compose v2（支持 `up --wait`）。本包提供预编译的服务端、Dockerfile、Compose 配置及登记电脑的公钥。构建时会联网获取 Linux 基础镜像和锁定版本的依赖。管理桥另需宿主机能运行 Node.js 22。

## 解压与检查

把 `QtMusicServer-Linux.tar.gz` 和同名的 `.sha256` 校验文件放到 Linux 主机的部署目录。先在空目录解压，检查文件。已有部署请先阅读下面的升级步骤。

```sh
sha256sum -c QtMusicServer-Linux.tar.gz.sha256
tar -xzf QtMusicServer-Linux.tar.gz
cd QtMusicServerFastify/deployment
```

## 已有服务升级

先备份原来的 `deployment/.env`、音乐目录、`mysql-data` 和 `server-data` 卷。保留原 Compose 项目名，默认是 `qtmusic`。不要执行 `docker compose down -v`。

1. 在原部署目录的上一级解压更新包，确保目录仍叫 `QtMusicServerFastify`。如曾改过 Dockerfile、compose.yaml、管理公钥或启动脚本，请先在空目录解压，比对并合并这些改动。
2. 在原来的 `QtMusicServerFastify/deployment` 确认 `.env`、音乐挂载路径和数据库密码均已保留。本包不会写入 `.env`、音乐或数据卷。不要用模板替换已有配置。
3. 按下文“启动与验收”执行。使用相同 Compose 项目名和卷可以保留账号、配对及曲库数据。

## 首次部署

在 `QtMusicServerFastify/deployment` 先生成配置，核对后再启动。

```sh
./start.sh --init
```

编辑新生成的 `.env`，保留两行随机数据库密码。可参考同目录的 `.env.example`，按服务器实际情况追加以下设置。此处的内网 IP 只是示例。

```ini
SERVER_BIND_IP=192.168.1.20
SERVER_PORT=9001
PUBLIC_BASE_URL=https://192.168.1.20:9001
MUSIC_DIR=/srv/qtmusic/music
```

`SERVER_BIND_IP` 必须是宿主机已有的接口地址，未设置时会监听所有接口。仅对可信网络或 VPN 开放播放器端口。MySQL 3306 和管理端口 9002 均无需对外发布。使用外部音乐目录时，请预先创建该目录，让容器用户 UID 1000 能读取歌曲并写入审核通过的文件。省略 `MUSIC_DIR` 时使用 `deployment/music`。

## 启动与验收

```sh
./start.sh --check
./start.sh
docker compose ps
```

`--check` 只检查 Compose 配置。启动命令会构建镜像并等待 MySQL 和服务端就绪。核对终端显示的证书指纹。启动失败时可用 `docker compose logs --tail=100 server mysql` 查看日志。修正配置后重跑 `./start.sh`。

## 在登记电脑上管理

管理私钥留在登记电脑上。Linux 服务器仅使用随包的 `deployment/admin-device.pub` 公钥。请勿上传整个开发目录。

1. 在 Linux 主机的 `deployment` 目录使用 Node.js 22 执行 `node admin-bridge.mjs`，管理期间保持运行。
2. 在登记的电脑上打开 SSH 隧道，替换用户名和主机名，核对主机指纹。

```sh
ssh -NT -o ExitOnForwardFailure=yes -L 127.0.0.1:19001:127.0.0.1:9002 user@host
```

3. 在登记电脑的本地项目 `QtMusicServerFastify/deployment` 目录另开终端，运行 `Open-Admin.cmd -UpstreamPort 19001`，访问 <http://127.0.0.1:19002/>。该工具只在管理电脑运行。
4. 首次部署在“设备管理”领取初始化码，再到 Linux 主机的 `deployment` 目录执行下列命令，替换示例码并设置管理员密码。已有管理员的部署跳过此步。

```sh
docker compose exec server node deployment/admin-cli.mjs bootstrap-owner --server https://127.0.0.1:9001 --code 替换为8位码 --username owner
```

在“设备管理”生成手机或电脑的配对码。管理结束后按 Ctrl+C 关闭签名服务、隧道和管理桥。
