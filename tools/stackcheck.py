#!/usr/bin/env python3
"""How deep a PO's stack has ever gone, from the marks startup.c paints below it.

  ../syncmaker/test/.venv/bin/python tools/stackcheck.py build/PO24/futel/futel.map [port]

Reads RAM from __bss_end (from the map of the build that's running) to the top. The PO must
be stopped: the PI can't read over SWD while the Play LED owns SWCLK.
"""
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "syncmaker", "test"))
from integrator import Integrator  # noqa: E402

MARK = 0x57AC57AC
RAM_TOP = 0x20008000


def main():
    map_text = open(sys.argv[1]).read()
    bss_end = int(re.search(r"(0x[0-9a-f]+)\s+__bss_end = \.", map_text).group(1), 16)
    port = sys.argv[2] if len(sys.argv) > 2 else "socket://localhost:4000"
    pi = Integrator(port, timeout=15)
    words, addr = [], bss_end
    try:
        while addr < RAM_TOP:
            n = min(256, (RAM_TOP - addr) // 4)
            for line in pi.run(f"poread 0x{addr:x} {n}"):
                parts = line.split()
                if len(parts) > 2 and parts[1].startswith("0x"):
                    words += [int(w, 16) for w in parts[2:]]
            addr += 4 * n
    finally:
        pi.close()
    untouched = 0
    while untouched < len(words) and words[untouched] == MARK:
        untouched += 1
    free = RAM_TOP - bss_end
    print(f"stack room {free} bytes above .bss; deepest use {free - 4 * untouched} bytes; "
          f"{4 * untouched} never touched")


if __name__ == "__main__":
    main()
