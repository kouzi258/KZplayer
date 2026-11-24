# Android 播放源码移植（2026-10-27）

状态：第三批静态源码，未编译 C++/Java/Gradle、未产出 APK、未进行真实音频或后台播放验收。Media3 1.8.0、OkHttp 4.12.0、Qt 6.9.3 模板是本批可复核的候选组合，不代表已经验证的 Android 工具链。

## 归属与调用

| 数据或能力 | 唯一拥有者 |
| --- | --- |
| 曲库、账户、收藏、歌单、站内信 | 已有 Qt 共享核心与 MobileLibrary |
| 播放器、播放队列、当前进度、音量、循环模式 | PlaybackService 中的 ExoPlayer |
| 播放数据库 | PlaybackService 独占的 PlaybackStore / `mobile-playback.db` |
| 配对凭据的写入 | 既有 AndroidLanCredentialStore + Keystore |
| 后台取流、证书校验、低码率准备 | PlaybackNetwork，直接读取同一份加密设备凭据 |
| QML 指令与状态投影 | MobilePlayer → JNI PlaybackBridge → MediaController → 服务 |

Qt 不另建能自行推进的播放队列，也不调用桌面 VLC 或桌面 PlaybackStateStore。界面在前台轮询只读状态，进入后台停止轮询；后台解码、下一首、取流和状态保存不调用 Qt。Bridge 只保留 Application Context，Activity 仅在返回桌面时临时取得。

播放器在服务启动时创建，服务释放时保存并释放资源。界面解除 MediaController 连接不发送 stop；通知栏/锁屏媒体控制使用 MediaSession。服务不对其他应用导出，自定义命令只接受同 UID；系统/受信控制器可以操作当前播放，不能注入任意媒体地址或改写队列。

## 取流规则

- 当前只支持已配对服务器的音频。曲库中的 `assetId` 与远端 `mediaId` 分开，队列保存逻辑媒体 ID，不保存访问令牌、请求头或带凭据的 URL。
- 每个媒体周期读取 `credentials/devices/<SHA256(serverId)>.secure`，使用与 C++ 一致的 AES-GCM 记录上下文解密。重新配对后的文件变化会替换传输客户端。
- 仅 HTTPS、配对的完整证书 SHA-256 指纹和同源地址；证书需在有效期内；拒绝重定向。对自签名局域网证书，明确配对的叶证书是信任依据，不使用全局“信任所有证书”。
- `/media/*` 走现有设备鉴权。服务不依赖短期账户 access token，也不复制账户刷新凭据。服务器撤销设备后，后续请求应失败并提示重新绑定。
- 默认请求 `/media/representations/:id/auto/prepare`；轮询准备结果，接受同源的 balanced/data-saver/speech-saver AAC 内容。不自动回落到大体积原音。原始音质只有用户明确选择时使用。
- 准备窗口 45 秒，每次准备 HTTP 调用最多 12 秒；加载重试有界。缓冲目标 60–180 秒，同时设置 24 MiB 目标缓冲字节阈值，实际占用仍须真机度量。
- 播放后持续缓冲 8 秒，自动模式每首允许一次降到 speech-saver；停止当前加载，按播放时间重新准备。每个媒体周期固定同一版本 URL，Range 重开核对 ETag；不将旧文件偏移应用到新码率音频。

传输仍须验证大文件 Range、TLS 后端、认证撤销、弱网下的时间定位、音频版本变更与自签名证书，不把 Java 语法检查当作流媒体联调。

## 保存与恢复

- SQLite 会话键为 `session/<SHA256(JSON([serverId,userId]))>`，与曲库使用同样的身份域；偏好属于本机。
- 保存队列、当前位置、音量、循环/随机模式；播放中约每 5 秒保存，操作和退出服务时也保存。强杀前最后一小段进度可能丢失。
- 支持记住音量或使用指定开始音量、恢复队列、恢复位置。启动恢复始终暂停，明确点击后才准备网络和发声。
- 队列最多 500 首，Qt 单次传入还受 220 KiB JSON 大小限制，超出的列表尾部不进入这一次队列。
- 退出账户、切换服务器会保存旧会话并停止/清空当前播放；界面立即清除旧投影，过期 scope 的指令被拒绝。播放缓存仍属于原账户。
- 界面重连同一 scope 不重置正在运行的服务。系统杀死整个进程后不自动复活/自动播放；再次登录并连接后恢复暂停队列。未实现系统重启后的媒体恢复广播。

## 验证记录与下一步

本批已做 QML lint、Java 语法解析、资源/Manifest/JNI 名称检查、既有架构基线和桌面 QML 模拟布局。播放弹窗在 320×640 中为 288×608，偏好弹窗在 320×400 中为 288×368，长内容可滚动。模拟状态没有经过服务或真实网络。

完整环境到位后必须依次检查：

1. Qt Android kit 与模板/Gradle/SDK/NDK/JDK 兼容性、Media3/OkHttp 符号解析和 Android lint；原生库 ABI 与 16 KB 对齐。
2. 冷启动配对→登录→获取目录→单曲/当前列表播放→队列操作；MediaSession 与 QML 的进度/状态一致。
3. 锁屏 60 分钟、返回桌面、移除最近任务、Activity 重建、服务重连、系统杀进程；确认 QtActivity 生命周期不会终止服务进程。
4. 焦点丢失/恢复、来电/导航、蓝牙切换、拔出耳机、系统音量与应用音量、锁屏上一首/下一首。
5. 自签名证书、证书变更/过期、错误指纹、重定向、密文篡改、设备撤销；认证头绝不发给其他 origin。
6. 96/48 kbps、服务端 FFmpeg 缺失/失败、超时、断网/恢复、弱网降档后继续原播放时间；长音频拖动、服务端音频替换、Range 不支持。
7. 登出时正在准备音频/缓冲/媒体键操作；两个服务器同 userId、两个账户同 mediaId、旧回调/旧行索引均不能串队列。
8. 存储空间不足、异常 SQLite、关闭恢复选项、500 首上限、长 metadata；保存失败应可见，不能默默丢弃错误。

仍未移植到 Android：SAF/MediaStore 本地文件与导入、离线下载/缓存管理、歌词、播放历史回写到账户、MV、上传、管理员页面、助手和桌宠。当前后台取流只能使用服务器音乐，不能将桌面绝对路径当手机路径。

## API 依据

- [Media3 后台服务与通知](https://developer.android.com/media/media3/session/background-playback)
- [Media3 1.8.0 MediaSession 源码](https://github.com/androidx/media/blob/1.8.0/libraries/session/src/main/java/androidx/media3/session/MediaSession.java)
- [Media3 1.8.0 ExoPlayer 源码](https://github.com/androidx/media/blob/1.8.0/libraries/exoplayer/src/main/java/androidx/media3/exoplayer/ExoPlayer.java)
- [Qt 6.9.3 Gradle 模板](https://github.com/qt/qtbase/blob/v6.9.3/src/android/templates/build.gradle)
