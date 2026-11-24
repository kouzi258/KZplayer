# Android Migration Plan

**2026-10-26 执行范围更新：** 用户已授权先静态移植部分代码，完整环境具备后再编译验证。第一批实现及限制见 [Android 静态移植说明](../../../mobile/android/README.md)。这次源码准备不代表阶段 0 的 APK、后台播放或真机验收已经通过。

- [x] 静态源码：提取共享构建目标，添加独立 Qt Quick 移动目标。
- [x] 静态源码：添加 Android Keystore 凭据桥与存储适配。
- [x] 静态源码：服务器绑定与账号注册/登录页面复用现有运行时。
- [x] 静态检查：QML lint、资源与接口名称、Manifest、既有架构约束。
- [ ] Android C++/Java 编译、APK 打包、设备连接与凭据验证。
- [ ] 阶段 0 的后台播放技术验证，以及后续完整功能移植。

> **For agentic workers:** Use `executing-plans` to execute the accepted stage task-by-task. This document is a migration roadmap and the stage-zero validation plan; it does not authorize implementation or publication. Do not dispatch subagents without user authorization.

**Goal:** 在保留桌面客户端和同一服务器的基础上，交付可注册、同步、在线/离线听歌、锁屏播放的 Android 客户端。

**Architecture:** 优先采用 Qt Quick/QML 移动界面，复用经依赖检查的 Qt/C++ 业务模块，并隔离 Android 平台能力。后台播放必须由独立于 Activity 的服务拥有；播放队列、会话、鉴权刷新和持久化只有一个权威写入方。第一阶段验证 Qt 生命周期与 Android 媒体服务的组合，验证通过后再冻结播放桥接方案。

**Tech Stack:** Qt 6、C++17、Qt Quick Controls、SQLite、Android SDK/NDK、Java/Kotlin 平台适配；Android Media3/MediaSession 为媒体系统集成候选；现有 Fastify/TypeScript 服务端继续共用。

**Spec:** 本文“范围与产品规则”是本轮规划依据；业务行为参考 `CONTEXT.md`、`docs/playback-persistence.md`、`docs/weak-network-playback.md`、`docs/online-mv-streaming.md`。

## 全局约束

- 初版文档只给计划；按上述后续授权进行静态源码准备，不承诺尚未验证的 Android 可编译性。
- Windows 版本保持可构建，服务器保持向后兼容；Android 使用独立构建目标和平台适配目录。
- 首版暂按 Android 10/API 29 起、ARM64 真机设计，x86_64 用于模拟器；最低版本是产品建议，不是现有项目已经支持的范围。
- Qt、NDK、SDK、JDK、Gradle、Media3 的具体版本在阶段 0 按官方兼容矩阵与实测锁定；已有 Qt 6.9.3 Windows 工具链不等于已有 Android 工具链。
- 测试在本地保留和执行，遵守已有“不上传测试代码”的要求；本轮不提交或推送。
- 保持 Claude 式克制布局、暖白/炭灰与陶土色；不把桌面侧栏、表格和弹窗等比例缩小。
- 任何账户同步必须隔离 serverId/accountId；设备身份和凭据属于每台设备，不复制桌面 refresh token 到手机。

## 源码依据与复用边界

| 当前模块 | 安卓处理 |
| --- | --- |
| `CMakeLists.txt` 全局要求 Widgets、查找 VLC，主程序与插件混合组织 | 拆出共享核心构建入口，桌面和移动目标分别选择依赖 |
| `account_sync/`、`library_core/`、`user_data/`、`lan_connection/` | 优先复用业务及协议；逐项替换平台相关实现，不声称可直接全部编译 |
| `playbackbackend.h` 的 `IPlaybackBackend` | 保留既有播放语义，作为后端适配边界；安卓生命周期由服务管理 |
| `playback_state/`、`media_cache/` | 复用模型和经过验证的存储/缓存逻辑；重新验证路径、文件授权、进程归属和后台行为 |
| `accountcredentialstore.cpp`、`lancredentialstore.cpp` | Windows DPAPI 分支不能移植，新增 Android Keystore 保护方案 |
| `windowsdnssdsource.*` | 接入 Android NSD；手动服务器地址始终可用，局域网权限拒绝不阻断手动接入 |
| `IPluginWidget` 返回 QWidget，`pluginwidgethost.*` 挂载桌面页面 | 移动页面用 QML 重做；业务能力接口保留，桌面插件二进制不直接加载 |
| `vlcplaybackbackend.*`、首次启动 VLC 下载 | 不搬运 Windows VLC；安卓音频引擎随安装包交付或使用系统/已打包依赖 |
| `QtMusicServerFastify/src/modules/` | 共用注册、会话、同步、站内信、转码、MV 等现有接口，按差异补能力声明与兼容测试 |

## 范围与产品规则

首个可用版本包含：服务器绑定后注册/登录、远程曲库与搜索、播放队列、歌词、后台和锁屏控制、下载与离线播放、收藏/歌单/历史/站内信、设备内播放状态恢复、浅深色主题。

后续补齐：本地音乐完整扫描、在线与本地 MV、上传、管理员功能、音乐助手、可视化和桌宠的移动呈现。普通用户不显示管理入口，所有管理请求仍由服务端校验角色；首版不展示尚未移植的空入口。

桌宠先作为应用内角色/聊天入口设计，不默认要求悬浮窗。可视化在页面不可见时停止动画。桌面插件热重载继续保留；Android 首版使用安装包内功能模块和能力开关，通过 APK/AAB 更新代码。

跨设备同步收藏、歌单、历史及站内信状态，沿用服务端冲突和幂等语义。音量、下载目录、缓存预算、当前队列和本机播放进度先保持设备独立；跨设备接续播放属于后续显式功能，不通过同步本机绝对路径实现。多设备同步不等于同步发声或远程控制。

## 阶段与交付门槛

### 0. 技术验证：先确认能成为可靠的安卓播放器

**涉及文件（实施时）：**
- 新增 `mobile/android/CMakeLists.txt`、`mobile/android/main.cpp`、`mobile/android/qml/Main.qml`。
- 新增 `mobile/android/package/AndroidManifest.xml` 与包内 Android 服务/桥接代码。
- 新增 `docs/android/toolchain.md`、`docs/android/acceptance.md`。
- 修改根 `CMakeLists.txt`：隔离桌面入口、Widgets、Windows VLC 搜索与部署。

- [ ] 列出本机 Android Qt kit、SDK、NDK、JDK 与可用设备；使用 `adb devices -l` 确认模拟器/真机，记录缺少项，不把工具链未安装误判为源码失败。
- [ ] 为共享模块逐个建立 Android 编译清单，记录 QtGui、Win32 API、文件路径和动态库依赖；先构建账号、曲库和 SQLite 的最小集合。
- [ ] 产出只含一个播放页面的调试 APK；验证真实服务器的带鉴权 HTTPS 音频和本地导入音频，音源 URL 不写进日志。
- [ ] 同时验证 Android 媒体服务方案：播放器、队列、取流和 token 刷新不能依赖存活的 Activity。优先验证 Media3 原生服务桥接；若保留 C++ 协调器需要 Qt 运行时，则使用服务侧 Qt 运行时和显式 IPC，不能用界面保活掩盖生命周期问题。
- [ ] 冻结“谁拥有队列、谁刷新凭据、谁写播放数据库、谁处理媒体键”的所有权表。Android 和 C++ 不各自维护可独立前进的播放队列。
- [ ] 真机验证锁屏连续播放 60 分钟、Activity 重建后不中断、锁屏切下一首、在界面关闭时 token 过期后的取流；用户强行停止应用不要求自动复活。
- [ ] 验证打包内所有原生库的 ABI、依赖和 16 KB page-size 兼容性；记录 Qt 官方支持矩阵及项目实测结果。

**通过条件：** APK 可安装，界面退出/重建后音频与鉴权链路仍可靠，媒体控制与队列状态一致。未通过前不展开所有插件 UI 重写；替代后端的选择先形成结论。

### 1. 共用核心与 Android 平台适配

**涉及文件：** 根 `CMakeLists.txt`、`account_sync/accountcredentialstore.*`、`lan_connection/lancredentialstore.*`、`lan_connection/landiscoverysource.h`、`user_data/`；新增 `platform/android/` 和 `mobile/android/bridge/`。

- [ ] 把共享 Qt Core/Network/Sql 目标和桌面 UI 目标分离，保留桌面现有行为。
- [ ] 实现 Keystore 凭据保护、应用私有数据库和缓存目录、Android NSD、网络切换与前后台事件。
- [ ] 本地文件使用 MediaStore / Storage Access Framework 的授权 URI；不把 `content://` 当普通文件路径，不要求全盘存储权限作为默认前提。
- [ ] 将平台能力结果映射成明确状态：授权拒绝、授权撤销、凭据不可用、无网络、服务器证书变化。

**通过条件：** 手机重启后可恢复绑定与登录；注销会清理相应会话；切换账号/服务器不串库；Windows 回归通过。

### 2. 移动 UI 与账号、曲库主链路

**涉及文件：** 新增 `mobile/android/qml/` 下的 `components/`、`pages/`、`theme/`，以及 `mobile/android/models/`；复用账号、曲库和同步接口。

- [ ] 导航采用“音乐 / 曲库 / 我的”，底部常驻迷你播放器；站内信放在“我的”并显示未读状态。
- [ ] 实现绑定服务器 → 展示允许注册状态 → 注册/登录 → 曲库/搜索 → 歌曲详情与播放的完整路径。
- [ ] 页面采用 QAbstractListModel 等增量模型，歌曲列表虚拟化；搜索取消旧请求，避免旧结果覆盖新输入。
- [ ] 按手机竖屏、横屏、平板宽屏重新布局；验证系统返回手势、键盘避让、48 dp 触控区域和字体放大。
- [ ] 从现有主题 JSON 映射语义色和间距到 QML，不尝试直接复用 QWidget QSS。

**通过条件：** 新用户仅靠手机即可完成绑定、注册和找到音乐，正常账号看不到管理员入口。

### 3. 播放、弱网和离线下载

**涉及文件：** `playbackbackend.h`、`playbackcoordinator.*`、`playback_state/`、`media_cache/`、`lan_connection/lanrepresentationclient.*`；新增经阶段 0 验证的 Android 播放后端和服务桥。

- [ ] 接入音频焦点、耳机断开、蓝牙/通知栏/锁屏控制、单曲循环与列表播放。
- [ ] 服务端已有低码率接口用于源选择和重试；明确它不等于 HLS/DASH 无缝自适应，换源时保留当前时间和恢复状态。
- [ ] 有完整本地文件时优先播放本地；网络播放使用有界缓存、取消和重试。下载文件与临时缓存分开，防止缓存清理误删用户下载。
- [ ] 后台下载选择符合 Android 限制的调度/前台执行方式，支持取消、恢复和存储空间不足提示；不依赖页面线程常驻。
- [ ] 保留重启后恢复队列/进度、默认不自动发声的规则；尊重 Android 系统媒体音量，不在启动时强行覆盖系统音量。

**通过条件：** 弱网、Wi-Fi/移动网络切换、断网恢复、拖动进度、系统回收后重开、重复点击播放都不会产生重复播放器或损坏下载。

### 4. 多设备数据一致性与站内信

**涉及文件：** `account_sync/userdatasyncruntime.*`、`library_core/libraryusersyncstore.*`、Android 歌单与站内信页面；必要时修改服务端 `modules/sync/`、`modules/inbox/`、`modules/session/`。

- [ ] 接入收藏、歌单、历史和站内信状态的现有增量同步与幂等 mutation。
- [ ] 分别验证电脑操作→手机同步、手机离线操作→联网补传、双端同时修改、退出再登录和设备撤销。
- [ ] 队列中的跨设备媒体引用使用服务器稳定标识；桌面路径不能成为手机可播放地址。
- [ ] 首版在启动、回到前台和应用内合理时机刷新站内信；后台即时推送另行实现，不能把轮询描述为推送。

**通过条件：** 双端变更可收敛，重复请求不会重复创建，账号退出和设备撤销后不继续使用旧授权。

### 5. 其余功能逐模块迁移

| 顺序 | 模块 | 验收重点 |
| --- | --- | --- |
| 1 | 本地媒体与 MV | 有才展示；本地优先；远程流的认证/Range；横屏与返回；不与音频重复发声 |
| 2 | 上传 | 系统选文件；上传状态和取消；后台约束；普通用户入口清晰 |
| 3 | 管理功能 | 仅管理员展示；服务端强制校验；手机端列表和详情独立布局 |
| 4 | 音乐助手与语音 | 复用命令/聊天能力；按需申请麦克风；后台和隐私行为明确 |
| 5 | 可视化与桌宠 | QML 呈现和帧率/耗电检查；应用内角色优先；无隐藏悬浮窗权限要求 |

**通过条件：** 每模块独立完成正常、空数据、错误、权限拒绝与取消路径后再进入下一模块，不先制造一批空壳入口。

### 6. 真机验收与交付

- [ ] 覆盖选定最低版本、近期 Android 版本、16 KB 环境、至少两类真机及一台平板布局。
- [ ] 验证长时间后台播放、来电/导航焦点、蓝牙、低内存、低电量、下载中杀进程、证书变化和更新保留数据。
- [ ] 记录冷启动、滚动/转场帧时长、内存、安装体积、下载速度与后台耗电；按实际基准设备给出指标，不把桌面截图测试当手机性能结果。
- [ ] 生成内测 APK、安装与服务器连接说明、测试报告；签名密钥不写入仓库，正式 AAB/商店发布属于独立交付步骤。

## 分批交付

### 静态源码第三批（2026-10-27）

用户再次授权继续源码移植。此批先完成播放器这一条链路，采用 Media3 1.8.0 原生服务的候选实现；仍不宣称阶段 0 或 Android 构建通过。

- [x] 原生服务唯一持有播放器、队列、进度和播放数据库；Qt 界面只控制和投影。
- [x] 独立于 Activity 的配对凭据读取、TLS 指纹固定、同源取流与低码率准备。
- [x] MediaSession 通知/媒体键、音频焦点、耳机拔出暂停与有界缓冲重试。
- [x] 原生服务队列状态桥、按账户隔离恢复、音量和恢复偏好；默认恢复暂停。
- [x] 曲库播放入口、迷你播放器、正在播放/队列/偏好页面。
- [x] Gradle/Manifest 与 JNI/QML 静态检查，记录编译和真机未验证项。

静态结果和后续真机用例见 `docs/android/playback-port.md`。以上勾选仅代表本批源码和静态检查，不勾选尚未执行的 Android 构建与功能验收。

### 静态源码第二批（2026-10-26）

本批继续执行用户授权的静态移植，不以缺少 Android 环境为阻塞，也不声称完成 APK 验收。

- [x] 移动沙箱数据库启动、进程锁和启动错误页；不导入桌面工作目录数据库。
- [x] 按服务器和用户隔离数据库，切换立即清空投影，复用目录客户端和同步运行时。
- [x] 曲库搜索、收藏、歌单增删改和歌曲管理；移动列表按需创建条目。
- [x] 站内信阅读、全部已读、归档、恢复、删除，以及未读与待同步状态。
- [x] 统一主题的移动导航、适配窄屏的操作弹窗、轻量转场与减少动态效果设置。
- [x] QML lint、源码/资源/权限检查、边界复核和后续真机用例记录。

第二批完成时，播放器、后台服务、下载、SAF/MediaStore、MV 和其他插件仍待后续阶段逐项移植；播放器与后台服务源码已在第三批补入。

1. **技术验证 APK：** 一个页面即可连接真实服务器，验证可靠后台播放。
2. **核心内测 APK：** 注册登录、曲库、播放、歌词、下载、离线和双端同步可用。
3. **功能扩展 APK：** 站内信完整体验、MV、上传、管理及助手等逐个验收。
4. **发布候选版：** 真机稳定性、兼容性、打包和升级路径通过。

不提前承诺总工期或代码复用百分比。阶段 0 完成后，以后台服务验证结果、原生库打包情况和真实设备测试修订估算。

## 官方资料

- [Qt 6.9 Android 支持矩阵](https://doc.qt.io/archives/qt-6.9/android.html)：用于核对目前桌面所用 Qt 分支，不代表选定安卓最终版本。
- [Qt Android Services](https://doc.qt.io/qt-6/android-services.html)：服务运行时与 QtService 的选择。
- [Android Media3 后台播放](https://developer.android.com/media/media3/session/background-playback)：播放器和媒体会话应脱离 Activity 生命周期。
- [Android 16 KB page size](https://developer.android.com/guide/practices/page-sizes)：原生库必须连同第三方依赖一起验证。
