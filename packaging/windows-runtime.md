# QtMusic · Windows x64

解压整个 ZIP 到一个新目录，运行 QtMusic.exe。请保留 app_plugins、plugins、platforms 和其他运行库目录。
在插件管理中选择需要的功能。首次连接音乐服务器时，请核对证书指纹，再输入管理员提供的配对码。

正式版使用 Windows 用户数据目录。需要便携模式时，可在可写目录运行 QtMusic.exe --portable。
带 portable.flag 的测试版默认把数据写到解压位置下的 data 目录。测试时请使用独立目录和测试账号。

便携模式的曲库、缓存、音频输出和传输偏好、自定义背景分别保存在 data/database、data/cache、
data/config 和 data/styles。需要配置服务器时，把 config.ini 放在 QtMusic.exe 旁。
默认不会从启动目录导入其他旧库，也不会自动添加上级目录的音乐。原库已登记的目录会保留。
如需隔离缓存，请将 MediaCache 中的 RootPath 留空，或指定独立的测试目录。

首次运行前，可用 PowerShell 执行 .\verify-package.ps1 -PackageDir . 核对清单和文件哈希。
自由聊天需要在电脑设置模型服务和密钥。请勿将个人配置和用户数据随软件分发。
如果插件管理中有「灵犀音箱」，请参阅 docs/lingxi.md。通过 USB2 连接后，可以直接说“灵犀音箱状态”，这类设备口令可在本机处理。
