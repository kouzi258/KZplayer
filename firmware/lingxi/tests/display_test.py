"""Compare the Lingxi ILI9341's GRAM to its RGB565 source on a static, paused screen.
Requires the board's USB2 UART and a single DAPLink. No reset, flash, playback
changes or pixel writes. The LCD read window is set to the entire display.
"""
import argparse
import hashlib
import json
import struct
import time
from pathlib import Path

import serial
from serial.tools import list_ports
from pyocd.core.helpers import ConnectHelper
from pyocd.core.session import Session
from pyocd.coresight.ap import (APv1Address, AccessPort, CSW_ADDRINC, CSW_SIZE, CSW_SIZE16,
                                 MEM_AP_CSW, MEM_AP_DRW, MEM_AP_TAR)
from pyocd.probe.debug_probe import DebugProbe

from serial_test import identify

CMD, DATA, SHADOW = 0x64000000, 0x64100000, 0x600B0000
W, H = 320, 240


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def check_paused(link):
    link.write(b"LX 3981 STATUS\n")
    deadline = time.monotonic() + 3
    while time.monotonic() < deadline:
        line = link.readline(1600)
        if not line.startswith(b"{"):
            continue
        reply = json.loads(line)
        if reply.get("device") == "LX1" and reply.get("seq") == 3981:
            require(reply["ok"] and reply["lcd"] == 0x9341, "No ILI9341 detected")
            require(reply["mode"] == "local" and not reply["playing"] and not reply["sleep"],
                    "Pause in independent mode, cancel timer and close QtMusic")
            return reply["track"], reply["position"]
    raise RuntimeError("No status from Lingxi")


def read_gram(ap):
    # In 16-bit 8080 mode each pair of pixels returns RG, BR, GB.
    # Fixed-address, halfword transfers avoid duplicated data on FSMC.
    for reg, last in ((0x2A, W - 1), (0x2B, H - 1)):
        ap.write16(CMD, reg)
        for value in (0, 0, last >> 8, last & 255):
            ap.write16(DATA, value)
    ap.write16(CMD, 0x2E)
    ap.read16(DATA)  # dummy
    old = ap.read_reg(MEM_AP_CSW)
    rgb = bytearray()
    try:
        ap.write_reg(MEM_AP_CSW, (old & ~(CSW_ADDRINC | CSW_SIZE)) | CSW_SIZE16)
        ap.write_reg(MEM_AP_TAR, DATA)
        count = W * H * 3 // 2
        while count:
            n = min(512, count)
            words = ap.dp.read_ap_multiple(ap.address.address + MEM_AP_DRW, n)
            rgb.extend(struct.pack(f">{n}H", *(word & 65535 for word in words)))
            count -= n
    finally:
        ap.write_reg(MEM_AP_CSW, old)
        ap.write16(CMD, 0)  # NOP, terminate the memory read
    return bytes(rgb)


def read_shadow(ap):
    return b"".join(struct.pack("<512I", *ap.read_memory_block32(SHADOW + offset, 512))
                    for offset in range(0, W * H * 2, 2048))


def inspect(ap):
    require((ap.read32(0xE0042000) & 4095) == 0x414 and ap.read16(0x1FFFF7E0) == 512,
            "Unexpected target")
    require((ap.read32(0xA0000008) & 0x1011) == 0x1011, "FSMC NE2 not ready")

    def register(reg, size=1):
        ap.write16(CMD, reg)
        ap.read16(DATA)
        return int.from_bytes(bytes(ap.read16(DATA) & 255 for _ in range(size)), "big")

    require(register(0xD3, 3) == 0x9341, "Unexpected display controller")
    status = register(0x09, 4)
    result = {
        "id": "0x9341", "power": hex(register(0x0A)), "orientation": hex(register(0x0B)),
        "format": register(0x0C) & 7, "inversion": bool(status & (1 << 13)),
        "brightness": register(0x52), "control": hex(register(0x54)),
        "pb8": (ap.read32(0x40010C08) >> 8) & 1,
    }
    before = read_shadow(ap)
    rgb = read_gram(ap)
    require(before == read_shadow(ap), "Screen changed during capture. Use a paused track with short lines")
    pixels = [(r >> 3) << 11 | (g >> 2) << 5 | (b >> 3) for r, g, b in struct.iter_unpack("BBB", rgb)]
    expected = struct.unpack(f"<{W * H}H", before)
    result.update(pixels=len(pixels), matched=sum(x == y for x, y in zip(pixels, expected)),
                  colors=len(set(pixels)), rgb_sha256=hashlib.sha256(rgb).hexdigest())
    return result, rgb


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--png", type=Path, help="Save the actual panel memory image locally")
    args = parser.parse_args()
    ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == (0x1A86, 0x7522)]
    probes = ConnectHelper.get_all_connected_probes(blocking=False)
    require(len(ports) == len(probes) == 1 and "DAPLink" in probes[0].product_name,
            "Connect only the Lingxi board and its PWLINK2")
    with serial.Serial(None, baudrate=115200, timeout=0.25, write_timeout=1) as link:
        link.dtr = link.rts = False
        link.port = ports[0]
        link.open()
        identify(link)
        position = check_paused(link)
        session = Session(probes[0], options={"no_config": True, "target_override": "cortex_m",
                         "auto_unlock": False, "connect_mode": "attach", "frequency": 1000000})
        try:
            session.open(init_board=False)
            dp = session.board.target.dp
            dp.connect(DebugProbe.Protocol.SWD)
            try:
                result, rgb = inspect(AccessPort.create(dp, APv1Address(0)))
            finally:
                dp.disconnect()
        finally:
            session.close()
        require(check_paused(link) == position, "Track or position changed during capture")
    result.update(track=position[0], position=position[1])
    print(json.dumps(result, indent=2))
    require(result["power"] == "0x9c" and result["orientation"] == "0x28" and result["format"] == 5
            and result["inversion"] and result["pb8"] == 1 and result["brightness"] == 255
            and result["control"] == "0x24", "Panel setup differs from the verified Lingxi module")
    require(result["matched"] == W * H and result["colors"] > 1, "Display memory differs or is blank")
    if args.png:
        from PIL import Image
        Image.frombytes("RGB", (W, H), rgb).save(args.png, format="PNG")


if __name__ == "__main__":
    main()
