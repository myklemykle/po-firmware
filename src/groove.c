/* A simple 16-step sequencer, with DTMF tones standing in for drums.
 *
 *   number keys          play a sound and select it
 *   write                toggle write mode, where number keys toggle that step for the sound
 *   play                 start or stop
 *   pattern + number     pick a pattern, at the end of the bar if playing
 *   pattern + write      clear the pattern
 *   sound + number       select a sound
 *   bpm                  cycle tempo presets
 *   bpm + left knob      set the tempo
 *   bpm + number         set the volume
 *
 * Patterns live in RAM, so they're lost at power off. Tempo comes from the 32kHz watch crystal.
 * If it won't start, the LCD shows 911 for a moment and tempo falls back to the less accurate
 * LFRCO.
 */
#ifndef MODEL_PO24
#error "groove uses the PO-24 LCD map"
#endif

#include "audio.h"
#include "po24_lcd.h"
#include "sine_table.h"

#define STEPS 16
#define PATTERNS 16
#define SOUNDS 16
#define VOICES 4

#define LF_HZ 32768UL
#define BPM_MIN 60
#define BPM_MAX 240

#define FRAME_MS 33
#define MESSAGE_MS 1000
#define KNOB_MS 20
#define KNOB_MOVED 80 /* out of 4095, to ignore noise until it's really turned */

/* Decays by 1/4096 per sample: a time constant of about 87ms. */
#define VOICE_AMP (8192L << 8)
#define VOICE_DECAY_SHIFT 12

/* Sounds are laid out 4x4 like a DTMF keypad. */
static const uint16_t dtmf_low[4] = { 697, 770, 852, 941 };
static const uint16_t dtmf_high[4] = { 1209, 1336, 1477, 1633 };
static uint32_t low_steps[SOUNDS], high_steps[SOUNDS];

/* Each step holds a bit per sound. */
static uint16_t patterns[PATTERNS][STEPS];
static uint8_t pattern, next_pattern, sound;

static volatile int playing;
static volatile int step;
static volatile uint16_t fired; /* sounds triggered, for the display to pick up */
static int write_mode;
static int bpm = 120;

static uint32_t next_tick, tick_fraction;
static volatile uint32_t ticks_per_step_q8;

typedef struct {
  uint32_t low_phase, high_phase, low_step, high_step;
  int32_t amp;
  int sound;
} voice_t;
static voice_t voices[VOICES];

static uint8_t bar_heights[8], eq_a, eq_b;
static int message_ms, message_value;

int16_t audio_render(void)
{
  int32_t mix = 0;

  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    if (v->amp > 0) {
      int32_t tone = (sine_table[v->low_phase >> 24] + sine_table[v->high_phase >> 24]) / 2;
      mix += (tone * (v->amp >> 8)) >> 15;
      v->low_phase += v->low_step;
      v->high_phase += v->high_step;
      v->amp -= (v->amp >> VOICE_DECAY_SHIFT) + 1;
    }
  }
  return (int16_t)mix;
}

static void trigger(int s)
{
  static int oldest;
  int use = -1;

  __disable_irq();
  for (int i = 0; i < VOICES; i++) {
    if (voices[i].sound == s) {
      use = i;
    }
  }
  if (use < 0) {
    use = oldest;
    oldest = (oldest + 1) % VOICES;
  }
  voice_t *v = &voices[use];
  v->sound = s;
  v->low_step = low_steps[s];
  v->high_step = high_steps[s];
  v->amp = VOICE_AMP;
  fired |= 1U << s;
  __enable_irq();
}

static void set_bpm(int value)
{
  bpm = value;
  /* Sixteenth notes: LF_HZ * 60 / (bpm * 4), in 1/256 ticks so that tempos stay exact on average */
  ticks_per_step_q8 = (LF_HZ * 15 * 256) / (uint32_t)bpm;
}

static void schedule_next_step(void)
{
  tick_fraction += ticks_per_step_q8;
  next_tick = (next_tick + (tick_fraction >> 8)) & _RTC_CNT_MASK;
  tick_fraction &= 0xff;
  while (RTC->SYNCBUSY & RTC_SYNCBUSY_COMP0) {
  }
  RTC->COMP0 = next_tick;
}

static void fire_step(void)
{
  uint16_t bits = patterns[pattern][step];
  for (int s = 0; s < SOUNDS; s++) {
    if (bits & (1U << s)) {
      trigger(s);
    }
  }
}

void RTC_IRQHandler(void)
{
  RTC->IFC = RTC_IFC_COMP0;
  if (!playing) {
    return;
  }
  step = (step + 1) % STEPS;
  if (step == 0) {
    pattern = next_pattern;
  }
  fire_step();
  schedule_next_step();
}

static void start(void)
{
  NVIC_DisableIRQ(RTC_IRQn);
  pattern = next_pattern;
  step = 0;
  tick_fraction = 0;
  next_tick = RTC->CNT;
  schedule_next_step();
  playing = 1;
  fire_step();
  NVIC_EnableIRQ(RTC_IRQn);
}

static void rtc_init(void)
{
  while (CMU->SYNCBUSY & CMU_SYNCBUSY_LFACLKEN0) {
  }
  CMU->LFACLKEN0 |= CMU_LFACLKEN0_RTC;
  while (CMU->SYNCBUSY & CMU_SYNCBUSY_LFACLKEN0) {
  }
  while (RTC->SYNCBUSY & RTC_SYNCBUSY_CTRL) {
  }
  RTC->CTRL = RTC_CTRL_EN;
  RTC->IFC = RTC_IFC_COMP0;
  RTC->IEN = RTC_IEN_COMP0;
  NVIC_SetPriority(RTC_IRQn, 1);
  NVIC_EnableIRQ(RTC_IRQn);
}

/* Knobs are voltage dividers. Left is PD5 on ADC channel 5; right is PD4, channel 4. */
static void adc_init(void)
{
  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_ADC0;
  ADC0->CTRL = (47UL << _ADC_CTRL_TIMEBASE_SHIFT) | (3UL << _ADC_CTRL_PRESC_SHIFT); /* 12MHz */
}

static int knob_left(void)
{
  ADC0->SINGLECTRL = ADC_SINGLECTRL_INPUTSEL_CH5 | ADC_SINGLECTRL_RES_12BIT
                     | ADC_SINGLECTRL_REF_VDD | ADC_SINGLECTRL_AT_32CYCLES;
  ADC0->CMD = ADC_CMD_SINGLESTART;
  while (!(ADC0->STATUS & ADC_STATUS_SINGLEDV)) {
  }
  return (int)ADC0->SINGLEDATA;
}

static void show_message(int value)
{
  message_value = value;
  message_ms = MESSAGE_MS;
}

static void cycle_bpm_preset(void)
{
  static const int presets[3] = { 80, 120, 140 };

  for (int i = 0; i < 3; i++) {
    if (bpm < presets[i]) {
      set_bpm(presets[i]);
      return;
    }
  }
  set_bpm(presets[0]);
}

static void number_key(int key, uint32_t held)
{
  if (held & KEY_BPM) {
    audio_set_volume(key);
    show_message(key + 1);
  } else if (held & KEY_PATTERN) {
    next_pattern = key;
    if (!playing) {
      pattern = key;
    }
    show_message(key + 1);
  } else if (held & KEY_SOUND) {
    sound = key;
    trigger(key);
    show_message(key + 1);
  } else if (write_mode) {
    patterns[pattern][key] ^= 1U << sound;
    if (patterns[pattern][key] & (1U << sound)) {
      trigger(sound);
    }
  } else {
    sound = key;
    trigger(key);
  }
}

static void update_leds(uint32_t held)
{
  uint16_t mask = 0;

  if (held & KEY_BPM) {
    mask = 1U << audio_volume();
  } else if (held & KEY_PATTERN) {
    mask = 1U << next_pattern;
  } else if (held & KEY_SOUND) {
    mask = 1U << sound;
  } else if (write_mode) {
    for (int i = 0; i < STEPS; i++) {
      if (patterns[pattern][i] & (1U << sound)) {
        mask |= 1U << i;
      }
    }
    if (playing) {
      mask ^= 1U << step;
    }
  } else if (playing) {
    mask = 1U << step;
  } else {
    mask = 1U << sound;
  }
  led_mask = mask;
}

/* Make the LCD dance. Top two grid rows show the pattern with an inverted playhead; the bottom
 * two bounce when sounds fire, as do the EQ bars. Characters swap on the beat. */
static void draw_frame(void)
{
  int now = step;
  int beat = now / 4;
  uint16_t new_sounds;

  __disable_irq();
  new_sounds = fired;
  fired = 0;
  __enable_irq();

  for (int s = 0; s < SOUNDS; s++) {
    if (new_sounds & (1U << s)) {
      bar_heights[s % 8] = 3;
      eq_a = 8;
      eq_b = (uint8_t)(4 + s % 5);
    }
  }

  lcd_clear();
  lcd_digits(message_ms > 0 ? message_value : bpm);

  lcd_cell(CELL_BK, 1);
  lcd_cell(CELL_PL, playing);
  lcd_cell(CELL_RC, write_mode);
  lcd_cell(CELL_HH, bpm < 100);
  lcd_cell(CELL_DC, bpm >= 100 && bpm < 130);
  lcd_cell(CELL_TH, bpm >= 130);

  for (int i = 0; i < STEPS; i++) {
    int on = patterns[pattern][i] != 0;
    if (playing && i == now) {
      on = !on;
    }
    lcd_cell(cell_grid[i][0], cell_grid[i][1], on);
  }
  for (int col = 0; col < 8; col++) {
    int h = bar_heights[col];
    lcd_cell(cell_grid[24 + col][0], cell_grid[24 + col][1], h > 0);
    lcd_cell(cell_grid[16 + col][0], cell_grid[16 + col][1], h > 1);
    if (h > 0) {
      bar_heights[col] = (uint8_t)(h - 1);
    }
  }
  for (int i = 0; i < 8; i++) {
    lcd_cell(cell_eq_a[i][0], cell_eq_a[i][1], i < eq_a);
    lcd_cell(cell_eq_b[i][0], cell_eq_b[i][1], i < eq_b);
  }
  if (eq_a > 0) {
    eq_a--;
  }
  if (eq_b > 0) {
    eq_b--;
  }

  if (playing) {
    lcd_cell(cell_keys[now / 2][0], cell_keys[now / 2][1], 1);
    lcd_cell(CELL_ML, beat & 1);
    lcd_cell(CELL_MR, !(beat & 1));
    lcd_cell(CELL_LH, beat & 1);
    lcd_cell(CELL_RH, !(beat & 1));
    lcd_cell(CELL_MA, now & 2);
    lcd_cell(CELL_RM, !(now & 2));
    lcd_cell(CELL_W1, now & 1);
    lcd_cell(CELL_W2, !(now & 1));
    lcd_cell(CELL_SP, new_sounds != 0);
    lcd_cell(CELL_TP, beat & 1);
    lcd_cell(CELL_DK, !(beat & 1));
  }
  lcd_flush();
}

int main(void)
{
  uint32_t last_keys = 0;
  int frame_ms = 0, knob_ms = 0;
  int bpm_used = 0, knob_start = 0;

  board_init();
  lcd_init();
  keys_init();
  if (!lf_crystal_ok) {
    lcd_show(911);
    delay_us(1000000);
  }
  audio_init();
  for (int s = 0; s < SOUNDS; s++) {
    low_steps[s] = audio_phase_step(dtmf_low[s / 4]);
    high_steps[s] = audio_phase_step(dtmf_high[s % 4]);
    voices[s % VOICES].sound = -1;
  }
  adc_init();
  set_bpm(bpm);
  rtc_init();
  led_scan_start();
  trigger(0);

  for (;;) {
    uint32_t keys = keys_read();
    uint32_t pressed = keys & ~last_keys;
    uint32_t released = last_keys & ~keys;
    last_keys = keys;

    for (int i = 0; i < 16; i++) {
      if (pressed & (1UL << i)) {
        number_key(i, keys);
        bpm_used |= (keys & KEY_BPM) != 0;
      }
    }
    if (pressed & KEY_PLAY) {
      if (playing) {
        playing = 0;
      } else {
        start();
      }
    }
    if (pressed & KEY_WRITE) {
      if (keys & KEY_PATTERN) {
        for (int i = 0; i < STEPS; i++) {
          patterns[pattern][i] = 0;
        }
      } else {
        write_mode = !write_mode;
      }
    }
    if (pressed & KEY_BPM) {
      bpm_used = 0;
      knob_start = knob_left();
    }
    if ((keys & KEY_BPM) && ++knob_ms >= KNOB_MS) {
      int knob = knob_left();
      knob_ms = 0;
      if (bpm_used >= 2 || knob > knob_start + KNOB_MOVED || knob < knob_start - KNOB_MOVED) {
        bpm_used = 2; /* from here the knob tracks directly */
        set_bpm(BPM_MIN + knob * (BPM_MAX - BPM_MIN) / 4095);
        show_message(bpm);
      }
    }
    if ((released & KEY_BPM) && !bpm_used) {
      cycle_bpm_preset();
      show_message(bpm);
    }

    update_leds(keys);
    audio_poll_plug();
    if (message_ms > 0) {
      message_ms--;
    }
    if (++frame_ms >= FRAME_MS) {
      frame_ms = 0;
      draw_frame();
    }
    delay_us(1000);
  }
}
