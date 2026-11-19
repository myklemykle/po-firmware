# Tracing an LCD from photos

Rough scripts from tracing the PO-24, kept to reuse on other models.

1. Photograph `lcd_pattern.py` patterns `all`, `com0`-`com3` and `segbit0`-`segbit5`, keeping
   the framing similar and getting the whole LCD in each shot.
2. In `align.py`, set the photo numbers and rough LCD corners, read from each photo.
3. Run `align.py OUT PHOTO_DIR`, then `decode.py OUT`, then `viz2.py OUT`, with opencv-python-headless
   and numpy. `viz2.png` labels each region with its COM.SEG address.
4. Thin strokes can lose a bit, so sanity-check addresses against the SEG lines the display
   really uses, then name the cells as in `tools/po24_lcd_map.py`.
