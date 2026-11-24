# 页面转场（2026-10-22）

> 2026-10-26：视觉与转场已重新实现，当前行为见 [UI 重做说明](ui-rework-20261026.md)。下面保留上一轮实现记录。

在整体 UI 调整后，补充页面切换和进入效果。

## 实际效果

- 普通内容页使用 190 ms 的 OutCubic 淡入上移：从 25% 不透明度、约 8 px 下方平滑进入，避免空白起步。
- 主窗口统一接入；访问插件页时自动接入其内部的 QStackedWidget，包括常见的页签内容栈。侧栏继续使用已有的短时选中底色和标记过渡。
- 沉浸播放页首次进入时播放相同的进入动画；重复打开当前可见页面不重播。
- 场景主题和超过 400 万物理像素的区域使用轻量遮罩渐隐，不采集整页图像。
- MV 页及含可见原生窗口、QOpenGLWidget、QQuickWidget 的页面直接呈现，以保持视频和原生绘制正常。

## 交互和开销

导航、当前页和焦点立即切换，动画只是覆盖在实际页面上的短暂视觉呈现，不改动真实控件的位置、布局和图形效果。

普通页面仅在布局稳定后采集一次进入页面的图像，在短动画中复用，结束后释放。覆盖层不接受鼠标和焦点；点击、滚轮、键盘输入会立即收起它并继续正常操作。连续切页取消上一动画和待执行任务，始终以最后一次选择为准。

窗口缩放、隐藏、主题更新、目标销毁和宿主减少动画属性都会清理覆盖层。插件页内部的控制器由各自的内容栈持有，随插件页面销毁，不保留插件实例或页面裸指针。

代码入口：

- `widgets/pagetransitioncontroller.{h,cpp}`：可复用控制器、覆盖层、自动降级与取消逻辑。
- `qtmusicshell.cpp`：主内容栈接入。
- `immersiveplaybackpage.cpp`：沉浸播放进入效果。
- `plugins/mv_player/mvplayerpage.cpp`：显式原生视频页面标记。

## 验证

主程序和相关插件构建成功。4 组相关回归通过：

1. PageTransition：立即导航、布局保持、快速切页、点击响应、缩放/主题/减少动画取消、原生页面排除、目标删除、隐藏、嵌套内容栈和场景主题的轻量处理。
2. PluginLayoutAudit：生产主窗口及插件布局；额外导出进入、途中和结束三个真实转场阶段，确认画面确实变化并正常结束。
3. ImmersivePlaybackLayout：沉浸界面布局、进度拖动与歌词跳转。
4. MvPlayer：16 项原生 VLC 检查，包括本地及 HTTP 播放、暂停、拖动、停止与重播。

100% / 150% 缩放下，布局矩阵各 133 张截图无布局问题；另有各 3 张转场阶段截图。截图用于检查视觉与布局，不代表实机帧率基准。

产物：`build/ui-motion/screenshots/`、`build/ui-motion/screenshots-150/`、`build/ui-motion/scale-150.txt`。

```powershell
.\scripts\build_deepseek_voice.ps1 -Targets @('QtMusic','QtMusicPageTransitionTest','QtMusicPluginLayoutAuditTest','QtMusicImmersivePlaybackLayoutTest','QtMusicMvPlayerTest')
$env:PATH='D:\worksoft\Qt\6.9.3\msvc2022_64\bin;' + $env:PATH
& 'D:\worksoft\Cmake\bin\ctest.exe' --test-dir build/deepseek-voice-release-en -R 'QtMusic(PageTransition|PluginLayoutAudit|ImmersivePlaybackLayout|MvPlayer)Test' --output-on-failure
```
