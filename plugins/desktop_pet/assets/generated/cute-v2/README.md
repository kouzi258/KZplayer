# 统一萌系重绘 v2

本轮针对角色设计本身重绘：修正过宽眼距、长脸、比例漂移和不够可爱的表情。全部新画稿使用 `character-master.png` 为共同角色参考。原生 imagegen 负责绘制，提示词保存在相邻 `.prompt.txt` 中。

与上一轮 `repair-v1` 的区别是允许修正脸型和眼距，原图只提供姿态意图，不再要求复制其五官位置。完整标准见 [design-spec.md](design-spec.md)。

## 查看

- [统一角色母版](character-master.png)
- [全部当前资源对照页](preview/index.html)
- [覆盖清单](coverage.json)：9 张基础动作条、6 张表情、28 段 WebP、2 段舞蹈 GIF，共 45 项。
- [自动切图检查](preview/sheet-checks.json)：透明度、独立轮廓、边缘触碰等结构检查，不能代替美术审片。
- `*-sheet.png`：各动作的全新关键姿态画稿；`archive/` 保存被修订版本。
- `preview/strips/`、`preview/stickers/`：切出的图片候选；`preview/storyboards/`：关键姿态分镜。

## 复现审片包

在仓库根目录运行：

```powershell
./tools/pet_asset_workflow/run-cute-v2.ps1 -Python python
```

脚本读取当前 qrc 资源范围，抽取旧图参考，切分已经生成的画稿，重建对照页与覆盖清单。它不会调用付费图片接口，也不会自动重绘。要重绘某张图，使用原生 imagegen，提供母版、对应提示词及必要的旧动作参考；保存新版本后重新打包。

## 画稿与动画状态

**当前优先级：先打通并验收一段完整点头视频，再继续批量动画。** 已实测原版点头为 121 帧 / 5.042 秒，新版分镜为 8 帧 / 2.8 秒，不能按相同动画质量处理。见 [连续动画制作与验收](motion-plan.md)。

`redrawn-keyposes-awaiting-review` 只说明已存在统一设计的关键姿态候选。分镜按每张 350 毫秒播放，供查看姿态，不是原来 1963 帧动画的完整修复结果，也没有保留原片节奏。镜像候选可能需要单独修正发饰和服装的左右细节。

软件正式资源入口仍使用原素材。本轮没有把少帧分镜替代正式动画。后续完整动画制作必须继续保持新母版的脸型、眼距，检查手脚运动、转身、头发和尾巴、动作衔接与节奏；不应直接用旧图高权重外观引导，把错误比例拉回结果。

角色原始署名 **ZipZipPipe**，来源与授权保留在 [NOTICE](../../NOTICE.md) 和 [LICENSE-WHALE-GIRL](../../LICENSE-WHALE-GIRL)。
