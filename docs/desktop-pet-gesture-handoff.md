# 桌宠待机小动作 · 接入交接文档

> 2026-09-23 更新：本文所述“尚未接入”的触发工作现已完成。当前行为、随机规则、
> 三边收起和顶部裁帧来源见 [随机待机与贴边收起](desktop-pet-idle-and-edges.md)。
> 下文保留为素材生产与接入前的交接记录。

> 面向读者：接手「把 12 条小动作接进主程序」的人（原计划交给 ChatGPT）。
> 素材生产、数据登记、测试基线**都已经做完**。这份文档只讲**还剩什么没接、怎么接、哪里有坑**。
> 日期：2026-09-22 ｜ 相关计划：`docs/superpowers/plans/2026-09-11-desktop-pet.md`

---

## 0. 一句话现状

12 条小动作（动画 WebP）已经**装盘、注册、进 qrc、进 manifest、被测试覆盖**，
唯独**没有任何东西会触发它们** —— 桌宠在真实运行中永远不会播放这些动作。
剩下要做的就一件事：**决定什么时候播放哪一条**。

已经完成、**请不要重做**的部分：

| 层 | 位置 | 状态 |
| --- | --- | --- |
| 素材 | `plugins/desktop_pet/assets/generated/ai-video/*.webp` | 12 条 8-bit alpha 动画 WebP，已装机 |
| 资源 | `plugins/desktop_pet/desktoppet.qrc` | `anim/<stem>.webp` 12 条 alias 已加 |
| 数据 | `assets/generated/ai-video/manifest.json` | `clips` 里 12 条 `gesture: true` / `playsOnce: true`，中文说明齐 |
| 枚举 | `petanimation.h` | `Action` 已含 12 个手势（`Peek`…`PeekSideRight`） |
| 注册 | `petanimation.cpp` | `allGestures()` / `clipName()` / `clipPlaysOnce()` / `profileFor()` 四处都已含 12 条 |
| 运行期 | `desktoppetwindow.cpp` `perform()` | hold 与台词两个 switch 已含 12 条 —— **但代码注释明写「尚未接任何触发」** |
| 测试 | `tests/plugin_runtime/tst_desktoppet.cpp` | 断言 `allGestures().size() == 12`；资产守卫覆盖全部 12 条 |

**测试基线（必须保持）**：`41 passed / 0 failed / 2 skipped`
（构建树 `build/pet-release/`，跑法见第 4 节。）

---

## 1. 12 条动作对照表

拍完编号 = `act-NN`；`stem` = 枚举词干，也是 `:/desktop_pet/anim/<stem>.webp` 里的名字。

| Action 枚举 | stem | 帧 | 画布 | 这条里她的站立高 | 落点姿势 | 备注 |
| --- | --- | --- | --- | --- | --- | --- |
| `Peek` | `peek` | 121 | 291×320 | 302 | **趴着探头** | 末 12 帧高恒定 512（原生），停在俯身探头 |
| `SitIdle` | `sit-idle` | 109 | 303×320 | 302 | **抱膝坐** | 唯一 109 帧的（尾部 12 帧死帧已裁） |
| `Nod` | `nod` | 121 | 235×320 | 302 | 站姿 | 安全，可直接接 idle |
| `Stretch` | `stretch` | 121 | 246×320 | 302 | 站姿 | 安全 |
| `Yawn` | `yawn` | 121 | 255×320 | 302 | 站姿 | 安全 |
| `Think` | `think` | 121 | 238×320 | 302 | 站姿 | 安全 |
| `Startled` | `startled` | 121 | 256×320 | 302 | **半蹲** | 落点略蹲（原生 1092），是设计不是缺陷 |
| `Cheer` | `cheer` | 121 | 236×320 | **279** | 站姿 | 站立高比其他条小 8% |
| `Stomp` | `stomp` | 121 | 246×320 | **295** | 站姿 | 小 2.2% |
| `Tumble` | `tumble` | 121 | 273×320 | **299** | **摔坐在地** | 小 0.9% |
| `PeekSideLeft` | `peek-side-left` | 121 | 111×320 | （斜探出姿势）265 | 保持探头 | **必须贴屏幕左缘** |
| `PeekSideRight` | `peek-side-right` | 121 | 111×320 | （同上，镜像）265 | 保持探头 | **必须贴屏幕右缘** |

Manifest 里的中文名（菜单可以直接用）：趴下探头 / 坐下 / 跟着点头 / 伸懒腰 / 打哈欠 /
歪头困惑 / 被吓一跳 / 原地欢呼 / 生气跺脚 / 摔倒坐地摸头 / 从左边框探头 / 从右边框探头。

---

## 2. 必须先知道的四条硬约束

### 2.1 画布约定：她的「大小」由画布比例决定，不是由素材内容决定

桌面宠把拿到的画布按 `m_size × m_size` **等比适配**后画出来
（`desktoppetwindow.cpp` 的 `drawFrame()`）：

```cpp
const QSizeF fitted = QSizeF(warped.size()).scaled(QSize(m_size, m_size), Qt::KeepAspectRatio);
const QRectF target(-fitted.width() / 2.0, -fitted.height(), fitted.width(), fitted.height());
```

- 画布高恒为 **320**，且高是长边 → 缩完高度正好 = `m_size`。
- 画的位置：**水平居中**在 `width()/2`，**底边**落在 `height() - 25`（地面线）。
- 窗口尺寸 = `(m_size + 80) × (m_size + 112)`（`setPetSize()`）。左右各留 40px 余量。

**推论**：如果哪条素材的站立高度不是 302，她在那条里就会比其他条矮一点。
`cheer` 是 279（**矮 8%，肉眼能看出来**），`stomp` 295，`tumble` 299。
原因不是抠像出错，是画布预算：全批共用 `s = 302/1156 = 0.26125` 要求抠像画布高 ≤ 1225，
`cheer` 的弹跳幅度把画布高推到 1328，`s` 被夹到 0.2410。这是有意的取舍，**别当成 bug 去"修"**。

### 2.2 12 条全部是「播一次就停」

`clipPlaysOnce()` 对这 12 条全部返回 `true`。运行期表现为：播完停在**末帧**不动，
靠 `perform()` 给的 **hold** 维持（`syncClip()` 里用 `QMovie::frameChanged` 在末帧
`setPaused(true)`，把 `m_clipSettled` 置真）。

**hold 的时长必须按 48 ms/帧估，不能按帧数 ÷ 24 fps。**
实测：QMovie 推进动画 WebP 会被系统定时器粒度向上取整到约 **48 ms/帧 ≈ 20.8 fps**
（manifest 的 `playbackRateCaveat` 有原始测量）。所以：

- 121 帧 → **5.81 s** 实际播放时长（不是 5.04 s）
- 109 帧（sit-idle）→ **5.23 s**
- 当前 `kGestureSeconds = 6.4` = 5.81 s 播放 + 约 0.6 s 停住。**这个值是对的，别改成 5.2。**

### 2.3 三条的落点不是站姿 —— 这是接入最难看的一处接缝

`peek` 末帧趴着、`sit-idle` 末帧抱膝坐、`tumble` 末帧摔坐在地上。
另外 `startled` 落点是半蹲。如果让它们播完直接回到 `Idle`（站姿），
屏幕上就是**「坐着 → 站着」的一帧瞬移**。

这条 `perform()` 的注释里也写了，意思是：**这是设计问题，不是 bug**，三个选项：

1. **加长 hold** —— 最省事。让坐姿多停一会儿，瞬移至少不显得像"卡了一下"。
2. **写一条「站起来」的桥接动作** —— 要新生成素材，成本最高，但只有这条路能真正消除接缝。
3. **只在站姿落点的动作后面接** —— 即 `peek` / `sit-idle` / `tumble` 只作为一段长待机的**结尾**
   （之后直接进 `Sleep` 或等用户交互），不接回 `Idle`。

选哪个是产品决定，不是技术决定。**别默默选 1 然后当它不存在。**

### 2.4 侧边探头必须贴屏幕边，否则会变成「飘在半空的半身像」

`peek-side-left` 的画布是 **111×320**：她的身体**被画布左缘切掉**，
画布里只有头和上半身，左缘就是她的身体缘。这是**故意的构图**，不是缺陷。

但 `drawFrame()` 把画布**水平居中**画在 `width()/2`，所以照常播放的结果是：
一个半身像浮在窗口正中间，看起来像被切了头而不是"从屏幕边探出来"。

要看起来对，必须让**画布左缘贴住屏幕左缘**：

```
fitted.width() = m_size * 111 / 320
窗口 x 需要 = area.left() - (width()/2 - fitted.width()/2)
```

`peek-side-right` 同理，画布**右缘**贴屏幕右缘。

还要一并决定（原文没做）：

- **她本来站在屏幕中间，怎么"走到"边缘去？** 瞬移、复用 `WalkLeft/Right`、
  还是只在她**本来就已经贴着**那侧边缘时才有资格触发？**最后一个风险最低**，建议先做这个。
- `keepOnScreen()` 会把窗口夹回屏内。贴边时窗口必然要**部分出屏**
  （左贴边时 `x` 是负的），所以贴边期间要么绕开 `keepOnScreen()`，要么加一个"允许出屏"的标记。
- 镜像那一对的画布现在是 **111 vs 111**（完全同宽）。早先差过 4px（111/115），
  根因是 `build_clips.py` 的裁剪框"左/上夹进源图边界、右/下不夹"，**已修**。
  所以两侧贴边偏移量的计算公式可以直接共用同一个宽度。

---

## 3. 要写的代码：三个接入点

> **架构纪律（`docs/execution-baseline.md` 是最高效力文档）**：
> 手势**必须**走既有的 `perform() → Animation::interact() → syncClip()` 链路，
> **不要**自己 `new QMovie`、不要另开一套播放/缓存。
> 也**不要**让 12 条 clip 常驻内存（单条解码约 25 MB，`syncClip()` 已经保证只留当前那条）。

### 3.1 菜单入口 —— `desktoppetwindow.cpp` `buildMenu()`（约 771–797 行）

现有菜单是手写的一串 `menu.addAction(...)`。建议加一个子菜单，**遍历 `allGestures()` 生成**，
而不是再手抄 12 行 —— 手抄会和枚举脱钩：

```cpp
QMenu* gestures = menu.addMenu(QStringLiteral("小动作"));
for (const DesktopPet::Action gesture : DesktopPet::allGestures()) {
    // 侧边探头两条不能直接 perform()，要走贴边模式（见 3.3）
    gestures->addAction(gestureMenuLabel(gesture), this, [this, gesture] {
        triggerGesture(gesture);
    });
}
```

菜单文案建议（`Action` → 中文）：

| Action | 菜单文案 |
| --- | --- |
| `Peek` | 探头张望 |
| `SitIdle` | 坐下 |
| `Nod` | 点点头 |
| `Stretch` | 伸个懒腰 |
| `Yawn` | 打个哈欠 |
| `Think` | 歪头困惑 |
| `Startled` | 吓一跳 |
| `Cheer` | 欢呼一下 |
| `Stomp` | 跺跺脚 |
| `Tumble` | 摔一跤 |
| `PeekSideLeft` | 从左边探出头 |
| `PeekSideRight` | 从右边探出头 |

### 3.2 待机轮播 —— 挂钩在「空闲多久」上

**先看清现有状态机**（`petanimation.cpp` `Animation::action()`）：

```cpp
if (m_dragging) return Action::Drag;
if (m_clock < m_overrideUntil) return m_override;      // perform() 的 override
if (m_playing && m_danceEnabled) return Action::Dance;
if (!m_playing && m_idleTime >= 60) return Action::Sleep;
return Action::Idle;
```

`m_idleTime` 就是那个"多久没被打扰"的时钟，它已经在 `advance()` 里累计，
并被 `interact()` / `cancelInteract()` / `setDragging()` 重置。

**推荐做法**：给 `Animation` 加一个只读访问器（例如 `double idleSeconds() const { return m_idleTime; }`），
在 `DesktopPetWindow::tick()` 里判断 —— 这样和 `Sleep` 用的是**同一个**"待机"定义，
不会出现两套互相矛盾的空闲计时。

约束（都要满足才允许抽一条）：

- 当前 `action() == Action::Idle`（不是 Dance / Drag / Sleep / 任何 override）；
- `idleSeconds()` 落在某个区间（建议 **20–45 秒**）—— 早于 20 秒她刚被打扰过，晚于 60 秒她已经睡了；
- 没有聊天窗口打开、不在拖拽；
- 抽出后**重置空闲计时**（`m_animation.interact(gesture, kGestureSeconds)` 本身就会重置，够了）。

**随机挑一条的注意事项**：
`peek` / `sit-idle` / `tumble` 属于 2.3 说的"非站姿落点"，如果走随机轮播，
建议给它们更长的 hold，或者干脆第一版先不进轮播、只在菜单里暴露。

### 3.3 侧边探头的贴边模式

需要一小段"贴着屏幕边播放"的逻辑，建议在 `DesktopPetWindow` 里加一个私有成员
（例如 `QPoint m_positionBeforeEdgePeek;` + `bool m_edgePeeking = false;`）：

1. 记下当前窗口位置；
2. 按 2.4 的公式把窗口移到目标边缘（临时关掉 `keepOnScreen()` 的夹取）；
3. `perform(Action::PeekSideLeft / PeekSideRight)`；
4. 播放结束（`m_clipSettled` 且 hold 到期）后把窗口挪回原位。

**或者更简单、风险更低的版本**：
只有当窗口**此刻本来就贴着**屏幕左/右边缘（`x() <= area.left()` / `x() >= area.right()-width()+1`）
时，才有资格抽中对应的侧边探头 —— 不需要移窗，也就不需要"还原位置"这套状态。
**建议第一版就这么做。**

---

## 4. 怎么编译与验收

### 编译（**脚本必须 `source`，不能 `bash`**）

```bash
cd /d/workspace/Qt/QtMusic
. build/pet-release/_ninja.sh QtMusicDesktopPetTest
```

> 沙箱会把子 bash 路由到被拉黑的 `wsl.exe`，`bash _ninja.sh` 会**静默失败**
> （只吐 16 字节 UTF-16 的"拒绝访问。"、**退出码 0**），极易误判成"构建成功、无工作可做"。
> 必须用 `. script.sh` 形式在当前 shell 里执行。

> 改了 `petanimation.h` 这类头文件后，如果构建显示"无工作可做"、程序行为纹丝不动，
> 用 `ninja -t deps <某个.obj>` 查一下；输出 `#deps 0` 说明这个对象被污染了
> （历史上是被手工 `cl.exe` 编译写进构建树导致的），删掉该 `.obj` 让它重编。

### 跑测试（**GUI 子系统，stdout 接不上，必须落文件**）

```bash
cd /d/workspace/Qt/QtMusic/build/pet-release
./QtMusicDesktopPetTest.exe -o "D:/workspace/Qt/QtMusic/build/pet-release/pet_test.log,txt"
tail -5 pet_test.log
```

（`-o` 的路径必须是 **Windows 形式** `D:/...`；用 `/d/...` 会报 `Unable to open file for logging`。）

**基线：`41 passed, 0 failed, 2 skipped`。改完不能少。**

### 建议补的测试

1. **落点真的停住了**：触发任一手势后，`clipSettled()` 必须在 hold 结束前变成 `true`
   —— 这证明它真的停在末帧，而不是被 hold 打断在半途。
2. **侧边探头贴边**：断言窗口几何使得"画布贴边侧 == 屏幕边"，容差 ±1px。
3. **轮播不会打断播放**：音乐在播（`action() == Dance`）时，轮播一条都不许抽出来。

### 桌宠视觉验收

日常测试只做断言。将 `QTMUSIC_PET_REVIEW_DIR` 指向单独的测试目录后，运行
`renderReviewArtifacts()` 可以查看动作与表情预览。需要逐帧核对时，额外设置
`QTMUSIC_PET_EXPORT_FRAMES=1`。复查结束后清除这两个环境变量，防止下次测试继续写入序列帧。

---

## 5. 明确不要做的事

- **不要新增第二套播放 / 缓存 / 下载 / 资料库 / 插件装载链路**（`docs/execution-baseline.md`）。
  手势必须复用 `perform()` → `Animation::interact()` → `syncClip()`。
- **不要把 12 条 clip 改成常驻内存。** 单条解码约 25 MB。
- **不要改已上线的 11 条 clip 的 manifest 条目**（`write_manifest_gestures.py` 的断言会拦）。
- **不要为了让 `cheer` 的站立高度变回 302 去改素材或改 `s` 公式** —— 那是 2.1 的取舍。
- CTest 里有架构守卫（禁旧 WebSocket 登录、明文令牌、未认证歌单/收藏/站内信接口回流）。
  **变红是有意设计，不要绕过。**

---

## 6. 素材与数据的出处（要查证时看这些）

| 内容 | 路径 |
| --- | --- |
| 拍摄单（提示词、风险、帧预算） | `build/pet-video/batch6/shots.json` |
| 编码报告（画布 / s / 站立高 / 每条的结论） | `build/pet-video/batch6/clips_report.json` |
| 原片触边权威判据 | `build/pet-video/batch6/edge_probe.json` |
| 原片包围盒轨迹 | `build/pet-video/batch6/raw_bbox.json` |
| 评审页（生成原样的对照页） | `build/pet-video/batch6/review/batch6-review.html` |
| 编码 / 闸门脚本 | `build/pet-video/batch6/build_clips.py` |
| 装机脚本 | `build/pet-video/batch6/install_webp.py` |
| manifest 写入脚本（幂等，带断言） | `build/pet-video/batch6/write_manifest_gestures.py` |
| 方法论（可复用） | 技能 `ai-video-to-alpha-sprite` |

---

## 7. 已知未解决

1. **`cheer` 站立矮 8%**：要和 idle 并排看不出尺寸跳的话，只能重生成一个幅度更小的版本，
   或者接受。现在选择的是接受（弹跳幅度与画布预算不可兼得）。
2. **三条非站姿落点的接缝**（2.3）：未解决，是设计问题。
3. **侧边探头的"走到边缘"**：未做。第一版建议只在她本来就贴边时触发。
4. **`startled` 落点是半蹲**：比其他"站姿落点"多一点点回 idle 的跳变，量比 1 小得多，
   但要心里有数。

---

*这份文档是 `docs/desktop-pet-gesture-handoff.md`。注意 `docs/` 下部分文件未被 git 跟踪
（`git ls-files docs/` 可以确认），改动前自己先留一份副本。*
