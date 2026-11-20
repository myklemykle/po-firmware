# Tracing an LCD from photos

## The quick way (used for the PO-33 K.O.)

1. `make APP=lcdtest` and flash it. It shows 18 test frames; any numbered key goes to the
   next, write goes back, and the LEDs count the frame (see `src/lcdtest.c`). It drives the LCD
   at full strength: at gentle settings some glass fades on the bit patterns.
2. Photograph all 18 frames in order, hand-held is fine, with the whole LCD in every shot.
3. `auto.py OUT photo1 ... photo18` (opencv-python-headless and numpy). It lines the photos
   up by itself, finds the LCD, and writes `OUT/map.png` with every region labelled COM.SEG,
   plus `OUT/cells.json`. If the set starts at a later frame, add `--first N`.
4. Name the cells in a `tools/<model>_lcd_map.py`, like `tools/po33_lcd_map.py`.

## The old way (used for the PO-24)

1. Photograph `lcd_pattern.py` patterns `all`, `com0`-`com3` and `segbit0`-`segbit5`, keeping
   the framing similar and getting the whole LCD in each shot.
2. In `align.py`, set the photo numbers and rough LCD corners, read from each photo.
3. Run `align.py OUT PHOTO_DIR`, then `decode.py OUT`, then `viz2.py OUT`, with opencv-python-headless
   and numpy. `viz2.png` labels each region with its COM.SEG address.
4. Thin strokes can lose a bit, so sanity-check addresses against the SEG lines the display
   really uses, then name the cells as in `tools/po24_lcd_map.py`.
