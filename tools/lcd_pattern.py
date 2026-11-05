#!/usr/bin/env python3
"""Show a test pattern on a PO's LCD over SWD, for mapping which COM/SEG drives what.

Halts the firmware so it can't overwrite the pattern. The pattern stays up after this
exits. Power cycle to run the firmware again.

A segment is identified by which patterns light it: its COM by com0-com3, its SEG number
by segbit0-segbit5 (each lights the SEG lines with that bit of their number set).

  lcd_pattern.py all | off | com0..com3 | segbit0..segbit5 | seg:N | com:C,seg:N
  lcd_pattern.py cells:C.S,C.S,...   (any list of COM.SEG cells)
"""
import os
import re
import subprocess
import sys

LCD_SEGD = (0x4008A040, 0x4008A044, 0x4008A048, 0x4008A04C)  # SEGD0L-3L, SEG0-31
LCD_SEGDH = (0x4008A050, 0x4008A054, 0x4008A058, 0x4008A05C)  # SEGD0H-3H, SEG32-39
NUM_SEGS = 40

# LED matrix pins share LCD SEG lines. Left disabled, the LCD driver pushes its waveform
# through the LEDs, so hold them off as GPIOs: rows low, columns high. (port base, pin)
GPIO_PA, GPIO_PB, GPIO_PC = 0x40006000, 0x40006024, 0x40006048
LED_ROWS = ((GPIO_PC, 0), (GPIO_PA, 5), (GPIO_PB, 3), (GPIO_PB, 15))
LED_COLS = ((GPIO_PB, 1), (GPIO_PA, 6), (GPIO_PA, 3), (GPIO_PA, 1))
GPIO_MODE_PUSHPULL = 4
GPIO_DOUTSET, GPIO_DOUTCLR = 0x10, 0x14


def led_off_lines(base, pin, dout_offset):
    """OpenOCD lines that set one LED pin's level and make it a push-pull output."""
    reg = base + (4 if pin < 8 else 8)
    shift = (pin & 7) * 4
    return [f"mww {base + dout_offset:#x} {1 << pin:#x}",
            f"mem2array v 32 {reg:#x} 1",
            f"mww {reg:#x} [expr {{($v(0) & ~{0xF << shift:#x}) | {GPIO_MODE_PUSHPULL << shift:#x}}}]"]


def cells(pattern):
    """Return the set of (com, seg) cells a pattern lights."""
    everything = {(c, s) for c in range(4) for s in range(NUM_SEGS)}
    if pattern == "all":
        return everything
    if pattern == "off":
        return set()
    if m := re.fullmatch(r"com([0-3])", pattern):
        return {x for x in everything if x[0] == int(m[1])}
    if m := re.fullmatch(r"segbit([0-5])", pattern):
        return {x for x in everything if x[1] >> int(m[1]) & 1}
    if m := re.fullmatch(r"seg:(\d+)", pattern):
        return {x for x in everything if x[1] == int(m[1])}
    if m := re.fullmatch(r"com:([0-3]),seg:(\d+)", pattern):
        return {(int(m[1]), int(m[2]))}
    if pattern.startswith("cells:"):
        return {tuple(int(n) for n in c.split(".")) for c in pattern[6:].split(",")}
    sys.exit(__doc__)


def script(lit):
    lines = ["adapter speed 100", "init", "halt"]
    for base, pin in LED_ROWS:
        lines += led_off_lines(base, pin, GPIO_DOUTCLR)
    for base, pin in LED_COLS:
        lines += led_off_lines(base, pin, GPIO_DOUTSET)
    for com in range(4):
        low = sum(1 << s for c, s in lit if c == com and s < 32)
        high = sum(1 << (s - 32) for c, s in lit if c == com and s >= 32)
        lines += [f"mww {LCD_SEGD[com]:#x} {low:#x}", f"mww {LCD_SEGDH[com]:#x} {high:#x}"]
    lines += ["mdw 0x4008A040 8", "shutdown"]
    return "\n".join(lines) + "\n"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    cfg = os.path.join(root, "build", "lcd_pattern.cfg")
    with open(cfg, "w") as f:
        f.write(script(cells(sys.argv[1])))
    ocd = os.path.join(root, "..", "openocd")
    cmd = [os.path.join(ocd, "src", "openocd"), "-s", os.path.join(ocd, "tcl"),
           "-f", "interface/cmsis-dap.cfg", "-c", "transport select swd",
           "-f", "target/efm32.cfg", "-f", cfg]
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        out, _ = proc.communicate(timeout=20)
    except subprocess.TimeoutExpired:
        proc.kill()
        sys.exit("OpenOCD hung: the probe may need a replug.")
    print("\n".join(l for l in out.splitlines() if re.search(r"Error|0x4008a0|halted", l)))
    sys.exit(proc.returncode)


if __name__ == "__main__":
    main()
