"""Run without arguments for a small desktop UI, or pass an input file for CLI use."""

from __future__ import annotations

import argparse
import queue
import sys
import threading
from pathlib import Path

from subtitle_core import FORMATS, MODELS, output_paths, transcribe


def run_gui() -> None:
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk

    root = tk.Tk()
    root.title("音频识别 · 字幕生成")
    root.geometry("760x500")
    root.minsize(640, 450)

    source = tk.StringVar()
    output_dir = tk.StringVar()
    model = tk.StringVar(value="small")
    language = tk.StringVar(value="auto")
    device = tk.StringVar(value="cpu")
    vad = tk.BooleanVar(value=False)
    formats = {name: tk.BooleanVar(value=True) for name in FORMATS}
    events: queue.Queue[tuple[str, object]] = queue.Queue()

    frame = ttk.Frame(root, padding=18)
    frame.pack(fill="both", expand=True)
    frame.columnconfigure(1, weight=1)

    def choose_source() -> None:
        selected = filedialog.askopenfilename(
            title="选择音频或视频", filetypes=[
                ("音频/视频", "*.mp3 *.flac *.wav *.m4a *.aac *.ogg *.mp4 *.mkv *.mov"),
                ("所有文件", "*.*"),
            ])
        if selected:
            source.set(selected)
            if not output_dir.get():
                output_dir.set(str(Path(selected).parent))

    def choose_output() -> None:
        selected = filedialog.askdirectory(title="选择输出目录")
        if selected:
            output_dir.set(selected)

    ttk.Label(frame, text="音频或视频").grid(row=0, column=0, sticky="w", pady=7)
    ttk.Entry(frame, textvariable=source).grid(row=0, column=1, sticky="ew", padx=9)
    ttk.Button(frame, text="浏览…", command=choose_source).grid(row=0, column=2)
    ttk.Label(frame, text="输出目录").grid(row=1, column=0, sticky="w", pady=7)
    ttk.Entry(frame, textvariable=output_dir).grid(row=1, column=1, sticky="ew", padx=9)
    ttk.Button(frame, text="浏览…", command=choose_output).grid(row=1, column=2)

    settings = ttk.Frame(frame)
    settings.grid(row=2, column=0, columnspan=3, sticky="ew", pady=(14, 6))
    for index in range(6):
        settings.columnconfigure(index, weight=1)
    ttk.Label(settings, text="模型").grid(row=0, column=0, sticky="w")
    ttk.Combobox(settings, textvariable=model, values=MODELS, state="readonly", width=13).grid(
        row=0, column=1, sticky="ew", padx=(0, 15))
    ttk.Label(settings, text="语言").grid(row=0, column=2, sticky="w")
    ttk.Combobox(settings, textvariable=language,
                 values=("auto", "zh", "en", "ja", "ko", "es", "fr", "de"), width=10).grid(
        row=0, column=3, sticky="ew", padx=(0, 15))
    ttk.Label(settings, text="设备").grid(row=0, column=4, sticky="w")
    ttk.Combobox(settings, textvariable=device, values=("cpu", "cuda"),
                 state="readonly", width=9).grid(row=0, column=5, sticky="ew")

    options = ttk.Frame(frame)
    options.grid(row=3, column=0, columnspan=3, sticky="w", pady=8)
    ttk.Label(options, text="导出").pack(side="left", padx=(0, 12))
    for name in FORMATS:
        ttk.Checkbutton(options, text=name.upper(), variable=formats[name]).pack(
            side="left", padx=(0, 12))
    ttk.Checkbutton(options, text="过滤静音（语音材料）", variable=vad).pack(
        side="left", padx=(12, 0))

    ttk.Label(frame, text="首次使用模型会下载；歌曲人声混音的识别结果建议人工校对。",
              foreground="#666666").grid(row=4, column=0, columnspan=3, sticky="w", pady=(4, 10))
    log = tk.Text(frame, height=10, state="disabled", wrap="word")
    log.grid(row=5, column=0, columnspan=3, sticky="nsew")
    frame.rowconfigure(5, weight=1)

    def append_log(message: str) -> None:
        log.configure(state="normal")
        log.insert("end", message + "\n")
        log.see("end")
        log.configure(state="disabled")

    def start() -> None:
        input_path = Path(source.get().strip())
        destination = Path(output_dir.get().strip() or input_path.parent)
        selected_formats = tuple(name for name in FORMATS if formats[name].get())
        if not input_path.is_file():
            messagebox.showerror("输入错误", "请选择已有的音频或视频文件。")
            return
        if not selected_formats:
            messagebox.showerror("输出错误", "至少选择一种字幕格式。")
            return
        paths = output_paths(input_path, destination, selected_formats)
        existing = [path for path in paths if path.exists()]
        overwrite = False
        if existing:
            overwrite = messagebox.askyesno(
                "覆盖文件", "以下文件已存在，是否覆盖？\n" +
                "\n".join(str(path) for path in existing))
            if not overwrite:
                return

        start_button.configure(state="disabled")
        append_log(f"开始：{input_path}")
        selected_model = model.get()
        selected_language = language.get().strip() or "auto"
        selected_device = device.get()
        use_vad = vad.get()

        def worker() -> None:
            try:
                results = transcribe(
                    input_path, destination, model_name=selected_model,
                    language=selected_language, device=selected_device,
                    vad=use_vad, formats=selected_formats, overwrite=overwrite,
                    progress=lambda message: events.put(("log", message)),
                )
                events.put(("done", results))
            except Exception as exc:
                events.put(("error", str(exc)))

        threading.Thread(target=worker, daemon=True).start()

    start_button = ttk.Button(frame, text="开始识别并生成字幕", command=start)
    start_button.grid(row=6, column=0, columnspan=3, pady=(15, 0))

    def poll_events() -> None:
        try:
            while True:
                kind, payload = events.get_nowait()
                if kind == "log":
                    append_log(str(payload))
                elif kind == "done":
                    start_button.configure(state="normal")
                    paths = [str(path) for path in payload]
                    append_log("输出文件：\n" + "\n".join(paths))
                    messagebox.showinfo("完成", "已生成字幕：\n" + "\n".join(paths))
                elif kind == "error":
                    start_button.configure(state="normal")
                    append_log("失败：" + str(payload))
                    messagebox.showerror("识别失败", str(payload))
        except queue.Empty:
            pass
        root.after(100, poll_events)

    root.after(100, poll_events)
    root.mainloop()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="本地音频识别与字幕生成工具")
    parser.add_argument("input", nargs="?", type=Path, help="音频或视频文件；省略时打开窗口")
    parser.add_argument("--output-dir", type=Path, help="输出目录；默认输入文件所在目录")
    parser.add_argument("--model", choices=MODELS, default="small")
    parser.add_argument("--language", default="auto", help="auto、zh、en、ja 等语言代码")
    parser.add_argument("--device", choices=("cpu", "cuda"), default="cpu")
    parser.add_argument("--vad", action="store_true", help="过滤静音；纯语音建议开启")
    parser.add_argument("--formats", default=",".join(FORMATS),
                        help="逗号分隔：srt,vtt,lrc,txt")
    parser.add_argument("--overwrite", action="store_true", help="覆盖已有输出文件")
    args = parser.parse_args(argv)

    if args.input is None:
        run_gui()
        return 0
    try:
        formats = tuple(value.strip().lower() for value in args.formats.split(","))
        paths = transcribe(
            args.input, args.output_dir or args.input.expanduser().resolve().parent,
            model_name=args.model, language=args.language, device=args.device,
            vad=args.vad, formats=formats, overwrite=args.overwrite,
        )
        for path in paths:
            print(path)
        return 0
    except (OSError, RuntimeError, ValueError) as exc:
        print(f"错误：{exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
