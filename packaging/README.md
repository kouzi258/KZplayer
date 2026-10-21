# Windows Release 验收包

## 本体与插件分开打包

```powershell
./packaging/package-split.ps1 -BuildDir build/windows-release-20260923 -OutputDirectory dist/windows-release-20260923
```

先构建对应目录中的 Release。脚本复用完整包的依赖部署与校验，再输出一个
`QtMusic-Core-Windows-x64.zip` 和 `plugins/` 下十个单插件 ZIP，每包附清单与 SHA-256。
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
./packaging/package.ps1 -BuildDir build -OutputZip dist/QtMusic-acceptance.zip
Expand-Archive dist/QtMusic-acceptance.zip build/package-acceptance
./packaging/verify-package.ps1 -PackageDir build/package-acceptance
./packaging/test-packaging.ps1 -PackageDir build/package-acceptance
```

脚本读取 CMakeCache.txt 选择匹配的 Qt 工具与 MSVC redistributable，使用
`windeployqt` 扫描宿主及十个业务 DLL（含桌宠、音乐可视化、音乐助手）。单配置生成器要求 CMAKE_BUILD_TYPE=Release；
需要时明确传入 `-QtBinDir` 和 `-VCRuntimeDir`（x64/Microsoft.VC*.CRT 目录）。
它不自动编译项目，打包前应完成构建；manifest 中的 Git revision/dirty 记录的是
打包时源码状态，不能证明旧二进制由当前源码构建，正式发行需干净重建。

产物为 ZIP、ZIP 的 `.sha256`、包内 `manifest.json`（逐文件大小、SHA-256、DLL 版本、
Git revision、Qt 版本）。清单验证在生成 ZIP 前自动执行，解压后可再次执行。
现有输出拒绝覆盖，换新文件名或自行归档旧包。失败清理只涉及本次唯一临时目录。

包含：QtMusic.exe、十个指定业务插件、libVLC/解码插件、MyLog、Qt 与 MSVC 运行库、
示例配置、README、验收说明与校验脚本。不复制整个构建目录、VLC SDK、测试夹具、
个人音乐、实际配置、数据库、日志和缓存。图标/主题资源已嵌入应用和插件。
桌宠动画图集、署名及第二批 AI 生成 WebP 动作已嵌入插件，许可另附于 `licenses/desktop_pet`；
`imageformats/qgif.dll` 用于自定义 GIF，`imageformats/qwebp.dll` 用于内置与自定义 WebP 动画，
验包会检查两者是否随包提供。

旧 `-Sources` 参数已移除，避免任意目录混入用户数据。旧 install.ps1 不再打入包，
验收采用干净目录解压运行，不需要管理员权限；不要覆盖现有安装。

跨设备步骤与结果表见 [ACCEPTANCE.md](ACCEPTANCE.md)。本包没有安装器、自动更新或
签名，FFmpeg 命令行工具也不随包提供。正式发行还需许可材料和真实设备验收。
