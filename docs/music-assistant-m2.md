# 音乐助手第二阶段：音乐业务命令

2026-09-21。第一阶段已按用户要求合并到原工作区，采用增量补丁保留其他开发的改动。
合并前备份：`build/assistant-merge-backup-20260921-101401/`，包含被合并文件及原工作区/暂存区补丁。
本轮不创建包含其他人工作区改动的混合提交。

## 实现内容

- `MusicCommandRuntime` 增加宿主异步执行器；每个请求拥有独立 operation 生命周期，仍只产生一个 completed。取消销毁请求对象并终止观察/网络请求，不反向撤销已提交副作用。
- `MusicToolService` 复用资料库、已配对连接和唯一播放协调器。歌曲、标签及歌单引用由宿主生成，绑定 owner 与当前服务器/账户上下文；引用只在会话内有效。
- 本地标题/作者/专辑搜索，以及服务器 `/media/search`、`/tags`、`/tags/:tagKey/music`。每页默认 20、最多 50；limit/offset 显式返回，结果不足不补造。响应最多 2 MiB，默认超时 15 秒，禁止跟随重定向并沿用证书固定。
- 播放控制新增独立 controlRevision；时间进度不会增加它，控制意图会。旧命令在提交前检查修订号，提交后等待匹配会话实际进入 Playing/Paused/Stopped。新控制意图使旧请求 superseded。
- `MusicPlaylistCommands` 的事务同时写入歌单、同步 outbox、服务器范围和 operationId 结果。相同操作重试读取原结果，不重复创建或加歌；同 ID 不同内容拒绝。
- 歌单同步读取队列时会核对助手操作的服务器/账户范围，避免同名账户在不同服务器之间串发。现有非助手队列维持原有行为。
- 反馈终端增加超时、被替代、部分完成筛选；桌宠显示可滚动复制的结构化结果。

模型网络 API 属于后续第三阶段。

## 手动验证

启用“音乐助手”，打开命令和反馈两个窗口。每条命令单独发送。以下引用需替换为当前反馈真实返回的值，不能直接使用示例文本。

```text
/help
/search {"source":"local","query":"夜晚","limit":10}
/search {"source":"server","query":"爵士","limit":10}
/tags.search {"query":"爵士"}
/tags.tracks {"tagRef":"替换为真实 tagRef","limit":10}
/track.get {"trackRef":"替换为真实 trackRef"}
/playlist.create {"name":"夜晚歌单","description":"手动测试音乐助手"}
/playlist.add {"playlistRef":"替换为真实 playlistRef","trackRefs":["替换为真实 trackRef"]}
/playlist.get {"playlistRef":"替换为真实 playlistRef"}
/play {"playlistRef":"替换为真实 playlistRef"}
/pause
/resume
/stop
```

也可以双击桌宠，在同一个聊天会话中按顺序执行。桌宠和调试插件有独立 owner，引用不跨窗口会话共享。关闭桌宠聊天后再次打开需重新查询引用。暂停或停止请发送显式命令；取消仅停止等待，不自动改变已提交的播放。

## 边界

- 本文记录 M2 交付时的边界。后续 M3 已接入模型 API、自然语言工具调用和持久聊天，见 [M3 说明](music-assistant-m3.md)。
- 标签第一版只支持一个 tagRef；多个标签的 all/any 组合尚未开放，未知字段会拒绝。
- 原有账户歌单缺少服务器来源元数据，工具不推断其归属；当前可访问本地歌单和助手在当前账户/服务器创建的歌单。不提供删除、覆盖或重命名工具。
- 搜索可以返回尚未进入本地目录的真实服务器歌曲并直接播放；为避免伪造目录修订号，加歌仅接受已投影到 LibraryCore 的资产。未同步项目明确返回 CATALOG_NOT_SYNCED，不影响同批其余项目；请刷新音乐馆后重新搜索。
- syncState=pending 表示本地提交成功，仍需现有同步器成功上传才是云端完成。数据库失败会回滚整个事务；取消不会删除已创建歌单。
- 超时反馈带 submitted 和最后观察状态。已提交的音源可能稍后打开，请用 /status 查询，不能因为超时自动重放播放命令。

## 自动验证

`QtMusicMusicToolsTest` 覆盖本地查找→建歌单→去重加歌→播放、真实状态等待、控制冲突、超时/取消、请求隔离、绑定音乐馆地址、标签结果、迟到响应、跨实例歌单去重、账户隔离及注入 outbox 故障时事务回滚。
`QtMusicPlaybackAudioOutputSwitchTest` 增加真实 PlaybackCoordinator 的控制修订号回归；原有命令、桌宠、插件和账户同步测试继续执行。

构建使用 Qt Creator 当前 Release 目录 `build/Desktop_Qt_6_9_3_MSVC2022_64bit-Release`，验证日志位于 `build/assistant-m2-reports/`。真实音乐馆联网、声卡听音及第二台设备手动验收尚未执行，自动测试中的网络使用固定协议夹具。

最终结果：Release 主程序和插件构建成功；11 个相关 CTest 目标全部通过（32.66 秒）。其中音乐工具测试 9 项通过，覆盖上述正常链路与失败场景。最终报告为 `build/assistant-m2-reports/final-tests.txt`。
