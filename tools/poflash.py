#!/usr/bin/env python3
"""Flash a PO firmware image through the Pocket Integrator (syncmaker): upload, po flash, po info.

  ../syncmaker/test/.venv/bin/python tools/poflash.py build/PO24/futel/futel.bin [port]

The port defaults to socket://localhost:4000 (the remote station); on the desk it's the PI's
/dev/cu.usbmodem*. Refuses to flash anything but an unlocked PO running futel or potest.
"""
import os
import sys
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "syncmaker", "test"))
from integrator import Integrator  # noqa: E402


def main():
    path = sys.argv[1]
    port = sys.argv[2] if len(sys.argv) > 2 else "socket://localhost:4000"
    image = open(path, "rb").read()
    pi = Integrator(port, timeout=5)
    try:
        status = pi.run("po status")[-1]
        info = pi.run("po info")[-1]
        print(status)
        print(info)
        if not status.startswith("po unlocked") or "app=" not in info:
            sys.exit("not an unlocked PO running our firmware: not flashing")
        if pi.upload("po.bin", image) != zlib.crc32(image):
            sys.exit("upload CRC mismatch")
        end = lambda l: l.startswith(("po flashed", "po error", "po absent", "po busy"))
        print(pi.run_long("po flash", end, 300)[-1])
        print(pi.run("po info")[-1])
    finally:
        pi.close()


if __name__ == "__main__":
    main()
