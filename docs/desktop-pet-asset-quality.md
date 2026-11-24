# 桌宠素材质量与收尾（2026-09-28）

本版视频素材和收尾已按用户要求恢复使用；后续统一画风重绘试验已停用。
当前映射见[恢复说明](desktop-pet-video-restored.md)。

本轮抽查全部 24 条原有 WebP 的首、中、末帧，再逐帧检查跳舞入场和循环。
审片图与编码报告在 `build/pet-quality-20260928/`；源素材保留，筛选不涉及用户数据。

| 素材 | 发现的问题 | 处理 |
| --- | --- | --- |
| dance-in | 第 14、17 帧面部和衣袖模糊 | 分别用原片第 13、16 帧替换 |
| dance-loop | 第 17、37、39、40 帧重影或轮廓模糊 | 分别用第 16、36、38、41 帧替换 |
| eat | 咀嚼画面可用，缺少拿出和收起餐具，程序还会在 2.5 秒截断 | 新绘六格收餐具图，反序用于拿起餐具；原咀嚼片只播一次 |
| sit-idle | 坐下后直接切回站立 | 新绘松手、撑地、蹲起、站好的收尾 |
| tumble | 摔坐后直接切回站立 | 新绘收腿、撑地、起身、整理裙摆的收尾 |
| 左右/下探头 | 先前已修正眼距，当前可用 | 保留 |
| dance-end、drag、pet、sing、sleep、walk、其余待机动作 | 抽样未发现需要整段淘汰的严重画面问题 | 保留，不把风格差异一律当作坏素材 |

跳舞原始副本在 `assets/generated/ai-video/recovery/dance-*-source.webp`，不编入 qrc。
替换只短暂保持清楚的邻帧，最长约 84 毫秒；不反转舞蹈，不改变循环端点或原始总时长
（入场 1208 ms、循环 2167 ms）。`scripts/refine_pet_dance.py` 可重复构建，避免累计修改。
原片中其余轻微运动模糊仍保留；本轮不是重生成整段舞蹈。

## 新绘资源

使用原生 imagegen 内置工具，参考当前动作末帧及 `assets/idle.png` 第一格。
三张原始透明 RGBA 图保存在 `plugins/desktop_pet/assets/generated/ai-video/recovery/`：

- `eat-return-sheet.png`：六格收餐具。
- `sit-return-sheet.png`：六格起身。
- `tumble-return-sheet.png`：六格摔倒后起身。

这些是六个实际绘制的姿势，不是光流补帧或用淡出代替动作。输出由 FFmpeg 切格、缩放、
无损封装为 `eat-entry.webp`、`eat-return.webp`、`sit-return.webp`、`tumble-return.webp`。
全都保留透明通道、320 高画布，收尾每格 200 ms，拿餐具每格 160 ms。
坐下收尾第 4 格尾鳍原画越过格线 3 像素，封装时扩大取样并左移 5 输出像素，
第 5 格排除相邻尾鳍残片；不截尾，也不将残片带到下一帧。自动验收检查四周没有可见触边像素。
采用关键帧动画质感，流畅度与原来的 24 fps 视频不同；后续可沿这套动作继续增加中间画。
可运行 `scripts/prepare_pet_recovery.ps1` 重新封装，不需要再次调用模型。

生成提示词的共通约束：1536×1024、3 列 × 2 行等分 512×512；透明背景；同一蓝发鲸鱼女仆；
保持帽子、围裙、尾巴、自然眼距、固定镜头和人物比例；完整身体、脚底基线固定；
清晰动漫线稿，无背景、文字、网格、拖影、光流、重叠四肢或淡出。
每组的动作提示如下（逐格从左到右，从上到下）：

1. **Eat recovery**: Finish the bite with bowl at chest and chopsticks near mouth;
   swallow and lower chopsticks toward bowl; open eyes and lower bowl to apron waist;
   lower bowl beside right hip; put bowl and utensils away behind hip;
   relax both hands beside skirt in neutral standing. Reverse only this prop-handling
   sequence for the entrance; never reverse chewing footage.
2. **Seated recovery**: Seated knees raised hugged with arms, opens eyes; release hug
   and place hands beside hips; lean forward onto feet into low crouch;
   push up with hands on bent knees; straighten knees lowering hands;
   fully upright neutral standing. Keep space above seated head for the rise.
3. **Tumble recovery**: Seated with legs extended and hand on forehead;
   lower hand to ground and draw feet closer; lean forward into crouch;
   push up with hands on knees; straighten and brush skirt;
   relaxed standing with hands by sides. Draw distinct intermediate poses.

## 播放行为

`clipEntryName()` 和 `clipReturnName()` 分别声明可选入场和收尾资源。
吃饭执行「站立 → 拿餐具 → 原咀嚼片 → 收餐具 → 站立」；坐下和摔倒执行
「原片 → 新绘起身 → 站立」。主片末帧不会回卷，收尾末帧停住后才交还待机/音乐动作。

所有单次动作按实际 QMovie 播放完成延长交互，包括解码和系统计时器延迟。
`clipSettled()` 现在对这三种动作表示收尾也已经结束。
用户再点同一动作会从入场重新播放，其他交互/拖拽/贴边可立即打断，旧片的回调不能恢复过期动作。
同一时间只保留当前动作所需片段，不预解码所有资源。

自动回归覆盖完整入场/主体/收尾、极短请求时长、末帧验证、重复播放、交互打断、贴边取消；
并保留原有舞蹈、睡眠、闲置心跳、聊天和插件加载测试。
