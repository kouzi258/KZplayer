# Android 静态移植 · 第一至三批

这不是已验证的 APK。按用户要求，先准备源码，Android 工具链齐备后再编译和真机验收。

## 已落到源码

- 根构建新增 `QTMUSIC_BUILD_DESKTOP` / `QTMUSIC_BUILD_MOBILE`，Android 默认只开移动端，Windows 默认仍只开桌面端。13 个业务静态库的定义迁到 `cmake/QtMusicCore.cmake`，未复制一套业务实现。
- `QtMusicMobile` 使用 QGuiApplication、Qt Quick 和 Quick Controls，不链接 Widgets，不装载桌面 UI 插件，也不下载 Windows VLC。
- 服务器添加/选择、连接、指纹确认和设备配对；账户登录、绑定后的注册、重试和退出。它们调用现有 LanConnectionService / AccountSessionRuntime。
- 明确的账号边界：有账户或登录请求在途时不能切换服务器；不向 QML 暴露 token、密码或请求头；密码提交后清空；注册校验继续由现有运行时与服务器执行。
- Android Keystore AES-GCM 凭据适配。设备和账户使用分离的目录与认证上下文，密文绑定记录 ID；密钥缺失或密文损坏时拒绝读取，无明文降级。账户只保存刷新凭据，访问令牌不落盘。
- 偏好写入移动应用自己的数据目录；浅/深色直接读取现有主题 JSON 的语义颜色，字号使用设备字体，不依赖 Windows 字体文件。
- Manifest 声明网络、媒体前台服务和播放唤醒锁权限，禁用应用备份及明文 HTTP。保留 Qt 部署占位符，不绑定本机 SDK/NDK 路径。
- 移动沙箱启动使用 UserDataBootstrap 和进程锁。只检查应用私有目录，不扫描桌面安装目录、当前工作目录或默认音乐路径。数据库启动失败显示错误页并保留数据，不继续写入。
- 曲库通过 LanCatalogClient 获取分页快照/增量，复用证书固定和设备鉴权。支持歌名/歌手/专辑搜索、收藏过滤；搜索防抖，QAbstractListModel + ListView 按需创建条目，同序内容更新不会重建整张列表。
- 收藏、歌单新建/重命名/删除、加入/移除歌曲通过 LibraryUserDataCoordinator 写入现有 SQLite 与待同步队列。新歌单使用随机正整数 ID 兼容桌面 int 接口，降低多设备都从 1 开始的冲突；仍需后续服务端统一分配 ID/冲突治理，随机 ID 不是唯一性保证。
- 站内信收件箱/归档箱、完整正文、自动已读、全部已读、归档、恢复和确认删除，复用 UserDataSyncRuntime；导航显示未读数，离线变更保存在当前账户队列中。
- 四个移动导航入口：曲库、歌单、消息、我的。服务器/账户/外观集中在「我的」。统一暖色主题，页面淡入和弹窗转场；“减少动态效果”与主题偏好在设备上持久保存。长弹窗正文滚动，键盘弹出后限制弹窗高度。
- Media3 原生服务独立持有播放器、队列和播放数据库；Qt 经 JNI/MediaController 发送操作并投影状态。接入媒体通知、媒体键、音频焦点、耳机断开暂停与应用返回后台的源码。
- 曲库播放/加入队列、播放当前列表、迷你播放器、进度拖动、上下首、循环/随机、队列选择/删除/清空、音量和恢复偏好。Android 播放入口已接桥接层，桌面 QML 预览不提供真实音频播放。
- 服务独立读取 Keystore 加密的设备配对凭据，固定服务器证书和 HTTPS 同源地址；默认请求服务端低码率版本，持续缓冲时按时间降档重开。限制缓冲与重试，拖动和重试保持同一音频版本，避免不同码率的字节偏移混用。
- 播放队列、位置、音量与模式按服务器/账户保存到原生服务自己的 SQLite 数据库；启动音量、是否恢复队列/进度等偏好持久化。恢复后暂停，不覆盖系统媒体音量。详见 [第三批播放移植说明](../../docs/android/playback-port.md)。

## 数据与同步边界

移动数据库路径为 `database/profiles/<SHA256(JSON([serverId,userId]))>/library.db`；访客的 userId 为空。每个服务器、每个用户各自存库，因为当前共享曲库的部分收藏/歌单读取接口没有 accountId 参数。注销后立即清空列表、搜索和打开的详情，下一事件轮次再释放旧运行时，避免在账户回调内部销毁正在执行的同步服务。已保存的个人缓存保留在原账户目录，登录同一账户才能重新投影。

目录和用户同步有明确先后：移动端安装 `setSynchronizationPrerequisite` 前置回调，每次用户同步前先完成曲库同步，失败时不推进用户同步游标。否则，当前共享同步核心会跳过尚未存在于本地曲库的收藏和歌单歌曲。桌面未设置此回调，保留原来的调用路径。目录更新失败可继续浏览缓存，操作错误和待同步数量均单独显示。

目录与同步之间发生服务器并发新增、目录删除但用户状态仍引用旧歌曲、服务器返回缺失媒体等边界仍需联调；前置目录同步不等同于服务端原子快照。首次安装离线时没有账户缓存；重启后需要先建立可信服务器连接并恢复登录，才开放该账户的缓存入口。未提供离线账户解锁。

## 本批边界

暂未接入：Android NSD 自动发现、MediaStore/SAF 本地文件、歌词、离线下载、播放历史跨设备同步、MV、上传、管理员管理页、桌宠与助手。

管理员目前只有身份显示，没有空壳管理入口。后台播放的队列、鉴权、通知和生命周期已落实为源码，但仍须按总计划阶段 0 编译并在真机验证；源码接线完成不等于后台行为已通过验收。

当前是手动 HTTPS 地址连接，证书需用户核对。恢复设备凭据后需点击连接；运行时在可信连接建立后尝试恢复登录。服务器未开放注册、重复用户名等错误仍由原服务返回并显示。

Android Manifest 参考 Qt 6.9.3 官方模板的 Activity 元数据。今后选定其他 Qt Android 版本时，需要核对模板变化、系统栏/安全区域、TLS 后端及部署依赖。`usesCleartextTraffic=false` 不能替代 Qt 网络层的 HTTPS 和证书校验，本实现仍复用现有地址规范化和证书固定策略。

## 现在可运行的静态检查

在仓库根目录运行（不编译、不连接服务器）：

```powershell
.\scripts\check_android_port.ps1 `
    -QtBinDir 'D:\worksoft\Qt\6.9.3\msvc2022_64\bin' `
    -CMake 'D:\worksoft\Cmake\bin\cmake.exe' -CheckLegacyBaseline
```

检查共享目标来源、资源注册、XML 权限配置、JNI 名称、QML lint；`-CheckLegacyBaseline` 额外运行需要完整桌面/服务端验收资产的历史架构检查。报告在 `build/android-static-review/results.json`。该检查不能证明 C++/Java 能编译或 Android 行为正确。

2026-10-27 已执行上述检查，194 项静态检查通过，15 个 QML 文件无 lint 诊断；5 个 Java 源文件通过 Java 语法解析，但没有解析 Android/Media3 类型或执行 Java 编译。第三批新增服务私有的 `mobile-playback.db`，避免 Qt 和原生服务各自写一份播放队列。历史架构检查仍使用精确路径白名单。

桌面 QML 解释器配合模拟模型检查过 420/320 像素页面布局；第三批另实例化播放器与偏好弹窗，检查 320×640、320×400 的窄屏滚动布局。产物仅在 `build/android-static-review/`，没有连接真实服务器，不属于 C++ 编译或 Android 验证。

320×400 视口的长内容弹窗检查：弹窗为 288×368，正文视口 254、高度 435 的内容可滚动。离屏渲染器提示平台 OpenGL/字体环境信息；这些截图只用于检查布局，不代表 Android 字体或系统栏效果。额外的 `moc` 元对象生成检查因本机 Qt 许可证服务不可用未执行成功；没有绕过许可检查，C++/Java 编译结论仍然未知。

## 完整环境具备后的构建

先在 Qt Creator 配置互相兼容的 Qt Android、主机 Qt、SDK、NDK、JDK，选择 ARM64 kit。以下命令中的环境变量由使用者指向实际安装位置，不应复制 Windows MSVC 路径作为 Android kit：

```powershell
& "$env:QTMUSIC_ANDROID_QT\bin\qt-cmake.bat" -S . -B build/android-arm64 `
    "-DQT_HOST_PATH=$env:QTMUSIC_HOST_QT" `
    "-DANDROID_SDK_ROOT=$env:QTMUSIC_ANDROID_SDK" `
    "-DANDROID_NDK_ROOT=$env:QTMUSIC_ANDROID_NDK" `
    -DQTMUSIC_BUILD_DESKTOP=OFF -DQTMUSIC_BUILD_MOBILE=ON -DBUILD_TESTING=OFF
cmake --build build/android-arm64 --target apk
```

最低版本设置为 API 29。目标 SDK、NDK 与 Qt 版本仍需按选定 kit 锁定。不要复用桌面构建目录。

也可在独立目录配置桌面 QML 预览：`QTMUSIC_BUILD_DESKTOP=OFF`、`QTMUSIC_BUILD_MOBILE=ON`，使用装有 Quick/QuickControls2 的桌面 Qt。Windows 预览使用 DPAPI，其他桌面平台使用仅进程内凭据；这不是 Android Keystore 验证。预览应用名与数据目录为 QtMusicMobile，不读取 QtMusic 桌面的绑定记录。

## 后续编译与真机验收清单

1. 桌面默认构建与移动目标均能编译；Android 包内没有 QWidget UI 插件或 Windows DLL；验证所有原生库的 16 KB 对齐。
2. Android TLS 后端可用且正确随包部署；不通过忽略全部 TLS 错误绕过连接问题。
3. 新安装→输入地址→连接→核对指纹→配对→注册/登录；注册未开放、错误配对码、重复用户名、网络中断和超时均有可读反馈。
4. 登录中切换服务器被阻止；切换前退出账户；证书变化要求重新核对；重装或密钥不可用后旧密文不能被当作有效登录。
5. 篡改/互换不同服务器或不同类型的 `.secure` 文件，应拒绝解密；记住登录重启可恢复；注销后刷新凭据删除；不可用的安全存储不产生明文文件。
6. 浅深色、竖屏/横屏、平板、键盘避让、返回手势、系统栏安全区域、字体放大和 TalkBack；长地址/指纹不能撑出视口。
7. 新设备登录已有账户：先目录、后用户同步，已有收藏/歌单条目不能缺失；目录失败时用户游标不推进；分页、增量和服务器空曲库正常。
8. A/B 账户切换、两个服务器复用相同 userId、登出时存在在途目录/同步请求：旧列表、消息正文和待提交弹窗立即消失，旧响应不进入新账户数据库。
9. 离线收藏、建歌单、删除歌单、消息已读/归档/恢复/删除 → 恢复网络 → 双端收敛；重启保留待同步队列；错误/取消不关闭编辑对话框；两设备并发修改歌单检查冲突。
10. 万首曲库滚动与搜索、长标题/消息/错误、320 像素宽度、横屏软键盘和大字体；减少动态效果后页面与弹窗直接切换。
11. 按 [播放服务验收清单](../../docs/android/playback-port.md) 检查首次取流、后台连续播放、媒体控制、弱网降档、拖动进度、退出账户和恢复状态。完成阶段 0 的编译与真机验证后，才能将这些源码能力认定为可用功能；下载仍待后续移植。

参考：[Qt Android 包模板](https://doc.qt.io/qt-6/cmake-target-property-qt-android-package-source-dir.html)、[Android Keystore](https://developer.android.com/privacy-and-security/keystore)。
