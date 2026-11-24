# 总设置、助手控制与服务器检查

更新：2026-10-28。

## 设置入口

点击顶部齿轮，或在主窗口按 **Ctrl+,**，打开宿主的总设置页。插件管理迁入“助手与插件”页签，也能从助手命令直接打开。

| 页签 | 可用操作 |
| --- | --- |
| 播放 | 保存启动音量、队列与进度记忆、自动续播偏好；选择和刷新音频输出设备 |
| 服务器 | 发现服务器、添加 HTTPS 地址、连接、同步曲库、选择在线播放音质；进入音乐馆完成配对 |
| 助手与插件 | 打开音乐助手、桌宠、语音设置和插件管理；查询宿主实际提供的命令 |
| 外观 | 应用主题，打开主题与背景配置页 |
| 数据与关于 | 查看并打开数据、备份、导出目录；打开下载管理；查看版本和快捷键 |

播放偏好需要点击保存；音频设备、主题与在线音质使用各自现有服务。保存失败不会提示成功，配置文件写入失败也不会先修改进程内的音质偏好。只读恢复模式下禁用播放偏好编辑。未保存的表单在切换页面后保留，可以撤销。

音频输出处于切换或刷新中时暂停重复选择；设备已拔出时保留原选择并标注不可用。服务器同步期间禁用重复同步。地址不含协议时按 HTTPS 处理，配对和证书确认仍在音乐馆进行。

从设置进入插件或下载页后，返回会逐级回到来源页面。历史以 QWidget 弱引用保存，跳过已卸载或移出页面栈的页面；插件导航选中状态也随返回恢复。未启用的插件入口会引导到插件管理。

## 助手与命令终端

可以直接对桌宠说：

- “下一首”“上一首”
- “音量调到 30”“把音量调到三十”“声音小一点”
- “开启静音”“取消静音”
- “切换到单曲循环”“随机播放”“列表循环”
- “打开设置”“打开服务器页面”“打开下载管理”
- “查看服务器连接状态”

白话请求仍通过已有聊天模型解释，再交由宿主执行；本次自动化测试使用模拟模型响应，不会调用真实付费模型。命令终端可直接使用以下命令，不依赖聊天模型：

```text
/next
/previous
/volume.set {"value":30}
/mute.set {"muted":true}
/mute.set {"muted":false}
/mode.set {"mode":"repeat-one"}
/app.open {"page":"settings"}
/server.status
/status
```

`mode` 支持 `loop`、`random`、`repeat-one`；`page` 支持 `settings`、`server`、`assistant`、`downloads`、`plugins`。

聊天模型的写操作按当轮意图开放。否定、引用、假设语句不授予对应操作；模型不能将设置页面替换成其他页面，或将明确音量改成不同数值。小幅音量调整先读取实际状态，整轮变化限制在 10 以内，重复查询不能累加放大。不能确定的参数会拒绝执行并要求明确说明。

播放器控制使用现有 PlaybackCoordinator，并核对控制修订号、播放会话和实际返回状态。最终回复中的音量、静音与播放顺序来自状态回读；页面打开失败不会回报已打开。`server.status` 只提供连接状态、同步状态和曲目数量。

## 服务器检查接口

- `/health/live`：存活检查，不等待数据库。
- `/health/ready`：存储和曲库目录就绪返回 HTTP 200，否则返回 HTTP 503。
- `/health`：沿用 HTTP 200 的兼容接口，通过 `ready`、`degraded` 和 `dependencies` 描述就绪状态。

存储检查默认最多等待 2500 毫秒。异常、拒绝和超时均返回不可用状态，不暴露底层错误信息。并发请求共享未完成的存储探测；超时后仍挂起的数据库请求不会反复堆积。响应禁止缓存。

## 验证记录

构建目录：`build/deepseek-voice-release-en`。已构建主程序、音乐助手/桌宠/语音插件，以及本轮相关测试。

12 组桌面检查通过：命令解析、命令运行时、命令工具、助手聊天、播放持久化、总设置界面、运行时配置、插件页面宿主、音乐馆生命周期、音乐助手插件、桌宠插件、架构守卫。

设置页验证了保存成功/失败、只读、草稿保留与撤销、HTTPS 地址校验及回车提交、同步禁用、音质失败回退、导航入口、音频切换中/失败/设备消失、嵌套返回与卸载页面。生成浅色/深色、900×650/720×560、5 个页签的 20 张截图；修复无窗口测试环境的中文字体加载，并抽查全部页签。

服务端类型检查与架构检查通过；测试共 115 项，113 通过、2 跳过、0 失败。跳过项为既有真实 FFmpeg 检查和依赖 bash 的启动脚本测试。

本轮没有进行真实服务器部署、真实 MySQL 故障注入或真实聊天模型联调；这些不属于以上测试结果的证明范围。

本地证据：

- `build/settings-review-20261028/screenshots/`
- `build/settings-review-20261028/verification.md`
- `build/settings-server-20261027/server-tests.log`

复现：

```powershell
./scripts/build_deepseek_voice.ps1 -Targets @('QtMusic','QtMusicAppSettingsTest','QtMusicRuntimeConfigTest','QtMusicMusicCommandParserTest','QtMusicMusicCommandRuntimeTest','QtMusicMusicToolsTest','QtMusicAssistantChatTest','QtMusicPlaybackPersistenceTest','QtMusicMusicAssistantTest','QtMusicDesktopPetTest','QtMusicLanLibraryLifecycleTest','QtMusicPluginWidgetHostTest')
$env:PATH = 'D:\worksoft\Qt\6.9.3\msvc2022_64\bin;' + $env:PATH
$env:QTMUSIC_SETTINGS_SCREENSHOT_DIR = Join-Path $PWD 'build/settings-review-20261028/screenshots'
& 'D:\worksoft\Cmake\bin\ctest.exe' --test-dir build/deepseek-voice-release-en -R 'QtMusic(ExecutionBaselineCheck|(MusicCommandParser|MusicCommandRuntime|MusicTools|AssistantChat|PlaybackPersistence|AppSettings|RuntimeConfig|MusicAssistant|DesktopPet|LanLibraryLifecycle|PluginWidgetHost)Test)$' --output-on-failure
```
