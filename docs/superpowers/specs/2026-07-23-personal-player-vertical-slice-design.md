# QtMusic 第一版个人播放器纵向切片设计

日期：2026-07-23  
状态：待用户复核  
范围：QtMusic 第一版个人播放器、流媒体基础、视觉系统与 UI 插件协作

## 1. 背景

QtMusic 已具备本地音乐、在线音乐、搜索、收藏、下载、上传、站内信、歌单、WebSocket 登录和插件运行时等能力，但当前产品体验仍接近功能型 Demo：

- 主界面沿用传统播放器布局，视觉层级和品牌特征不足。
- 播放适配层只使用了 LibVLC 的基础播放能力。
- 切歌时会销毁并重建播放器，网络缓冲、错误和输出设备状态没有完整暴露。
- 服务端直接输出文件流，尚未建立适合音乐播放的 Range、缓存和媒体能力协议。
- QSS、核心页面和 UI 插件还没有共享稳定的设计令牌与主题契约。
- 家庭云、完整 KTV 和多设备同步的目标较大，不适合作为第一版的实现主线。

第一版需要先证明 QtMusic 即使不依赖家庭服务器和 KTV，也是一款值得个人长期使用的音乐播放器。同时，这一纵向切片必须为后续家庭云、KTV 和重度插件客制化留下稳定边界。

## 2. 产品定位

第一版定位为：

> 一款具有沉浸视觉、稳定本地与局域网播放能力、并能通过 UI 插件深度客制化的个人桌面音乐播放器。

家庭云与完整 KTV 是后续迭代，不进入第一版业务闭环。第一版只保留必要的媒体来源、播放终端和能力声明接口，确保后续扩展不需要推翻播放核心。

## 3. 设计目标

### 3.1 用户目标

- 不部署服务器也能完成导入、浏览、播放和基础设置。
- 从个人曲库选择歌曲后，快速进入稳定播放。
- 播放页具有明确的 QtMusic 视觉特征，而不是通用播放器模板。
- 本地文件和局域网音乐都能拖动、暂停、恢复和连续播放。
- 用户可以选择输出设备、音量策略和基础音效。
- 安装 UI 插件后，插件控件与宿主主题保持一致。

### 3.2 工程目标

- 保留 VLC 作为唯一内置播放引擎。
- 将播放状态、媒体描述、音频分析和 UI 展示解耦。
- 为 HTTP 音频流补齐 Range、缓存和媒体描述基础。
- 建立 QSS 与 UI 插件共用的设计令牌和主题契约。
- 高频音频视觉不通过频繁重载 QSS 实现。
- 插件异常不能中断基础播放。
- 为家庭云、KTV 和远程控制提供可扩展但不提前实现的接口。

## 4. 非目标

第一版不实现：

- 完整家庭账号、邀请、儿童权限和家庭成员管理。
- 完整 KTV 点歌、MV、麦克风混音、评分和房间治理。
- 公网一键远程接入。
- 严格多设备音频同步。
- 播放中途无感切换不同码率。
- 手机长期运行家庭主服务器。
- 替换 VLC 或同时维护第二套播放引擎。
- 完整虚拟歌姬美术与 AI 动画生产系统。
- 面向第三方的插件商店和自动付费体系。

## 5. 第一版纵向切片

第一版必须完整打通以下路径：

```text
启动 QtMusic
  → 打开个人曲库
  → 选择本地或局域网歌曲
  → 获取统一媒体描述
  → VLC 打开并稳定播放
  → 播放状态驱动控制区与沉浸播放页
  → PCM 分析驱动“音轨地平线”
  → UI 插件控件继承当前主题
  → 切歌、跳转、暂停和异常恢复
```

该路径既是用户可感知的完整成果，也是播放、网络、视觉和插件架构的联合验证。

## 6. 总体架构

```text
┌─────────────────────────────────────────────────────┐
│                    QtMusic Host                     │
│                                                     │
│  Library UI ── Playback UI ── Immersive Stage       │
│       │             │                │               │
│       └────── Playback Coordinator ──┘               │
│                       │                              │
│        ┌──────────────┼──────────────┐               │
│        │              │              │               │
│  Media Source    VLC Playback    Analysis Bus        │
│  Resolver        Adapter         (read-only)         │
│        │              │              │               │
│  Local / HTTP     Audio Output    Wave / Beat        │
│                       │              │               │
│                 Theme Context ── UI Plugin Host      │
└─────────────────────────────────────────────────────┘
             │
             │ HTTP GET / HEAD / Range
             ▼
┌─────────────────────────────────────────────────────┐
│               QtMusicServerFastify                  │
│ Auth Boundary ─ Media Catalog ─ Stream Service      │
│                           │                         │
│                      File Storage                   │
└─────────────────────────────────────────────────────┘
```

### 6.1 Playback Coordinator

Playback Coordinator 是 UI、播放队列和 VLC 适配层之间的唯一编排入口。

职责：

- 接收播放、暂停、跳转、上一首、下一首和切换模式命令。
- 维护当前 `PlaybackQueue` 与当前媒体。
- 请求 `MediaSourceResolver` 生成可播放资源。
- 把 VLC 事件转换为稳定的 QtMusic 播放状态。
- 在歌曲接近结束时准备下一首资源。
- 把播放状态提供给控制区、歌词页、沉浸播放页和历史记录。

非职责：

- 不解析具体 HTTP Range。
- 不直接绘制 UI。
- 不执行频谱或节拍算法。
- 不把 LibVLC 指针暴露给页面或插件。

### 6.2 Media Source Resolver

所有媒体来源转换为统一的 `PlayableMedia`：

```text
PlayableMedia
- mediaId
- sourceKind: Local | Http
- playbackUrl
- title
- artist
- album
- durationMs
- container
- codec
- bitrate
- sampleRate
- bitDepth
- channels
- fileSize
- coverUrl
- lyricUrl
- qualityProfile
- versionTag
```

本地来源返回文件 URL；网络来源返回经过鉴权且可 Range 读取的 HTTP URL。页面和播放队列不根据 URL 形式判断业务类型。

第一版允许部分媒体字段为空，但字段语义必须固定。媒体扫描和服务端返回值逐步补全这些字段。

### 6.3 VLC Playback Adapter

`IPlaybackBackend` 定义稳定播放后端接口，内置 `VlcPlaybackBackend` 独占封装 LibVLC。旧 `MediaPlayerAdapter` 已由 2026-07-28 播放内核契约重构替代。

第一版需要提供：

- 打开、播放、暂停、停止、跳转。
- 当前时间、总时长和播放速度。
- 打开中、缓冲中、播放中、暂停、结束、失败等状态。
- 缓冲百分比和可读错误。
- 音量、静音、输出设备和均衡器。
- 当前媒体的实际音频参数。
- PCM 分析回调的启用和关闭。
- 下一媒体准备状态。

适配层必须隐藏 LibVLC 生命周期。宿主与插件不能直接创建、释放或保存 LibVLC 对象。

第一版不强制承诺所有格式完全无缝。应先减少当前切歌时销毁播放器和重新打开输出设备造成的明显停顿，再通过测试记录同格式、异格式、本地和网络媒体的实际边界。

### 6.4 Audio Analysis Bus

LibVLC PCM 回调只负责把必要数据写入有界缓冲区，不在解码线程中执行复杂分析。

分析工作在线程池或专用低优先级线程中完成，并输出降采样后的 `AudioAnalysisFrame`：

```text
AudioAnalysisFrame
- playbackTimestampMs
- rms
- peak
- frequencyBands[]
- beatStrength
- confidence
```

消费者包括：

- 音轨地平线。
- 频谱插件。
- 动态背景。
- 未来虚拟歌姬动作控制。

约束：

- Analysis Bus 只读，不修改播放 PCM。
- 慢消费者只丢弃旧帧，不阻塞播放。
- 用户关闭所有可视化后，可以完全停止 PCM 分析。
- 第一版的 `beatStrength` 可以是基础能量变化估计，不承诺专业 BPM/节拍跟踪精度。

### 6.5 Theme Context

Theme Context 是 QSS、核心控件和 UI 插件共享的主题入口。

设计令牌至少包括：

```text
Colors
- windowBg
- panelBg
- elevatedBg
- textPrimary
- textSecondary
- accent
- accentSecondary
- border
- hover
- selected
- danger

Geometry
- spacingXs / Sm / Md / Lg / Xl
- radiusSm / Md / Lg
- controlHeightSm / Md / Lg

Motion
- motionFast
- motionNormal
- motionSlow

Typography
- displayFont
- bodyFont
- utilityFont
- textXs / Sm / Md / Lg / Xl
```

QSS 使用令牌渲染稳定的静态外观；Theme Context 同时向自绘控件和插件提供只读快照。

### 6.6 UI Plugin Host

现有 UI 插件继续通过宿主挂载页面或工具，但第一版增加主题与布局契约。

每个插件控件需要声明：

```text
WidgetContribution
- contributionId
- title
- preferredSlot
- minimumSize
- preferredSize
- resizable
- themeApiVersion
- capabilities[]
```

插件可以：

- 添加页面。
- 向舞台插槽贡献控件。
- 读取公开主题令牌。
- 订阅经过整理的播放状态或分析帧。
- 保存自己的配置。

插件不能：

- 访问宿主私有 UI 对象。
- 持有 LibVLC 对象。
- 在音频实时线程中运行普通业务代码。
- 覆盖安全、错误或基础播放控制。

插件不兼容当前主题 API 时，宿主使用默认容器样式承载插件，保证内容仍可见和可操作。

## 7. 视觉设计

### 7.1 双态体验

QtMusic 使用两个视觉状态：

- **沉浸播放**：面向普通用户，隐藏布局工具，突出歌曲、歌词、封面和声音反馈。
- **舞台编辑**：面向重度客制化，显示网格、插槽、插件控件、主题和预设。

两种状态使用同一组件树和布局数据。舞台编辑不是另一套播放器，只是显示编辑工具和控件边界。

### 7.2 视觉语言

第一版采用“声场剧院 + 模块现场”的融合方向：

- 背景色由专辑主色生成，但必须经过对比度和饱和度限制。
- 导航与常用操作保持安静，不和歌曲内容争夺注意力。
- 播放页只保留一个主要动态焦点。
- 模块边框、网格和插件面板只在舞台编辑中出现。
- 尊重系统减少动态效果设置，并提供完全关闭实时背景和频谱的选项。

### 7.3 音轨地平线

“音轨地平线”是第一版标志性视觉，同时承担：

- 播放进度。
- 可拖动跳转。
- 预计算波形。
- 当前频谱或能量反馈。
- 已播放与未播放区分。
- 缓冲区间提示。

它不是单纯的频谱柱状图。静态波形表达整首歌曲结构，实时能量只对当前位置附近产生克制反馈。

第一版允许在无法获得预计算波形时退化为普通进度轨道，不阻塞播放。

### 7.4 QSS 与自绘边界

QSS 负责：

- 窗口、面板、导航、按钮、列表、滚动条、输入框、弹层和普通状态。
- 字体、颜色、间距、圆角和交互状态。

自绘或专用控件负责：

- 音轨地平线。
- 实时频谱。
- 专辑取色动态背景。
- 高频动效。
- 未来虚拟歌姬。

禁止通过每帧替换 QSS 来实现音频响应效果。

## 8. 网络流媒体设计

### 8.1 接口行为

第一版保留现有媒体 URL 形式，并为流接口补充：

```http
HEAD /media/stream/{musicId}
GET  /media/stream/{musicId}
GET  /media/stream/{musicId}
Range: bytes={start}-{end}
```

响应需要正确提供：

- `Content-Type`
- `Content-Length`
- `Accept-Ranges: bytes`
- `Content-Range`
- `ETag`
- `Last-Modified`
- `Content-Disposition: inline`

合法 Range 返回 `206`，无法满足的 Range 返回 `416`。无 Range 的 GET 返回完整内容，但仍以文件流方式发送。

### 8.2 音质策略

第一版默认策略：

- 本地文件：直接播放源文件。
- 局域网：默认原始音质直传。
- 公网：允许用户手动选择原始、高品质或省流量。
- 自动档位可以先根据配置和连接类型在切歌时决定，不要求播放中途切流。

具体转码编码和参数在实现规划前通过目标设备兼容性验证确定，本设计不预先锁死编码。

### 8.3 缓存与预取

- 客户端缓存媒体描述、封面和歌词。
- 音频缓存按 `mediaId + versionTag + qualityProfile` 区分。
- 下一首预取只读取小段头部数据或建立连接，不下载完整文件。
- 用户切换队列或音质档位后取消无用预取。
- 服务端不把完整音频读入内存。
- 手机临时节点只提供原始文件直传，不执行实时转码。

## 9. 数据流

### 9.1 本地播放

```text
用户双击歌曲
  → Playback Coordinator 更新 PlaybackQueue
  → Media Source Resolver 生成本地 PlayableMedia
  → VLC Adapter 打开文件
  → VLC 事件更新 PlaybackState
  → UI、歌词和历史订阅状态
  → PCM 回调写入 Analysis Bus
  → 音轨地平线消费分析帧
```

### 9.2 网络播放

```text
用户双击服务器歌曲
  → Resolver 获取媒体描述和鉴权播放 URL
  → VLC 发起 GET/Range
  → 服务端验证权限与 musicId
  → Stream Service 返回文件区间
  → VLC 缓冲并播放
  → 缓冲/错误事件传回 Playback Coordinator
  → UI 展示缓冲或可执行的恢复操作
```

### 9.3 UI 插件主题更新

```text
用户切换主题
  → Theme Context 创建新 ThemeSnapshot
  → 宿主生成并应用 QSS
  → 自绘控件读取新令牌并重绘
  → UI Plugin Host 广播主题变化
  → 插件控件在同一更新周期刷新
```

## 10. 状态与错误处理

统一播放状态：

```text
Idle
Resolving
Opening
Buffering
Playing
Paused
Ended
Failed
```

错误分类：

- `SourceUnavailable`：文件不存在或服务器无此媒体。
- `Unauthorized`：登录失效或没有访问权限。
- `NetworkInterrupted`：连接中断或超时。
- `RangeUnsupported`：服务端不支持跳转读取。
- `CodecUnsupported`：当前 VLC 构建无法解码。
- `OutputUnavailable`：音频输出设备断开。
- `PluginFailure`：插件初始化、主题或分析消费失败。
- `UnknownPlaybackError`：无法归类的 VLC 错误。

恢复策略：

- 网络短暂中断：保留队列和位置，在有限次数内重新打开相同档位。
- 原档位持续失败：提示用户选择较低音质，不静默改变用户设置。
- 输出设备断开：暂停播放并提示选择新设备；用户允许时可回退系统默认设备。
- Range 不支持：允许从头播放，但禁用不可靠的远距离拖动并显示原因。
- 插件失败：卸载或旁路插件，不停止基础播放。
- 媒体失败：保留错误项并允许重试，不自动无限跳过整个队列。

## 11. 性能与资源约束

- PCM 回调不得进行文件、网络或 UI 操作。
- Analysis Bus 使用固定上限缓冲；消费者落后时丢弃旧帧。
- 实时可视化使用固定刷新上限，并在窗口隐藏、最小化或系统省电时降频。
- 动态背景使用降采样封面和缓存色板。
- 网络发送使用文件区间流，不将音频完整载入内存。
- 预取任务可取消，并受并发和总缓存上限约束。
- 插件声明资源等级；宿主可以关闭高耗能分析或动画能力。

第一版先采集启动、开播、缓冲、跳转、切歌和分析线程耗时基线，再根据实测制定数值阈值。

## 12. 安全边界

- 本地播放不要求登录。
- 网络媒体 URL 必须经过现有认证边界或使用短期播放凭据。
- 路径由服务端根据 `musicId` 解析，客户端不能提交任意服务器文件路径。
- Range 参数必须校验并限制在文件长度内。
- 插件只获得声明过的宿主能力。
- 音频分析接口只提供 PCM 特征或受控数据块，不暴露宿主任意内存。
- 第一版不自动把局域网服务暴露到公网。

## 13. 兼容与迁移

- 保留当前 `Music`、`PlaybackQueue` 和插件运行时，逐步把新职责移入明确模块。
- 现有 `stream_url` 继续可用，新增媒体字段保持可选。
- 旧插件没有主题声明时使用兼容容器，不立即拒绝加载。
- 当前 QSS 先映射为第一版令牌，再逐页清理硬编码样式。
- 现有播放页面通过 Playback Coordinator 迁移，避免各页面直接操作 VLC。

## 14. 测试策略

### 14.1 单元测试

- 播放状态转换。
- PlaybackQueue 与下一首准备。
- Range 解析和边界校验。
- MediaDescriptor/PlayableMedia 映射。
- ThemeSnapshot 生成与令牌回退。
- Analysis Bus 有界缓冲和慢消费者处理。
- 插件能力与主题版本兼容判断。

### 14.2 集成测试

- VLC 本地播放、暂停、跳转、结束和切歌。
- VLC 通过 Fastify Range 接口播放和跳转。
- 网络断开后保留位置并恢复。
- 输出设备断开与重新选择。
- 开启/关闭 PCM 分析不改变播放结果。
- 主题切换同步更新宿主和示例 UI 插件。
- 插件抛出异常后基础播放继续。

### 14.3 格式与设备矩阵

- MP3、FLAC、WAV、AAC/M4A、Ogg。
- 不同采样率、位深和声道组合。
- Windows 默认声卡、USB 声卡、HDMI 和蓝牙输出。
- 本地文件、局域网服务器和公网服务器。
- 正常网络、限速、高延迟、断线和不支持 Range 的兼容服务。

### 14.4 视觉验证

- 明暗主题。
- 100%、125%、150% 和 200% 缩放。
- 最小支持窗口和全屏。
- 长标题、缺失封面、缺失歌词和空曲库。
- 减少动态效果和关闭可视化。
- 插件控件在不同插槽与尺寸下的布局。

## 15. 第一版验收标准

第一版完成时必须满足：

- 无服务器情况下可以导入并稳定播放本地音乐。
- 局域网媒体支持 Range、跳转和断线后的可理解恢复。
- 播放 UI 不再依赖 250ms 轮询作为唯一状态来源。
- VLC 错误、缓冲和输出设备状态可被 UI 使用。
- 用户可以选择并持久化音频输出设备。
- 下一首准备机制不会下载完整文件或阻塞当前播放。
- 音轨地平线同时表达进度、波形和实时能量，并可退化为普通进度条。
- 核心页面使用统一设计令牌和 QSS。
- 至少一个 UI 插件能够继承主题并贡献可布局控件。
- 插件或分析模块失败不会中断基础播放。
- 家庭云和 KTV 可以通过稳定媒体、终端与能力接口继续扩展，无需直接访问 VLC 或宿主私有 UI。

## 16. 后续迭代

第一版之后按独立设计继续：

1. 家庭云身份、成员、设备、权限和同步。
2. 家庭 KTV 房间、点歌终端、MV、麦克风与评分。
3. 公网远程接入和邀请插件。
4. 多设备时钟同步。
5. 完整舞台编辑器、主题包和插件分发。
6. 虚拟歌姬角色、美术资源和 AI 动作包生产线。

这些后续能力复用本设计中的 `PlayableMedia`、Playback Coordinator、Analysis Bus、Theme Context 和 Widget Contribution 契约。
