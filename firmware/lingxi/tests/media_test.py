"""Build with MinGW and simulate a read-only TF card. Never accesses real drives."""
import argparse
import hashlib
import io
import math
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave

root=Path(__file__).resolve().parents[1]

def sound(rate,channels):
    data=io.BytesIO()
    with wave.open(data,"wb") as track:
        track.setparams((channels,2,rate,0,"NONE",""))
        track.writeframes(b"".join(struct.pack("<h",int(14000*math.sin(2*math.pi*440*i/rate)))*channels
                                    for i in range(4*rate)))
    return data.getvalue()

def album(songs,title):
    items={"NAME.TXT":title.encode(),"FONT.BIN":struct.pack("<17H",ord(title[0]),*([0x5555]*16))}
    index=[]
    for i,data in enumerate(songs,1):
        fn=f"{i:04d}"
        items[fn+".WAV"]=data
        items[fn+".LRC"]="[00:00.00]开场\n[00:02.45]间奏\n".encode()
        index.append(fn+".WAV\t"+hashlib.sha256(data).hexdigest()+f"\t乐曲{i}\n")
    items["INDEX.TXT"]="".join(index).encode()
    return items

def fixture(path,first=None,desktop=None):
    # 128 MiB, 1 KiB clusters, two FATs. Multisector reads may not cross cluster boundaries.
    sectors=262144
    spc=2
    reserved=32
    nf=1024
    data_start=reserved+2*nf
    fat=bytearray(512*nf)
    struct.pack_into("<II",fat,0,0x0ffffff8,0x0fffffff)
    boot=bytearray(512)
    boot[:11]=b"\xeb\x58\x90QTMUSIC "
    struct.pack_into("<HBHBHHBHHHIIIHHIHH",boot,11,512,spc,reserved,2,0,0,248,0,63,255,0,sectors,nf,0,0,2,1,6)
    boot[64:67]=b"\x80\x00\x29"
    boot[71:90]=b"QTMUSICTESTFAT32   "
    boot[510:]=b"\x55\xaa"
    audio=first or sound(32000,1)
    main=album([audio,sound(44100,2)],"旅途")
    if desktop:
        for name in ("0001.WAV","NAME.TXT","0001.LRC","FONT.BIN","INDEX.TXT"):
            main[name]=(desktop/name).read_bytes()
        if not main["INDEX.TXT"].startswith(b"0001.WAV\t"):
            raise ValueError("Expected the single-track QtMusicBoardLinkTest export")
        print("Using Qt desktop song, index, lyrics, playlist and glyphs.",flush=True)
    tree={"QTMUSIC":{"P01":main,"P02":album([sound(48000,1)],"雨声")}}
    free=2
    with path.open("xb") as f:
        f.truncate(sectors*512)
        f.write(boot);f.seek(6*512);f.write(boot)
        def record(key,cluster,size,is_dir):
            stem,_,ext=key.partition(".")
            name=key if key.startswith(".") else stem.ljust(8)+ext.ljust(3)
            return struct.pack("<11sB8xH4xHI",name.encode(),16 if is_dir else 32,cluster>>16,cluster&65535,size)
        def place(node,parent):
            nonlocal free
            folder=isinstance(node,dict)
            length=1 if folder else max(1,(len(node)+512*spc-1)//(512*spc))
            start=free;free+=length
            assert free<=(sectors-data_start)//spc+2
            for c in range(start,free):
                struct.pack_into("<I",fat,4*c,c+1 if c+1<free else 0xfffffff)
            data=node
            if folder:
                data=b"" if not parent else record(".",start,0,True)+record("..",0 if parent==2 else parent,0,True)
                for name,entry in node.items():
                    d=isinstance(entry,dict)
                    data+=record(name,place(entry,start),0 if d else len(entry),d)
                assert len(data)<=512
            f.seek((data_start+(start-2)*spc)*512);f.write(data)
            return start
        place(tree,0)
        f.seek(512*reserved);f.write(fat);f.write(fat)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cube",type=Path,default=os.getenv("STM32_CUBE_F1","E:/CuBeStm32/STM32Cube/Repository/STM32Cube_FW_F1_V1.8.7"))
    parser.add_argument("--image",type=Path,help="Additional preloaded 2+1 FAT volume")
    parser.add_argument("--first-wav",type=Path,help="Use a desktop-exported WAV as first track")
    parser.add_argument("--desktop-album",type=Path,help="Directory from QTMUSIC_LINGXI_EXPORT_TEST")
    args=parser.parse_args()
    fat=args.cube.resolve()/"Middlewares/Third_Party/FatFs/src"
    with tempfile.TemporaryDirectory() as td:
        exe=Path(td)/"player-test.exe"
        command=["gcc","-DUNICODE","-D_UNICODE","-std=gnu11","-O2","-include","tests/host/fixture.h",
                 "-I","tests/host","-I","src","-I",fat,"src/wav_file.c","src/decoder.c","src/library.c",
                 "src/player.c","tests/host/player_test.c",fat/"ff.c",fat/"option/ccsbcs.c","-o",exe]
        subprocess.run(command,cwd=root,check=True)
        path=Path(td)/"sample.fat"
        fixture(path,args.first_wav.read_bytes() if args.first_wav else None,args.desktop_album)
        subprocess.run([exe,path],check=True)
        if args.image:subprocess.run([exe,args.image.resolve()],check=True)

if __name__=="__main__":main()
