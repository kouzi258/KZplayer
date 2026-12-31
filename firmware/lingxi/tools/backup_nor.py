"""Read U9 using the diagnostic build. No write or erase command is issued."""
from pathlib import Path
import struct, time, serial, hashlib
from serial.tools import list_ports
from pyocd.core.helpers import ConnectHelper
from pyocd.core.session import Session
from pyocd.probe.debug_probe import DebugProbe
from pyocd.coresight.ap import AccessPort,APv1Address
out=Path(__file__).resolve().parents[3]/"output/backups/lingxi"
out.mkdir(parents=True,exist_ok=True)
ports=[p.device for p in list_ports.comports() if (p.vid,p.pid)==(0x1a86,0x7522)]
probes=ConnectHelper.get_all_connected_probes(blocking=False)
if len(probes)!=1 or "DAPLink" not in probes[0].product_name or len(ports)!=1:raise RuntimeError("Check board connection")
s=Session(probes[0],options={"no_config":True,"target_override":"cortex_m","auto_unlock":False,"connect_mode":"attach","frequency":3000000})
u=serial.Serial(port=None,baudrate=115200,timeout=3)
u.port=ports[0];u.dtr=False;u.rts=False
def fetch(ap,part):
    u.write(f"SNAP {part}\n".encode())
    for _ in range(6):
        if u.readline().strip()==b"SNAP READY":break
    else:raise RuntimeError("Diagnostic did not confirm matching dual reads")
    b=bytearray()
    for offset in range(0,524288,4096):
        b+=struct.pack("<1024I",*ap.read_memory_block32(0x60000000+offset,1024))
    return bytes(b)
try:
    s.open(init_board=False)
    dp=s.board.target.dp
    dp.connect(DebugProbe.Protocol.SWD)
    ap=AccessPort.create(dp,APv1Address(0))
    u.open()
    data=bytearray()
    for n in range(16):
        buf=fetch(ap,n)
        data+=buf
        print("Block",n,"non-FF bytes",len(buf)-buf.count(255),flush=True)
    dp.disconnect()
finally:
    s.close();u.close()
if len(data)!=8388608:raise RuntimeError("Wrong NOR size")
sha=hashlib.sha256(data).hexdigest()
path=out/("w25q64-"+sha[:16]+".bin")
with path.open("xb") as stream:stream.write(data)
if data!=path.read_bytes():raise RuntimeError("Backup write failed")
path.with_suffix(".sha256").write_text(sha+"  "+path.name+"\n",encoding="ascii")
print("Verified",path,sha,"blank trailing bytes",len(data)-len(data.rstrip(b"\xff")))
