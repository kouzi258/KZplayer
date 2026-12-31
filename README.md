# QtMusic / Kzplayer

正式部署包在 `output/release`，本机测试包在 `output/test`。Linux 服务器使用
`output/release/server/QtMusicServer-Linux.tar.gz` 及其 `.sha256` 校验文件。
[Linux 部署与升级](QtMusicServerFastify/deployment/release.md) · [打包与验包](packaging/README.md)

QtMusic 是一个基于 Qt 6 Widgets 和 LibVLC 的本地优先音乐播放器。宿主负责播放、
资料库、下载与缓存；歌单、主题、在线音乐等可拆卸功能通过动态插件接入。

面向开发与维护的[项目技术文档](docs/项目技术文档/项目技术文档.md)涵盖技术栈、核心流程、事务、插件实例、服务端、Android 和关键函数的中文注释代码。

当前项目仍处于第一版开发阶段。建议先以本地播放器使用，再按需要启用插件或部署
局域网服务。公共互联网音乐平台、云同步和远程管理尚未达到生产可用状态。

## 当前支持状态

| 能力 | 状态 | 说明 |
| --- | --- | --- |
| 启动加载页 | 可用 | 唱片和波形随主题绘制，后台准备播放组件和曲库，插件加载显示实际序号 |
| 本地导入、目录扫描、播放、收藏、历史 | 可用 | 使用新的 `LibraryCore` 和宿主播放链路 |
| 启动与播放偏好 | 可用 | SQLite 保存音量、静音、播放顺序、歌曲队列与进度；支持固定启动音量和可选自动续播 |
| 歌单 | 可用 | `qt_music.playlist` 插件，默认启用 |
| 主题切换 | 可用 | `qt_music.theme_switcher` 插件，默认启用 |
| 同步歌词 | 可用 | 普通 LRC 按行渐变，增强 LRC 和明文 YRC 按字或词高亮 |
| [MV 放映厅](docs/mv-player.md) | 可用 | 本地视频、视频流、视频库搜索与歌曲绑定、全屏播放 |
| 音乐可视化 | 可用 | `qt_music.visualizer` 插件，歌词页内的流光频谱、星环脉冲与粒子音浪，默认启用 |
| 鲸鱼娘桌宠 | 可用 | `qt_music.desktop_pet` 插件，随机小动作、音乐律动、鼠标互动与三边探头收起，默认启用 |
| 音乐 AI 助手 | M4 已接入 | 持久聊天与表情气泡；重启问候、清空当前显示并保留历史记忆；按标签、专辑、歌手批量整理命名歌单，默认 bg.png 封面；双终端调试插件默认禁用 |
| 音乐馆 | 可用 | `qt_music.online_music` 默认启用，支持搜索、收藏、加入歌单、下载和查看可用 MV |
| HTTP 分片缓存、离线回退、下一首预取 | 可用 | 由宿主统一持有，插件不会创建第二套缓存 |
| 局域网目录、配对、证书固定、Range 流媒体 | 自动验收通过 | `qt_music.lan_library` 默认启用；宿主持有连接、曲库、播放和缓存 |
| 局域网 AAC 音质表征 | 可用 | 服务端按需生成 256/96 kbps M4A；未就绪时明确回退原文件 |
| 上传、审核、站内信 | 可用 | 宿主负责流式上传与同步；上传、站内信默认启用，管理入口仅对 owner/admin 显示 |
| 公网生产部署 | 实验性 | 可部署测试服务，不建议直接对公众开放 |

架构范围和实施顺序以 [执行基线](docs/execution-baseline.md) 为准。

Linux 首次部署：参见 [Linux 服务器部署手册](docs/linux-server-deployment.md)。
一键启动与配置参考 [Docker + MySQL 部署指南](QtMusicServerFastify/deployment/README.md)。
提供 Linux/Windows 启动脚本、持久化数据卷和命令行配对管理；Docker 容器实际运行验收待完成。

## 目录概览

```text
QtMusic/
|- CMakeLists.txt                 Qt 客户端和内置插件构建入口
|- config.example.ini            客户端运行配置模板
|- app_plugins/                  应用插件投放目录说明
|- interface/                    插件和宿主能力接口
|- plugins/                      内置插件源码
|- playback*, media_cache/       播放协调与统一媒体缓存
|- library_core/                 本地资料库
|- lan_connection/               局域网发现、配对和鉴权 Core
|- QtMusicServerFastify/         Fastify + TypeScript 服务端
`- docs/                         设计、接口和阶段文档
```

## 构建客户端

### 依赖

- Windows 10/11，当前主要开发平台
- Qt 6.5 或更高版本，MSVC 2022 64 位套件
- CMake 3.19 或更高版本
- Visual Studio 2022 C++ 工具链
- `VLC/` 中的开发文件，以及同版本的 64 位 VLC 运行库和 `plugins/` 目录
- 可选：Qt Multimedia、Qt Test

最省事的方式是用 Qt Creator 打开根目录的 `CMakeLists.txt`，选择 MSVC 2022 64 位
Kit，然后构建 `Release`。命令行示例：

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_PREFIX_PATH="C:\Qt\6.9.3\msvc2022_64"
cmake --build build --config Release
```

将 `CMAKE_PREFIX_PATH` 改成自己的 Qt 安装目录。构建会同时生成客户端和十一个内置
插件，并把插件复制到可执行文件附近的 `app_plugins` 目录。VLC DLL 和 VLC 的
`plugins` 目录也由 CMake 复制；不要把 QtMusic 插件放进 VLC 的 `plugins` 目录。

测试默认关闭。日常验证可以在独立目录配置测试，再只构建本次需要的测试目标。例如：

```powershell
$qt = 'C:\Qt\6.9.3\msvc2022_64'
$env:Path = "$qt\bin;$env:Path"
cmake -S . -B build/tests -G "Visual Studio 17 2022" -A x64 `
  "-DCMAKE_PREFIX_PATH=$qt" -DBUILD_TESTING=ON
cmake --build build/tests --config Release --target QtMusicThemeSceneTest
ctest --test-dir build/tests -C Release -R '^QtMusicThemeSceneTest$' --output-on-failure
```

运行全量测试时，先构建 `build/tests` 的默认目标，再去掉 `ctest` 的 `-R` 过滤条件。

### 界面测试与输出空间

桌宠测试直接加载同一构建目录里的插件资源。构建 `QtMusicDesktopPetTest` 时会自动生成
对应插件。单独拷贝测试程序会缺少动画资源，建议直接从该构建目录运行 CTest。

日常运行 `ctest --test-dir build/tests -C Release -j 3 -LE extended --output-on-failure`，
会保留桌宠拖拽、悬停、表情和音乐互动。改动桌宠素材或准备发布时去掉 `-LE extended`，
完整回归会再检查动画帧、透明边缘、衔接和真实待机时间。用 `-L desktop-pet` 可只跑桌宠三组。
直接运行 `QtMusicDesktopPetTest` 仍会执行全部用例。

日常运行布局测试时，截图仅在检查失败时写入。需要人工比对时，把环境变量
`QTMUSIC_PLUGIN_UI_REVIEW_DIR` 指向独立的空目录。桌宠静态预览使用
`QTMUSIC_PET_REVIEW_DIR`，只有同时设置 `QTMUSIC_PET_EXPORT_FRAMES=1` 才导出整段序列。
检查结束后清除这些环境变量，避免后续每次测试都生成数千帧。

浏览器回归检查可选，覆盖管理网页断网后翻页、轮询时保留焦点、手机端追加歌曲和断开连接。
先构建 `QtMusicServerFastify`，使用已安装的 Chrome 和 `playwright-core`。
在项目根目录运行 `node tests/ui/check_network_pages.mjs`。如果依赖装在独立的测试目录，
将 `NODE_PATH` 指向该目录下的 `node_modules`。测试使用内存数据，不连接实际服务器，也不保存截图。

## 本地使用

1. 启动 `QtMusic.exe`。
2. 点击左下角“导入”，选择单个文件或目录。
3. 单文件导入默认复制到受管音乐目录；目录导入由资料库任务在后台核对。
4. 双击歌曲或点击“播放全部”开始播放。
5. 点击底部封面或“词”进入宿主级沉浸播放页；有同名或关联的 LRC、YRC 时会同步歌词。
6. 删除资料库项目时，可选择只删除索引或同时删除实际文件。

本地播放不依赖服务器、网络插件或媒体缓存。网络不可用时，已完整缓存的在线媒体
仍可离线回退播放。

### 歌词显示

把歌词放在音频旁边，保留相同的文件名主体。例如 `晚风.flac` 可搭配 `晚风.lrc` 或 `晚风.yrc`。单文件导入时，两种歌词都会随音频一起复制。如果音频因重名改名，歌词也会使用新的文件名主体。

| 类型 | 示例 | 显示效果 |
| --- | --- | --- |
| 普通 LRC | `[00:01.00]晚风` | 保留原有的逐行滚动和整行渐变 |
| 增强 LRC | `[00:01.00]<00:01.00>晚<00:01.30>风<00:02.00>` | 按字或词的实际起止时间着色，也识别夹在文字之间的方括号时间标记 |
| 明文 YRC | `[1000,1400](1000,300,0)晚(1800,600,0)风` | 每个字有开始时间和持续时长，字间停顿期间高亮保持不动 |

带逐字时间的歌曲默认逐字显示。点左上方的“逐字”可切换成“逐行”，再次点击即可恢复。切换只影响本次运行中的显示。带时间的歌词行仍可点击跳转。双语歌词只高亮原文，译文同时显示。某行时间标记无效时，该行回到普通 LRC 效果。

加载顺序为曲目指定的本地文件、与音频同名的文件、同目录中可以唯一匹配的歌名和歌手。自动匹配时优先使用带时间的增强 LRC。若同名 LRC 只有行时间，且同名 YRC 包含有效逐字时间，则使用 YRC，保留时间和原文都匹配的 LRC 译文。

支持 UTF-8、UTF-16、Windows 常见 GBK 编码、时间偏移和同一行多个起始时间。歌词页只读取本地文件，不自动下载远程歌词或推算单字时间。

点击沉浸页播放区最右侧的队列按钮可展开或收起播放列表。宽屏默认同时显示唱片、歌词与队列，
中等宽度优先留给歌词。右上方可调节音量，点击音量图标切换静音。

小批量导入完成后，窗口上方显示可手动关闭的通知。鼠标移入可延长查看时间。
需要更多时间时会显示进度和取消按钮。部分文件失败时可在结果窗口内选择或复制错误详情。

## 启动与播放偏好

点击播放栏音量图标，再点“启动与播放偏好…”。默认记住上次音量、静音、播放顺序、
歌曲和队列，并恢复退出时的进度；启动后保持暂停，点击播放即可继续。
可改用 0–100% 的固定启动音量，关闭队列或进度记忆，或开启“上次退出时正在播放，
下次启动后自动续播”。关闭队列记忆会清除已保存的歌曲与进度，当前播放不受影响。

数据存放在现有用户数据目录的 `database/playback.db`，每 5 秒记录一次播放进度，
退出时再保存。便携模式使用程序目录下的 `data/database/playback.db`。
详细行为与验证见 [播放偏好持久化](docs/playback-persistence.md)。

## 音乐可视化与新主题

点击播放栏封面、歌曲名或“词”进入歌词页，再点右上角“音乐可视化”切换画面，
点“返回歌词”恢复唱片、滚动歌词和播放队列。插件 `qt_music.visualizer` 默认启用，
不再占用独立侧栏入口；插件停用或卸载时回到歌词视图并收起切换按钮。
插件界面仅保留模式、动态效果、强度和画布，播放控制、进度及当前歌词由歌词页提供。

提供“流光频谱”“星环脉冲”“粒子音浪”三种模式。粒子音浪以玫红和暖金呈现
240 根镜像插值辐条、随频段起伏的轮廓、能量驱动的粒子流和重拍扩散。
可调动感强度；关闭“动态效果”时不绘制粒子和扩散，只保留实时频谱。
数据来自宿主现有音频分析，不创建播放器或解码器。暂停、切歌或数据中断超过 1.5 秒
时清空旧帧；切回歌词、关闭歌词页、禁用或卸载时释放音频订阅和绘制定时器。
复用宿主已有 FFT 的 32 项可视化频段；桌宠原有八频段保持兼容。
画面是频谱的艺术呈现，不是原始 PCM 波形，插值也不增加实际频率分辨率。

呈现方式、动态效果开关与强度保存在 `plugin_config.ini` 的 `Visualizer/v1/` 命名空间。
支持热重载与失败回滚；运行时分析数据不持久化。

在主题中心选择新主题：

- **午夜森林**：深松绿背景、薄荷绿强调色和柔金点缀。
- **暖纸**：奶油纸色背景、陶土红强调色和深苔绿点缀。
- **赛博朋克**：雨夜霓虹都市全窗背景、玻璃感导航与播放栏、青/洋红边框，主题中心采用双列卡片。
- **酒馆冒险**：深木棕背景、烛光金与苔绿，宋体标题和暖色唱片细节。

四套主题均使用完整 schema v2 JSON，嵌入应用资源，统一更新宿主和插件。
主题中心右上角“更换背景图…”可为当前主题选图，立即应用并保存到用户主题 JSON 的
`scene.image`。图片自动复制到应用数据目录，重启或移动原图后仍然有效。

```powershell
cmake --build build --config Release --target QtMusicVisualizerTest QtMusicMusicVisualizationBridgeTest
ctest --test-dir build -C Release -R "Visualizer|MusicVisualizationBridge" --output-on-failure
```

设计及验收范围见 [可视化插件说明](docs/visualizer-and-themes.md)。

## 鲸鱼娘桌宠

构建客户端后会自动生成并投放 `QtMusicDesktopPetPlugin.dll`，默认启用。左侧“我的音乐”
区域的“桌宠”入口提供设置；在插件管理中可独立禁用、启用和热重载。

- 鼠标停在主页侧栏入口时，声波持续跳动，黑胶唱片持续转动。停在“桌宠”上会看到小汐微笑，点击时她会大笑。移开鼠标后动效停止。
- 打开“我的音乐 → 桌宠”，点湖景里的小汐即可摸头，睡着时再点就能叫醒她。也可以喂小鱼干、送表情，或在“舞蹈与外观”中点选舞蹈试跳。桌宠显示时，页面跟随桌面动作。隐藏时，动作只在页面内播放，桌面位置不变。
- 摸头、喂食、玩球或选择小动作时，小汐会在身旁送出对应的表情气泡。右键“表情”可手动选择六种表情。开启“减少界面动效”后表情仍会显示，省去弹跳和淡出。
- 蓝发鲸鱼娘全身透明逐帧动画：眨眼待机、挥手、开心、吃饭、玩球、拖拽、睡觉和唤醒。
  已恢复原图集、原表情及视频转换的连续动画；左右探头保留自然眼距修正。
- 播放音乐时以约 3.3 秒一轮轻轻摇摆，RMS 和低频只影响幅度（最大约 3°），不随音量加速。
  保留自然眨眼；明显节拍只触发最多 2 像素的小幅起伏，密集或持续节拍不会连续抖动。
  暂停、停止和缓冲时回到待机；未收到分析帧时使用基础律动，不将其标记为节拍分析。
- 单击摸头或唤醒；双击打开聊天输入框；拖拽移动；滚轮调整大小；右键可播放/暂停、喂食、玩球、切歌和隐藏。
- 吃饭包含拿起/收好餐具，坐下和摔倒包含起身收尾；完整播完后才回到站立，新的交互仍可立即打断。
  主体动作恢复原视频转换的连续帧，保留之前的进入和收尾。见 [素材恢复说明](docs/desktop-pet-video-restored.md)。
- 待机时小汐双脚站稳，尾巴、耳鳍、双手和脑袋随呼吸轻轻摆动，偶尔眨眼。每累计待机 70–110 秒，才会点头、伸懒腰、思考、打哈欠、坐下或短距离散步。欢呼仍可手动触发。
- 拖动小汐后在桌面松手，她会双手叉腰、皱眉鼓脸，同时送出生气表情，随后恢复待机或跟随音乐。拖到左、右或下边缘松手仍会收起。
- 散步靠近屏幕边缘会向内走；鼠标靠近、聊天、播放音乐时停下自动走动。鼠标停留约一秒会点头回应，同一次停留不重复打扰。
- 设置页和右键菜单均可关闭“自由走动”或“鼠标停留时回应”，重启后保留。关闭自由走动仍可原地做小动作和手动走路，详见 [桌宠陪伴行为](docs/desktop-pet-companion.md)。
  没有播放音乐时，未互动 2 分钟睡觉、4 分钟醒来、5 分钟向模型发送隐藏心跳，弹出撒娇回复并轻晃对话框。同一段待机只触发一次，随机动作不重置计时。可在“互动动作 → 小动作”中选择动作并点“播放动作”，或在桌面右键菜单的“小动作”中体验全部 12 种动作。
- 拖到屏幕左、右、下边缘松手可收起为小型探头，单击或拖拽恢复；保存收起方向，音乐变化不会自动展开。
  [随机待机与贴边说明](docs/desktop-pet-idle-and-edges.md) 记录素材来源和行为规则。
  设置页提供动作试玩、120–360 像素尺寸、置顶开关和“找回桌宠”。
- 可选“左右踏步舞”和“抬手摆裙舞”：原版手脚、裙摆逐帧动作，每组 12 帧，
  在桌宠中约 4 秒一轮，不随音量加速；点击选择并试玩，重启后保留。默认仍为轻轻摇摆。
  [素材包](plugins/desktop_pet/assets/generated/README.md) 提供原始透明图集、运行时 GIF 和 WebP。
- 可选择本地舞蹈 GIF（≤20 MB、≤2048 × 2048），其他互动仍使用内置动作；无效文件保留
  当前动作，重启后文件丢失则回退内置动画。GIF 以原速的 75% 播放，不随音量加速。
  自定义文件按路径引用，请保留在固定位置。
- 大小、位置、显示、置顶、音乐舞蹈和 GIF 路径保存到 `plugin_config.ini` 的 `DesktopPet/v1/`
  命名空间。隐藏停止动画并释放分析订阅；禁用或卸载会销毁窗口，不影响宿主音乐播放。

内置动作无需网络、账号或 API Key。当前使用原图集与视频转换素材；角色原始参考来自 [vlln/whale-girl](https://github.com/vlln/whale-girl)，
角色署名 ZipZipPipe；固定版本和上游 MIT 许可见
[素材说明](plugins/desktop_pet/assets/NOTICE.md)。这是同人桌宠，不代表 DeepSeek 官方产品。

桌宠相关自动验收：

```powershell
cmake --build build --config Release --target QtMusicDesktopPetTest QtMusicMusicVisualizationBridgeTest
ctest --test-dir build -C Release -R "DesktopPet|MusicVisualizationBridge" --output-on-failure
```

## 音乐助手：双终端与音乐工具

宿主提供 `host.music-commands` 1.0 能力，负责命令校验、排队、请求关联、取消与反馈记录。
桌宠双击打开聊天输入框，使用统一的 `MusicLineEdit`：跟随主题、支持中文输入法、回车发送、
Esc 关闭、保留未发送草稿。输入 `/help` 查看命令，`/status` 查询真实播放器快照；普通文字
交给小汐的模型 API。这一入口不依赖音乐助手调试插件是否启用。

模型使用用户指定的阿里云 `deepseek-v4.1-flash`，密钥读取用户环境变量 **`TalkModel Api`**
（含空格），兼容 `TALKMODEL_API_KEY` 和 `DASHSCOPE_API_KEY`。无需将密钥写入代码。
小汐支持普通聊天，也可按明确请求调用音乐工具；聊天不会自动获得播放权限。
需要等待设备回包的工具可同时实现 [IAsyncPluginMusicTools](interface/IAsyncPluginMusicTools.h)。
宿主沿用插件 README 和参数校验，调用前检查插件是否仍启用。插件在收到设备确认后返回结果，
操作对象销毁后停止后续步骤。已送达设备的指令可能已生效，取消等待后可查询设备状态确认。
示例见[灵犀音箱](plugins/board_link/boardcommands.cpp)。已有同步插件可继续使用原接口。
对话自动保存在用户数据目录的 `database/assistant_chat.sqlite`，重启恢复；模型只取得有限的
近期对话和本轮必要音乐结果。人设与回复 JSON 见 [whale-girl.json](music_assistant/whale-girl.json)。
填充聊天气泡随主题变化，带已有六种表情贴纸；关闭输入框后新回复可在桌宠旁短暂冒泡，
不抢焦点。详见 [第三阶段说明](docs/music-assistant-m3.md)。

在插件管理中启用默认禁用的“音乐助手”（`qt_music.music_assistant`），进入“我的音乐”下的
音乐助手页，可分别打开命令终端和反馈终端。两者默认隐藏，关闭调试窗口后仍继续接收结果；
反馈按序列、请求 ID、阶段和结果筛选。停用或卸载插件会关闭所属会话、取消未完成请求。
聊天开启思考模式，最终回复中的动作名由客户端校验后播放；心跳提示不显示成用户消息，历史仍持久保存。
主动陪伴节奏、取消规则与兼容方式见 [桌宠思考对话与闲置心跳](docs/desktop-pet-presence.md)。
桌宠聊天关闭时结束手动命令会话，模型回复继续；隐藏或停用桌宠才取消模型本轮，不影响调试终端。

支持 `/help`、`/status`、`/search`、`/tags.search`、`/tags.tracks`、`/track.get`、
`/play`、`/pause`、`/resume`、`/stop`、`/playlist.list`、`/playlist.get`、
`/playlist.create`、`/playlist.add`、`/tracks.select` 和 `/playlist.addselection`。
未知字段和超限参数均拒绝，完整参数由 `/help` 返回。
搜索结果提供当前会话内可复制的歌曲/标签引用；播放和歌单操作使用这些引用，不能传任意地址。
桌宠聊天增加可滚动、可复制的结构化结果区。

可以直接对桌宠说“把爵士标签的歌曲做成《爵士时光》歌单”，或按专辑、歌手收集歌曲并加入
指定歌单。宿主自动分页并按字段精确匹配，一组最多 1000 首；重复歌曲自动跳过。新建歌单
默认使用资源 `:/images/bg.png`，加入已有歌单保留原封面；创建与批量加歌不会自动播放。
完整流程、示例与限制见 [第四阶段说明](docs/music-assistant-m4.md)。

本地搜索复用资料库；服务器搜索先使用当前登录的音乐馆，未登录时仅自动使用唯一可用的已配对
服务器。标签检索只使用已有标准标签，第一版一次筛选一个标签。创建和加歌的业务写入、同步
队列和去重记录原子提交；已提交的播放不会因助手取消而自动停止。播放返回 `PLAYING` 前会
观察真实播放状态，用户插入新操作时旧命令返回 `STALE_CONTEXT` 或 `SUPERSEDED`。

歌单命令可访问本地歌单和本工具在当前服务器/账户创建的歌单；旧账户歌单缺少来源绑定时不
推断其服务器归属。刚被搜索到但尚未进入本地音乐馆目录的歌曲可直接播放，加歌会逐项返回
`CATALOG_NOT_SYNCED`，请刷新音乐馆后重试。操作明细区分 `added`、`skipped`、`failed`。

通道为应用内部结构化协议，不执行系统 shell；终端日志在内存，聊天与歌单去重记录分别持久化。
自然语言搜索、播放及歌单操作已接入。多标签组合、公共平台来源和供应商配置 UI 尚未实现。使用示例和
验证边界见 [第二阶段说明](docs/music-assistant-m2.md)。参见
[音乐 AI 助手设计稿](docs/superpowers/specs/2026-09-21-music-ai-assistant-design.md) 和
[双终端第一阶段计划](docs/superpowers/plans/2026-09-21-music-assistant-command-channels.md)。

```powershell
cmake --build build --config Release --target QtMusicMusicToolsTest QtMusicMusicCommandParserTest QtMusicMusicCommandRuntimeTest QtMusicMusicCommandCapabilityTest QtMusicMusicAssistantTest QtMusicDesktopPetTest
ctest --test-dir build -C Release -R "MusicTools|MusicCommand|MusicAssistant|DesktopPet|MusicVisualizationBridge" --output-on-failure
```

## 客户端配置

复制模板：

```powershell
Copy-Item config.example.ini config.ini
```

`config.ini` 已被 Git 忽略。客户端按以下顺序查找它：

1. 当前工作目录；
2. `QtMusic.exe` 所在目录；
3. 可执行文件目录的上一级。

默认配置关闭网络功能：

```ini
[Features]
NetworkEnabled=false

[MediaCache]
Enabled=true
DiskLimitMiB=2048
MemoryLimitMiB=64
ChunkSizeKiB=512
MaxMergedFetchMiB=4
PartialTtlDays=7
CompleteTtlDays=30
CleanupIntervalMinutes=30
RootPath=
```

`RootPath` 留空时，普通模式使用系统缓存目录。通过 `--portable` 或 `portable.flag`
启动时，音频和 MV 分别使用程序目录下的 `data/cache/media` 与 `data/cache/mv-stream`。
音频缓存仍可指定绝对路径。关闭缓存只会让 HTTP 播放回到直连路径，
不会删除已有缓存。

## 部署 Fastify 服务端

服务端位于 `QtMusicServerFastify/`。它提供 HTTPS、设备配对、媒体目录、搜索、
HTTP Range、上传、同步收藏、标签、歌单和站内信路由。

媒体目录和设备安全库使用 SQLite；用户、收藏、歌单、标签等业务数据默认使用
MySQL。服务端启动时会创建需要的表。

### 安装与构建

需要 Node.js 20 或更高版本，以及 `pnpm`：

```powershell
cd QtMusicServerFastify
corepack enable
pnpm install
pnpm typecheck
pnpm test
pnpm build
```

本地快速试运行可以不用 MySQL：

```powershell
$env:QTMUSIC_STORAGE_DRIVER="json"
$env:QTMUSIC_SERVER_HOST="127.0.0.1"
$env:QTMUSIC_PUBLIC_BASE_URL="https://127.0.0.1:9001"
pnpm start
```

首次启动会在 `data/tls/` 自动生成自签名证书，并创建稳定的服务器 ID。不要在更新
程序时删除 `data/server-id`、`data/tls/` 或 `data/devices.db`，否则客户端会把它视为
新服务器或报告证书指纹变化。

### MySQL 初始化

生产或长期运行建议使用 MySQL 8。数据库可以位于同机，也可以位于私有网络中的
独立数据库主机。不要把 3306 端口直接开放到公网。

```sql
CREATE DATABASE qtmusic CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;
CREATE USER 'qtmusic'@'127.0.0.1' IDENTIFIED BY 'replace-with-a-long-password';
GRANT ALL PRIVILEGES ON qtmusic.* TO 'qtmusic'@'127.0.0.1';
FLUSH PRIVILEGES;
```

数据库不在本机时，把 `127.0.0.1` 改成服务端的私网地址，并同时限制防火墙来源。
配置账号需要具有创建、修改项目表的权限。

复制环境变量模板：

```powershell
Copy-Item .env.example .env
```

关键变量：

```dotenv
QTMUSIC_SERVER_HOST=0.0.0.0
QTMUSIC_SERVER_PORT=9001
QTMUSIC_PUBLIC_BASE_URL=https://192.168.1.20:9001
QTMUSIC_SERVER_NAME=Home Music Library
QTMUSIC_DATA_DIR=data
QTMUSIC_ADMIN_PORT=9002
QTMUSIC_MDNS_ENABLED=true

QTMUSIC_STORAGE_DRIVER=mysql
QTMUSIC_MYSQL_HOST=127.0.0.1
QTMUSIC_MYSQL_PORT=3306
QTMUSIC_MYSQL_USER=qtmusic
QTMUSIC_MYSQL_PASSWORD=replace-with-a-long-password
QTMUSIC_MYSQL_DATABASE=qtmusic
```

服务端不会自动读取 `.env`。构建后使用 Node 的环境文件参数启动：

```powershell
node --env-file=.env dist/main.js
```

将音频放入 `data/music/`。扫描器会递归发现 `.aac`、`.flac`、`.m4a`、`.mp3`、
`.mpga`、`.ogg`、`.wav` 和 `.wma`。默认每 30 秒核对一次；`歌手 - 歌名.mp3`
会提取出歌手和歌名，父目录名作为专辑名。

### 服务检查与配对

公开的健康和连接信息接口不需要设备令牌：

```powershell
curl.exe -k https://127.0.0.1:9001/health
curl.exe -k https://127.0.0.1:9001/connection/info
```

管理页只监听服务端本机回环地址：

```text
http://127.0.0.1:9002/
```

在管理页生成六位配对码。配对码有效期五分钟且只能使用一次。客户端完成配对后，
服务端会签发设备令牌；除健康、连接信息和配对接口外，其余接口都要求：

```http
Authorization: Bearer <device-token>
```

需要脱离客户端诊断配对接口时，也可以用 API 调试工具调用
`POST /connection/pair`，请求体为：

```json
{
  "code": "123456",
  "deviceId": "my-desktop",
  "displayName": "My Desktop",
  "protocolVersion": 1
}
```

### 局域网部署

局域网服务器推荐配置：

```dotenv
QTMUSIC_SERVER_HOST=0.0.0.0
QTMUSIC_PUBLIC_BASE_URL=https://192.168.1.20:9001
QTMUSIC_MDNS_ENABLED=true
QTMUSIC_ADMIN_PORT=9002
```

只开放 `9001/TCP` 给可信局域网。`9002/TCP` 不需要开放，因为管理页始终只监听
`127.0.0.1`。mDNS 用于自动发现；发现不可用时，客户端 Core 支持手动地址。

客户端 `config.ini` 中启用 LAN；mDNS 不可用时可填写固定地址：

```ini
[Lan]
Enabled=true
ProtocolVersion=1
ManualAddress=https://192.168.1.20:9001
PreferredQualityProfile=auto
```

启动客户端后，“在线音乐”区域会出现“局域网音乐”。选择服务器并连接；首次连接时，
在服务端本机管理页生成六位配对码，核对客户端显示的 SHA-256 指纹后输入配对码并
确认指纹。配对成功后客户端会同步目录，歌曲仍交给宿主唯一的 Playback Coordinator、
分片缓存、下载任务和收藏投影处理。

Windows 设备凭据使用 DPAPI 加密后保存在用户数据目录；插件本身不接触设备令牌、
宿主数据库、VLC 或媒体缓存。忘记服务器会删除本机信任凭据并把对应远端投影标记为
离线，不会误删本地歌曲。

### 按需 AAC 转码与缓存

转码默认关闭。服务器安装 `ffmpeg` 和 `ffprobe` 后，可在 `.env` 中启用：

```dotenv
QTMUSIC_TRANSCODING_ENABLED=true
QTMUSIC_FFMPEG_PATH=C:\tools\ffmpeg\bin\ffmpeg.exe
QTMUSIC_FFPROBE_PATH=C:\tools\ffmpeg\bin\ffprobe.exe
QTMUSIC_REPRESENTATIONS_DIR=data\representations
QTMUSIC_REPRESENTATIONS_DB=data\representations.db
QTMUSIC_REPRESENTATIONS_MAX_BYTES=21474836480
QTMUSIC_REPRESENTATIONS_MIN_FREE_BYTES=2147483648
QTMUSIC_TRANSCODING_WORKERS=1
QTMUSIC_TRANSCODING_MAX_ATTEMPTS=2
QTMUSIC_REPRESENTATIONS_CLEANUP_SECONDS=1800
```

客户端局域网页可选“原始音质”“高音质 AAC（256 kbps）”或“省流量 AAC
（96 kbps）”。AAC 尚未生成、生成失败或工具不可用时，服务器只返回原始媒体的
独立回退描述；客户端继续播放原文件，并保留其 MP3/FLAC 等真实缓存身份。下载接口
始终下载原文件。转码成品通过临时文件验证后原子发布，支持 HEAD 与单段 Range。

转码缓存默认上限 20 GiB、最低空闲空间 2 GiB，按最近访问时间清理；正在生成和在
管理页固定的成品不会被清除。本机管理页 `http://127.0.0.1:9002/` 可查看并固定成品。
真实工具验收命令：

```powershell
cd QtMusicServerFastify
pnpm smoke:transcoding
```

如果工具不在 PATH，烟测会明确跳过；常规测试仍使用假适配器验证队列、回退和
Range 契约。

在服务器本机管理页可以撤销已配对设备。撤销后该设备必须在客户端忘记服务器并重新
配对，不能复用旧令牌。服务器证书确实发生轮换时，也必须先核对新证书来源，再执行
“忘记服务器 -> 重新配对”；客户端不会静默接受变化后的证书指纹。

部署后可运行独立进程验收脚本，检查 HTTPS 配对、证书指纹、目录、HEAD 和 Range：

```powershell
cd QtMusicServerFastify
pnpm build
pnpm smoke:lan
```

该脚本使用临时数据目录和随机本机端口，不会修改正式服务器数据。

### 远端服务器部署

服务器和 MySQL 的一键 Docker 部署、首次 owner 创建、设备配对与撤销、备份以及
MySQL 中断验收见 [部署指南](QtMusicServerFastify/deployment/README.md)。服务健康接口
区分 `alive`、`ready` 和 `degraded`；数据库不可用时客户端继续本地播放并保留待同步操作。

远端部署目前适合个人测试、VPN 或受控私网，不建议直接面向公网用户。推荐做法：

1. 使用固定域名或固定 VPN 地址。
2. 设置 `QTMUSIC_MDNS_ENABLED=false`。
3. 只开放 HTTPS 服务端口，保持管理端口和 MySQL 不对外。
4. 使用真实 TLS 证书，并把证书和私钥路径写入环境变量。
5. 持久化整个数据目录和 MySQL，并定期备份。

```dotenv
QTMUSIC_SERVER_HOST=0.0.0.0
QTMUSIC_SERVER_PORT=9001
QTMUSIC_PUBLIC_BASE_URL=https://music.example.com:9001
QTMUSIC_MDNS_ENABLED=false
QTMUSIC_TLS_CERT_PATH=/etc/qtmusic/tls/fullchain.pem
QTMUSIC_TLS_KEY_PATH=/etc/qtmusic/tls/privkey.pem
QTMUSIC_DATA_DIR=/var/lib/qtmusic
```

Linux 上可以交给 systemd：

```ini
[Unit]
Description=QtMusic Server
After=network-online.target mysql.service

[Service]
Type=simple
User=qtmusic
WorkingDirectory=/opt/qtmusic/server
EnvironmentFile=/etc/qtmusic/server.env
ExecStart=/usr/bin/node /opt/qtmusic/server/dist/main.js
Restart=on-failure
RestartSec=3

[Install]
WantedBy=multi-user.target
```

如果前面放反向代理，必须保证客户端看到的证书与服务端公布并固定的证书一致。
当前更适合直接提供 TLS，或使用四层 TCP/TLS 透传；不要直接在普通 HTTP 反代层终止
TLS，否则证书指纹固定会失配。
当前版本不提供不安全 HTTP 开关，局域网连接同样需要显式核对证书指纹。

需要持久化和备份的内容：

- `QTMUSIC_DATA_DIR/music/`、`uploads/`、`covers/`、`lyrics/`；
- `catalog.db`、`devices.db`、`server-id` 和 `tls/`；
- MySQL 的 `qtmusic` 数据库。

## 使用在线播放插件

在线音乐插件是可拆卸的目录与 UI Adapter。实际播放、Range 请求、缓存、下载落盘和
收藏投影仍由宿主执行，插件不会持有独立播放器或缓存。

对兼容的在线 API，编辑客户端 `config.ini`：

```ini
[Features]
NetworkEnabled=true

[Network]
MediaBaseUrl=https://music.example.com/media
UploadUrl=https://music.example.com/upload
MailboxBaseUrl=https://music.example.com
```

然后启动客户端，点击右上角齿轮进入插件管理，启用
`qt_music.online_music`。启用后“音乐馆”会出现在“在线音乐”区域，支持目录、搜索、
播放、下载、收藏和添加到歌单。

在线 API 至少需要提供：

- `GET <MediaBaseUrl>/list`
- `GET <MediaBaseUrl>/search?keyword=...&limit=...&offset=...`
- 返回项目中的 `stream_url`、`download_url`、`cover_url`、`lyric_url`
- 流媒体最好支持 `HEAD`、`Range`、`ETag` 和 `Last-Modified`

详细响应结构见 [网络 API 说明](docs/network-api-spec.md)。

自托管 Fastify 服务应通过局域网连接完成设备配对，再登录账户。宿主统一附加设备或
账户请求上下文；在线、上传、站内信和管理插件都不会读取或保存令牌。

### 上传审核与站内信

上传和站内信插件默认启用。从左侧“在线音乐”进入“上传音乐”，未登录时可从上传页前往
账户登录；站内信可从标题栏进入。服务器管理插件默认启用，但导航和插件管理中的条目仅对
当前已登录的 owner/admin 显示；普通用户不能打开管理页或发起管理操作。退出、刷新会话或切换
账户后会关闭管理页并清空管理数据。已有的显式禁用设置继续生效，管理员可在插件管理中重新启用。
首次 owner 初始化由服务器终端的 `deployment/admin-cli.mjs bootstrap-owner` 完成，客户端不提供初始化表单。
上传文件先流式写入服务器隔离目录，成功接收后状态为 `pending_review`，不会立即出现在
音乐馆。管理员可试听、批准、驳回或重试失败操作；批准后文件移动到音乐目录的
`approved/` 子目录并进入在线目录，驳回会删除隔离文件。接收、批准、驳回和处理失败
都会产生幂等站内信，未读消息由标题栏红点提示。

服务端限制由以下环境变量控制，客户端显示值只作提示：

```dotenv
QTMUSIC_UPLOAD_MAX_BYTES=209715200
QTMUSIC_UPLOADS_PER_DAY=5
QTMUSIC_UPLOAD_EXTENSIONS=.mp3,.flac,.wav,.m4a,.ogg,.aac,.wma
```

`publishing_failed` 和 `rejecting_failed` 会保留可恢复状态供管理员重试。执行恢复前先检查
服务器日志、隔离目录和音乐目录权限，不要直接改数据库状态。

## 使用插件

桌宠回复语音由默认启用的 **DeepSeek Voice** 插件提供，使用本机选定的元气声线。
直接在“桌宠设置”或桌宠右键菜单切换“开启语音助手”；关闭后立即停声。语音服务在后台运行，没有独立页面。
配置与生命周期说明见 [桌宠语音说明](docs/deepseek-voice.md)。

### 管理现有插件

点击标题栏右上角的齿轮打开插件管理。可执行以下操作：

- 扫描并手动加载插件；
- 启动、停止和重载；
- 启用或禁用，并在下次启动时保留选择；
- 查看插件 ID、版本、依赖、状态和文件路径。

主题入口是齿轮右侧的衣服图标。主题切换本身由
`qt_music.theme_switcher` 插件提供，但不占用侧栏位置。

内置插件：

| 插件 ID | 默认状态 | 位置 |
| --- | --- | --- |
| `qt_music.playlist` | 启用 | 我的音乐 |
| `qt_music.theme_switcher` | 启用 | 标题栏入口 |
| `qt_music.desktop_pet` | 启用 | 我的音乐；桌面透明悬浮窗 |
| `qt_music.deepseek_voice` | 启用 | 后台桌宠语音；开关位于桌宠设置与右键菜单 |
| `qt_music.lan_library` | 启用 | 在线音乐 |
| `qt_music.online_music` | 启用 | 在线音乐及标题栏账户入口 |
| `qt_music.upload` | 启用 | 在线音乐；页面提供登录入口 |
| `qt_music.mailbox` | 启用 | 标题栏站内信入口 |
| `qt_music.admin` | 启用 | 我的音乐；仅当前已登录的 owner/admin 可见 |

插件启用状态写入可执行文件目录的 `plugin_state.ini`，插件私有配置写入
`plugin_config.ini`。热重载使用 `.plugin_cache` 的影子副本。排查插件行为时可以删除
这些运行文件重置状态，但不要把它们提交到版本库。

### 安装第三方插件

1. 确认插件使用与当前客户端相同的 Qt、编译器、架构和插件接口版本。
2. 将 Windows `.dll`、Linux `.so` 或 macOS `.dylib` 放进 `app_plugins/`。
3. 在插件管理页刷新或手动加载，也可以重启客户端让它自动发现。
4. 插件替换后使用“重载”；运行时会先卸载页面，再从影子副本重新装载。

宿主会扫描当前工作目录、应用目录和应用目录上一级中的 `app_plugins`。第三方插件
是与宿主同权限运行的本机代码，没有进程沙箱，只安装可信来源的 DLL。

### 开发插件

插件至少实现 [`IBasePlugin`](interface/IBasePlugin.h)，有页面时再实现
[`IPluginWidget`](interface/IPluginWidget.h) 和
[`IPluginWidgetPresentation`](interface/IPluginWidgetPresentation.h)：

```cpp
class ExamplePlugin final : public QObject,
                            public IBasePlugin,
                            public IPluginWidget
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID IBASEPLUGIN_IID FILE "exampleplugin.json")
    Q_INTERFACES(IBasePlugin IPluginWidget)
    // 实现生命周期、宿主能力访问和 widget() 等接口。
};
```

元数据示例：

```json
{
  "id": "example.plugin",
  "name": "Example Plugin",
  "version": "0.1.0",
  "dependencies": [],
  "capabilities": ["example.capability"],
  "defaultEnabled": false,
  "navigationPlacement": "my_music",
  "requiresSession": false
}
```

插件必须通过宿主接口提交播放、下载、收藏、主题和资料库操作。不要直接创建 VLC
播放器、媒体缓存、下载分片器或宿主数据库连接。完整示例可参考 `plugins/playlist/`、
`plugins/online_music/` 和 [插件目录说明](app_plugins/README.md)。

插件 ABI 在 1.0 前仍可能调整，升级客户端时应同时重新构建插件。

## 常见问题

### 配置了服务器但在线页面仍为空

确认 `NetworkEnabled=true`，URL 使用正确的 `http/https/ws/wss` 协议，且在线插件已
启用。若目标是新的 Fastify LAN 服务，还要注意上文的设备令牌与用户令牌限制；
当前不能把它当成普通公共在线 API 直接使用。

### 服务端启动后客户端报告证书变化

不要重新生成 `server-id` 和 `data/tls/`。证书确实更换时，应在客户端删除旧配对并
重新确认新指纹，而不是忽略校验。

### 插件 DLL 已复制但没有出现

检查 Qt 版本、MSVC 运行库、x64/x86 架构、插件 IID 和依赖是否一致。QtMusic 业务
插件必须位于 `app_plugins`，不能放进 VLC 的 `plugins`。

### 如何完全离线运行

保持 `NetworkEnabled=false`，不启用在线、上传和站内信插件即可。本地资料库、歌单、
主题、本地播放、歌词和播放历史不需要服务器。

### LAN 插件生命周期接口更新

LAN 插件现已接入暂停接收请求、在途目录/配对请求清理和回滚恢复。
升级等待期间不会取消已经交给宿主的音乐播放和下载。
`ILanLibraryService`、`ILanConnectionService` 的 IID 已升级到 `/2.0`，
更新时必须一起重新构建客户端与依赖这些接口的插件，不能混用旧 DLL。
LAN 元数据保留旧 `capabilities` 数组作为过渡，并增加版本化 `provides/requires`；
旧数组产生的弃用警告暂属预期。`QtMusicLanPluginUpgradeTest` 使用生产插件、页面、
模型源码构建两代 DLL，覆盖文件替换升级、启动失败回滚、依赖拒绝、请求排空/取消和
重复文件通知。测试夹具独立输出到 `build/plugin_runtime_fixtures/lan`，不部署到
`app_plugins`；版本差异和故障注入仅用于测试构建，当前仍不承诺稳定 ABI。

插件管理页选中一行即可查看代次、生命周期、提供能力、当前依赖解析、失败摘要与
回滚原因。升级期间操作按钮暂停，结束后恢复；后台升级失败不会反复弹窗。
“自动重试抑制摘要”表示同一失败内容不自动重复加载，改换 DLL 内容或手动重载可重试。

插件作者可声明结构化契约，例如：

```json
{
  "provides": [{ "capability": "music.lan-source", "version": "1.0.0" }],
  "requires": [
    { "capability": "network.lan-connection", "version": ">=2.0.0 <3.0.0", "required": true },
    { "capability": "host.media-actions", "version": ">=1.0.0 <2.0.0", "required": true }
  ]
}
```

支持精确版本、`>=最低版本`、`>=最低版本 <最高版本` 和 `*`，不支持 `^`、`~`、
`||` 或预发布版本。热升级插件须实现 `IPluginLifecycleParticipant`，在排空期间拒绝
新任务、追踪并协作取消已有任务、清理页面和回调、支持回滚恢复。未接入的旧插件
需要重启替换；停止失败或任务未结束时不会强制卸载。完整限制见
[插件 ABI 就绪度](docs/plugin-abi-readiness.md)。

## 更多文档

- [执行基线](docs/execution-baseline.md)
- [产品工作计划](docs/product-work-plan.md)
- [网络 API 说明](docs/network-api-spec.md)
- [Fastify 服务端说明](QtMusicServerFastify/README.md)
- [插件目录说明](app_plugins/README.md)
- [打包说明](packaging/README.md)
