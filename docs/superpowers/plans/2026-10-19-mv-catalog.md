# MV Catalog Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**Goal:** 用小 MV 图标打开已绑定视频，自动索引软件目录 MV_Video，持久化音频与 local/Web URL 关系。

**Architecture:** 在现有 LibraryCore SQLite 数据库增加 mv_videos 表，独立 LibraryMvStore 负责索引与绑定。宿主提供 IMvLibraryService，MV 插件展示目录及绑定编辑器；歌曲行通过音乐 ID 查询绑定后调用现有播放器。扫描在工作线程执行，文件变化防抖后重扫。

**Tech Stack:** Qt 6 Widgets/Core/Sql，现有 libVLC。

**Spec:** 本聊天 2026-10-19 用户要求：小图标、自动读取软件内 MV_Video、MV 数据库表、local/Web URL、按名称优先绑定音频。

## Global Constraints

- 保留现有工作区改动；复用库数据库和 VLC，不增加运行时依赖。
- local 文件存在时优先使用，缺失时回退 Web；未匹配文件保留目录记录。
- Unicode 规范化、大小写与空格归一；完整音频文件名优先，再匹配歌手+标题、标题；同级多候选不自动绑定。
- 扫描不得覆盖手动绑定或 Web URL；删除文件保留记录并标记不可用；只读模式不写库。

### Task 1: 数据与扫描

**Files:** `library_core/librarycore.cpp`, new `library_core/librarymvstore.h/.cpp`, new `tests/library_core/tst_librarymvstore.cpp`, `CMakeLists.txt`.

**Interfaces:** `LibraryMvStore(databasePath, readOnly)`, `videos(QString*)`, `scanDirectory(QString, QString*)`, `saveBinding(MvVideo, QString*)`; `MvVideo` 包含 mvId/audioAssetId/title/localUrl/webUrl/localAvailable/manualBinding。

- [x] 新增 schema 6 的 mv_videos，外键 audio_asset_id 指向 media_assets；为音频和本地 URL 建唯一索引。
- [x] 扫描仅枚举受支持视频扩展，按上述规则匹配；事务 upsert 保留人工绑定和 Web 地址，文件存在性由读取时判断。
- [x] 添加临时目录/SQLite 测试：重复扫描不重复、中文/大小写、歧义不绑、后导入音频可重绑、Web 保留与缺失回退、只读、schema 5 升级。

```cpp
QVERIFY(store.scanDirectory(videoDirectory, &error));
QCOMPARE(store.videos(&error).first().audioAssetId, audioAssetId);
QVERIFY(store.scanDirectory(videoDirectory, &error));
QCOMPARE(store.videos(&error).size(), 1);
```

### Task 2: 宿主与插件

**Files:** new `interface/IMvLibraryService.h`, new `library_core/mvlibrarybridge.h/.cpp`, `qtmusic.cpp`, `plugins/mv_player/mvplayerplugin.*`, `plugins/mv_player/mvplayerpage.*`.

**Interfaces:** IMvLibraryService 提供目录/音频列表、保存绑定、请求刷新与 observe；桥接层持有 watcher、扫描线程及防抖 timer。

- [x] 启动创建 MV_Video（可写时），工作线程扫描，扫描完成及音频库更新时刷新；监视目录和已发现子目录。
- [x] 插件页面增加目录列表，双击播放，绑定编辑器可选择音频和编辑 local/Web URL；断开订阅后卸载。
- [x] 构建 QtMusic、QtMusicMvPlayerTest；保持无宿主目录服务的独立插件测试可用。

### Task 3: 小图标与验收

**Files:** `listitembox.*`, `commonpage.*`, `qtmusic_library.cpp`, `qtmusic.h`, `qtmusicshell.*`, `docs/mv-player.md`.

- [x] 歌曲行增加紧凑 MV 图标，绑定存在时显示，点击按 asset ID 查询当前可用 URL；播放器附近提供 MV 目录小入口。
- [x] 本地播放优先，文件缺失可用 Web；没有可播放源显示明确提示，从歌曲行切到 MV 时暂停音频。
- [x] 构建宿主，运行新扫描测试、现有库测试、MV 播放测试及命令回归；记录实际结果和目录/绑定用法。

Run: `./scripts/build_deepseek_voice.ps1 -Targets @('QtMusic','QtMusicLibraryMvStoreTest','QtMusicLibraryCoreTest','QtMusicMvPlayerTest')`。
Expected: build success；对应 CTest 全部通过。
