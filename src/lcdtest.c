/* LCD mapping firmware: steps through test frames for photographing, one per key press.
 *
 * Any numbered key or play shows the next frame, write goes back one. The LEDs count the
 * frame, so each photo says which frame it is: frame n lights LED n, and frames 16 and up
 * light LED n - 16 with LED 16 (the last). The frames, in order:
 *
 *   0 off, 1 all,
 *   2-5 com0-com3 (every SEG on one COM),
 *   6-11 segbit0-segbit5 (every COM, on the SEG lines with that bit of their number set),
 *   12-17 the same six inverted (the SEG lines with that bit clear).
 *
 * Comparing each segbit photo with its inverse reads a cell's SEG number bit by bit without
 * guessing a darkness threshold. tools/lcd_trace/auto.py decodes a set of these photos.
 */
#include "board.h"

#define NUM_COMS 4
#define NUM_SEGS 40
#define NUM_FRAMES 18

static void show_frame(int frame)
{
  lcd_clear();
  for (int com = 0; com < NUM_COMS; com++) {
    for (int seg = 0; seg < NUM_SEGS; seg++) {
      int on;
      if (frame == 0) {
        on = 0;
      } else if (frame == 1) {
        on = 1;
      } else if (frame < 6) {
        on = com == frame - 2;
      } else if (frame < 12) {
        on = (seg >> (frame - 6)) & 1;
      } else {
        on = !((seg >> (frame - 12)) & 1);
      }
      lcd_cell(com, seg, on);
    }
  }
  lcd_flush();

  for (int i = 0; i < 16; i++) {
    led_level[i] = LED_OFF;
  }
  led_level[frame % 16] = LED_MID;
  if (frame >= 16) {
    led_level[15] = LED_MID;
  }
}

int main(void)
{
  board_init();
  lcd_init();
  /* Full drive. At futel's gentle setting the K.O.'s bigger glass fades out whenever
   * neighbouring SEG lines switch against each other, which blanks most segbit frames. Off
   * segments may ghost faintly at this level; the decoder compares frames, so that's fine. */
  LCD->DISPCTRL = (LCD->DISPCTRL & ~(_LCD_DISPCTRL_CONLEV_MASK | _LCD_DISPCTRL_VBLEV_MASK))
                  | (31UL << _LCD_DISPCTRL_CONLEV_SHIFT) | (7UL << _LCD_DISPCTRL_VBLEV_SHIFT);
  keys_init();
  led_scan_start();

  int frame = 0;
  uint32_t held = 0;
  show_frame(frame);
  for (;;) {
    uint32_t keys = keys_read();
    uint32_t pressed = keys & ~held;
    held = keys;
    if (pressed & (0xffffUL | KEY_PLAY)) {
      frame = (frame + 1) % NUM_FRAMES;
      show_frame(frame);
    } else if (pressed & KEY_WRITE) {
      frame = (frame + NUM_FRAMES - 1) % NUM_FRAMES;
      show_frame(frame);
    }
    delay_us(1000);
  }
}
