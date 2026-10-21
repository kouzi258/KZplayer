"""Detect native MSVC /showIncludes bytes for Ninja when only Chinese resources exist."""
from pathlib import Path
import re
import subprocess
import sys

root = Path(sys.argv[1]).resolve()
probe = root / "CMakeFiles/msvc-prefix-probe"
probe.mkdir(parents=True, exist_ok=True)
source = probe / "probe.cpp"
source.write_text("#include <stddef.h>\nint voice_prefix_probe;\n", encoding="ascii")
result = subprocess.run(["cl.exe", "/nologo", "/showIncludes", "/c", str(source),
                         "/Fo" + str(probe / "probe.obj")], capture_output=True)
if result.returncode:
    raise RuntimeError("MSVC dependency-prefix probe failed: " + repr(result.stdout + result.stderr))
prefix = None
for line in (result.stdout + result.stderr).splitlines():
    match = re.search(rb"[A-Za-z]:[\\/].*stddef\.h", line)
    if match:
        prefix = line[:match.start()]
        break
if not prefix:
    raise RuntimeError("No /showIncludes dependency prefix found.")
rules = root / "CMakeFiles/rules.ninja"
raw = rules.read_bytes()
replacement = b"msvc_deps_prefix = " + prefix
raw, count = re.subn(rb"(?m)^msvc_deps_prefix = [^\r\n]*", lambda _: replacement, raw)
if count != 1:
    raise RuntimeError("Expected exactly one Ninja MSVC prefix.")
rules.write_bytes(raw)
print("MSVC dependency prefix configured from native compiler bytes.")
