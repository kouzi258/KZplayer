# DeepSeek Voice MCP 与桌宠语音插件设计提案

日期：2026-10-12。状态：实施完成，语音链路与受影响回归已验收。用户要求给出方案后直接执行常规工作，不再反复请求许可。

2026-10-13 更新：本文的独立语音页面方案已被 `2026-10-13-pet-voice-toggle-design.md` 取代。当前语音插件无页面，开关直接位于桌宠设置与右键菜单。

## 目标与现状

把桌宠现有 DeepSeek 文字回复，交给本机 Qwen3-TTS 以已选定的元气声线生成语音，随后播放。MCP 服务名称为 `DeepSeek Voice`，配置键建议为 `deepseek_voice`。DeepSeek 继续负责回答内容，Qwen3-TTS 负责发声。

已核对的本机文件：

- 交接文件：`D:\DeepSeek Voice\README.md`。
- 模型环境：`E:\Qwen3-TTS-Local\.venv\Scripts\python.exe`，Python 3.12。
- 日常模型：`E:\Qwen3-TTS-Local\models\Qwen3-TTS-12Hz-1.7B-Base`，主权重与 speech_tokenizer 权重均存在。
- 声线：`D:\DeepSeek Voice\voices\cute_v2_lively.pt`；选择记录为同目录的 `selected_voice.json`。
- 既有生成程序：`D:\DeepSeek Voice\generate_voice.py`。
- GPU 实测：RTX 4060 Laptop，CUDA 可用，BF16 可用，PyTorch 2.8.0+cu128。
- 本次实测音频：`D:\DeepSeek Voice\outputs\deepseek_voice_preflight_20261012.wav`；24 kHz，单声道，PCM16，4.4 秒，模型加载 8.58 秒，生成 10.39 秒，峰值显存 4.113 GiB。它验证现有模型与声线，未验证拟建 MCP 或插件。

桌宠位于 `D:\workspace\Qt\QtMusic\plugins\desktop_pet`。聊天通过宿主的 `IHostAssistantChat`，回复历史具有 `id`、`reply`、`state`、`kind` 等字段；只有 `state=complete` 的回复进入自动朗读。

## 方案选择

推荐常驻 stdio MCP：由宿主启动 Python 进程，通过 MCP JSON-RPC 调用合成。模型首次使用时加载，后续复用。优点是服务可以被其他 MCP 客户端使用，桌宠也减少重复加载；需要处理协议、取消和进程退出。

备选是每次回复调用现有 CLI。实现较少，但每段都重新导入依赖与加载模型，不利于连续对话，也不能直接满足独立 MCP 的交付目标。

另一种选择是外置本机 HTTP 服务。它便于多个客户端共享模型，但增加端口、服务常驻和连接管理；本次以单个 QtMusic 宿主使用为范围，采用 stdio。

## 项目约束与复用检查

依据 `docs/execution-baseline.md`、`app_plugins/README.md`、`README.md` 插件开发说明和 `docs/plugin-abi-readiness.md`：

1. 现有模块提供 DeepSeek 对话、回复观察、插件管理、主题、配置和音乐播放；尚无 TTS 或语音输出模块。
2. 复用聊天与插件体系，在宿主新增范围限定于回复语音的运行时；保持音乐播放仍由既有 Playback Coordinator 管理。
3. 通过现有 EventBus 传递语音请求和状态，通过现有 `IHostAssistantChat` 读取回复；不为单一实现额外引入新的 C++ 抽象接口。
4. MCP 进程管理、合成队列和语音输出集中在宿主运行时，插件只保存朗读偏好并提交意图。
5. 不建立第二套音乐队列、音乐播放器、媒体缓存、下载器、资料库或插件装载器。回复 WAV 是插件命名空间中的临时语音产物。

业务 DLL 投放到 `app_plugins`。语音插件实现 `IBasePlugin`、`IPluginWidget`、`IPluginWidgetPresentation` 和 `IPluginLifecycleParticipant`，声明稳定 ID 和版本化能力要求，与宿主使用同一 Qt、MSVC、架构和构建模式。

## MCP 服务

代码放在 `D:\DeepSeek Voice` 下，复用已有环境、模型、选定声线和离线设置。模型推理使用 CUDA、BF16、SDPA、`local_files_only=True`；日志写 stderr，stdout 只承载 MCP 消息，遵循 [MCP 服务开发文档](https://modelcontextprotocol.io/docs/develop/build-server)。

工具包括：

- `get_voice_status`：返回模型、声线、CUDA、模型加载状态和当前任务状态，不触发合成。
- `synthesize_speech`：接收非空文字，最多 2000 字；按句子分段并生成唯一命名的 WAV。返回请求 ID、音频路径、采样率、时长、实际朗读文字和耗时。输出限定在服务自己的输出目录。
- `release_voice_model`：空闲时释放模型，供独立 MCP 客户端管理显存；忙时返回明确的忙状态。

模型与声线在第一次合成时加载，单进程中的 GPU 合成串行执行。部署范围为单个活动服务进程；额外 MCP 客户端不得同时启动另一个常驻模型实例。启动入口与示例配置会说明这一限制。

长回复按完整句子组织，目标每段不超过 120 字，超长单句按标点或字符边界切开。逐段输出供宿主按序播放。新文件使用请求 ID 和段序号，完成后原子提交 WAV，避免覆盖、读取半成品和乱序。

合成前清理代码块、Markdown 标记与链接 URL，保留可朗读正文和链接标题。清理后为空的内容不合成。原始聊天回复不改变。

## 宿主语音运行时

新增 `assistant_voice` 模块，由 QtMusic 宿主持有：

- MCP 进程与协议客户端：使用 `QProcess`，完成 initialize、initialized、tools/list 与 tools/call；读取独立 stderr，拒绝非协议 stdout；有请求超时、进程退出和初始化失败状态。
- 合成队列：追踪插件 owner、回复 ID、段序号和取消状态；句段合成串行，先完成的段可以播放，后续段继续合成。采用有界队列，避免大量自动回复积压。
- 语音输出：宿主用 Qt Multimedia 的 `QAudioSink` 输出服务生成的 PCM WAV，音量独立；音乐的播放队列、当前曲目和进度保持由既有播放器管理。

现有 EventBus 增加语音请求、停止请求、状态查询和状态反馈契约。请求与反馈均带 requestId 和 ownerId；插件只处理自己的反馈。宿主注册 `host.assistant-voice@1.0.0`，供元数据依赖检查使用，其对外协议由事件定义表达。

停止朗读立即停止声音、清空该 owner 的排队内容并丢弃已取消请求的迟到结果。取消推理优先采用协作取消；若底层推理未立即停止，模型任务留在宿主进程管理范围，插件卸载不保留 DLL 回调。超时或进程故障时终止宿主拥有的 MCP 子进程，并在下一次请求时重新启动。

应用退出先停语音输出、取消队列，再关闭 MCP 子进程，最后销毁运行时。语音错误显示在语音状态中，文字聊天继续可用。

## DeepSeek 桌宠语音插件

插件 ID：`qt_music.deepseek_voice`。显示名称：`DeepSeek Voice`。源码目录：`plugins/deepseek_voice`，构建目标：`QtMusicDeepSeekVoicePlugin`。

声明依赖 `host.assistant-chat >=1.0.0 <2.0.0` 与 `host.assistant-voice >=1.0.0 <2.0.0`。插件采用项目既有主题与配置服务，配置键置于 `DeepSeekVoice/v1/`。

默认启用插件和新回复朗读。设置页面提供自动朗读开关、音量、试听、停止朗读及状态。通过现有聊天能力观察新完成回复，不直接访问桌宠窗口、宿主数据库或模型 API 密钥。

启动和恢复观察时以当前历史为基线，避免把旧对话重新读一遍。每个回复 ID 只入队一次。用户聊天回复默认朗读；自动心跳朗读单独设开关，默认关闭。取消、错误、中间推理和工具调用结果不自动朗读。试听使用短句“你好呀，我是小汐。今天想聊点什么？”与同一条合成播放链路。

关闭聊天弹窗不取消正常朗读。用户点击停止朗读、关闭自动朗读或禁用语音插件时取消所属语音任务。插件 quiesce 拒绝新任务，停止订阅和播放请求；cleanup 删除页面、定时器与回调；rollback 恢复一次观察并重新建立当前历史基线。

## 文件与交付范围

- `D:\DeepSeek Voice`：MCP 入口、可复用模型运行模块、启动脚本、依赖记录、示例 MCP 配置、协议与音频验证程序、README 接入说明。
- QtMusic：`assistant_voice/` 宿主运行时和 MCP 客户端；`plugins/deepseek_voice/` DLL；`interface/PluginEvents.h` 事件契约与 `PluginCapabilities.h` 能力 ID；宿主注册/退出接线；CMake 构建、测试、复制与安装配置；打包清单；插件使用说明。
- 保留原有 CLI 与选定声线文件；无需重新下载权重或重新设计音色。

## 验收

1. 独立客户端完成真实 MCP 初始化、列工具、状态查询与合成调用；stdout 不被模型日志污染。
2. 用选定 `.pt` 合成新文字，核对非静音、24 kHz、PCM16、独立输出文件、耗时与显存记录。
3. 验证 Qt 客户端的请求匹配、失败、超时、取消、分段排序和迟到结果忽略。
4. 用可控聊天能力验证新回复朗读一次、旧历史不朗读、错误/取消/心跳过滤、禁用取消和回滚不重复订阅。
5. 构建宿主与新插件，跑受影响的聊天、桌宠、插件运行时测试和相关架构守卫。
6. 实际执行一次本机生成与播放，记录软件播放完成状态。真实扬声器是否可听保留给用户现场确认；不能仅以文件存在宣称用户听到了声音。

交付与实测结果见 `docs/deepseek-voice.md`。独立 MCP、宿主语音输出与插件均已完成；真实 CUDA 合成和默认音频设备播放通过，七个相关 Qt 测试套件通过。原有全局架构守卫因现存聊天历史与播放列表 SQL 建表位置报错，未改动该守卫或这些已有模块。
