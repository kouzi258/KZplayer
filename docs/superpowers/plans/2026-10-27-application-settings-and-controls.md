# 软件设置入口与控制闭环 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. 本轮在用户指定的现有工作区连续实施，保留全部既有未提交修改，不另建缺少当前功能的 checkout，不提交 unrelated changes。

**Goal:** 提供真正的全局设置入口，完善助手常用控制、模块返回行为和服务器健康反馈。

**Architecture:** 复用 PlaybackSessionRuntime、ILanLibraryService、IThemeManager 和 MusicCommandRuntime。设置页属于宿主，插件仍维护自己的专用设置；所有播放操作仍通过 PlaybackCoordinator。服务器健康检查独立于业务路由，保持现有 /health 响应兼容。

**Tech Stack:** Qt 6 Widgets/C++17、CMake/CTest、Fastify/TypeScript/node:test。

**Spec:** 用户本轮要求：暂停桌宠美术，完善服务器、桌宠助手控制命令、页面交互和软件总设置入口。

## Global Constraints

- 不更改桌宠素材，不调用付费生成。
- 不引入第二套播放、数据库、服务器认证或插件装载路径。
- 保留只读恢复模式；写入失败不得显示保存成功。
- 助手只根据当轮用户明确意图开放写操作；否定、引用和假设不可授权。
- 不读取或输出真实密钥，不对现有服务器执行部署或数据修改。

## Task 1：总设置与导航

- [x] 将现有播放偏好表单提取为可复用 QWidget，保留原对话框；新增宿主 AppSettingsPage，含播放、服务器、助手与插件、外观、数据与关于。
- [x] 顶部齿轮改为“设置”，添加 Ctrl+,；插件管理从设置页进入。播放设置使用既有 preferences()/setPreferences()，显示保存结果。
- [x] 服务器页使用既有 LAN snapshot、发现、连接和同步；助手页列出可用命令并进入现有助手/桌宠/语音设置；主题使用宿主主题管理器；数据页只打开现有目录。
- [x] 修复模块嵌套返回：保存实际当前 QWidget，弱引用防止插件卸载后悬空。重复打开同一页面不污染返回路径。
- [x] 添加 Qt UI 行为测试：保存/失败反馈、只读、服务器不可用、快捷入口、紧凑尺寸截图与焦点操作。

## Task 2：助手控制

- [x] 扩充真实 catalog：next、previous、volume.set {value:0..100}、mute.set {muted:bool}、mode.set {mode:loop|random|repeat-one}、app.open {page:settings|server|assistant|downloads|plugins}、server.status。
- [x] MusicToolService 复用 transport 检查下一首/上一首，新增小型参数控制回调；音量/静音/模式回读实际 PlaybackSnapshot，页面请求由宿主执行并确认。
- [x] AssistantChatRuntime 扩展当轮中文意图门禁、修订号更新及控制结果回读；状态反馈新增音量、静音、模式与队列数量，不泄漏路径/令牌。
- [x] 在既有 parser、tools、chat 测试中覆盖参数拒绝、无当前歌曲、过期请求、否定指令和成功后的实际反馈。

## Task 3：服务器就绪检查

- [x] 深化现有 /health：存储异常/超时返回 degraded，不抛出泛化 500，也不泄漏异常详情；合并并发探测防止堆积。
- [x] 增加 /health/ready，依赖正常返回 200，不可用返回 503；/health/live 仍独立返回存活，/health 保留 200 兼容旧探针。
- [x] 新增真实路由注入测试：成功、存储拒绝/挂起、目录不可用、恢复；更新部署文档。

## Validation

- [x] 服务端 npm run typecheck、npm run check:architecture、npm test。
- [x] 构建 QtMusic 与本轮相关 Qt 测试目标；执行 parser/runtime/tools/chat、playback persistence、settings UI、LAN/plugin 回归与架构守卫。
- [x] 使用现有 Qt 工具链和截图测试验证设置页；记录构建目录、命令、测试结果与未验证的真实部署边界。

实施接口（新增字段均保持旧调用方兼容）：

```cpp
// MusicToolContext
std::function<void(const QString&, const QJsonObject&)> configurePlayback;
std::function<bool(const QString&)> openPage;
std::function<QJsonObject()> serverStatus;
```

```ts
// /health/ready 使用与 /health 相同的实际探测结果
reply.code(snapshot.ready ? 200 : 503).send(ok(snapshot));
```

完成记录：2026-10-28。使用说明与验收边界见 docs/application-settings-and-controls.md；主程序及相关插件已构建，本轮 12 组桌面检查通过，服务端 113 通过、2 跳过。
