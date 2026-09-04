# Windows Release 验收包

在仓库根目录执行（PowerShell 5.1 或 7，MSVC x64）：

```powershell
cmake --build build --config Release --parallel 4
./packaging/package.ps1 -BuildDir build -OutputZip dist/QtMusic-acceptance.zip
Expand-Archive dist/QtMusic-acceptance.zip build/package-acceptance
./packaging/verify-package.ps1 -PackageDir build/package-acceptance
./packaging/test-packaging.ps1 -PackageDir build/package-acceptance
```

脚本读取 CMakeCache.txt 选择匹配的 Qt 工具与 MSVC redistributable，使用
`windeployqt` 扫描宿主及六个业务 DLL。单配置生成器要求 CMAKE_BUILD_TYPE=Release；
需要时明确传入 `-QtBinDir` 和 `-VCRuntimeDir`（x64/Microsoft.VC*.CRT 目录）。
它不自动编译项目，打包前应完成构建；manifest 中的 Git revision/dirty 记录的是
打包时源码状态，不能证明旧二进制由当前源码构建，正式发行需干净重建。

产物为 ZIP、ZIP 的 `.sha256`、包内 `manifest.json`（逐文件大小、SHA-256、DLL 版本、
Git revision、Qt 版本）。清单验证在生成 ZIP 前自动执行，解压后可再次执行。
现有输出拒绝覆盖，换新文件名或自行归档旧包。失败清理只涉及本次唯一临时目录。

包含：QtMusic.exe、六个指定业务插件、libVLC/解码插件、MyLog、Qt 与 MSVC 运行库、
示例配置、README、验收说明与校验脚本。不复制整个构建目录、VLC SDK、测试夹具、
个人音乐、实际配置、数据库、日志和缓存。图标/主题资源已嵌入应用和插件。

旧 `-Sources` 参数已移除，避免任意目录混入用户数据。旧 install.ps1 不再打入包，
验收采用干净目录解压运行，不需要管理员权限；不要覆盖现有安装。

跨设备步骤与结果表见 [ACCEPTANCE.md](ACCEPTANCE.md)。本包没有安装器、自动更新或
签名，FFmpeg 命令行工具也不随包提供。正式发行还需许可材料和真实设备验收。
