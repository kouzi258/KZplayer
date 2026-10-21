"""Standalone speech transcription and subtitle formatting."""

from __future__ import annotations

import os
import re
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Iterable, Sequence


FORMATS = ("srt", "vtt", "lrc", "txt")
MODELS = ("tiny", "base", "small", "medium", "large-v3")


@dataclass(frozen=True)
class Cue:
    start: float
    end: float
    text: str


def clean_text(value: str) -> str:
    return re.sub(r"\s+", " ", value).strip()


def _cue(start: float, end: float, text: str) -> Cue | None:
    text = clean_text(text)
    if not text:
        return None
    start = max(0.0, float(start))
    return Cue(start, max(start + 0.1, float(end)), text)


def cues_from_segments(segments: Iterable[object], *, max_seconds: float = 5.0,
                       max_chars: int = 42) -> list[Cue]:
    """Split recognized word timestamps into short readable cues."""
    cues: list[Cue] = []
    for segment in segments:
        words = getattr(segment, "words", None) or []
        valid_words = [word for word in words
                       if getattr(word, "start", None) is not None
                       and getattr(word, "end", None) is not None
                       and clean_text(getattr(word, "word", ""))]
        if not valid_words:
            item = _cue(segment.start, segment.end, segment.text)
            if item:
                cues.append(item)
            continue

        start = end = None
        text = ""
        for word in valid_words:
            word_start = max(0.0, float(word.start))
            word_end = max(word_start, float(word.end))
            fragment = str(word.word)
            candidate = clean_text(text + fragment)
            if text and (word_start - end > 0.8
                         or word_end - start > max_seconds
                         or len(candidate) > max_chars):
                item = _cue(start, end, text)
                if item:
                    cues.append(item)
                start = end = None
                text = ""
            if start is None:
                start = word_start
            end = word_end
            text += fragment
            if text.rstrip().endswith(("。", "！", "？", ".", "!", "?")) \
                    and end - start >= 1.2:
                item = _cue(start, end, text)
                if item:
                    cues.append(item)
                start = end = None
                text = ""
        if text:
            item = _cue(start, end, text)
            if item:
                cues.append(item)
    return cues


def _timestamp(seconds: float, *, decimal: str = ",") -> str:
    milliseconds = max(0, round(seconds * 1000))
    hours, remainder = divmod(milliseconds, 3_600_000)
    minutes, remainder = divmod(remainder, 60_000)
    whole_seconds, fraction = divmod(remainder, 1000)
    return f"{hours:02}:{minutes:02}:{whole_seconds:02}{decimal}{fraction:03}"


def render_subtitles(cues: Sequence[Cue], format_name: str) -> str:
    if format_name == "srt":
        return "\n\n".join(
            f"{index}\n{_timestamp(cue.start)} --> {_timestamp(cue.end)}\n{cue.text}"
            for index, cue in enumerate(cues, 1)) + "\n"
    if format_name == "vtt":
        return "WEBVTT\n\n" + "\n\n".join(
            f"{_timestamp(cue.start, decimal='.')} --> "
            f"{_timestamp(cue.end, decimal='.')}\n{cue.text}"
            for cue in cues) + "\n"
    if format_name == "lrc":
        lines = []
        for cue in cues:
            centiseconds = max(0, round(cue.start * 100))
            minutes, remainder = divmod(centiseconds, 6000)
            seconds, fraction = divmod(remainder, 100)
            lines.append(f"[{minutes:02}:{seconds:02}.{fraction:02}]{cue.text}")
        return "\n".join(lines) + "\n"
    if format_name == "txt":
        return "\n".join(cue.text for cue in cues) + "\n"
    raise ValueError(f"不支持的格式: {format_name}")


def output_paths(source: Path, output_dir: Path, formats: Sequence[str]) -> list[Path]:
    if not formats or any(value not in FORMATS for value in formats):
        raise ValueError("格式必须从 srt、vtt、lrc、txt 中选择")
    if len(set(formats)) != len(formats):
        raise ValueError("输出格式不能重复")
    return [output_dir / f"{source.stem}.{value}" for value in formats]


def write_outputs(cues: Sequence[Cue], paths: Sequence[Path], *, overwrite: bool) -> None:
    if not cues:
        raise ValueError("未识别出可用语音，未生成字幕")
    existing = [str(path) for path in paths if path.exists()]
    if existing and not overwrite:
        raise FileExistsError("输出文件已存在：" + "、".join(existing))
    for path in paths:
        path.parent.mkdir(parents=True, exist_ok=True)
        contents = render_subtitles(cues, path.suffix[1:].lower())
        temporary_path = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="w", encoding="utf-8-sig" if path.suffix.lower() == ".lrc" else "utf-8",
                newline="\n", dir=path.parent, prefix=f".{path.name}.",
                suffix=".tmp", delete=False,
            ) as temporary:
                temporary.write(contents)
                temporary_path = Path(temporary.name)
            os.replace(temporary_path, path)
        finally:
            if temporary_path is not None:
                temporary_path.unlink(missing_ok=True)


def transcribe(source: Path, output_dir: Path, *, model_name: str = "small",
               language: str = "auto", device: str = "cpu", vad: bool = False,
               formats: Sequence[str] = FORMATS, overwrite: bool = False,
               progress: Callable[[str], None] = print) -> list[Path]:
    source = source.expanduser().resolve()
    output_dir = output_dir.expanduser().resolve()
    if not source.is_file():
        raise FileNotFoundError(f"找不到输入文件: {source}")
    if model_name not in MODELS:
        raise ValueError(f"未知模型: {model_name}")
    if device not in ("cpu", "cuda"):
        raise ValueError("设备只能是 cpu 或 cuda")
    paths = output_paths(source, output_dir, formats)
    existing = [str(path) for path in paths if path.exists()]
    if existing and not overwrite:
        raise FileExistsError("输出文件已存在：" + "、".join(existing))

    # Avoid a concurrent cache symlink check race on Windows accounts without
    # symlink permission. The cache may use more disk, but needs no elevation.
    if os.name == "nt":
        os.environ.setdefault("HF_HUB_DISABLE_SYMLINKS", "1")
    try:
        from faster_whisper import WhisperModel
    except ImportError as exc:
        raise RuntimeError("未安装 faster-whisper；请先运行 pip install -r requirements.txt") from exc

    progress(f"加载 {model_name} 模型…")
    model_options = {"device": device,
                     "compute_type": "int8" if device == "cpu" else "float16"}
    try:
        model = WhisperModel(model_name, local_files_only=True, **model_options)
    except FileNotFoundError:
        progress("本地没有该模型，开始下载；未登录 Hugging Face 也可使用。")
        model = WhisperModel(model_name, **model_options)
    progress("正在识别音频…")
    segments, info = model.transcribe(
        str(source), language=None if language == "auto" else language,
        beam_size=5, word_timestamps=True, vad_filter=vad,
    )
    progress(f"识别语言：{info.language}")
    recognized = []
    last_percent = -1
    for segment in segments:
        recognized.append(segment)
        duration = getattr(info, "duration", 0) or 0
        if duration:
            percent = min(100, int(segment.end / duration * 100))
            if percent >= last_percent + 10:
                progress(f"识别进度约 {percent}%")
                last_percent = percent

    cues = cues_from_segments(recognized)
    write_outputs(cues, paths, overwrite=overwrite)
    progress(f"完成：{len(cues)} 条字幕")
    return paths
