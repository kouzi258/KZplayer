"""Cross-build the firmware. No flashing and no network access in this script."""
from pathlib import Path
import argparse, concurrent.futures, os, shutil, subprocess, sys
ROOT = Path(__file__).resolve().parents[1]
DEFAULT = ROOT.parents[1] / "build" / "lingxi"
parser = argparse.ArgumentParser()
parser.add_argument("--cube", type=Path, default=os.getenv("STM32_CUBE_F1","E:/CuBeStm32/STM32Cube/Repository/STM32Cube_FW_F1_V1.8.7"))
parser.add_argument("--gcc", type=Path, default=os.getenv("ARM_GCC_BIN",str(DEFAULT/"toolchains"/"bin")))
parser.add_argument("--out", type=Path, default=DEFAULT/"obj")
parser.add_argument("--check", action="store_true",help="Build read-only hardware diagnostic instead of player")
parser.add_argument("--music", type=Path,help="Optional FAT12 image to replace the internal demo")
args=parser.parse_args()
out=args.out.resolve()
out.mkdir(parents=True,exist_ok=True)
def run(cmd):
    subprocess.run([str(x) for x in cmd],check=True,cwd=out)
def tool(name):
    name="arm-none-eabi-"+name
    app=shutil.which(name,path=str(args.gcc.resolve())) or shutil.which(name)
    if not app: raise SystemExit("Install Arm GNU toolchain and pass --gcc <bin>")
    return app
cube=args.cube.resolve()
cmsis=cube/"Drivers/CMSIS"
cpu=cmsis/"Device/ST/STM32F1xx"
hal=cube/"Drivers/STM32F1xx_HAL_Driver"
fat=cube/"Middlewares/Third_Party/FatFs/src"
if not (fat/"ff.c").is_file(): raise SystemExit("Pass --cube <STM32Cube_FW_F1_V1.8.7>")
gcc=tool("gcc")
sources=[cpu/"Source/Templates/gcc/startup_stm32f103xe.s",cpu/"Source/Templates/system_stm32f1xx.c"]
for unit in ("hal","hal_rcc","hal_rcc_ex","hal_gpio","hal_cortex","hal_flash","hal_flash_ex","hal_dma","hal_sd","ll_sdmmc","hal_i2c","hal_pwr","hal_i2s"):
    sources.append(hal/"Src"/("stm32f1xx_"+unit+".c"))
if args.check:
    sources += [ROOT/"src/board.c",ROOT/"src/audio.c",ROOT/"tests/check.c"]
else:
    sources += [fat/"ff.c",fat/"option/ccsbcs.c"]+sorted((ROOT/"src").glob("*.c"))
    run([sys.executable,ROOT/"tools/assets.py",out]+([args.music.resolve()] if args.music else []))
    sources.append(out/"assets.S")
base=[gcc,"-mcpu=cortex-m3","-mthumb","-mfloat-abi=soft","-Os","-g2","-ffunction-sections","-fdata-sections","-fno-common","-DSTM32F103xE","-DUSE_HAL_DRIVER","--specs=nano.specs"]
if args.check: base+=["-DLX_FACTORY"]
for folder in (ROOT/"src",out,hal/"Inc",cmsis/"Include",cpu/"Include",fat):
    base+=["-I",folder]
def build(src):
    obj=out/(src.name+".o")
    flags=["-std=gnu11"] if src.suffix==".c" else []
    if ROOT in src.parents: flags+=["-Wall","-Wextra","-Werror","-Wno-unused-parameter","-Wno-missing-field-initializers"]
    run(base+flags+["-c",src,"-o",obj])
    return obj
with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
    objects=list(pool.map(build,sources))
name="check" if args.check else "lingxi"
elf=out/(name+".elf")
run(base+objects+["-T",ROOT/"board.ld","-Wl,--gc-sections,-Map="+name+".map","--specs=nosys.specs","-o",elf])
for fmt,ext in [("binary","bin"),("ihex","hex")]:
    run([tool("objcopy"),"-O",fmt,elf,out/(name+"."+ext)])
run([tool("size"),elf])
print(elf.with_suffix(".bin"))
