/* A simple 16-step sequencer, with DTMF tones standing in for drums.
 *
 *   number keys          play a sound and select it
 *   write                toggle write mode, where number keys toggle that step for the sound
 *   write held + number  while playing, record that sound on the nearest step
 *   play                 start or stop
 *   pattern + numbers    make a chain: the first press in a hold starts a new one, and each
 *                        press adds a pattern. Playback loops the chain. While playing, it
 *                        takes over at the end of the bar. Picking one pattern is a chain of one.
 *   pattern + write      clear the pattern
 *   sound + number       select a sound
 *   bpm                  cycle tempo presets
 *   bpm + right knob     set the tempo
 *   bpm + left knob      set the swing, shown as 0-95
 *   bpm + number         set the volume
 *
 * Stopping saves any changes to the patterns, tempo, swing or chain to flash, with the
 * floppy disk lit on the LCD meanwhile. If saving fails, the LCD shows 960 for a moment, or 961 if
 * the supply is too low to write safely. Tempo comes from the 32kHz watch crystal. If it
 * won't start, the LCD shows 911 for a moment and tempo falls back to the less accurate LFRCO.
 */
#ifndef MODEL_PO24
#error "groove uses the PO-24 LCD map"
#endif

#include "audio.h"
#include "patstore.h"
#include "po24_lcd.h"
#include "sine_table.h"

#define STEPS STORE_STEPS
#define PATTERNS STORE_PATTERNS
#define SOUNDS 16
#define VOICES 4

#define LF_HZ 32768UL
#define BPM_MIN 60
#define BPM_MAX 240

#define FRAME_MS 33
#define SAVE_MIN_MV 2100 /* flash needs 1.98V and draws up to 74mA, so leave some margin */
#define SAVE_FADE_MS 150 /* longer than any tone still ringing at stop */
#define SAVE_SHOW_MS 300 /* the write is far quicker than the LCD could show */
#define MESSAGE_MS 1000
#define KNOB_MS 20
#define KNOB_MOVED 80 /* out of 4095, to ignore noise until it's really turned */
#define SWING_MAX 95 /* percent of a step that even-numbered steps get delayed */
#define MIN_STEP_TICKS 8 /* COMP0 takes a few ticks to sync, so never schedule closer than this */

/* Tones are flat and ring for half a step, with a fade of about 1.4ms at each end to avoid clicks. */
#define VOICE_AMP 8192
#define VOICE_FADE_PER_SAMPLE 128

/* Sounds are laid out 4x4 like a DTMF keypad. */
static const uint16_t dtmf_low[4] = { 697, 770, 852, 941 };
static const uint16_t dtmf_high[4] = { 1209, 1336, 1477, 1633 };
static uint32_t low_steps[SOUNDS], high_steps[SOUNDS];

/* Each step holds a bit per sound. */
enum { SETTING_BPM, SETTING_SWING, SETTING_PATTERN, SETTING_CHAIN_LENGTH, SETTING_CHAIN };
static store_t store;
#define patterns store.patterns
static uint8_t pattern, sound;

#define CHAIN_MAX (STORE_SETTINGS - SETTING_CHAIN)
static uint8_t chain[CHAIN_MAX];
static int chain_length = 1, chain_position;
static int chain_restart; /* a new chain starts at the end of this bar */

static volatile int playing;
static volatile int step;
static volatile uint16_t fired; /* sounds triggered, for the display to pick up */
static int write_mode;
static int bpm = 120;

static uint32_t step_start_tick, next_tick, tick_fraction;
static volatile uint16_t skip_next_step; /* sounds just tapped in, not to play again right away */
static volatile uint32_t ticks_per_step_q8;
static volatile uint32_t tone_samples;
static volatile int swing; /* percent */

typedef struct {
  uint32_t low_phase, high_phase, low_step, high_step;
  uint32_t samples_left;
  int32_t amp;
  int sound;
} voice_t;
static voice_t voices[VOICES];

static uint8_t bar_heights[8], eq_a, eq_b;
static int message_ms, message_value;
static int saving;
static int write_held;
static volatile int supply_mv;

int16_t audio_render(void)
{
  int32_t mix = 0;

  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    if (v->samples_left > 0) {
      v->samples_left--;
      if (v->amp < VOICE_AMP) {
        v->amp += VOICE_FADE_PER_SAMPLE;
      }
    } else if (v->amp > 0) {
      v->amp -= VOICE_FADE_PER_SAMPLE;
    } else {
      continue;
    }
    int32_t tone = (sine_table[v->low_phase >> 24] + sine_table[v->high_phase >> 24]) / 2;
    mix += (tone * v->amp) >> 15;
    v->low_phase += v->low_step;
    v->high_phase += v->high_step;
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
  v->samples_left = tone_samples;
  fired |= 1U << s;
  __enable_irq();
}

static void set_bpm(int value)
{
  bpm = value;
  /* Sixteenth notes: LF_HZ * 60 / (bpm * 4), in 1/256 ticks so that tempos stay exact on average */
  ticks_per_step_q8 = (LF_HZ * 15 * 256) / (uint32_t)bpm;
  tone_samples = (SAMPLE_RATE * 15U / (uint32_t)bpm) / 2;
}

/* Swing delays the even-numbered steps, which are odd here since step counts from 0: the gap
 * before one grows by the swing and the gap after it shrinks by the same amount. */
static void schedule_next_step(void)
{
  uint32_t share = (step & 1) ? 100U - (uint32_t)swing : 100U + (uint32_t)swing;
  uint32_t gap = (uint32_t)(((uint64_t)ticks_per_step_q8 * share) / 100U);

  step_start_tick = next_tick;
  tick_fraction += gap;
  next_tick = (next_tick + (tick_fraction >> 8)) & _RTC_CNT_MASK;
  tick_fraction &= 0xff;
  if (((next_tick - RTC->CNT) & _RTC_CNT_MASK) < MIN_STEP_TICKS) {
    next_tick = (RTC->CNT + MIN_STEP_TICKS) & _RTC_CNT_MASK;
  }
  while (RTC->SYNCBUSY & RTC_SYNCBUSY_COMP0) {
  }
  RTC->COMP0 = next_tick;
}

static void fire_step(void)
{
  uint16_t bits = patterns[pattern][step] & (uint16_t)~skip_next_step;
  skip_next_step = 0;
  for (int s = 0; s < SOUNDS; s++) {
    if (bits & (1U << s)) {
      trigger(s);
    }
  }
}

/* Which chain position plays after this bar. */
static int next_chain_position(void)
{
  return chain_restart ? 0 : (chain_position + 1) % chain_length;
}

void RTC_IRQHandler(void)
{
  RTC->IFC = RTC_IFC_COMP0;
  if (!playing) {
    return;
  }
  step = (step + 1) % STEPS;
  if (step == 0) {
    chain_position = next_chain_position();
    chain_restart = 0;
    pattern = chain[chain_position];
  }
  fire_step();
  schedule_next_step();
}

static void start(void)
{
  NVIC_DisableIRQ(RTC_IRQn);
  chain_position = 0;
  chain_restart = 0;
  pattern = chain[0];
  step = 0;
  skip_next_step = 0;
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

/* Knobs are voltage dividers. */
#define KNOB_LEFT ADC_SINGLECTRL_INPUTSEL_CH5 /* PD5 */
#define KNOB_RIGHT ADC_SINGLECTRL_INPUTSEL_CH4 /* PD4 */

static void adc_init(void)
{
  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_ADC0;
  ADC0->CTRL = (47UL << _ADC_CTRL_TIMEBASE_SHIFT) | (3UL << _ADC_CTRL_PRESC_SHIFT); /* 12MHz */
}

static int supply_read_mv(void)
{
  ADC0->SINGLECTRL = ADC_SINGLECTRL_INPUTSEL_VDDDIV3 | ADC_SINGLECTRL_RES_12BIT
                     | ADC_SINGLECTRL_REF_1V25 | ADC_SINGLECTRL_AT_32CYCLES;
  ADC0->CMD = ADC_CMD_SINGLESTART;
  while (!(ADC0->STATUS & ADC_STATUS_SINGLEDV)) {
  }
  return (int)(ADC0->SINGLEDATA * 3 * 1250 / 4095);
}

static int knob_read(uint32_t knob)
{
  ADC0->SINGLECTRL = knob | ADC_SINGLECTRL_RES_12BIT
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

/* Add a sound to the step nearest now, in time, so that this stays right with swing. A tap
 * rounded forward has already played, so the cursor skips it when it gets there. */
static void record_live(int key)
{
  __disable_irq();
  uint32_t elapsed = (RTC->CNT - step_start_tick) & _RTC_CNT_MASK;
  uint32_t gap = (next_tick - step_start_tick) & _RTC_CNT_MASK;
  int target_step = step;
  int target_pattern = pattern;
  if (elapsed * 2 >= gap) {
    target_step = (step + 1) % STEPS;
    if (target_step == 0) {
      target_pattern = chain[next_chain_position()];
    }
    skip_next_step |= (uint16_t)(1U << key);
  }
  patterns[target_pattern][target_step] |= (uint16_t)(1U << key);
  __enable_irq();
}

static void chain_add(int key, int starting_new)
{
  __disable_irq();
  if (starting_new) {
    chain_length = 0;
    chain_restart = 1;
  }
  if (chain_length < CHAIN_MAX) {
    chain[chain_length++] = (uint8_t)key;
  }
  if (chain_position >= chain_length) {
    chain_position = 0;
  }
  __enable_irq();
  if (!playing) {
    chain_position = 0;
    chain_restart = 0;
    pattern = chain[0];
  }
}

static void number_key(int key, uint32_t held, int *write_used, int *chain_started)
{
  if (playing && (held & KEY_WRITE)) {
    record_live(key);
    sound = key;
    trigger(key);
    *write_used = 1;
  } else if (held & KEY_BPM) {
    audio_set_volume(key);
    show_message(key + 1);
  } else if (held & KEY_PATTERN) {
    chain_add(key, !*chain_started);
    *chain_started = 1;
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

/* Set notes are low and the cursor is medium; high is too bright for everyday use. Holding a
 * modifier swaps the pattern for its value, keeping the cursor running. */
static void update_leds(uint32_t held)
{
  uint8_t levels[16] = { 0 };

  if (held & KEY_BPM) {
    for (int i = 0; i <= audio_volume(); i++) {
      levels[i] = LED_LOW;
    }
  } else if (held & KEY_PATTERN) {
    for (int i = 0; i < chain_length; i++) {
      levels[chain[i]] = LED_LOW;
    }
    levels[pattern] = LED_MED;
  } else if (held & KEY_SOUND) {
    levels[sound] = LED_LOW;
  } else if (write_mode || playing) {
    for (int i = 0; i < STEPS; i++) {
      if (patterns[pattern][i] & (1U << sound)) {
        levels[i] = LED_LOW;
      }
    }
  } else {
    levels[sound] = LED_LOW;
  }
  if (playing) {
    levels[step] = LED_MED;
  }
  for (int i = 0; i < 16; i++) {
    led_level[i] = levels[i];
  }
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
  lcd_cell(CELL_RC, write_mode || write_held);
  lcd_cell(CELL_DK, saving);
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
  }
  lcd_flush();
}

/* Saving stalls the CPU, so let tones finish and turn off the LEDs, whose scan would freeze. */
static void save_changes(void)
{
  store.settings[SETTING_BPM] = (uint16_t)bpm;
  store.settings[SETTING_SWING] = (uint16_t)swing;
  store.settings[SETTING_PATTERN] = chain[0];
  store.settings[SETTING_CHAIN_LENGTH] = (uint16_t)chain_length;
  for (int i = 0; i < CHAIN_MAX; i++) {
    store.settings[SETTING_CHAIN + i] = (i < chain_length) ? chain[i] : 0;
  }
  if (!patstore_changed(&store)) {
    return;
  }
  supply_mv = supply_read_mv();
  if (supply_mv < SAVE_MIN_MV) {
    show_message(961);
    return;
  }
  saving = 1;
  draw_frame();
  for (int i = 0; i < 16; i++) {
    led_level[i] = LED_OFF;
  }
  delay_us(SAVE_FADE_MS * 1000);
  if (patstore_save(&store)) {
    show_message(960);
  }
  delay_us((SAVE_SHOW_MS - SAVE_FADE_MS) * 1000);
  saving = 0;
}

int main(void)
{
  uint32_t last_keys = 0;
  int frame_ms = 0, knob_ms = 0;
  int bpm_used = 0, write_used = 0, chain_started = 0;
  int left_start = 0, right_start = 0, left_live = 0, right_live = 0;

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
  patstore_load(&store);
  if (store.settings[SETTING_BPM] >= BPM_MIN && store.settings[SETTING_BPM] <= BPM_MAX) {
    bpm = store.settings[SETTING_BPM];
  }
  if (store.settings[SETTING_SWING] <= SWING_MAX) {
    swing = store.settings[SETTING_SWING];
  }
  /* A log from before chains has only the selected pattern, which makes a chain of one. */
  chain[0] = (uint8_t)(store.settings[SETTING_PATTERN] % PATTERNS);
  if (store.settings[SETTING_CHAIN_LENGTH] >= 1 && store.settings[SETTING_CHAIN_LENGTH] <= CHAIN_MAX) {
    chain_length = store.settings[SETTING_CHAIN_LENGTH];
    for (int i = 0; i < chain_length; i++) {
      chain[i] = (uint8_t)(store.settings[SETTING_CHAIN + i] % PATTERNS);
    }
  }
  pattern = chain[0];
  adc_init();
  supply_mv = supply_read_mv();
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
        number_key(i, keys, &write_used, &chain_started);
        bpm_used |= (keys & KEY_BPM) != 0;
      }
    }
    if (pressed & KEY_PATTERN) {
      chain_started = 0;
    }
    if (pressed & KEY_PLAY) {
      if (playing) {
        playing = 0;
        save_changes();
      } else {
        start();
      }
    }
    if (pressed & KEY_WRITE) {
      write_used = 0;
      if (keys & KEY_PATTERN) {
        for (int i = 0; i < STEPS; i++) {
          patterns[pattern][i] = 0;
        }
        write_used = 1;
      }
    }
    /* Toggle on release, since holding it while playing records instead. */
    if ((released & KEY_WRITE) && !write_used) {
      write_mode = !write_mode;
    }
    write_held = (keys & KEY_WRITE) != 0;
    if (pressed & KEY_BPM) {
      bpm_used = 0;
      left_live = right_live = 0;
      left_start = knob_read(KNOB_LEFT);
      right_start = knob_read(KNOB_RIGHT);
    }
    if ((keys & KEY_BPM) && ++knob_ms >= KNOB_MS) {
      int left = knob_read(KNOB_LEFT), right = knob_read(KNOB_RIGHT);
      knob_ms = 0;
      /* A knob takes over once it's really turned, so holding BPM doesn't jump the setting. */
      left_live |= left > left_start + KNOB_MOVED || left < left_start - KNOB_MOVED;
      right_live |= right > right_start + KNOB_MOVED || right < right_start - KNOB_MOVED;
      if (right_live) {
        bpm_used = 1;
        set_bpm(BPM_MIN + right * (BPM_MAX - BPM_MIN) / 4095);
        show_message(bpm);
      }
      if (left_live) {
        bpm_used = 1;
        /* Cubed, so the musical low range gets most of the twist: half turn is about 12, three
         * quarters about 40. The top values all sound like flams. */
        uint32_t k = (uint32_t)left;
        swing = (int)((k * k / 4095U) * k / 4095U * SWING_MAX / 4095U);
        show_message(swing);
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
