# QtMusic 第一版个人播放器测试规格

日期：2026-07-23  
状态：待用户复核  
依据：`2026-07-23-personal-player-vertical-slice-design.md`

## 1. 目的

本文定义 QtMusic 第一版个人播放器纵向切片的测试范围、黑盒与白盒分工、测试接口以及执行约束。

测试对象包括：

- 本地音乐播放。
- 局域网 HTTP 音频流。
- VLC 播放适配层。
- 播放状态与队列。
- PCM 分析总线和音轨地平线。
- QSS、设计令牌和主题切换。
- UI 插件主题继承、布局和故障隔离。
- 输出设备、网络异常和恢复流程。

家庭云身份、完整 KTV、多设备严格同步和虚拟歌姬动画不属于本轮功能验收，只验证第一版为它们保留的接口不会泄漏 VLC 或宿主私有 UI。

## 2. 测试分类原则

### 2.1 黑盒测试

黑盒测试只通过公开界面、公开协议或可观察结果判断行为，不依赖内部类、私有状态或算法实现。

适合黑盒测试的功能：

- 用户启动、导入、浏览、播放、暂停、切歌和跳转。
- 本地与网络音乐的听感连续性和 UI 状态。
- HTTP `HEAD`、完整 `GET` 和 Range `GET`。
- 输出设备选择、断开和恢复。
- 明暗主题、缩放、减少动态效果和插件主题一致性。
- 网络限速、延迟、断线、重连和不支持 Range 的服务。
- 插件安装、启用、禁用、异常和主题不兼容。
- 不同格式、声卡和显示缩放下的兼容性。
- 用户可见的错误提示和恢复操作。

黑盒测试回答：“用户或协议调用方看到的结果是否正确？”

### 2.2 白盒测试

白盒测试直接验证模块内部状态、边界条件、队列策略、并发控制和资源释放。

适合白盒测试的功能：

- Playback Coordinator 状态机。
- PlaybackQueue 索引、循环、随机和下一首准备。
- Range 头解析、区间归一化和越界处理。
- `MediaDescriptor` 到 `PlayableMedia` 的映射。
- VLC 事件到 QtMusic 状态的转换。
- Analysis Bus 的有界缓冲、丢帧和慢消费者隔离。
- 预取取消、缓存键和缓存失效。
- ThemeSnapshot 生成、令牌回退和版本兼容。
- UI 插件能力声明、主题 API 版本判断和安全回退。
- 输出设备持久化和无效设备回退策略。
- 错误分类与有限重试计数。

白盒测试回答：“内部实现是否在所有边界下保持正确和可控？”

### 2.3 组合原则

关键能力不能只做一种测试：

- Range：白盒验证解析算法，黑盒验证真实 HTTP 响应。
- 播放状态：白盒验证状态机，黑盒验证按钮、进度和声音结果。
- 插件隔离：白盒验证异常旁路，黑盒验证基础播放不中断。
- 主题：白盒验证令牌，黑盒验证宿主与插件同时刷新。
- PCM 分析：白盒验证缓冲与线程边界，黑盒验证可视化不会影响声音。

## 3. 测试层级

| 层级 | 主要技术 | 是否访问内部实现 | 目标 |
|---|---|---:|---|
| 单元测试 | Qt Test、TypeScript 测试运行器 | 是 | 纯逻辑、边界、状态转换 |
| 组件测试 | 假 VLC 后端、假媒体源、Fastify `inject()` | 部分 | 单模块公开接口与依赖交互 |
| 集成测试 | 真实 LibVLC、临时媒体目录、真实 HTTP 监听 | 否或有限 | 播放、Range、主题和插件协作 |
| 端到端测试 | 打包后的 QtMusic 与测试服务器 | 否 | 完整纵向链路 |
| 探索与人工测试 | 人工听测、视觉检查、设备拔插 | 否 | 自动化难以可靠判断的体验 |

## 4. 黑盒测试清单

### 4.1 本地播放

| 编号 | 优先级 | 场景 | 预期 |
|---|---:|---|---|
| BB-LOCAL-001 | P0 | 导入包含 MP3、FLAC、WAV、M4A、Ogg 的目录 | 支持的文件进入曲库；不支持文件不导致扫描失败 |
| BB-LOCAL-002 | P0 | 双击任意本地歌曲 | 状态依次进入打开、播放；标题、时长和进度正确 |
| BB-LOCAL-003 | P0 | 播放、暂停、继续 | 位置保持；继续后没有从头播放 |
| BB-LOCAL-004 | P0 | 拖动到歌曲中部和接近结尾 | 在允许误差内到达目标位置；UI 与声音一致 |
| BB-LOCAL-005 | P0 | 上一首、下一首、列表循环、随机、单曲循环 | 实际播放项与队列模式一致 |
| BB-LOCAL-006 | P1 | 播放同格式连续曲目 | 不出现当前实现中明显的长停顿 |
| BB-LOCAL-007 | P1 | 缺失封面、歌词或部分元数据 | 使用明确回退，不阻塞播放 |
| BB-LOCAL-008 | P1 | 播放期间原文件被移动或删除 | 显示可理解错误，队列仍可继续操作 |

### 4.2 HTTP 流媒体

| 编号 | 优先级 | 场景 | 预期 |
|---|---:|---|---|
| BB-HTTP-001 | P0 | `HEAD /media/stream/{id}` | 返回 MIME、长度、Range 能力、ETag 和修改时间，不返回正文 |
| BB-HTTP-002 | P0 | 无 Range 的完整 GET | 返回 `200` 和完整文件字节 |
| BB-HTTP-003 | P0 | 请求 `bytes=0-1023` | 返回 `206`、正确 `Content-Range` 和 1024 字节 |
| BB-HTTP-004 | P0 | 请求开放尾区间 `bytes=1024-` | 返回从 1024 到文件结尾的正确字节 |
| BB-HTTP-005 | P0 | 请求后缀区间 `bytes=-1024` | 返回文件最后 1024 字节；小文件按实际长度返回 |
| BB-HTTP-006 | P0 | 起点超过文件长度 | 返回 `416` 和 `Content-Range: bytes */{length}` |
| BB-HTTP-007 | P0 | VLC 播放网络 FLAC 并拖动 | 服务端只发送请求区间，播放器快速恢复 |
| BB-HTTP-008 | P1 | 同一媒体并发多客户端读取不同区间 | 内容正确，服务器内存不随文件总大小线性增长 |
| BB-HTTP-009 | P1 | 文件更新后重复请求 | ETag 或版本变化，旧缓存不会继续使用 |
| BB-HTTP-010 | P1 | 无权限或无此媒体 | 分别返回认证错误或 `404`，不泄漏服务器路径 |

### 4.3 网络异常

| 编号 | 优先级 | 场景 | 预期 |
|---|---:|---|---|
| BB-NET-001 | P0 | 播放中断网后恢复 | UI 显示缓冲/中断；有限重试后从接近原位置恢复 |
| BB-NET-002 | P0 | 服务器持续不可用 | 停止无限重试，提供重试或切换来源操作 |
| BB-NET-003 | P1 | 限速低于当前音质所需带宽 | 缓冲状态可见；不伪装成暂停或结束 |
| BB-NET-004 | P1 | 高延迟但带宽充足 | 首次播放和跳转可完成，超时策略不会过早失败 |
| BB-NET-005 | P1 | 服务端不支持 Range | 允许从头播放；禁用不可靠跳转并说明原因 |
| BB-NET-006 | P1 | 切歌时仍有上一首预取 | 取消无用请求，不继续占用带宽 |

### 4.4 输出设备和音质设置

| 编号 | 优先级 | 场景 | 预期 |
|---|---:|---|---|
| BB-AUDIO-001 | P0 | 枚举默认、USB、HDMI 和蓝牙设备 | 显示 VLC 实际可用设备，不显示失效重复项 |
| BB-AUDIO-002 | P0 | 选择输出设备并重启 | 选择被恢复；设备无效时提示并安全回退 |
| BB-AUDIO-003 | P0 | 播放中拔出输出设备 | 暂停或安全回退，不崩溃、不丢失队列 |
| BB-AUDIO-004 | P1 | 开关 ReplayGain | 音量变化符合设置，无削波或突发跳变 |
| BB-AUDIO-005 | P1 | 切换均衡器预设 | 设置立即作用，并可恢复关闭状态 |
| BB-AUDIO-006 | P1 | 原始音质局域网播放 | 服务端返回源文件字节，不生成转码版本 |

### 4.5 视觉、主题和音轨地平线

| 编号 | 优先级 | 场景 | 预期 |
|---|---:|---|---|
| BB-UI-001 | P0 | 明暗主题切换 | 宿主和已加载插件在同一更新周期刷新 |
| BB-UI-002 | P0 | 缺少预计算波形 | 音轨地平线退化为普通可拖动进度条 |
| BB-UI-003 | P0 | 开启实时能量显示 | 视觉响应播放，声音不出现卡顿、爆音或节奏改变 |
| BB-UI-004 | P0 | 关闭全部可视化 | PCM 分析停止，基础播放正常 |
| BB-UI-005 | P1 | 最小窗口、全屏和不同 DPI | 控件不重叠；文本可读；插件插槽满足最小尺寸 |
| BB-UI-006 | P1 | 系统启用减少动态效果 | 高频背景和非必要动画被关闭或显著简化 |
| BB-UI-007 | P1 | 极亮、极暗和低对比度封面 | 自动背景仍满足文字和控制可读性 |

### 4.6 UI 插件

| 编号 | 优先级 | 场景 | 预期 |
|---|---:|---|---|
| BB-PLUGIN-001 | P0 | 加载示例 UI 插件 | 插件页面或控件可见，继承当前主题 |
| BB-PLUGIN-002 | P0 | 插件声明不兼容主题 API | 使用宿主回退容器，基础操作仍可用 |
| BB-PLUGIN-003 | P0 | 插件初始化抛出异常 | 插件被隔离，基础播放和其他插件继续 |
| BB-PLUGIN-004 | P0 | 分析插件消费速度过慢 | 可视化丢帧，但声音和播放时间不受影响 |
| BB-PLUGIN-005 | P1 | 禁用、启用和重新加载插件 | 插槽、订阅和资源正确移除并恢复 |
| BB-PLUGIN-006 | P1 | 切换主题时插件正在显示 | 不闪退、不出现永久旧主题状态 |

## 5. 白盒测试清单

### 5.1 Playback Coordinator 和队列

| 编号 | 优先级 | 测试点 |
|---|---:|---|
| WB-PLAY-001 | P0 | 所有合法状态转换与非法转换拒绝 |
| WB-PLAY-002 | P0 | `Resolving → Opening → Buffering → Playing` 事件顺序 |
| WB-PLAY-003 | P0 | 暂停期间收到缓冲事件不会错误进入 Playing |
| WB-PLAY-004 | P0 | Ended 只推进一次队列 |
| WB-PLAY-005 | P0 | 单曲循环、列表循环和随机模式边界 |
| WB-PLAY-006 | P0 | 空队列、单曲队列和删除当前项 |
| WB-PLAY-007 | P1 | 下一首预取被切歌、清空队列或退出取消 |
| WB-PLAY-008 | P1 | 随机模式使用固定种子后结果可复现 |

### 5.2 Range 和媒体映射

| 编号 | 优先级 | 测试点 |
|---|---:|---|
| WB-RANGE-001 | P0 | 标准闭区间、开放尾区间和后缀区间 |
| WB-RANGE-002 | P0 | 零长度文件、单字节文件和最大安全文件长度 |
| WB-RANGE-003 | P0 | 负数、非数字、多 Range、倒置区间和溢出 |
| WB-RANGE-004 | P0 | 起点越界、终点自动裁剪和 `416` 长度 |
| WB-MEDIA-001 | P0 | 本地与 HTTP 媒体映射为统一 PlayableMedia |
| WB-MEDIA-002 | P1 | 缺失字段、未知编码和旧服务端兼容值 |
| WB-MEDIA-003 | P1 | `mediaId + versionTag + qualityProfile` 缓存键稳定 |

### 5.3 VLC 适配层

| 编号 | 优先级 | 测试点 |
|---|---:|---|
| WB-VLC-001 | P0 | LibVLC 状态与 QtMusic 状态一一映射 |
| WB-VLC-002 | P0 | 同一底层事件重复到达时不重复发布业务事件 |
| WB-VLC-003 | P0 | 错误信息为空时仍生成可分类的回退错误 |
| WB-VLC-004 | P0 | 创建失败、打开失败和输出失败时资源释放 |
| WB-VLC-005 | P1 | 输出设备 ID 持久化和无效 ID 回退 |
| WB-VLC-006 | P1 | 下一媒体准备不替换当前媒体或提前写入历史 |
| WB-VLC-007 | P1 | 关闭分析后撤销 PCM 回调并释放缓冲 |

### 5.4 Analysis Bus

| 编号 | 优先级 | 测试点 |
|---|---:|---|
| WB-ANALYSIS-001 | P0 | PCM 回调只执行固定上限复制或无锁写入 |
| WB-ANALYSIS-002 | P0 | 缓冲满时丢弃旧帧，不阻塞生产者 |
| WB-ANALYSIS-003 | P0 | 慢消费者、异常消费者和取消订阅互不影响 |
| WB-ANALYSIS-004 | P1 | RMS、Peak 和频带输出对固定测试波形符合容差 |
| WB-ANALYSIS-005 | P1 | 时间戳单调，跳转后旧分析帧被清除 |
| WB-ANALYSIS-006 | P1 | 无消费者时停止分析线程或进入空闲状态 |

### 5.5 主题和插件

| 编号 | 优先级 | 测试点 |
|---|---:|---|
| WB-THEME-001 | P0 | 完整令牌、缺失令牌和非法颜色的回退 |
| WB-THEME-002 | P0 | ThemeSnapshot 不可变，跨线程读取安全 |
| WB-THEME-003 | P1 | 一次切换只产生一个主题版本 |
| WB-PLUGIN-001 | P0 | 主题 API 版本兼容矩阵 |
| WB-PLUGIN-002 | P0 | 插件卸载后订阅、控件和回调全部移除 |
| WB-PLUGIN-003 | P0 | 插件异常触发旁路，不传播到播放线程 |
| WB-PLUGIN-004 | P1 | 插槽尺寸约束和默认布局恢复 |

## 6. 测试 API 设计

以下 API 是测试性约束。具体类名可在实施计划中微调，但能力和隔离边界不得丢失。

### 6.1 C++ 播放后端接口

Playback Coordinator 依赖接口而不是直接依赖 `MediaPlayerAdapter`：

```cpp
class IPlaybackBackend {
public:
    virtual ~IPlaybackBackend() = default;

    virtual void open(const PlayableMedia& media) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void stop() = 0;
    virtual void seek(qint64 positionMs) = 0;

    virtual PlaybackState state() const = 0;
    virtual qint64 positionMs() const = 0;
    virtual qint64 durationMs() const = 0;
    virtual BufferStatus bufferStatus() const = 0;
    virtual PlaybackError lastError() const = 0;

    virtual QList<AudioOutputDevice> outputDevices() const = 0;
    virtual void setOutputDevice(const QString& deviceId) = 0;
    virtual void setAnalysisEnabled(bool enabled) = 0;
};
```

测试提供 `FakePlaybackBackend`，可以按脚本发出状态、缓冲、结束和失败事件，不启动真实 VLC。

约束：

- 业务测试不得依赖 LibVLC 指针。
- Fake 后端必须支持虚拟时间。
- 事件需要携带媒体会话 ID，防止旧媒体事件污染新媒体。

### 6.2 媒体来源接口

```cpp
class IMediaSourceResolver {
public:
    virtual ~IMediaSourceResolver() = default;
    virtual QFuture<Result<PlayableMedia, SourceError>>
        resolve(const QueueItem& item, QualityProfile profile) = 0;
};
```

测试实现需要支持：

- 立即成功。
- 延迟成功。
- 可取消请求。
- 认证失败、文件不存在和网络错误。
- 返回缺失可选字段的旧版媒体描述。

### 6.3 时钟与调度接口

```cpp
class IPlaybackClock {
public:
    virtual ~IPlaybackClock() = default;
    virtual qint64 monotonicMs() const = 0;
};

class ITaskScheduler {
public:
    virtual ~ITaskScheduler() = default;
    virtual TaskId scheduleAfter(qint64 delayMs, std::function<void()> task) = 0;
    virtual void cancel(TaskId id) = 0;
};
```

状态机、重试、预取和超时测试必须使用虚拟时钟，不得依赖真实 `sleep`。

### 6.4 Analysis Bus 接口

```cpp
struct AudioAnalysisFrame {
    QString mediaSessionId;
    qint64 playbackTimestampMs;
    float rms;
    float peak;
    QVector<float> frequencyBands;
    float beatStrength;
    float confidence;
};

class IAudioAnalysisSubscription {
public:
    virtual ~IAudioAnalysisSubscription() = default;
    virtual void cancel() = 0;
};

class IAudioAnalysisBus {
public:
    virtual ~IAudioAnalysisBus() = default;
    virtual std::unique_ptr<IAudioAnalysisSubscription>
        subscribe(std::function<void(const AudioAnalysisFrame&)> consumer) = 0;
};
```

测试 API 还应暴露只读统计：

```text
AnalysisDiagnostics
- producedFrames
- deliveredFrames
- droppedFrames
- activeConsumers
- queueDepth
- queueCapacity
```

统计只用于测试和诊断，不能成为 UI 正常运行的必需依赖。

### 6.5 主题与插件测试接口

```cpp
struct ThemeSnapshot {
    QString themeId;
    int apiVersion;
    quint64 revision;
    QHash<QString, QVariant> tokens;
};

class IThemeContext {
public:
    virtual ~IThemeContext() = default;
    virtual ThemeSnapshot current() const = 0;
};
```

UI 插件测试宿主需要支持：

```text
load(plugin)
initialize(themeSnapshot)
mount(slot)
themeChanged(themeSnapshot)
unmount()
shutdown()
```

每一步都允许注入失败，用于验证回滚、卸载和基础播放隔离。

### 6.6 HTTP 流媒体契约

#### HEAD

```http
HEAD /media/stream/{musicId}
Authorization: Bearer <token>
```

成功响应：

```http
HTTP/1.1 200 OK
Content-Type: audio/flac
Content-Length: 12345678
Accept-Ranges: bytes
ETag: "media-version"
Last-Modified: Thu, 23 Jul 2026 10:00:00 GMT
Content-Disposition: inline; filename*=UTF-8''song.flac
```

正文必须为空。

#### 完整 GET

```http
GET /media/stream/{musicId}
```

- 返回 `200`。
- 字节必须与源文件一致。
- 不允许把服务器绝对路径写入头或错误正文。

#### 单区间 GET

```http
GET /media/stream/{musicId}
Range: bytes=1024-2047
```

成功响应：

```http
HTTP/1.1 206 Partial Content
Content-Range: bytes 1024-2047/12345678
Content-Length: 1024
Accept-Ranges: bytes
ETag: "media-version"
```

第一版只支持单区间。收到语法合法的多区间请求时，服务端忽略 Range 并返回完整 `200`；测试必须验证响应不包含 `Content-Range`，且正文与完整源文件一致。语法非法或单区间无法满足时返回 `416`。

#### 越界 GET

```http
GET /media/stream/{musicId}
Range: bytes=999999999-
```

响应：

```http
HTTP/1.1 416 Range Not Satisfiable
Content-Range: bytes */12345678
```

### 6.7 测试诊断快照

开发和测试构建可以提供只读诊断快照：

```text
PlaybackDiagnostics
- mediaSessionId
- mediaId
- state
- positionMs
- durationMs
- bufferedPercent
- retryCount
- outputDeviceId
- analysisEnabled
- prefetchedMediaId
- lastErrorCode
```

约束：

- Release UI 不依赖诊断快照。
- 快照不得包含访问令牌、服务器文件路径或完整用户隐私数据。
- 快照读取不得改变播放状态。

服务端如需故障注入端点，只能在测试构建中注册，必须绑定回环地址并由随机测试密钥保护；生产构建不得包含可启用的故障注入路由。

## 7. 测试规范约束

### 7.1 确定性

- 单元测试不得使用真实等待时间判断超时。
- 随机播放测试必须固定随机种子。
- 时间相关逻辑必须使用可替换的单调时钟。
- 测试不得依赖执行顺序。
- 相同提交和相同测试数据应产生相同结果。

### 7.2 隔离

- 每个测试使用独立临时目录、数据库和配置。
- 不读取或修改用户真实曲库、`config.ini`、插件目录和数据库。
- 网络测试默认绑定 `127.0.0.1` 和动态端口。
- 测试结束必须关闭 VLC、HTTP 监听、线程、计时器和文件句柄。
- 测试失败也必须执行清理。

### 7.3 测试媒体

仓库内只保存可再分发的小型测试媒体：

- 静音。
- 固定频率正弦波。
- 左右声道识别音。
- 短脉冲。
- 已知时长与元数据的 MP3、FLAC、WAV、M4A 和 Ogg。
- 两段用于连续播放边界验证的配对音频。

每个媒体文件需要记录：

```text
- SHA-256
- 容器
- 编码
- 时长
- 采样率
- 位深
- 声道
- 生成方式
- 许可证或自生成声明
```

不得把商业音乐作为自动化测试数据提交到仓库。

### 7.4 音频断言

- 原始直传使用 SHA-256 或精确字节区间比较。
- 解码后 PCM 不跨平台要求逐字节一致。
- PCM 测试使用时长、声道、RMS、Peak、频率峰值和允许容差。
- 人工听测不能替代自动化状态、协议和资源测试。
- 自动化波形通过不代表没有爆音；发布候选仍需要耳机和扬声器听测。

### 7.5 UI 断言

- 关键布局使用控件几何、可见性、焦点顺序和截图基线组合验证。
- 截图比较必须设置固定 DPI、字体、窗口大小和主题。
- 动态背景截图前使用固定封面和冻结动画时间。
- 颜色断言基于 ThemeSnapshot 或像素容差，不比较压缩后单个精确像素。
- 插件 UI 必须单独覆盖最小尺寸和宿主回退容器。

### 7.6 并发与线程

- 测试必须验证 PCM 生产线程不执行 UI、磁盘和网络操作。
- 跨线程信号使用会话 ID 和时间戳拒绝陈旧事件。
- 慢消费者测试必须填满有界队列并验证丢帧计数。
- 禁止用增加 `sleep` 时间修复竞态测试。
- 检测到线程、计时器或监听端口泄漏时，测试进程应失败。

### 7.7 超时与重试

- 单元测试中的超时由虚拟时钟推进。
- 集成测试必须设置明确的总超时和单步骤超时。
- 产品重试次数和退避由配置注入，测试使用较小值。
- 测试框架不得自动重跑掩盖不稳定测试。
- 被隔离的不稳定测试必须有负责人、原因和移除条件，不能长期作为默认策略。

### 7.8 日志与隐私

- 失败日志记录测试编号、媒体 ID、会话 ID、状态转换和错误分类。
- 不记录密码、Bearer Token、完整用户路径和未脱敏 URL 查询参数。
- HTTP 失败保存请求方法、路径、Range 和响应头。
- 音频故障保存诊断统计，不保存用户实际 PCM。

## 8. 覆盖率与质量门槛

覆盖率是辅助门槛，不替代功能验收。

最低目标：

- Range 解析、状态机、缓存键、主题回退：分支覆盖率不低于 90%。
- Playback Coordinator、Analysis Bus、插件生命周期：分支覆盖率不低于 85%。
- 其他新增纯逻辑：行覆盖率不低于 80%。
- 所有 P0 错误分支至少有一个明确测试。
- 所有设计文档中的第一版验收标准至少映射一个黑盒测试。

禁止通过排除关键文件、删除断言或只覆盖 getter 来满足覆盖率。

## 9. 持续集成建议

### 每次提交

- C++ 单元测试。
- TypeScript 单元和 Fastify `inject()` 测试。
- Range、媒体映射、状态机、主题和插件生命周期。
- 格式化、静态检查和测试资源校验。

### 每次合并

- 真实 LibVLC 本地播放集成测试。
- Fastify 真实 HTTP Range 集成测试。
- 示例 UI 插件加载与主题切换。
- 固定 DPI 的关键页面截图。

### 发布候选

- Windows 默认声卡、USB、HDMI 和蓝牙设备矩阵。
- 局域网与公网模拟网络条件。
- 全格式媒体矩阵。
- 资源泄漏与长时间播放。
- 人工听测和视觉验收。
- 安装包内 VLC 插件、字体、QSS 和 UI 插件资源验证。

## 10. 发布阻断条件

出现以下任一情况不得发布第一版：

- 任意 P0 测试失败。
- 本地播放、HTTP Range、暂停恢复或输出设备回退不可用。
- 插件异常可以导致基础播放崩溃或停止。
- PCM 分析导致可重复的爆音、卡顿或播放速度变化。
- 服务端可通过 `musicId` 读取音乐目录之外的文件。
- 日志泄漏认证令牌或服务器绝对路径。
- 主题切换使核心播放控件不可读或不可操作。
- 存在线程、端口、文件句柄或 VLC 对象的稳定泄漏。
- 设计文档的第一版验收标准没有对应测试证据。

## 11. 需求追踪

| 设计要求 | 主要黑盒测试 | 主要白盒测试 |
|---|---|---|
| 本地个人播放器可独立使用 | BB-LOCAL-001～008 | WB-PLAY-001～008 |
| HTTP Range 和跳转 | BB-HTTP-001～010 | WB-RANGE-001～004 |
| VLC 状态与错误可用 | BB-LOCAL-002～005、BB-NET-001～002 | WB-VLC-001～007 |
| 输出设备可选择和恢复 | BB-AUDIO-001～003 | WB-VLC-005 |
| 音轨地平线不影响声音 | BB-UI-002～004 | WB-ANALYSIS-001～006 |
| QSS 与 UI 插件同步主题 | BB-UI-001、BB-PLUGIN-001～006 | WB-THEME-001～003、WB-PLUGIN-001～004 |
| 插件失败不影响基础播放 | BB-PLUGIN-003～005 | WB-PLUGIN-002～003 |
| 后续能力不依赖 VLC 私有对象 | BB-PLUGIN-001～005 | 接口编译测试与依赖边界测试 |

## 12. 第一轮测试实现顺序

1. Range 解析白盒测试和 Fastify Range 黑盒测试。
2. Playback Coordinator 状态机与 FakePlaybackBackend。
3. 本地 LibVLC 播放、暂停、跳转和错误集成测试。
4. 媒体描述映射、缓存键和下一首预取取消。
5. Analysis Bus 有界缓冲与固定波形测试。
6. ThemeSnapshot、QSS 令牌和示例 UI 插件。
7. 完整纵向链路端到端测试。
8. 输出设备、异常网络、DPI 和长时间播放矩阵。

该顺序先建立可重复的底层测试接口，再逐步接入真实 VLC、网络、UI 和设备，避免端到端失败时无法定位原因。
