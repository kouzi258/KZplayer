# 桌宠素材修复工作流

> 2026-10-28：用户选择继续使用完整原版，只有摸头反馈采用最新即梦点头视频。`cute-v2` 与 `repair-v1` 保留作候选归档，不接入整套正式资源。下面的精修流程是历史实验记录。

## 当前摸头视频导入

`import_video.py` 仅处理用户已有的绿幕视频，不调用生成接口。它保留每个源帧和原时间戳，输出固定画布的透明 WebP，并逐帧检查透明通道与时长。输出目录必须是新目录。

```powershell
python tools/pet_asset_workflow/import_video.py --source 'path/to/jimeng-video.mp4' --output 'build/pet-touch/import-new' --crop 320 60 960 715
```

此裁剪范围针对本次已检查的 1280×720 视频，其他视频应重新检查角色范围。当前资源与来源记录见 [摸头素材说明](../../plugins/desktop_pet/assets/generated/jimeng-pet-20261027/README.md)。运行导入脚本不会自行修改 qrc 或正式资源清单。

## 历史精修实验

当前试片为原 `nod.webp` 的 121 帧、5.042 秒动作。已用原生 imagegen 精修第 0、40、120 帧，并完成本地传播、透明动画打包和对照预览。**这是候选素材，尚未通过动作审片，没有替换正式资源。**

流程：原动画拆帧 → 人物参考 + 原动作关键帧 → imagegen 精修 → 透明边界等比对齐 → EbSynth 引导传播 → 可选运动补偿平滑 → WebP 与逐帧对照 → 审片后才接入桌宠。

## 已保存的素材

- `plugins/desktop_pet/assets/generated/repair-v1/inputs/`：原始参考和抽取帧。
- `plugins/desktop_pet/assets/generated/repair-v1/keyframes/`：3 张精修母图及完整 `.prompt.txt`。
- 同目录上一级的 `provenance.json`：来源、输入输出哈希、生成工具与审片状态。
- `plugins/desktop_pet/assets/generated/repair-v1/preview/`：本轮关键帧对照、动画候选及质量报告。
- `build/pet-repair-20261027/nod/`：可重建的原帧、配准帧、传播帧、日志、交互审片页面。

母图通过 Codex 原生 imagegen 生成，背景为真实透明。脚本没有内置图片 API 调用，不会在重跑时重新生成母图。要改画风或补关键帧，先使用 imagegen 编辑对应原帧，并同时提供已经选定的母图作为风格参考；保存新版本及提示词，再执行 `import-key`。

## 一键运行

在仓库根目录使用 PowerShell。依赖 Python、Pillow、NumPy、OpenCV；首次构建 EbSynth 还需要 MSVC C++ 工具及 Windows SDK，并下载固定版本的开源源码。

```powershell
python -m pip install -r tools/pet_asset_workflow/requirements.txt
./tools/pet_asset_workflow/run-pilot.ps1 -Python python
python tools/pet_asset_workflow/test_workflow.py
```

本机已完成依赖检查和 EbSynth 编译，可直接运行。自定义 Python 时传解释器绝对路径。`setup-ebsynth.ps1` 支持 `-VcToolsPath` 和 `-WindowsSdkPath` 覆盖自动发现。

默认路径下已存在的传播帧会复用。修改关键帧后使用 `run-pilot.ps1 -Fresh`，明确重建该工作目录的派生帧；母图与原动画保留。更换源动画必须使用新的工作目录，避免混用旧缓存。

## 分步骤或扩展其他动作

```powershell
$job = 'build/pet-repair-20261027/another-action'
python tools/pet_asset_workflow/workflow.py prepare --work $job --source path/to/action.webp
python tools/pet_asset_workflow/workflow.py import-key --work $job --frame 0 --image path/to/key-master.png
# 每个明显的表情/姿态变化都应补关键帧，再传播。
python tools/pet_asset_workflow/workflow.py propagate --work $job --ebsynth build/pet-repair-20261027/ebsynth-core/ebsynth.exe --threads 4
python tools/pet_asset_workflow/workflow.py pack --work $job
python tools/pet_asset_workflow/workflow.py review --work $job
# 可选的颜色稳定实验；保留原始传播结果供比较。
python tools/pet_asset_workflow/workflow.py stabilize --work $job
python tools/pet_asset_workflow/workflow.py pack --work $job --sequence stable-frames
python tools/pet_asset_workflow/workflow.py review --work $job --sequence stable-frames
python tools/pet_asset_workflow/workflow.py export-preview --work $job --destination path/to/review-only-assets
```

先快速试验可给 `propagate` 加 `--frames 0,10,20,40`，然后 `review`；完整序列生成前，`pack` 会拒绝打包。自定义多关键帧项目使用分步命令，一键脚本固定复现本轮的三张母图。

## 实现与限制

- 使用 [EbSynth 开源核心](https://github.com/jamriska/ebsynth)，固定提交 `2f5c97c0c21a86bb7334dee61453623e6a3d41c3`，CPU 后端。源码及可执行文件哈希记录在构建目录的 `provenance.json`。它不是商业版 EbSynth 视频应用。
- OpenCV DIS 从原动画计算运动位置引导；EbSynth 使用外观、透明遮罩及位置引导，从时间上最近的母图传播。此包装脚本不等于完整的时序一致性模型。
- `stabilize` 在原动作匹配可信、两帧均不透明的区域混合上一帧颜色，减少部分闪动，但可能软化细线。它也会混合后续关键帧，因此审片必须同时看原始传播版和稳定版。
- 母图只做等比缩放、平移和透明合成。轮廓 IoU 用于提示对齐程度，不代表人物或画风通过验收。
- WebP 保留输入时长和透明通道。当前使用无损、逐帧关键帧编码来规避小图增量编码的透明度问题；文件偏大，仅作为审片版，接入前应单独评估编码体积、解码时间和缓存。
- `quality*.json` 检查总时长、输入时间线上各帧透明度、边缘触碰、相邻帧像素变化。原动作移动、表情变化也会触发突变提示；数值降低不能代替审美判断。
- `review*.html` 同步显示原始与候选，支持暂停、逐帧拖动、220/320/640 高度和深浅背景。用完整帧序列审查实际节奏；抽样预览只用于检查画面。

## 本轮审片结论与下一步

三张关键帧改善了线条、发色和衣服细节。自动传播版仍有脸部、裙边变软、关键帧切换时轮廓变化的问题；平滑版只能部分缓解。当前原动作第 0 帧是挥手，第 120 帧是闭眼站立，不能把此片段直接称为无缝待机循环。

下一轮优先补修挥手放下、睁闭眼切换与回到站立的中间帧，并改善局部对齐。通过动作审片后，再制作与正式待机衔接的过渡，最后更新 `desktoppet.qrc` 和 active manifest。此次没有更新这两个正式入口。

原角色和衍生素材继续保留 [NOTICE](../../plugins/desktop_pet/assets/NOTICE.md) 与相邻许可证中的署名。

## Live2D 的位置

实时 Live2D 的成本取决于网格、变形器、参数组合、纹理和遮罩等，不能仅凭“待机”断定高或低，也不能在没有实际模型时承诺占用。参见 [Live2D 性能说明](https://docs.live2d.com/en/cubism-editor-manual/performance/)。

可以先用 Live2D 制作呼吸、眨眼、头发摆动，再[离线导出图像序列](https://docs.live2d.com/en/cubism-editor-manual/exporting-images/)打包为现有动画格式。运行时无需新增 Live2D 模型计算，但仍有图片解码与缓存开销。本轮未安装 Live2D、拆层或绑定模型；当前实现是修复原动作的离线工作流。
