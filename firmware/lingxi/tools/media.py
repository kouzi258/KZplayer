"""Prepare a portable, read-only music library for Lingxi. Source files stay on the PC."""
import argparse, hashlib, os, re, shutil, struct, subprocess, tempfile
from pathlib import Path
from urllib.parse import quote
from PIL import Image, ImageFont, ImageDraw

def track_id(path):
    # QUrl::fromLocalFile(...).toEncoded() as used by PhonePlaybackBridge.
    s=path.resolve().as_posix()
    uri="file://"+("/" if os.name=="nt" else "")+quote(s,safe="/:@!$&'()*+,;=-._~")
    return hashlib.sha256(uri.encode("ascii")).hexdigest()

def bitmap(chars):
    system=Path(os.environ.get("QTMUSIC_CJK_FONT",os.path.join(os.getenv("WINDIR","C:/Windows"),"Fonts/msyh.ttc")))
    if not system.is_file():raise SystemExit("Set QTMUSIC_CJK_FONT to an installed Chinese font.")
    font=ImageFont.truetype(str(system),15)
    mono=Path(os.getenv("WINDIR","C:/Windows"))/"Fonts"/"consola.ttf"
    latin=ImageFont.truetype(str(mono if mono.exists() else system),14 if mono.exists() else 11)
    rows=bytearray()
    for code in sorted({ord(c) for c in chars if 32<=ord(c)<65535}):
        char=chr(code)
        face=latin if code<128 else font
        img=Image.new("L",(16,16))
        x,y,x2,y2=face.getbbox(char)
        ImageDraw.Draw(img).text((((8 if code<128 else 16)-(x2-x))//2-x, (16-(y2-y))//2-y),char,255,font=face)
        rows+=struct.pack("<H",code)
        for yy in range(16):
            word=sum((img.getpixel((xx,yy))>=82)<<(15-xx) for xx in range(16))
            rows+=struct.pack("<H",word)
    return bytes(rows)

def fat12(files):
    """Small, deterministic FAT12, 4 KiB clusters, 8.3 paths. No partition table."""
    dirs={"":{}}
    for name,blob in files.items():
        folder=""
        for part in name.upper().split("/")[:-1]:
            sub=(folder+"/"+part).lstrip("/")
            dirs[folder][part]=sub
            dirs.setdefault(sub,{})
            folder=sub
        dirs[folder][name.split("/")[-1].upper()]=blob
    s=512;cluster=4096
    fat=bytearray(12*s)
    fat[:3]=bytes([0xf8,0xff,0xff])
    area=bytearray()
    starts={"":0}
    def alloc(num):
        first=len(area)//cluster+2
        if first+num>4084:raise ValueError("Image too large for FAT12")
        for i in range(first,first+num):
            p=i*3//2
            cur=struct.unpack_from("<H",fat,p)[0]
            value=0xfff if i==first+num-1 else i+1
            v=(cur&15)|(value<<4) if i&1 else (cur&0xf000)|value
            struct.pack_into("<H",fat,p,v)
        area.extend(bytes(num*cluster))
        return first
    for name in list(dirs)[1:]:starts[name]=alloc(1)
    root=bytearray(cluster)
    def entry(name,start,length,attr):
        stem,_,ext=name.partition(".")
        if name in (".",".."):stem=name
        if len(stem)>8 or len(ext)>3:raise ValueError(name)
        return struct.pack("<11sB14xHI", (stem.ljust(8)+ext.ljust(3)).encode("ascii"),attr,start,length)
    for folder,items in dirs.items():
        data=bytearray()
        if folder:
            data+=entry(".",starts[folder],0,16)
            data+=entry("..",starts[folder.rpartition("/")[0]],0,16)
        for name,val in items.items():
            if isinstance(val,str): data+=entry(name,starts[val],0,16)
            else:
                first=alloc((len(val)+cluster-1)//cluster) if val else 0
                pos=(first-2)*cluster
                if val:area[pos:pos+len(val)]=val
                data+=entry(name,first,len(val),32)
        if len(data)>=cluster:raise ValueError("Directory full")
        if folder:
            pos=(starts[folder]-2)*cluster
            area[pos:pos+len(data)]=data
        else:root[:len(data)]=data
    boot=bytearray(s)
    boot[:11]=b"\xeb\x3c\x90QTMUSIC "
    n=1+len(fat)//s+len(root)//s+len(area)//s
    struct.pack_into("<HBHBHHBHHHII",boot,11,s,8,1,1,128,n,0xf8,len(fat)//s,32,2,0,0)
    boot[36:62]=struct.pack("<BBBI11s8s",0x80,0,0x29,0x3143584c,b"QTMUSIC    ",b"FAT12   ")
    boot[510:]=b"\x55\xaa"
    return bytes(boot+fat+root+area)

def read_text(path):
    raw=path.read_bytes()
    for enc in ("utf-8-sig","gb18030","utf-16"):
        try:return raw.decode(enc)
        except UnicodeError:pass
    return raw.decode("utf-8","replace")

def pack(name,paths,rate,compression,ffmpeg,ids=None):
    if any(c in name for c in "\n\t\r") or not name.strip():raise ValueError("Invalid playlist name")
    if not paths or len(paths)>128:raise ValueError("A playlist holds 1..128 tracks")
    files={"NAME.TXT":name.encode("utf-8")[:63]}
    text=name
    index=[]
    with tempfile.TemporaryDirectory() as d:
        for i,source in enumerate(paths,1):
            if not source.is_file():raise FileNotFoundError(source)
            key="%04d"%i
            dest=Path(d)/(key+".WAV")
            title=re.sub(r"[\r\n\t]"," ",source.stem)[:45]
            media_id=ids[i-1] if ids else track_id(source)
            index.append(f"{key}.WAV\t{media_id}\t{title}\n")
            text+=title
            cmd=[str(ffmpeg),"-nostdin","-v","error","-i",str(source),"-vn","-map_metadata","-1","-ac","1","-ar",str(rate),"-c:a",compression,str(dest)]
            subprocess.run(cmd,check=True)
            files[dest.name]=dest.read_bytes()
            lrc=source.with_suffix(".lrc")
            if lrc.is_file():
                lyrics=read_text(lrc).replace("\r","").replace("\0","")
                if len(lyrics.encode("utf8"))>65535:raise ValueError("LRC larger than 64 KiB")
                files[key+".LRC"]=lyrics.encode("utf8")
                text+=lyrics
            print(key,title,len(files[dest.name]),flush=True)
    files["INDEX.TXT"]="".join(index).encode("utf8")
    files["FONT.BIN"]=bitmap(c for c in text if ord(c)>127)
    if len(files["FONT.BIN"])>192*1024:raise ValueError("Playlist needs too many glyphs, split it.")
    return files

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("songs",type=Path,nargs="+")
    ap.add_argument("--name",default="我的歌单")
    ap.add_argument("--ffmpeg",default=shutil.which("ffmpeg"))
    ap.add_argument("--rate",type=int,default=32000,choices=[16000,22050,24000,32000,44100,48000])
    ap.add_argument("--adpcm",action="store_true")
    ap.add_argument("--out",required=True,type=Path,help="Staging directory, e.g. D:/music-card")
    ap.add_argument("--image",type=Path,help="Optional small FAT12 file for the diagnostic programmer")
    args=ap.parse_args()
    if not args.ffmpeg:ap.error("Set --ffmpeg to the ffmpeg executable")
    key="L"+hashlib.sha256(args.name.encode("utf8")).hexdigest()[:7].upper()
    files=pack(args.name,args.songs,args.rate,"adpcm_ima_wav" if args.adpcm else "pcm_s16le",args.ffmpeg)
    dest=args.out/"QTMUSIC"/key
    dest.mkdir(exist_ok=False,parents=True)
    for name,b in files.items():(dest/name).write_bytes(b)
    print("Exported:",dest)
    if args.image:
        img=fat12({"QTMUSIC/"+key+"/"+n:v for n,v in files.items()})
        with args.image.open("xb") as stream:stream.write(img)
        print("Image bytes:",len(img))
if __name__=="__main__":main()
