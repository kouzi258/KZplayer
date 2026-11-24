# Music Assistant Command Channels Implementation Plan

> **For agentic workers:** 使用现有 executing-plans 技能按任务执行；本计划只覆盖 M1，先阅读关联设计稿。2026-09-21 已执行实现；原分步清单保留作设计基线，实际验证及范围调整以文末执行记录和交接文档为准。

**Goal:** 建立可手动验证的命令终端与反馈终端，证明命令接收、执行、关联、取消和生命周期闭环。

**Architecture:** 宿主的 MusicCommandRuntime 提供版本化能力；独立音乐助手插件包含两个默认隐藏的调试视图。先注册 help/status 两个真实只读命令，未实现的业务命令明确拒绝，后续工具和模型复用同一协议。

**Tech Stack:** C++、Qt 6 Widgets/Core/Test、现有 Plugin Runtime、QJsonObject、QObject context；M1 不需要外部 API、网络或密钥。

**Spec:** `docs/superpowers/specs/2026-09-21-music-ai-assistant-design.md`

## Global Constraints

- 继续复用唯一 PlaybackCoordinator、媒体缓存、本地资料库、账户与 LAN 连接。
- EventBus 上的 senderId 只用于路由，不作为权限证明。
- 每个被接收的请求恰有一个完成结果。
- 身份与授权不接受模型自报。
- 默认沿用当前 supervisor 的 3000 ms 排空与 1000 ms 取消宽限，不在 GUI 线程阻塞等待。
- 新增能力不等于冻结 C++ ABI；发布时宿主与插件仍一起构建。
- 原计划要求同步 Qt Creator 实际启动目录；用户随后要求避免干扰另一个 AI 的工作。因此本轮仅在独立 worktree 构建、测试、交付，不回写主项目、Qt Creator 构建目录或现用 DLL。合并后的实际启动目录验收留到用户要求覆盖时执行。

## 文件分工与接口

新建 `interface/MusicCommandTypes.h`、`interface/IHostMusicCommands.h` 定义公开协议。宿主实现放在 `music_commands/`；调试视图放在 `plugins/music_assistant/`。不把命令调度塞进桌宠窗口。

以下为 M1 需实现的接口形状，名称在各任务中保持一致：

```cpp
struct MusicCommandRequest {
    int protocolVersion = 1;
    QString requestId;
    QString turnId;
    QString command;
    QJsonObject arguments;
    qint64 expectedControlRevision = -1; // M1 只读，M2 定义控制修订号。
};

struct MusicCommandEvent {
    quint64 sequence = 0;
    QString requestId;
    QString turnId;
    QString phase;
    QString outcome;
    QString code;
    QJsonObject data;
};

struct MusicCommandFeedbackPage {
    QList<MusicCommandEvent> events;
    quint64 nextSequence = 0;
    bool gap = false;
};

class IHostMusicCommands {
public:
    virtual ~IHostMusicCommands() = default;
    virtual QJsonArray commandCatalog() const = 0;
    virtual bool submit(QObject* owner, const MusicCommandRequest& request,
                        QString* admissionError = nullptr) = 0;
    virtual MusicCommandFeedbackPage readFeedback(QObject* owner,
        quint64 afterSequence, int limit = 100) const = 0;
    virtual QMetaObject::Connection observeFeedback(QObject* owner,
        std::function<void()> ready) = 0;
    virtual void cancelOwner(QObject* owner) = 0;
    virtual void closeOwner(QObject* owner) = 0;
};
```

接口 IID：`com.qtmusic.IHostMusicCommands/1.0`。调用均在 GUI 线程接收，耗时工作后续异步执行。owner 为调用插件拥有的 QObject，宿主建立内部代次记录；observe/submit 不接受模型提供的 owner。closeOwner 关闭入口、取消所属工作、释放订阅和反馈；同 owner 不能重新打开，回滚由新的 owner 建立新代次。

宿主复制请求数据到自身拥有的存储；不能只保留指向插件静态 QStringLiteral 数据的浅引用。observe 的回调必须随 context 断开，在卸载前显式 closeOwner，遵守当前插件 ABI 限制。

`submit=false` 仅表示未入队，例如 owner 已关闭、队列已满、版本不可识别；这种调用不建立活动请求。成功入队的非法命令以 completed/failed/UNKNOWN_COMMAND 回答。事件 ready 仅通知“有数据”，调用方用 readFeedback 获取结构化反馈。

## Task 1：固定文本语法和命令目录

**Files:**
- Create: `interface/MusicCommandTypes.h`
- Create: `music_commands/musiccommandparser.h/.cpp`
- Create: `music_commands/musiccommandcatalog.h/.cpp`
- Test: `tests/music_commands/tst_musiccommandparser.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Produces: `bool parseCommandLine(const QString&, MusicCommandRequest*, QString*)`。
- Produces: `QJsonArray musicCommandCatalog()`；只发布 help/status，无参数，额外参数报 INVALID_ARGUMENTS。
- parser 只写 command/arguments；requestId/turnId 由调用层生成，不能从文本注入。

- [ ] 写下列 Qt Test，加上空输入、8 KiB 上限、非对象 JSON、尾随内容、嵌入换行、未知参数与 Unicode 测试。

```cpp
MusicCommandRequest request;
QString error;
QVERIFY(parseCommandLine(QStringLiteral("/status"), &request, &error));
QCOMPARE(request.command, QStringLiteral("status"));
QVERIFY(request.arguments.isEmpty());
QVERIFY(request.requestId.isEmpty());
QVERIFY(!parseCommandLine(QStringLiteral("/status {} && whoami"), &request, &error));
QVERIFY(!parseCommandLine(QStringLiteral("/status []"), &request, &error));
QVERIFY(!parseCommandLine(QStringLiteral("/status\n/help"), &request, &error));
```

- [ ] 运行 `cmake --build <active-build> --target QtMusicMusicCommandParserTest` 和 `ctest --test-dir <active-build> -R QtMusicMusicCommandParserTest --output-on-failure`，记录首次失败。
- [ ] 实现：去掉行首尾空白；匹配 `^/([a-z][a-z0-9.]*)`；其余内容空则 `{}`，否则用 QJsonDocument 解析并要求单个对象。拒绝未注册命令、额外字段、超长文本、CR/LF。命令大小写敏感，不做 shell 展开。
- [ ] 同命令目录生成帮助文本和参数校验信息；完整工具 schema 后续由该目录导出，避免三份定义漂移。
- [ ] 重跑测试；在本任务完成审查后提交本任务文件，勿包含工作区既有改动。

## Task 2：实现双通道运行时和反馈日志

**Files:**
- Create: `interface/IHostMusicCommands.h`
- Create: `music_commands/musiccommandruntime.h/.cpp`
- Create: `music_commands/musiccommandjournal.h/.cpp`
- Test: `tests/music_commands/tst_musiccommandruntime.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: Task 1 的类型与目录。
- Produces: `MusicCommandRuntime`，实现 IHostMusicCommands；构造函数接收 `std::function<QJsonObject()> statusReader` 和 QObject parent。
- `statusReader` 在宿主创建，无插件回调实现；仅输出 state、title、artist、positionMs、durationMs，M1 不输出媒体路径或凭据。

- [ ] 写测试，先跑失败。最小循环：

```cpp
MusicCommandRuntime runtime([] {
    return QJsonObject{{"state", "paused"}, {"title", "Test track"}};
});
QObject owner;
MusicCommandRequest request;
request.requestId = QStringLiteral("req-1");
request.turnId = QStringLiteral("turn-1");
request.command = QStringLiteral("status");
QVERIFY(runtime.submit(&owner, request));
QTRY_VERIFY(runtime.readFeedback(&owner, 0).events.size() >= 2);
auto page = runtime.readFeedback(&owner, 0);
QCOMPARE(page.events.last().phase, QStringLiteral("completed"));
QCOMPARE(page.events.last().data.value("state").toString(), QStringLiteral("paused"));
QVERIFY(runtime.submit(&owner, request)); // 读取/提交重试不重复执行。
QCOMPARE(runtime.readFeedback(&owner, page.nextSequence).events.size(), 0);
runtime.closeOwner(&owner);
QVERIFY(!runtime.submit(&owner, request));
```

- [ ] 增加同 ID 不同内容冲突、两个 owner 隔离、未知命令、取消待执行请求、owner 销毁、通知重入测试。用计数 statusReader 验证重复请求没有二次调用。
- [ ] 实现 GUI 事件循环队列：submit 同步登记请求，queued invoke 执行；记录 accepted 与一个 completed。校验失败也有唯一 completed。取消发生在执行前返回 CANCELLED；只读已完成结果保持不变。
- [ ] 容量固定：每 owner 最多 16 个待执行请求、1000 个事件。预留完成结果容量，合并 progress，读游标过期返回 gap；活动请求去重记录不因事件淘汰而消失。整轮结束/owner 关闭后释放。
- [ ] 状态参数 JSON 规范化后计算摘要用于冲突检查。接收和存储字符串要有明确宿主所有权。关闭 owner 时停止回调，不在 QObject destroyed 中调用已销毁对象。
- [ ] 运行 `QtMusicMusicCommandRuntimeTest`；检查无重复完成事件、无日志密钥/路径字段。
- [ ] 审查并提交本任务文件。

## Task 3：接入真实宿主能力

**Files:**
- Modify: `interface/PluginCapabilities.h`
- Modify: `pluginmanager.cpp`
- Modify: `qtmusic.h`、`qtmusic.cpp`
- Test: `tests/plugin_runtime/tst_musiccommandcapability.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: MusicCommandRuntime / IHostMusicCommands。
- Produces: `PluginCapabilities::MusicCommands = "host.music-commands"`，版本 `1.0.0`。
- statusReader 从现有 PlaybackCoordinator::snapshot() 生成状态 JSON，明确区分 Opening/Buffering/Playing/Paused/Failed 等状态。

- [ ] 测试宿主对象可通过 IHostCapabilityProvider 获取、qobject_cast 到新接口，能力注册表公布相同版本；空对象时不公布能力。
- [ ] 按当前 host capability 注册模式在 core 初始化前创建 runtime；在 `PluginManager::setCorePlugin` 增加接口检测和版本 provision，避免只有对象没有依赖声明。
- [ ] 定义销毁顺序：先停止插件并关闭所属工作，再注销能力并销毁 runtime，最后释放 PlaybackCoordinator。重复启动只创建一个 runtime。
- [ ] 由实际宿主入口提交 `/status`，对照当前快照；测试读取不能切歌、改队列或更改播放状态。
- [ ] 运行 `QtMusicMusicCommandCapabilityTest` 和相关 plugin dependency 测试；审查并提交。

## Task 4：提供两个可隐藏的终端视图

**Files:**
- Create: `plugins/music_assistant/musicassistantplugin.h/.cpp/.json`
- Create: `plugins/music_assistant/commandterminalpanel.h/.cpp`
- Create: `plugins/music_assistant/feedbackterminalpanel.h/.cpp`
- Test: `tests/plugin_runtime/tst_musicassistant.cpp`
- Modify: `CMakeLists.txt`、`app_plugins/README.md`

**Interfaces:**
- Consumes: IHostMusicCommands、parseCommandLine。
- Produces: `qt_music.music_assistant` 插件，defaultEnabled=false；requires `host.music-commands >=1.0.0 <2.0.0`。
- 两视图共享运行时 owner，不互相读取控件文本。输入提交 request；输出用独立 cursor 读取 journal。

- [ ] 写测试：插件初始无终端可见、打开两个视图、提交 `/status`、反馈显示 completed、关闭任意视图后另一路仍可用、重新打开不重复执行。
- [ ] 输入面板有命令输入、发送、取消本插件工作；反馈面板有序列/请求筛选和只读详情。以纯文本显示曲目名和错误，禁止执行 HTML/脚本；无活动模型连接按钮不伪装已接入 API。
- [ ] 生成 requestId/turnId 后调用 submit；admissionError 在输入面板展示。反馈 cursor 独立于渲染是否可见；隐藏不清除后台完成记录。
- [ ] 实现 IPluginLifecycleParticipant；排空拒绝提交，cancelPendingOperations 调用 cancelOwner，cleanup 调用 closeOwner 后销毁视图与 owner，回滚建立新 owner。
- [ ] 测试动态 DLL 启停/卸载/回滚、owner 销毁后 ready 回调不再调用、关闭调试视图不会卸载插件。
- [ ] 运行 `QtMusicMusicAssistantTest`；审查并提交本任务文件。

## Task 5：M1 交付验收与后续计划入口

**Files:**
- Modify: `README.md`、`packaging/package.ps1`、`packaging/verify-package.ps1`
- Modify: `packaging/ACCEPTANCE.md`
- Add: M1 运行记录到本计划的执行记录节。

- [ ] 从 `CMakeLists.txt.user` 或当前 preset 确认 `<active-build>` 的实际路径，不能假定旧 `build/pet-release` 仍是用户使用目录。
- [ ] 构建宿主、新插件及上述测试，运行 `ctest --test-dir <active-build> -R "MusicCommand|MusicAssistant|DesktopPet|MusicVisualizationBridge" --output-on-failure`。
- [ ] 在真实启动目录验证两终端、请求关联与默认禁用；播放一首歌后 `/status` 能返回 Playing，暂停后返回 Paused。
- [ ] 打包检查包含新插件且不含密钥/对话数据；桌宠的 qwebp.dll 与原动画资源仍正常。
- [ ] 在 README 写清 M1 只提供内部通道与只读命令，尚无模型控制；交付后再将设计稿 M2 拆成业务计划，优先落实请求关联搜索与歌单幂等。
- [ ] 自查设计稿第 4 节与本计划接口一致；确认未把未实现的搜索、播放、歌单工具发布给模型。

## 后续计划的验收边界

M2 必须覆盖本地/自建服务器搜索、标签检索、确定的播放回执、创建歌单并去重加歌。歌单工具开放前完成宿主事务内的持久幂等与同步 outbox 测试；不是先接 API 再补重复写入防护。

M3 单独编写模型连接和多轮编排计划，先选定一种实际兼容协议并核对官方契约；包含 profile、密钥、流解析、工具调用完成边界、预算与取消。M4/M5 按设计稿的桌宠体验和生命周期场景展开。

## 执行记录

2026-09-21：已检查相关宿主/插件接口及服务端现有搜索和标签路由，仅创建设计与 M1 计划，尚未新增代码、构建目标或执行测试。

2026-09-21 M1 实现更新：

- 任务 1–4 已完成：宿主 `MusicCommandRuntime`、版本化 `host.music-commands` 能力、独立请求与游标反馈、幂等去重、取消、owner 隔离及默认禁用的双终端插件。
- 每 owner 最多 16 个待执行请求、1000 条反馈及 4096 个保留去重键；会话键用尽返回 `SESSION_FULL`，通过关闭旧 owner 并新建会话恢复。M1 无 progress 事件。
- 新增复用的 `MusicCommandClient` 与主题化 `MusicLineEdit`；双击桌宠打开聊天框，关闭保留草稿、释放自己的命令会话。右键保留播放控制。中文输入法回车选词不发送。
- 任务 5 的代码、构建目标、文档及打包清单已更新；只读指令仅 `/help` 和 `/status`，普通聊天提示尚未接 API。
- 使用 MSVC 2022 / Qt 6.9.3 Release 构建独立播放器；解析、运行时、真实插件能力依赖、助手 DLL 生命周期、桌宠和音乐分析桥接测试通过。截图覆盖聊天明暗主题和独立终端；手动听歌、第二台设备、主工作区覆盖验收未执行。
- 实现采用独立分支 `codex/music-assistant-m1`。快照基线含任务开始前用户已有改动，后续仅合并本次实现增量，禁止将快照基线整体覆盖回主工作区。
- 具体交付位置、补丁基线和测试记录见 [M1 交接](../../music-assistant-m1-handoff.md)。后续 M2/M3 尚未启动。

2026-09-21 后续更新：用户授权合并，M1 已按增量补丁合入原工作区并保留其他改动。M2 音乐工具实现及验收记录见 [第二阶段说明](../../music-assistant-m2.md)。用户随后明确仅使用 ChatGPT 原生 skills，后续不沿用本文件开头的第三方技能流程要求。
