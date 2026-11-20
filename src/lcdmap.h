/* Digit segment wiring from https://hackingthepo.weebly.com/ (generated from its tables).
 * Each model wires the digits differently. The page has no PO-24 map, so that one was
 * traced from photos of test patterns (see lcd_map_photos.md).
 * { COM, SEG } for segments A-G of the digits left to right. */

#ifdef MODEL_PO16
static const struct { uint8_t com, seg; } digit_map[3][7] = {
  { {0, 3}, {1, 3}, {2, 3}, {3, 3}, {2,25}, {0,25}, {1,25} },
  { {0, 4}, {1, 4}, {2, 4}, {3, 4}, {2, 2}, {0, 2}, {1, 2} },
  { {0,24}, {1,24}, {2,24}, {3,24}, {2, 1}, {0, 1}, {1, 1} },
};
#endif

#ifdef MODEL_PO14
static const struct { uint8_t com, seg; } digit_map[3][7] = {
  { {0, 3}, {0, 2}, {2, 2}, {3, 3}, {2, 3}, {1, 3}, {1, 2} },
  { {0, 4}, {0, 1}, {2, 1}, {3, 4}, {2, 4}, {1, 4}, {1, 1} },
  { {0,24}, {0, 0}, {2, 0}, {3,24}, {2,24}, {1,24}, {1, 0} },
};
#endif

#ifdef MODEL_PO12
static const struct { uint8_t com, seg; } digit_map[3][7] = {
  { {3,29}, {2,29}, {1,29}, {0,29}, {1, 5}, {3, 5}, {2, 5} },
  { {3, 3}, {2, 3}, {1, 3}, {0, 3}, {1,25}, {3,25}, {2,25} },
  { {3, 4}, {2, 4}, {1, 4}, {0, 4}, {1, 2}, {3, 2}, {2, 2} },
};
#endif

#ifdef MODEL_PO24
static const struct { uint8_t com, seg; } digit_map[3][7] = {
  { {3, 1}, {2, 1}, {1, 1}, {0, 1}, {1, 4}, {3, 4}, {2, 4} },
  { {3, 0}, {2, 0}, {1, 0}, {0, 0}, {1,24}, {3,24}, {2,24} },
  { {3,28}, {2,28}, {1,28}, {0,28}, {1,26}, {3,26}, {2,26} },
};
#define LEADING_ONE 0, 4 /* the clock's 1X */
/* LCD drive: boost level 0-7 and contrast 0-31. See lcd_init. */
#define LCD_BOOST 0
#define LCD_CONTRAST 27
#endif

#ifdef MODEL_PO33
/* Traced by tools/lcd_trace/auto.py (docs/po33_lcd_map.md). */
static const struct { uint8_t com, seg; } digit_map[3][7] = {
  { {3,24}, {2,24}, {1,24}, {0,24}, {1, 1}, {3, 1}, {2, 1} },
  { {3,26}, {2,26}, {1,26}, {0,26}, {1, 0}, {3, 0}, {2, 0} },
  { {3,27}, {2,27}, {1,27}, {0,27}, {1,28}, {3,28}, {2,28} },
};
#define LEADING_ONE 0, 1
/* Full drive: the K.O.'s glass fades at the PO-24 setting whenever neighbouring SEG lines
 * switch against each other. */
#define LCD_BOOST 7
#define LCD_CONTRAST 31
#endif
