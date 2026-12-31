"""Two original short melodies on a fallback FAT volume, plus a small fixed UI glyph set."""
import io,math,struct,sys,wave
from pathlib import Path
from media import bitmap, fat12
out=Path(sys.argv[1])
songs=[
    ("湖畔晚风", [64,67,71,74,72,67,64,62,60,64,67,72,71,67,62,64], ["湖面的风轻轻吹","星光落在水里","远处的小船","等着晚霞归来"]),
    ("雨后车站", [69,72,76,74,69,67,64,60,65,69,72,76,74,72,69,67], ["雨后的站台","脚步渐渐轻快","听见钟声","下一站是晴天"])
]
def tone(notes):
    sr=11025
    buf=io.BytesIO()
    with wave.open(buf,"wb") as w:
        w.setparams((1,2,sr,0,"NONE",""))
        raw=bytearray()
        for i in range(sr*8):
            t=i/sr
            current=int(t*2)
            y=0
            for j in range(max(0,current-3),current+1):
                age=t-j*.5
                p=math.tau*440*2**((notes[j]-69)/12)*age
                y+=(math.sin(p)+.24*math.sin(p*2.001)+.33*math.sin(p*.5))*min(1,age*75)*math.exp(-age*3.9)
            raw+=struct.pack("<h",round(12600*y*min(1,(8-t)*5)))
        w.writeframes(raw)
    return buf.getvalue()
files={"NAME.TXT":"灵犀随听".encode()}
index=[]
chars="".join(chr(i) for i in range(32,127))+"灵犀随听蓝牙电脑本机播放控制独立联动设备主机连接已断开专辑歌曲音乐歌单音量暂停中下一首上一首单曲循环顺序随机全部收藏列表切换灯光睡眠定时分钟秒板载存储内置卡未就绪无歌词等待恢复正在模式错误声重新加载找不到曲目助手大小原版重试转接桌面接力没有就按键旋钮与电脑联动外部库当前快进后退倍速喜爱"
chars+="上一首播放暂停下一首切换歌单第曲序列板载内置电脑联动点按控制音量"
for i,(title,notes,lines) in enumerate(songs,1):
    k=f"{i:04d}"
    files[k+".WAV"]=tone(notes)
    files[k+".LRC"]="".join(f"[00:{j*2:02d}.00]{line}\n" for j,line in enumerate(lines)).encode()
    index.append(f"{k}.WAV\t-\t{title}\n")
    chars+=title+"".join(lines)
files["INDEX.TXT"]="".join(index).encode()
(out/"glyphs.bin").write_bytes(bitmap(chars))
(out/"demo.fat").write_bytes(Path(sys.argv[2]).read_bytes() if len(sys.argv)>2 else fat12(files))
(out/"assets.S").write_text(""".section .rodata.assets,"a",%progbits
.balign 4
.global font_start,font_end,disk_start,disk_end
font_start:
.incbin "glyphs.bin"
font_end:
.balign 4
disk_start:
.incbin "demo.fat"
disk_end:
""",encoding="ascii")
