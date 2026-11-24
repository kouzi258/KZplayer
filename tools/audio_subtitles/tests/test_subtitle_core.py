from __future__ import annotations

import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from subtitle_core import Cue, cues_from_segments, output_paths, render_subtitles, transcribe, write_outputs


class SubtitleCoreTests(unittest.TestCase):
    def test_word_timestamps_split_on_pause_and_keep_unicode(self) -> None:
        segment = types.SimpleNamespace(
            start=1.0, end=5.0, text="你好 world 再见",
            words=[
                types.SimpleNamespace(start=1.0, end=1.4, word="你好"),
                types.SimpleNamespace(start=1.4, end=1.9, word=" world"),
                types.SimpleNamespace(start=3.0, end=3.4, word=" 再见"),
            ],
        )
        self.assertEqual(cues_from_segments([segment]), [
            Cue(1.0, 1.9, "你好 world"), Cue(3.0, 3.4, "再见")])

    def test_segment_fallback_and_valid_subtitle_timecodes(self) -> None:
        fallback = types.SimpleNamespace(start=3661.234, end=3663.678,
                                         text="  Hello   world  ", words=None)
        cues = cues_from_segments([fallback])
        self.assertEqual(cues, [Cue(3661.234, 3663.678, "Hello world")])
        self.assertIn("01:01:01,234 --> 01:01:03,678", render_subtitles(cues, "srt"))
        self.assertIn("01:01:01.234 --> 01:01:03.678", render_subtitles(cues, "vtt"))
        self.assertIn("[61:01.23]Hello world", render_subtitles(cues, "lrc"))
        self.assertEqual(render_subtitles(cues, "txt"), "Hello world\n")

    def test_refuses_to_replace_existing_lyrics_without_overwrite(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            paths = output_paths(root / "song.mp3", root, ("srt", "lrc"))
            paths[1].write_text("hand edited", encoding="utf-8")
            with self.assertRaises(FileExistsError):
                write_outputs([Cue(0, 1, "new")], paths, overwrite=False)
            self.assertFalse(paths[0].exists())
            self.assertEqual(paths[1].read_text(encoding="utf-8"), "hand edited")
            write_outputs([Cue(0, 1, "new")], paths, overwrite=True)
            self.assertIn("new", paths[0].read_text(encoding="utf-8"))
            self.assertIn("new", paths[1].read_text(encoding="utf-8-sig"))

    def test_empty_recognition_does_not_write_files(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "silent.srt"
            with self.assertRaises(ValueError):
                write_outputs([], [path], overwrite=False)
            self.assertFalse(path.exists())

    def test_transcription_exports_files_with_fake_model(self) -> None:
        calls = []

        class FakeModel:
            def __init__(self, *args, **kwargs):
                calls.append((args, kwargs))

            def transcribe(self, path, **kwargs):
                calls.append((path, kwargs))
                segment = types.SimpleNamespace(
                    start=2.0, end=3.0, text="你好", words=None)
                info = types.SimpleNamespace(language="zh", duration=4.0)
                return iter([segment]), info

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            audio = root / "song.mp3"
            audio.write_bytes(b"fake audio")
            fake_module = types.SimpleNamespace(WhisperModel=FakeModel)
            with patch.dict(sys.modules, {"faster_whisper": fake_module}):
                paths = transcribe(audio, root, language="zh", formats=("srt", "vtt"),
                                   progress=lambda _: None)
            self.assertEqual([path.suffix for path in paths], [".srt", ".vtt"])
            self.assertIn("00:00:02,000 --> 00:00:03,000", paths[0].read_text(encoding="utf-8"))
            self.assertEqual(calls[1][1]["language"], "zh")
            self.assertTrue(calls[1][1]["word_timestamps"])
            self.assertTrue(calls[0][1]["local_files_only"])

    def test_missing_cache_downloads_without_a_token(self) -> None:
        attempts = []

        class FakeModel:
            def __init__(self, *args, **kwargs):
                attempts.append(kwargs)
                if kwargs.get("local_files_only"):
                    raise FileNotFoundError("not cached")

            def transcribe(self, path, **kwargs):
                segment = types.SimpleNamespace(start=0.0, end=1.0,
                                                text="hello", words=None)
                return iter([segment]), types.SimpleNamespace(language="en", duration=1.0)

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            audio = root / "sample.wav"
            audio.write_bytes(b"fake")
            with patch.dict(sys.modules, {"faster_whisper": types.SimpleNamespace(
                    WhisperModel=FakeModel)}):
                transcribe(audio, root, formats=("srt",), progress=lambda _: None)
            self.assertEqual(len(attempts), 2)
            self.assertTrue(attempts[0]["local_files_only"])
            self.assertNotIn("local_files_only", attempts[1])


if __name__ == "__main__":
    unittest.main()
