# 测试包与正式发布包

在项目根目录打开 `output`。其中 release 只放交付文件，test 放本机试用包。每个包旁边的 .sha256 用于核对文件完整性。
编译中间文件、测试日志与旧包保留在 build 下。升级前请备份已有配置和数据。

| 平台 | 正式版 | 测试版 |
| --- | --- | --- |
| Linux 服务端 | `output/release/server/QtMusicServer-Linux.tar.gz` | `output/test/server/QtMusicServer-test.zip`，仅供本机预览 |
| Windows | `output/release/windows/QtMusic-Windows-x64.zip` | `output/test/windows/QtMusic-Windows-x64-test.zip` |
| Android | `output/release/android/QtMusic-Link.apk`，仅使用发布签名后生成 | `output/test/android/QtMusic-Link-test.apk` |

**Linux 服务器只需上传正式服务端 tar.gz 和同名的 .sha256 文件**。正式包提供预编译的 dist、Docker 构建文件、可执行的 `deployment/start.sh` 和设备公钥。
[部署说明](../QtMusicServerFastify/deployment/release.md)随包提供。管理员私钥留在登记电脑。
测试服务端 ZIP 解压后双击 Preview-Admin.cmd，使用独立的示例曲库、临时密钥与 21643 端口。
Windows 测试包默认便携模式，数据写入自己的解压目录。两种 Windows 包均使用 x64 Release 编译产物。

## 生成与校验

在项目根目录用 PowerShell 执行。服务端先在 QtMusicServerFastify 目录安装 pnpm 依赖。Windows 的 BuildDir 指向已经完成的 Release 构建。
生成和校验 Linux 包需要构建机安装 Python 3，发布脚本只使用标准库。Linux 服务器使用已有包时不需要在宿主机安装 Python。
重打包前请移走同名压缩包和校验文件，或为新包明确指定不同的输出文件名。

```powershell
./QtMusicServerFastify/deployment/Package-Server.ps1 -Channel Release
./QtMusicServerFastify/deployment/Package-Server.ps1 -Channel Test
./packaging/package.ps1 -BuildDir build/lake-preview -Channel Release
./packaging/package.ps1 -BuildDir build/lake-preview -Channel Test
./mobile/companion/build.ps1 -Channel Test
./packaging/verify-outputs.ps1
```

Android 需要 JDK 17 或 21 和 Android SDK 35。详见[Android 打包和签名](../mobile/companion/README.md#从源码打包)。


## 本体与插件分开打包

```powershell
./packaging/package-split.ps1 -BuildDir build/windows-release-20260923 -OutputDirectory output/release/windows-split
```

先构建对应目录中的 Release。脚本复用完整包的依赖部署与校验，再输出一个
`QtMusic-Core-Windows-x64.zip` 和 `plugins/` 下的单插件 ZIP，每包附清单与 SHA-256。
本体 `app_plugins/` 没有业务 DLL，Qt/VLC/MSVC 公共运行库保留在本体。
插件 ZIP 内只有一个业务 DLL、说明、校验脚本、元信息及适用许可。

本体解压后运行 `Start-Portable.cmd`；逐个复制插件 DLL 到本体 `app_plugins` 后重启。
也可在插件管理点“手动加载”选择单个 DLL，但该入口不会复制安装外部文件，也不接受 ZIP。
默认禁用的插件需另行启用。运行后生成数据会改变文件集，严格验包应在首次运行前执行。
`package-sizes.json` 记录压缩及解压字节数，`plugins.json` 记录 ID、版本和默认启用状态。

## 完整验收包

在仓库根目录执行（PowerShell 5.1 或 7，MSVC x64）：

```powershell
cmake --build build --config Release --parallel 4
./packaging/package.ps1 -BuildDir build -Channel Test
Expand-Archive output/test/windows/QtMusic-Windows-x64-test.zip build/package-acceptance
./packaging/verify-package.ps1 -PackageDir build/package-acceptance
./packaging/test-packaging.ps1 -PackageDir build/package-acceptance
```

脚本读取 CMakeCache.txt 选择匹配的 Qt 工具与 MSVC redistributable，使用
`windeployqt` 扫描宿主及业务 DLL（含桌宠、音乐可视化、音乐助手）。单配置生成器要求 CMAKE_BUILD_TYPE=Release；
需要时明确传入 `-QtBinDir` 和 `-VCRuntimeDir`（x64/Microsoft.VC*.CRT 目录）。
它不自动编译项目，打包前应完成构建；manifest 中的 Git revision/dirty 记录的是
打包时源码状态，不能证明旧二进制由当前源码构建，正式发行需干净重建。

产物为 ZIP、ZIP 的 `.sha256`、包内 `manifest.json`（逐文件大小、SHA-256、DLL 版本、
Git revision、Qt 版本）。清单验证在生成 ZIP 前自动执行，解压后可再次执行。
现有输出拒绝覆盖，换新文件名或自行归档旧包。失败清理只涉及本次唯一临时目录。

包含：QtMusic.exe、指定业务插件、libVLC/解码插件、MyLog、Qt 与 MSVC 运行库、
示例配置、README 与校验脚本，测试包另含验收说明。不复制整个构建目录、VLC SDK、测试夹具、
个人音乐、实际配置、数据库、日志和缓存。图标/主题资源已嵌入应用和插件。
桌宠动画图集、署名及第二批 AI 生成 WebP 动作已嵌入插件，许可另附于 `licenses/desktop_pet`；
`imageformats/qgif.dll` 用于自定义 GIF，`imageformats/qwebp.dll` 用于内置与自定义 WebP 动画。
主窗口和系统托盘通过 `imageformats/qico.dll` 加载多尺寸图标。验包会检查这三个解码器。

旧 `-Sources` 参数已移除，避免任意目录混入用户数据。旧 install.ps1 不再打入包，
验收采用干净目录解压运行，不需要管理员权限；不要覆盖现有安装。

跨设备步骤与结果表见 [ACCEPTANCE.md](ACCEPTANCE.md)。本包没有安装器、自动更新或
签名，FFmpeg 命令行工具也不随包提供。正式发行还需许可材料和真实设备验收。
