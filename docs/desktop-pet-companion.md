# 桌宠陪伴行为

2026-10-27：本轮完善动作、走动和鼠标回应，复用已有角色动画，不增加模型调用或音频采集。

## 实际变化

之前走路只能通过菜单或设置页手动触发，播放器中的鼠标活动还会重置随机动作计时，导致使用播放器时桌宠长期没有自主动作。

现在将“用户是否活跃”和“桌宠何时做小动作”分开：操作播放器会推迟睡觉和取消过时的闲置心跳，但不会重置桌宠自己的动作间隔。直接摸头、拖拽和手动选择动作仍重置间隔，避免互动刚结束又连续触发。

- 每累计 18–40 秒可用待机时间触发一次动作；启用自由走动时，短距离散步与两个原地动作交替。首次待机动作优先散步。
- 自动散步最多约 3.4 秒，速度随角色尺寸变化，保持当前高度，限制在当前屏幕可用区域。靠边时选择空间更大的方向；空间不足则伸懒腰，不自动贴边或跨屏。
- 鼠标进入桌宠区域时停止自动散步，便于点击和拖拽。停留约 0.8 秒后，空闲的桌宠点头回应；同一次停留只回应一次，两次回应至少间隔 20 秒。
- 音乐、聊天窗口、生成回复、菜单、按住鼠标和表情展示会阻止新的自主动作。开始播放、打开聊天、鼠标靠近或隐藏时停止自动散步。
- 自动走动结束或被鼠标打断时，以 0.4 秒淡入淡出衔接原地姿态。继续复用已有片段、解码释放和一次性动作恢复机制。
- 自动动作不作为用户活动；原有 2 分钟睡觉、4 分钟醒来和 5 分钟闲置心跳规则保留。睡眠或已有互动中不会插入鼠标点头。

## 设置

“桌宠 → 陪伴设置”和右键菜单都提供：

| 设置 | 默认 | 关闭后的行为 |
| --- | --- | --- |
| 自由走动 | 开启 | 停止正在进行的自动散步；保留原地小动作及手动走路 |
| 鼠标停留时回应 | 开启 | 不再自动点头；摸头、双击聊天和拖拽继续可用 |

两处开关同步，分别持久化到 `DesktopPet/v1/autoWalk` 和 `DesktopPet/v1/pointerInteraction`。缺少新配置的旧安装采用默认值，保留原有位置、尺寸、舞蹈和语音设置。

## 验证入口

复用 `QtMusicDesktopPetTest`，新增以下行为回归：

- `idleScheduleAlternatesWalksAndGestures`：散步与原地动作的节奏、关闭散步、音乐与睡眠让位。
- `pointerAttentionWaitsAndDoesNotRepeatedlyInterrupt`：停留阈值、同次停留去重、重新进入的冷却及忙碌期间抑制。
- `hostActivityStillAllowsAShortInwardWalkAndPointerGreeting`：持续向宿主发送鼠标移动事件，验证真实窗口仍自动向内走动，并在鼠标进入后停下回应。
- `autonomousWalkingYieldsToControlsAndCompanionSettingsPersist`：设置页与菜单同步、禁用立即生效、手动走路保留、音乐与聊天中止自动走动、插件重启恢复设置。

本轮构建与测试产物记录于 `build/pet-companion-20261027/`；此目录为本地生成产物，不属于插件运行依赖。

2026-10-27 验证结果：

- Qt 6.9.3 / MSVC Release：主程序、桌宠 DLL、桌宠测试与布局测试重新构建成功。
- 完整桌宠回归：66 项通过、0 失败；2 项可选聊天/动画导图测试未设置输出目录而跳过。
- Windows 原生窗口专项：自动散步、宿主活动不阻断、鼠标停留回应、音乐/聊天让位与设置持久化通过（含初始化/清理共 4 项）。
- 现有插件布局检查在 100% 和 150% 缩放均通过；检查了桌宠设置页浅色小窗口、深色大窗口截图。
- 本轮没有重新生成角色动画，也未进行多显示器热插拔人工验收。

测试命令（使用对应 Qt/VLC 运行环境）：

```powershell
./scripts/build_deepseek_voice.ps1 -Targets @('QtMusic', 'QtMusicDesktopPetTest', 'QtMusicPluginLayoutAuditTest')
$env:QT_QPA_PLATFORM = 'offscreen'
./build/deepseek-voice-release-en/QtMusicDesktopPetTest.exe
$env:QT_QPA_PLATFORM = 'windows'
./build/deepseek-voice-release-en/QtMusicDesktopPetTest.exe autonomousWalkingYieldsToControlsAndCompanionSettingsPersist hostActivityStillAllowsAShortInwardWalkAndPointerGreeting
```
