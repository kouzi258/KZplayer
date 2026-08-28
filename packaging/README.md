打包说明

1. 生成压缩包

在仓库根目录打开 PowerShell，运行：

    .\packaging\package.ps1

默认会把以下条目尝试包含到压缩包：

- build\Debug\QtMusic.exe
- VLC（目录）
- musics（目录）
- images（目录）
- resource.qrc
- README.md

压缩包位置：dist\QtMusic.zip（可通过 -OutputZip 覆盖）

如果脚本找不到某些文件会发出警告并跳过。

2. 在目标机器安装

把生成的 dist\QtMusic.zip 复制到目标机器，双击或在 PowerShell 中运行：

    .\install.ps1 -ZipPath .\QtMusic.zip -TargetDir "%ProgramFiles%\\QtMusic"

脚本会解压到目标目录并尝试在桌面创建快捷方式。

3. 自定义

- 编辑 package.ps1 中的 Sources 数组以包含或排除更多文件。
- 如果需要创建真正的 Windows 安装程序（.msi 或 .exe），建议使用 WiX、Inno Setup 或 NSIS。脚本现在提供简单的便携包+安装脚本方案。