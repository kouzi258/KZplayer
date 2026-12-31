"""Check a single Lingxi UART without the debug probe. Default is read-only."""
import argparse
import json
import time
from contextlib import nullcontext
from pathlib import Path

import serial
from serial.tools import list_ports


def identify(link):
    deadline = time.monotonic() + 5.0
    while time.monotonic() < deadline:
        if link.readline(1600).strip() == b"LXB1 QtMusic.Lingxi 1":
            return
    raise RuntimeError("No Lingxi banner. Check USB2, SW1 and close QtMusic.")


def run(link, seconds, output):
    seq = 0

    def request(command):
        nonlocal seq
        seq += 1
        link.write(f"LX {seq} {command}\n".encode("ascii"))
        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            data = link.readline(1600)
            if not data.startswith(b"{"):
                continue
            reply = json.loads(data)
            if reply.get("device") == "LX1" and reply.get("seq") == seq:
                if not reply.get("ok"):
                    raise RuntimeError(reply.get("error", "unexpected board error"))
                return reply
        raise TimeoutError(command.split()[0])

    keys = ("source", "tf", "track", "count", "list", "lists", "position", "cues",
            "mode", "playing", "volume", "sleep", "dma", "lost", "underruns", "fault")
    initial = request("STATUS")
    print(json.dumps({k: initial[k] for k in keys}), flush=True)
    if seconds == 0:
        return
    if initial["mode"] != "local" or initial["playing"] or initial["sleep"] or initial["fault"]:
        raise RuntimeError("Only run on a healthy, paused independent board without an active timer.")
    if not initial["count"] or initial["codec"] != 0x8311:
        raise RuntimeError("Missing library or codec.")
    last = None
    start = time.monotonic()
    with (output.open("x", encoding="utf-8") if output else nullcontext()) as log:
        try:
            if request("VOLUME 0")["localVolume"] != 0:
                raise RuntimeError("Cannot mute device.")
            request("TRACK 1")
            last_dma = initial["dma"]
            while True:
                reply = request("STATUS")
                sample = {k: reply[k] for k in keys}
                sample["elapsed"] = round(time.monotonic() - start, 2)
                if log:
                    print(json.dumps(sample), file=log, flush=True)
                if last != reply["track"]:
                    print(json.dumps(sample), flush=True)
                if (not reply["playing"] or reply["volume"] or reply["fault"]
                        or reply["lost"] != initial["lost"] or reply["underruns"] != initial["underruns"]
                        or reply["dma"] == last_dma):
                    raise RuntimeError(sample)
                last_dma, last = reply["dma"], reply["track"]
                if sample["elapsed"] >= seconds:
                    break
                time.sleep(min(3, max(0.05, seconds - sample["elapsed"])))
            print("PASSED", sample)
        finally:
            # Finish paused even after a failed assertion. Never end by unmuting a playing track.
            request("PAUSE")
            request(f"TRACK {initial['track']}")
            stopped = request("PAUSE")
            if stopped["playing"]:
                raise RuntimeError("Could not pause board, leaving volume at zero")
            request(f"SEEK {initial['position']}")
            request(f"VOLUME {initial['localVolume']}")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", help="Select a Lingxi CH340 when more than one is connected")
    ap.add_argument("--seconds", type=int, default=0, help="Opt-in muted playback soak, e.g. 1800")
    ap.add_argument("--log", type=Path)
    args = ap.parse_args()
    if args.seconds < 0:
        ap.error("--seconds cannot be negative")
    devices = [p.device for p in list_ports.comports() if p.vid == 0x1a86 and p.pid in (0x7522, 0x7523)
               and (not args.port or args.port.upper() == p.device.upper())]
    if len(devices) != 1:
        ap.error("Connect one supported UART or choose --port explicitly.")
    port = serial.Serial(port=None, baudrate=115200, timeout=0.2, write_timeout=1)
    port.dtr = False
    port.rts = False
    port.port = devices[0]
    with port as link:
        identify(link)
        run(link, args.seconds, args.log)


if __name__ == "__main__":
    main()
