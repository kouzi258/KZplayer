"""One connected DAPLink + STM32F103ZE. Back up all internal Flash, program and verify."""
import argparse, hashlib, time, struct
from pathlib import Path
from pyocd.core.helpers import ConnectHelper
from pyocd.core.session import Session
from pyocd.flash.file_programmer import FileProgrammer
parser=argparse.ArgumentParser()
parser.add_argument("bin",type=Path)
parser.add_argument("--pack",default="D:/STM32Pack/.Download/Keil.STM32F1xx_DFP.2.4.1.pack")
parser.add_argument("--backup",type=Path,default=Path(__file__).resolve().parents[3]/"output/backups/lingxi")
parser.add_argument("--program",action="store_true",help="Without this flag only read and compare")
args=parser.parse_args()
image=args.bin.read_bytes()
start=0x08000000
size=512*1024
def require(ok,msg):
    if not ok: raise SystemExit(msg)
require(8<=len(image)<=size,"Invalid firmware length")
sp,reset=struct.unpack("<II",image[:8])
require(0x20000000<sp<=0x20010000 and start<reset<start+len(image) and reset&1,"Invalid F103 vector table")
probes=ConnectHelper.get_all_connected_probes(blocking=False)
require(len(probes)==1 and 'DAPLink' in probes[0].product_name,"Connect exactly one DAPLink")
options={"pack":[args.pack],"target_override":"stm32f103ze","frequency":1000000,
         "no_config":True,"connect_mode":"halt" if args.program else "attach","auto_unlock":False,"resume_on_disconnect":True,
         "hide_programming_progress":True}
def digest(buf):return hashlib.sha256(buf).hexdigest()
with Session(probes[0],options=options) as s:
    target=s.target
    ap=target.dp.aps[0]
    require((ap.read32(0xE0042000)&4095)==0x414 and ap.read16(0x1ffff7e0)==512,"Wrong device")
    def read(n):
        return b"".join(bytes(ap.read_memory_block8(start+i,min(4096,n-i))) for i in range(0,n,4096))
    if args.program:
        original=read(size)
        sha=digest(original)
        args.backup.mkdir(parents=True,exist_ok=True)
        path=args.backup/("firmware-"+sha[:16]+".bin")
        known=next((p for p in args.backup.glob("*.bin") if digest(p.read_bytes())==sha),None)
        if not known:
            require(original==read(size),"Unstable SWD read, aborted before programming")
            with path.open("xb") as stream:stream.write(original)
            path.with_suffix(".sha256").write_text(sha+"  "+path.name+"\n",encoding="ascii")
            known=path
        require(digest(known.read_bytes())==sha,"Backup verification failed")
        print("Saved and verified:",known,flush=True)
        if image!=original[:len(image)]:
            target.reset_and_halt()
            FileProgrammer(s,chip_erase="sector",smart_flash=True,trust_crc=False,
                           keep_unwritten=True).program(
                str(args.bin.resolve()),file_format="bin",base_address=start)
    verify=read(len(image))
    require(verify==image,"Readback mismatch, restore the reported backup")
    print("Verified:",len(image),digest(verify),flush=True)
    if args.program:
        target.reset()
        time.sleep(0.3)
        print("State:",target.get_state())
