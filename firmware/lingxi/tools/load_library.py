"""Provision a FAT image into a blank region of W25Q64. Diagnostic build only.
The first 64 KiB are reserved. Never erase or overwrite a non-matching page.
"""
import argparse,hashlib,struct,zlib
from pathlib import Path
import serial
from serial.tools import list_ports
from pyocd.core.helpers import ConnectHelper
from pyocd.core.session import Session
from pyocd.probe.debug_probe import DebugProbe
from pyocd.coresight.ap import AccessPort,APv1Address
p=argparse.ArgumentParser()
p.add_argument("image",type=Path)
p.add_argument("--backup",required=True,type=Path)
p.add_argument("--program",action="store_true")
p.add_argument("--from-block",type=int,default=0,help="Resume at verified block (zero-based)")
a=p.parse_args()
backup=a.backup.read_bytes()
image=a.image.read_bytes()
base=65536
if len(backup)!=0x800000 or hashlib.sha256(backup).hexdigest()!=a.backup.with_suffix(".sha256").read_text().split()[0]:
    raise SystemExit("Missing or invalid backup")
if len(image)<512 or image[510:512]!=b"\x55\xaa" or len(image)>len(backup)-base or len(image)%512:
    raise SystemExit("Expected a 512-byte sector FAT image")
if backup[base:base+len(image)].count(255)!=len(image):raise SystemExit("Refusing to replace nonblank data")
if not a.program:raise SystemExit("Preflight OK. No change without --program.")
ports=[p.device for p in list_ports.comports() if (p.vid,p.pid)==(0x1a86,0x7522)]
probes=ConnectHelper.get_all_connected_probes(blocking=False)
if len(ports)!=1 or len(probes)!=1 or "DAPLink" not in probes[0].product_name:raise SystemExit("Connect one board")
s=Session(probes[0],options={"no_config":True,"target_override":"cortex_m","auto_unlock":False,"connect_mode":"attach","frequency":3000000})
u=serial.Serial(port=None,baudrate=115200,timeout=10)
u.port=ports[0];u.dtr=False;u.rts=False
try:
    s.open(init_board=False)
    dp=s.board.target.dp
    dp.connect(DebugProbe.Protocol.SWD)
    ap=AccessPort.create(dp,APv1Address(0))
    u.open()
    info=u.readline()
    if b"NOR=EF4017" not in info and b"NOR=EF4017" not in u.readline():
        raise RuntimeError("Not a matching diagnostic image")
    chunk=262144
    # Publish boot sector last so incomplete volumes are not mounted.
    pages=list(range(chunk,len(image),chunk))+[0]
    for i,offset in enumerate(pages):
        if i<a.from_block: continue
        data=image[offset:offset+chunk]
        for start in range(0,len(data),4096):
            block=data[start:start+4096]
            ap.write_memory_block32(0x60000000+start,struct.unpack("<%dI"%(len(block)//4),block))
        dp.flush()
        u.reset_input_buffer()
        u.write(f"STAGE {base+offset:x} {len(data):x} {zlib.crc32(data):x}\n".encode())
        for _ in range(5):
            line=u.readline().strip()
            if not line or b"REFUSED" in line:raise RuntimeError(f"Failed block {i}: {line!r}")
            if line==b"STAGE VERIFIED": break
        else:raise RuntimeError(f"Verify failed on block {i}")
        print("Verified block",i+1,"of",len(pages),hex(base+offset),flush=True)
    dp.disconnect()
finally:
    s.close();u.close()
print("Verified NOR content against",hashlib.sha256(image).hexdigest())
