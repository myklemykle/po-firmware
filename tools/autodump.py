#!/usr/bin/env python3
"""Dump futel's saved knob moves (automation lanes) from a PO over the Pocket Integrator.

Reads the newer of the two flash banks (src/automation.c) with the PO stopped, and prints each
lane: pattern, sound and kind (A0 A's note length, A1 A's pitch, B0 B's speed, B1 B's formants,
BL B's live note lengths), then its 64 points, 4 a step, '.' where never recorded.

  ../syncmaker/test/.venv/bin/python tools/autodump.py [port] [--pattern N]   (N from 1)

Run with the syncmaker test venv; it imports integrator.py from ../syncmaker/test.
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "syncmaker", "test"))
from integrator import Integrator  # noqa: E402

FLASH_BYTES = 256 * 1024
AREA_START = FLASH_BYTES - 4 * 4096          # patstore's log pages
BANK_BYTES = 2048 * 9                        # AUTOMATION_BANK_BYTES
BANKS = [AREA_START - 2 * BANK_BYTES, AREA_START - BANK_BYTES]
LANES = {0x504F4133: 231, 0x504F4132: 255}  # POA3, and POA2 from before the stack got 2KB
POINTS = 64
KINDS = ["A0", "A1", "B0", "B1", "BL"]


def read_words(pi, addr, count):
    words = []
    while count:
        n = min(count, 256)
        for line in pi.run(f"poread 0x{addr:x} {n}"):
            parts = line.split()
            if len(parts) > 2 and parts[1].startswith("0x"):
                words += [int(w, 16) for w in parts[2:]]
        addr += 4 * n
        count -= n
    return words


def main():
    args = sys.argv[1:]
    only = None
    if "--pattern" in args:
        i = args.index("--pattern")
        only = int(args[i + 1]) - 1
        del args[i:i + 2]
    port = args[0] if args else "socket://localhost:4000"
    pi = Integrator(port, timeout=15)
    try:
        best = None
        for bank in BANKS:
            magic, seq = read_words(pi, bank, 2)
            if magic in LANES and (best is None or (seq - best[1]) & 0xFFFFFFFF < 0x80000000):
                best = (bank, seq, LANES[magic])
        if best is None:
            print("no saved knob moves")
            return
        max_lanes = best[2]
        words = read_words(pi, best[0] + 8, ((max_lanes + 1) * 2 + max_lanes * POINTS) // 4)
    finally:
        pi.close()
    raw = struct.pack(f"<{len(words)}I", *words)
    keys = struct.unpack_from(f"<{max_lanes + 1}H", raw)
    points = raw[(max_lanes + 1) * 2:]
    used = 0
    print(f"bank 0x{best[0]:x}, save #{best[1]}")
    for lane in range(max_lanes):
        key = keys[lane]
        if key == 0xFFFF:
            continue
        used += 1
        pattern, sound, kind = key >> 8 & 0xF, key >> 4 & 0xF, key & 0xF
        if only is not None and pattern != only:
            continue
        values = struct.unpack_from(f"<{POINTS}b", points, lane * POINTS)
        cells = ["." if v == -128 else str(v) for v in values]
        steps = " | ".join(" ".join(f"{c:>4}" for c in cells[s * 4:s * 4 + 4]) for s in range(16))
        name = KINDS[kind] if kind < len(KINDS) else f"k{kind}"
        print(f"lane {lane:3} pattern {pattern + 1:2} sound {sound + 1:2} {name}: {steps}")
    print(f"{used} of {max_lanes} lanes in use")


if __name__ == "__main__":
    main()
