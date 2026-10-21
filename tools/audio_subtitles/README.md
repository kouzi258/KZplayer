# 音频识别与字幕生成（独立工具）

这个工具不接入 QtMusic，也不修改播放器数据。它在本机用 faster-whisper 识别音频或视频中的人声，按时间轴生成同名 `.srt`、`.vtt`、`.lrc` 和 `.txt`。歌曲可导出 LRC，但伴奏强、混响重或多人同时演唱时，需要人工校对文字和时间。

## Windows 窗口版

1. 安装 Python 3.10 或更新版本。
2. 双击 `install_windows.bat`，它只在本目录创建 `.venv` 并安装依赖。
3. 双击 `run_windows.bat`，选文件、输出目录、模型和格式后开始识别。

默认使用 `small` 模型、CPU `int8`，无需安装系统 FFmpeg。模型首次使用会从网络下载；下载后可离线识别。`medium` 或 `large-v3` 通常更适合难辨认的人声，但速度更慢、占用更多内存。选择 `cuda` 需要可用的 NVIDIA CUDA/cuDNN 环境；不能确定时先用 CPU。

Windows 下工具默认关闭 Hugging Face 缓存的符号链接，以便普通账户无需管理员权限也能下载模型；模型缓存可能因此多占一些磁盘空间。
工具先尝试从本地缓存加载模型；只有首次使用某个模型时才连接 Hugging Face 下载。首次下载若看到 `unauthenticated requests` 提示，只表示匿名下载速度与频率限制较低，不影响继续使用，也无需把令牌写入工具。

## 命令行

在本目录运行：

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe subtitle_tool.py "D:\Music\speech.mp3" --language zh --model small
```

默认把四种文件输出到输入文件旁边。只要 SRT 和 VTT、改用另一个目录：

```powershell
.\.venv\Scripts\python.exe subtitle_tool.py "D:\Music\speech.mp3" --formats srt,vtt --output-dir "D:\Subtitles"
```

纯语音可加 `--vad` 过滤较长静音；歌曲建议先保持关闭。现有同名输出文件默认不会被覆盖，确认需要重做时加 `--overwrite`。不传文件参数会打开窗口，`--help` 查看完整参数。

LRC 使用 UTF-8 BOM 方便 Windows 文本编辑器识别编码。SRT、VTT 和 TXT 使用 UTF-8。字幕按识别出的词时间戳切成短句，LRC 使用每句起始时间；它不是逐字卡拉 OK 歌词。

运行格式与导出测试：

```powershell
python -m unittest discover -s tests -v
```

识别引擎的安装、模型与 GPU 要求见 [faster-whisper 官方文档](https://github.com/SYSTRAN/faster-whisper)。
