# 界面舒适度调整（2026-10-22）

> 2026-10-26：视觉与转场已重新实现，当前行为见 [UI 重做说明](ui-rework-20261026.md)。下面保留上一轮实现记录。

## 视觉方向

参考 Claude 的温暖、克制与阅读感，保持音乐播放器自身的操作习惯。

- Studio Light：暖白、细灰边框、陶土色强调；Stage Dark：炭灰、暖白文字与柔和杏色强调；暖纸主题同步调整。
- 新配置默认使用 Studio Light；已保存的主题选择继续生效。自定义背景和场景主题仍使用原有主题 API。
- 中文使用 Microsoft YaHei UI；品牌字标使用 Georgia（未安装时系统回退）；时间信息保留等宽字体。
- 控件圆角 7 px、容器 10 px；主要内容留白 24–28 px。减轻窗框、表格边框、隔行底色与非主要操作的视觉重量。
- 统一输入框、按钮、页签、菜单、分组、进度条、滚动条与键盘焦点表现。主要按钮的图标跟随前景色，保证深浅主题都清晰。

## 布局和交互

- 主窗口重新整理品牌、搜索、账户入口和播放栏。Ctrl+K 聚焦在线搜索；歌曲与歌手超长时省略，悬停显示完整文本。
- 导航区独立滚动，插件增加或窗口缩小时仍可访问末尾入口。导航支持 Tab 聚焦、Enter / 空格激活。
- 本地、收藏、历史列表按比例分配标题、歌手、专辑；较窄时收起专辑列。来源说明放在标题下，右侧保留固定操作空间。列标题同步变化。
- 列表使用像素滚动和随视口调整的布局，修复从大窗口切回小窗口后行宽残留、右侧按钮被裁切的问题。
- 空音乐列表展示引导文案并禁用“播放全部”。
- 管理员控制台去掉重复外层分组标题，保留权限控制与管理页签；上传页统一标题与辅助信息层级。
- 站内信使用独立的两行预览绘制：状态与标题分层、长标题省略，详情标题及元信息层级更清楚；消息选择、未读和归档逻辑保持不变。
- 导航选中状态采用细标记和浅底色，减少悬停缩放。图标及导航动画遵循 Qt 的动画样式提示，也接受宿主 `qtMusicReducedMotion` 属性；没有添加视频页面截图过渡。

## 验证

主程序和涉及的插件已在 Qt 6.9.3 / MSVC Release 构建通过。

7 组 CTest 通过：ThemeScene、ImmersivePlaybackLayout、OnlineBridge、AdminPlugin、UploadPlugin、MailboxPlugin、PluginLayoutAudit。

布局审查覆盖 32 种界面状态：插件及音乐列表在 720×480 / 1024×680 下的明暗主题，生产主窗口在 1100×700 / 1280×800 / 1600×1000 下的明暗及暖纸主题。100% 和 150% 缩放分别生成 133 张截图，共 266 张，布局检查无失败。

自动检查包括按钮裁切、页面被迫撑大、导航末尾可达、歌曲行不超出视口、右侧操作仍在行内、键盘激活和减少动画状态。人工查看了主窗口、管理员、上传、站内信和高分屏截图。截图使用固定数据与 Qt offscreen 平台，不代表实际播放帧率测试。

本地预览与报告：

- `build/ui-comfort/index.html`：精选界面预览。
- `build/ui-comfort/after/report.json`：100% 布局报告。
- `build/ui-comfort/after-150/report.json`：150% 布局报告。
- `build/ui-comfort/scale-150.txt`：高分屏测试日志。

复验：

```powershell
.\scripts\build_deepseek_voice.ps1 -Targets @('QtMusic','QtMusicPluginLayoutAuditTest','QtMusicThemeSceneTest','QtMusicImmersivePlaybackLayoutTest','QtMusicAdminPluginTest','QtMusicUploadPluginTest','QtMusicOnlineBridgeTest','QtMusicMailboxPluginTest')
$env:PATH='D:\worksoft\Qt\6.9.3\msvc2022_64\bin;' + $env:PATH
& 'D:\worksoft\Cmake\bin\ctest.exe' --test-dir build/deepseek-voice-release-en -R 'QtMusic(PluginLayoutAudit|ThemeScene|ImmersivePlaybackLayout|AdminPlugin|UploadPlugin|OnlineBridge|MailboxPlugin)Test' --output-on-failure
```

本次仅修改本地源码并生成构建和预览，没有提交或推送 Git。

后续已补充页面进入转场、嵌套页签动效和取消逻辑，见 [页面转场](ui-motion.md)。
