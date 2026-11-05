/* Button and audio test: the 16 numbered keys play DTMF tones through the codec.
 *
 * At boot it beeps once to prove the audio path. The LCD shows the last key pressed, and that
 * key's LED lights while it's held. Hold BPM and press a key to set the volume, 1-16, as on
 * stock firmware. BPM alone shows the volume on the LCD and LEDs.
 */
#include "audio.h"
#include "sine_table.h"

/* Keys are laid out 4x4 like a DTMF keypad. */
static const uint16_t dtmf_low[4] = { 697, 770, 852, 941 };
static const uint16_t dtmf_high[4] = { 1209, 1336, 1477, 1633 };

static volatile uint32_t low_step, high_step;
static volatile int gate;

int16_t audio_render(void)
{
  static uint32_t low_phase, high_phase;
  static int32_t envelope; /* 0-256, ramps to avoid clicks */

  if (gate && envelope < 256) {
    envelope++;
  } else if (!gate && envelope > 0) {
    envelope--;
  }
  int32_t mix = (sine_table[low_phase >> 24] + sine_table[high_phase >> 24]) * 3 / 8;
  low_phase += low_step;
  high_phase += high_step;
  return (int16_t)(mix * envelope / 256);
}

static void play(uint32_t low_hz, uint32_t high_hz)
{
  low_step = audio_phase_step(low_hz);
  high_step = audio_phase_step(high_hz);
  gate = 1;
}

/* Lowest numbered key held, or -1. */
static int lowest_key(uint32_t keys)
{
  for (int i = 0; i < 16; i++) {
    if (keys & (1UL << i)) {
      return i;
    }
  }
  return -1;
}

int main(void)
{
  int held = -1, bpm_was_held = 0;

  board_init();
  lcd_init();
  lcd_show(0);
  keys_init();
  audio_init();

  play(1000, 1000);
  delay_us(250000);
  gate = 0;

  for (;;) {
    uint32_t keys = keys_read();
    int key = lowest_key(keys);
    int bpm_held = (keys & KEY_BPM) != 0;
    int lit;

    if (bpm_held) {
      if (key >= 0) {
        audio_set_volume(key);
      }
      if (!bpm_was_held || key >= 0) {
        lcd_show(audio_volume() + 1);
      }
      gate = 0;
      held = -2; /* no tone until keys are released after BPM */
      lit = audio_volume();
    } else {
      if (key != held && !(held == -2 && key >= 0)) {
        held = key;
        if (held >= 0) {
          play(dtmf_low[held / 4], dtmf_high[held % 4]);
          lcd_show(held + 1);
        } else {
          gate = 0;
        }
      }
      lit = held;
    }
    bpm_was_held = bpm_held;
    audio_poll_plug();

    /* About 1ms per scan, with a low-duty LED pulse to keep its current safe. */
    if (lit >= 0) {
      led_on(lit);
      delay_us(100);
      led_off(lit);
      delay_us(900);
    } else {
      delay_us(1000);
    }
  }
}
