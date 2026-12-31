# Rock onset fixtures

The four `.csv.z` files use Qt's `qCompress` format. Each file starts with
a four-byte big-endian uncompressed length followed by a zlib stream.
The tests read one file at a time with `qUncompress` and `QBuffer` without
writing an extracted copy. To inspect the text with Python, use
`zlib.decompress(path.read_bytes()[4:]).decode("utf-8")`.

These CSV files contain only RMS and 32 linear FFT magnitude measurements (no audio).
They were exported with AudioFrameAnalyzer from local 48 kHz stereo PCM on 2026-09-23:

- shanhai: 草东没有派对《山海》03:38–03:50
- dafengchui: 草东没有派对《大风吹》02:58–03:10
- lanni: 草东没有派对《烂泥》01:48–02:00

Each uses a 33.33 ms hop, 1024-point FFT and the legacy 4096-frame RMS window.
Tests discard the first 2 s for initialization. These are high-energy regression
fixtures, not human-annotated drum labels or a claim of instrument separation.
Live VLC tests additionally cover real callback cadence and frame timestamps.

## Dancin beat alignment

`dancin-beats.csv.z` contains 56–76 s of Aaron Smith/Luvli's Dancin, decoded
from the local MP3 to 48 kHz stereo PCM. It uses the same 1024-point production
FFT and 33.33 ms hop. The first eight seconds include acquisition and a drum break.

`dancin-kick-reference.csv` was measured independently from the PCM at 64–76 s:
4096-point Hann FFT, 5 ms hop, summed magnitude at 35–140 Hz, positive difference,
local peaks above the segment's 88th percentile, strongest peak within 250 ms.
Timestamps use window centers. The resulting 24 peaks have a median 500 ms interval.
These are an offline low-frequency attack reference, not human annotations or
proof of complete drum separation. The regression compares every production
ripple to its corresponding reference peak (80 ms tolerance); counts alone cannot pass.
No audio is included in either fixture. Neither BPM nor track identity enters production code.
