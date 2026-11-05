#!/usr/bin/env python3
"""Generate the PO-24 LCD map: docs/po24_lcd_map.jpg, docs/po24_lcd_map.md and src/po24_lcd.h.

Cell addresses were traced from photos of tools/lcd_pattern.py test patterns (see
lcd_map_photos.md). Label positions are pixels on docs/po24_lcd_all_on.jpg.

Needs opencv-python-headless.
"""
import os

import cv2

DOCS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs")

# LCD pin -> (EFM32 pin, LCD_SEG line), from hackingthepo.weebly.com, which traced a PO-1x.
# The LED pins don't appear: the LCD doesn't use those lines.
PINS = {5: ("PB5", 22), 6: ("PB6", 23), 7: ("PB2", 34), 8: ("PA7", 35), 9: ("PA8", 36),
        10: ("PA9", 37), 11: ("PB4", 21), 12: ("PA11", 39), 13: ("PA10", 38), 14: ("PB0", 32),
        15: ("PD12", 31), 16: ("PD11", 30), 17: ("PF9", 27), 18: ("PD9", 28), 19: ("PF8", 26),
        20: ("PF2", 0), 21: ("PF6", 24), 22: ("PF3", 1), 23: ("PE8", 4), 24: ("PF4", 2),
        25: ("PF5", 3), 26: ("PF7", 25), 27: ("PD10", 29), 28: ("PE9", 5), 29: ("PE12", 8),
        30: ("PE14", 10), 31: ("PE11", 7), 32: ("PE13", 9), 33: ("PE15", 11), 34: ("PA15", 12),
        35: ("PA0", 13), 36: ("PE10", 6), 37: ("PA2", 15), 38: ("PA4", 17)}

# (COM, SEG): (name, what it is, label x, label y)
CELLS = {}


def cell(com, seg, name, what, x, y):
    assert (com, seg) not in CELLS and all(v[0] != name for v in CELLS.values())
    CELLS[com, seg] = (name, what, x, y)


# Digits: A-G per seven-segment convention, numbered like the website's maps.
for digit, abcd, fge, xs in ((2, 1, 4, (1214, 1186, 1240)), (3, 0, 24, (1303, 1275, 1328)),
                             (4, 28, 26, (1389, 1362, 1416))):
    mid, left, right = xs
    for com, seg_name, x, y in ((3, "A", mid, 55), (2, "B", right, 86), (1, "C", right, 142),
                                (0, "D", mid, 174)):
        cell(com, abcd, f"{digit}{seg_name}", f"Digit {digit} segment {seg_name}", x, y)
    for com, seg_name, x, y in ((3, "F", left, 86), (2, "G", mid, 115), (1, "E", left, 142)):
        cell(com, fge, f"{digit}{seg_name}", f"Digit {digit} segment {seg_name}", x, y)
cell(0, 4, "1X", "Leading 1", 1154, 112)

# Note grid: 01-32, left to right, top to bottom.
GRID_SEGS = (9, 7, 10, 8, 5, 29, 25, 3)
GRID_X = (535, 606, 676, 747, 818, 889, 960, 1031)
GRID_Y = (62, 121, 178, 234)
for row, com in enumerate((3, 2, 1, 0)):
    for col, seg in enumerate(GRID_SEGS):
        cell(com, seg, f"{row * 8 + col + 1:02}", f"Grid row {row + 1}, column {col + 1}",
             GRID_X[col], GRID_Y[row])

# Keys under the grid: K1-K8, left to right.
for i, (com, seg) in enumerate(((0, 15), (1, 15), (2, 15), (3, 15), (3, 2), (2, 2), (1, 2), (0, 2))):
    cell(com, seg, f"K{i + 1}", f"Key {i + 1} under the grid", 538 + i * 70, 338)

# EQ bars: A1-A8 and B1-B8, bottom to top.
for i, (com, seg) in enumerate(((3, 38), (2, 38), (1, 38), (0, 38), (0, 30), (1, 30), (2, 30), (3, 30))):
    cell(com, seg, f"A{i + 1}", f"Left EQ bar {i + 1} from the bottom", 1445, 528 - i * 23.3)
for i, (com, seg) in enumerate(((3, 32), (2, 32), (1, 32), (0, 32), (0, 31), (1, 31), (2, 31), (3, 31))):
    cell(com, seg, f"B{i + 1}", f"Right EQ bar {i + 1} from the bottom", 1506, 528 - i * 23.3)

for args in (
    (0, 22, "HH", "HIP-HOP", 165, 203),
    (1, 22, "DC", "DISCO", 120, 265),
    (2, 22, "TH", "TECHNO", 165, 330),
    (3, 22, "TP", "Tape deck", 122, 490),
    (0, 23, "RC", "Record", 238, 98),
    (1, 23, "PL", "Play", 366, 100),
    (2, 23, "MA", "Mic arm and tab", 330, 205),
    (3, 23, "MC", "Left microphone", 232, 402),
    (1, 34, "LH", "Left headphones", 350, 268),
    (2, 34, "LB", "Left ball and marks", 337, 398),
    (3, 34, "DK", "Floppy disk", 300, 522),
    (3, 17, "ML", "Metronome left arm", 56, 110),
    (0, 17, "MR", "Metronome right arm", 126, 110),
    (3, 37, "BK", "Printer and its thin lines, frame, metronome body, AB", 790, 435),
    (3, 35, "SQ", "Small square on the printer", 476, 445),
    (1, 35, "W1", "Inner paper curves, both sides", 1170, 386),
    (2, 35, "W2", "Outer paper curves, both sides", 1190, 356),
    (3, 36, "BC", "Bottom curves, both sides", 1164, 590),
    (0, 6, "T1", "Ticks beside the frame, both sides", 1132, 192),
    (3, 11, "D1", "Dotted columns, group 1", 1080, 117),
    (3, 12, "D2", "Dotted columns, group 2", 1080, 88),
    (3, 13, "D3", "Dotted columns, group 3", 1080, 158),
    (0, 21, "RH", "Right headphones", 1320, 230),
    (1, 21, "S1", "Blob above the speaker", 1236, 234),
    (2, 21, "SP", "Speaker", 1205, 268),
    (3, 21, "RM", "Right microphone", 1195, 334),
    (0, 24, "R1", "Blob right of the headphones", 1402, 268),
    (0, 26, "BR", "Bracket beside the battery", 1438, 255),
    (0, 27, "R2", "Blob beside the bracket", 1374, 287),
    (1, 27, "BT", "Battery and plug", 1492, 258),
    (2, 27, "PM", "PM", 1488, 155),
    (3, 27, "AM", "AM", 1495, 85),
    (0, 39, "EB", "Earbuds", 1323, 308),
    (1, 39, "AL", "ALT key", 1315, 380),
    (2, 39, "DM", "Diamond symbol", 1300, 487),
    (3, 39, "SR", "Serial port", 1313, 586),
):
    cell(*args)


def label(img, text, x, y):
    x, y = int(x * SCALE), int(y * SCALE)
    (w, h), _ = cv2.getTextSize(text, cv2.FONT_HERSHEY_SIMPLEX, 0.66, 2)
    cv2.rectangle(img, (x - w // 2 - 3, y - h // 2 - 4), (x + w // 2 + 3, y + h // 2 + 4),
                  (255, 255, 255), cv2.FILLED)
    cv2.putText(img, text, (x - w // 2, y + h // 2), cv2.FONT_HERSHEY_SIMPLEX, 0.66,
                (0, 0, 200), 2, cv2.LINE_AA)


SCALE = 1.5


def write_picture():
    img = cv2.imread(os.path.join(DOCS, "po24_lcd_all_on.jpg"))
    img = cv2.resize(img, None, fx=SCALE, fy=SCALE, interpolation=cv2.INTER_CUBIC)
    for name, _, x, y in CELLS.values():
        label(img, name, x, y)
    cv2.imwrite(os.path.join(DOCS, "po24_lcd_map.jpg"), img, [cv2.IMWRITE_JPEG_QUALITY, 88])


def write_table():
    lines = ["# PO-24 Office LCD map", "",
             "Generated by `tools/po24_lcd_map.py`. Traced from photos of test patterns on one",
             "PO-24 (TE010AS24B). The digits are confirmed by counting on the real display. The",
             "rest come from the photos and haven't been lit one at a time.",
             "", "![PO-24 LCD with segment names](po24_lcd_map.jpg)", "",
             "The small cells BC, BR, D1-D3, LB, R1, R2, S1, T1, W1 and W2 were lit together and",
             "showed the expected shapes with nothing stray. Which of them is which comes from the",
             "photos, so check one with `tools/lcd_pattern.py com:C,seg:N` before relying on it.", "",
             "## By LCD pin", "",
             "COM pins 1-4 are PE4-PE7 (LCD_COM0-3). `--` means nothing was found on that cell.", "",
             "| LCD pin | EFM32 | LCD_SEG | COM0 | COM1 | COM2 | COM3 |",
             "|---|---|---|---|---|---|---|"]
    for pin, (gpio, seg) in sorted(PINS.items()):
        row = [CELLS.get((c, seg), ("--",))[0] for c in range(4)]
        lines.append(f"| {pin} | {gpio} | {seg} | " + " | ".join(row) + " |")
    lines += ["", "## By name", "", "| Name | COM | SEG | What it is |", "|---|---|---|---|"]
    for (com, seg), (name, what, _, _) in sorted(CELLS.items(), key=lambda kv: kv[1][0]):
        lines.append(f"| {name} | {com} | {seg} | {what} |")
    with open(os.path.join(DOCS, "po24_lcd_map.md"), "w") as f:
        f.write("\n".join(lines) + "\n")


def write_header():
    by_name = {v[0]: k for k, v in CELLS.items()}
    lines = ["/* Generated by tools/po24_lcd_map.py. PO-24 LCD cells as COM, SEG, named as in",
             " * docs/po24_lcd_map.md. */", "#ifndef PO24_LCD_H", "#define PO24_LCD_H", ""]
    for name, (com, seg) in sorted(by_name.items()):
        if not (name.isdigit() or name[0] in "AB" and name[1:].isdigit() or name[0] == "K"):
            lines.append(f"#define CELL_{name} {com}, {seg}")
    groups = (("cell_grid", [f"{i:02}" for i in range(1, 33)]),
              ("cell_keys", [f"K{i}" for i in range(1, 9)]),
              ("cell_eq_a", [f"A{i}" for i in range(1, 9)]),
              ("cell_eq_b", [f"B{i}" for i in range(1, 9)]))
    for array, names in groups:
        lines += ["", f"static const uint8_t {array}[{len(names)}][2] = {{"]
        for i in range(0, len(names), 8):
            row = names[i:i + 8]
            lines.append("  " + " ".join(f"{{{by_name[n][0]},{by_name[n][1]}}}," for n in row))
        lines.append("};")
    lines += ["", "#endif"]
    path = os.path.join(os.path.dirname(DOCS), "src", "po24_lcd.h")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


def main():
    used = {seg for _, seg in CELLS}
    assert used <= {seg for _, seg in PINS.values()}, used - {seg for _, seg in PINS.values()}
    write_picture()
    write_table()
    write_header()
    print(f"{len(CELLS)} cells")


if __name__ == "__main__":
    main()
