"""Build a Linux release with POSIX modes, also on a Windows build host."""
import argparse
import gzip
import json
from pathlib import Path
import re
import tarfile


ROOT = "QtMusicServerFastify/"
START = "deployment/start.sh"
ASSETS = {
    ".dockerignore", ".env.example", "Dockerfile", "package.json", "pnpm-lock.yaml",
    "pnpm-workspace.yaml", "README.md", "deployment/.env.example",
    "deployment/admin-bridge.mjs", "deployment/admin-cli.mjs",
    "deployment/admin-device.pub", "deployment/admin-proof.mjs", "deployment/admin.mjs",
    "deployment/compose.yaml", "deployment/healthcheck.mjs", START,
}
REQUIRED = ASSETS | {"dist/main.js", "dist/admin/adminApp.js", "dist/modules/upload/uploadRoutes.js"}


def mode(name):
    if name not in ASSETS and not re.fullmatch(r"dist/(?:[\w-]+/)*[\w-]+\.js", name):
        raise ValueError("Unexpected release file: " + name)
    return 0o755 if name == START else 0o644


def pack(source, output):
    # Only files are emitted. Extracting an update preserves the owner and mode
    # of existing directories, especially deployment/music and deployment/.
    with output.open("xb") as raw, gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0) as zipped:
        with tarfile.open(fileobj=zipped, mode="w|", format=tarfile.USTAR_FORMAT) as tar:
            for item in sorted(source.rglob("*")):
                if item.is_symlink():
                    raise ValueError("Unexpected link: " + str(item))
                if item.is_dir():
                    continue
                if not item.is_file():
                    raise ValueError("Unexpected entry: " + str(item))
                name = item.relative_to(source).as_posix()
                info = tarfile.TarInfo(ROOT + name)
                info.mode = mode(name)
                info.size = item.stat().st_size
                with item.open("rb") as stream:
                    tar.addfile(info, stream)


def verify(archive):
    found = set()
    with tarfile.open(archive, "r:gz") as tar:
        for entry in tar:
            if not entry.isfile() or not entry.name.startswith(ROOT):
                raise ValueError("Invalid release member: " + entry.name)
            name = entry.name[len(ROOT):]
            if name in found or entry.mode != mode(name):
                raise ValueError("Duplicate entry or wrong permissions: " + name)
            found.add(name)
            if name not in {START, "package.json", "Dockerfile", ".dockerignore"}:
                continue
            text = tar.extractfile(entry).read().decode("utf-8")
            if name == START and (not text.startswith("#!/bin/sh\n") or "\r" in text):
                raise ValueError("Linux start.sh requires a POSIX shebang and LF endings")
            if name == "package.json" and json.loads(text)["scripts"]["start"] != "node dist/main.js":
                raise ValueError("Incorrect server entry point")
            if name == "Dockerfile" and ("COPY dist ./dist" not in text or "install --prod --frozen-lockfile" not in text):
                raise ValueError("Dockerfile does not use the release build")
            if name == ".dockerignore" and "!dist/**" not in text.splitlines():
                raise ValueError("Compiled assets excluded from Docker build")
    if REQUIRED - found:
        raise ValueError("Missing release files: " + ", ".join(sorted(REQUIRED - found)))
    print("Linux release verified ({} files)".format(len(found)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--pack", type=Path, metavar="STAGING_DIR")
    args = parser.parse_args()
    if args.pack:
        pack(args.pack, args.archive)
    verify(args.archive)
