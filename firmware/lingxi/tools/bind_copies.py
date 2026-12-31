"""Bind already provisioned source tracks to verified copies in a personal QtMusic install."""
import argparse
import hashlib
import json
from pathlib import Path
from media import track_id

def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f,"sha256").hexdigest()

def copy_or_compare(src, dest, copy):
    if src.is_symlink() or dest.is_symlink() or not src.is_file():
        raise ValueError("Use ordinary local files")
    expected=sha(src)
    if copy and not dest.exists():
        with dest.open("xb") as f:
            f.write(src.read_bytes())
    if not dest.is_file() or sha(dest)!=expected:
        raise ValueError(f"Missing or different local copy: {dest}")
    return expected

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app",type=Path,required=True,help="Personal install directory, never a release staging folder")
    parser.add_argument("--copy",action="store_true",help="Also copy missing audio files and LRCs without overwriting")
    parser.add_argument("songs",nargs="+",type=Path)
    args=parser.parse_args()
    root=args.app.resolve(strict=True)
    if not (root/"QtMusic.exe").is_file():parser.error("Specify the QtMusic.exe directory")
    library=root/"musics"
    storage=root/"user_data"/"lingxi"
    for folder in (library,storage.parent,storage):
        if folder.is_symlink() or folder.resolve().parent not in (root,root/"user_data"):
            parser.error("Expected normal local subdirectories")
        folder.mkdir(exist_ok=True)
    index=storage/"aliases.json"
    if index.is_symlink():parser.error("Refusing to follow alias file link")
    data=json.loads(index.read_text(encoding="utf-8")) if index.exists() else {}
    for original in args.songs:
        if not original.is_file() or original.stat().st_size>32*1024*1024:
            parser.error("A track is missing or exceeds 32 MiB")
        dest=library/original.name
        if args.copy and original.suffix.lower() not in (".mp3",".flac",".m4a",".ogg",".wav",".aac",".opus",".wma"):
            parser.error("Select a supported audio file")
        fingerprint=copy_or_compare(original,dest,args.copy)
        lrc=original.with_suffix(".lrc")
        if args.copy and lrc.is_file():
            copy_or_compare(lrc,dest.with_suffix(".lrc"),True)
        data[track_id(original)]=dict(local=track_id(dest),sha256=fingerprint,bytes=dest.stat().st_size)
    tmp=storage/"aliases.pending"
    with tmp.open("x",encoding="utf8") as f:
        json.dump(data,f,indent=2)
    tmp.replace(index)
    print("Verified",len(args.songs),"managed copies.")
