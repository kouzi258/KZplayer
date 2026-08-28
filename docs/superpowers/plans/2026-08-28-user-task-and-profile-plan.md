# QtMusic 阶段三实施计划

1. 建立 `UserTaskCore` 的任务类型、SQLite Store、恢复规则与单工作线程 Runtime。
2. 实现托管导入的暂存、固定目标、原子提交、检查点、取消和恢复。
3. 将 `LibraryScanController` 收缩为任务 Runtime Adapter，移除自行创建线程的逻辑。
4. 扩展 `LibraryCore` 歌单 CRUD、旧歌单只读迁移及行为测试。
5. 新增 `IPlaylistLibrary` 与 `LibraryPlaylistBridge`，让歌单插件只访问宿主能力。
6. 深化 Media Cache 的完整固定与原子导出 Interface，并由下载 Adapter 提交任务。
7. 移除正常模式独立收藏、歌单和整文件下载写路径。
8. 更新 CMake、执行基线守卫与阶段状态；只做静态检查，编译和运行由用户验收。

## 实施结果

- 2026-08-28：以上源码步骤全部落地，执行基线静态守卫通过。
- 任务恢复完成事件已提升到宿主级，重启后完成的导入仍会刷新 LibraryCore 投影并
  投递目标歌单事件。
- Cache Export 在缓存初始化失败或运行时关闭时会明确回传失败，不会遗留永久
  `Running` 任务；扫描失败事件也与下载、导入失败隔离。
- 按用户约定未执行编译、单元测试或运行调试，阶段状态保持“等待用户验收”。
