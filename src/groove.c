/* A simple 16-step sequencer with two instruments: A plays DTMF tones, B plays drum samples.
 * Each pattern has a layer of notes for each, and both play. Most controls work on the current
 * instrument's layer.
 *
 *   number keys          play a sound and select it
 *   write                toggle write mode, where number keys toggle that step for the sound
 *   write held + number  while playing, record that sound on the nearest step
 *   play                 start or stop
 *   pattern + numbers    make a chain: the first press in a hold starts a new one, and each
 *                        press adds a pattern. Playback loops the chain. While playing, it
 *                        takes over at the end of the bar. Picking one pattern is a chain of one.
 *   pattern + write      clear the current instrument's layer of the pattern
 *   sound + number       select a sound
 *   bpm                  cycle tempo presets
 *   bpm + right knob     set the tempo
 *   bpm + left knob      set the swing, shown as 0-95
 *   bpm + number         set the volume
 *   sound + pattern + left knob
 *                        pick the instrument: left half A, right half B
 *   number + knobs, on B trim that sound: left moves its start, right its end, anywhere in its
 *                        recording, shown in hundredths of a second. Slow turns move finely and
 *                        fast ones far. When a knob comes to rest the change plays: the first
 *                        moment from the start, or the last up to the end
 *   knobs, in write mode while playing
 *                        record the selected sound's parameters over the pattern: the left knob
 *                        sets note length, from 1/32 step to 8 steps, and the right knob bends
 *                        both tones up to an octave either way
 *   knobs, holding write while playing
 *                        same, for the sounds on the current step
 *   pattern + write      also clears that layer's recorded knob moves
 *
 * Played sounds ring for as long as their key is held. A sound recorded live keeps that length.
 * On B, knob length is four times A's, from 1/8 step to 32, so the default lets most drums ring.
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
#include "automation.h"
#include "drum_kit.h"
#include "patstore.h"
#include "pitch_table.h"
#include "po24_lcd.h"
#include "sine_table.h"

#define STEPS STORE_STEPS
#define PATTERNS STORE_PATTERNS
#define SOUNDS 16
#define VOICES 6 /* shared by both instruments */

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

#define CONTROL_SAMPLES 64 /* recompute animated pitches about every 1.4ms */
#define SMOOTHING_SHIFT 3 /* each update moves 1/8 of the way, smoothing over about 11ms */
#define KNOB_CENTER 2048
#define KNOB_DEADZONE 60 /* so a roughly centered knob is exactly the default */
#define KNOB_ACTIVE_MS 200 /* a knob counts as being turned for this long after it moves */
#define KNOB_NOISE 12

/* Tones are flat and ring for half a step, with a fade of about 1.4ms at each end to avoid clicks. */
#define VOICE_AMP 8192
#define VOICE_FADE_PER_SAMPLE 128

/* Parameter A sets note length, read when a note starts; B bends both tones as it plays. */
#define PARAM_LENGTH 0
#define PARAM_PITCH 1
#define KIND(param, inst) ((param) + AUTO_PARAMS * (inst)) /* its automation lane kind */
#define LENGTH_OCTAVES 4 /* length doubles every 127/4 of the knob, from 1/32 step to 8 steps */
#define HELD_FOREVER 0xFFFFFFFFUL

/* Sounds are laid out 4x4 like a DTMF keypad. */
static const uint16_t dtmf_low[4] = { 697, 770, 852, 941 };
static const uint16_t dtmf_high[4] = { 1209, 1336, 1477, 1633 };
static uint32_t low_steps[SOUNDS], high_steps[SOUNDS];

/* Each step holds a bit per sound. The instrument went where logs from before it hold the unused
 * end of the chain, a 0 that means A. Trims follow, a start and end per sound as an offset into
 * its recording plus 1, so 0 means untrimmed. */
enum { SETTING_BPM, SETTING_SWING, SETTING_PATTERN, SETTING_CHAIN_LENGTH, SETTING_CHAIN };
#define SETTING_INSTRUMENT 67
#define SETTING_TRIM 68
static store_t store;
static uint16_t (*const layers)[STORE_PATTERNS][STORE_STEPS] = store.patterns;
#define patterns (layers[instrument]) /* the layer being edited */
static uint8_t pattern, sound;

enum { INSTRUMENT_TONES, INSTRUMENT_DRUMS };
static volatile int instrument;
#define KIT_STEP 32768U /* the kit is at half the audio rate: half a sample per output sample, Q16 */
#define LENGTH_DRUM_SHIFT 2 /* B's lengths are 4x A's */
#define INSTRUMENT_HYSTERESIS 150
#define KIT_RATE (SAMPLE_RATE / 2)

/* Where each drum plays from and to, in kit_data. */
static uint32_t region_start[KIT_SOUNDS], region_end[KIT_SOUNDS];
#define REGION_MIN (KIT_RATE / 100) /* 10ms */
#define AUDITION_SAMPLES (KIT_RATE * 3 / 10) /* 300ms */
#define TRIM_ACCEL 16 /* knob counts per reading that double a trim's speed */
#define AUDITION_REST_MS 150 /* a knob this still has stopped moving */

#define CHAIN_MAX (SETTING_INSTRUMENT - SETTING_CHAIN)
static uint8_t chain[CHAIN_MAX];
static int chain_length = 1, chain_position;
static int chain_restart; /* a new chain starts at the end of this bar */

static volatile int playing;
static volatile int step;
static volatile uint16_t fired; /* sounds triggered, for the display to pick up */
static int write_mode;
static int bpm = 120;

static uint32_t step_start_tick, next_tick, tick_fraction;
static volatile uint16_t skip_next_step[STORE_LAYERS]; /* just tapped in, not to play again right away */
static volatile uint32_t ticks_per_step_q8;
static volatile uint32_t tone_samples;
static volatile int swing; /* percent */
static volatile uint32_t samples_into_step, samples_this_step;
static volatile uint32_t sample_clock;

typedef struct {
  uint32_t low_phase, high_phase, low_step, high_step;
  uint32_t low_base, high_base;
  int32_t smooth[AUTO_PARAMS]; /* deviation, times 256 */
  uint32_t samples_left;
  int32_t amp;
  int sound;
  int held; /* by a finger, so it rings until the key's released */
  uint32_t started_at; /* sample_clock */
  int instrument;
  int plain; /* an audition: no recorded pitch */
  const int8_t *sample; /* B: its drum, position in Q16 source samples */
  uint32_t sample_pos, sample_end, sample_step;
} voice_t;
static voice_t voices[VOICES];

static uint8_t bar_heights[8], eq_a, eq_b;
static int message_ms, message_value;
static int saving;
static int write_held;
static volatile int supply_mv;

/* Where playback is, in animation points and 1/256ths towards the next. Swing stretches steps,
 * so this uses the current step's actual length. Called with audio's interrupt level or masked. */
static int position(int *fraction)
{
  uint32_t gap = samples_this_step ? samples_this_step : 1;
  uint32_t scaled = samples_into_step * AUTO_POINTS_PER_STEP;
  uint32_t within = scaled / gap;

  if (within >= AUTO_POINTS_PER_STEP) {
    within = AUTO_POINTS_PER_STEP - 1;
    *fraction = 255;
  } else {
    *fraction = (int)(((scaled % gap) * 256) / gap);
  }
  return step * AUTO_POINTS_PER_STEP + (int)within;
}

static void animate_voice(voice_t *v, int snap)
{
  int fraction;
  int point = position(&fraction);
  int kind = KIND(PARAM_PITCH, v->instrument);
  int32_t target = v->plain ? 0 : automation_value(pattern, v->sound, kind, point, fraction) * 256;
  int32_t *pitch = &v->smooth[PARAM_PITCH];

  *pitch = snap ? target : *pitch + ((target - *pitch) >> SMOOTHING_SHIFT);
  uint32_t ratio = pitch_ratio[(*pitch >> 8) + 127];
  if (v->instrument == INSTRUMENT_DRUMS) {
    v->sample_step = (KIT_STEP * ratio) >> 16;
  } else {
    v->low_step = (uint32_t)(((uint64_t)v->low_base * ratio) >> 16);
    v->high_step = (uint32_t)(((uint64_t)v->high_base * ratio) >> 16);
  }
}

/* Note length for a value of -127 to 127, where 0 is half a step on A and two on B, times
 * 2^(4 * value / 127). */
static uint32_t length_samples(int value, int inst)
{
  uint64_t r = pitch_ratio[value + 127];
  uint64_t r4 = ((r * r) >> 16) * ((r * r) >> 16) >> 16;
  uint32_t samples = (uint32_t)((tone_samples * r4) >> 16);
  if (inst == INSTRUMENT_DRUMS) {
    samples <<= LENGTH_DRUM_SHIFT;
  }
  return samples > 0 ? samples : 1;
}

/* The inverse, for a key held this long: the nearest value, by bisection since it only rises. */
static int length_value(uint32_t samples, int inst)
{
  int lo = -127, hi = 127;

  while (lo < hi) {
    int mid = (lo + hi + 128 * 2) / 2 - 128; /* floor, for negatives too */
    if (length_samples(mid + 1, inst) <= samples) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  /* lo is the largest value not longer than held, unless held is shorter than all of them */
  if (lo < 127 && samples - length_samples(lo, inst) > length_samples(lo + 1, inst) - samples) {
    lo++;
  }
  return lo;
}

/* Length as a percentage of a step, for the LCD. */
static int length_percent(int value, int inst)
{
  return (int)((uint64_t)length_samples(value, inst) * 50 / (tone_samples ? tone_samples : 1));
}

int16_t audio_render(void)
{
  static int control;
  int32_t mix = 0;

  samples_into_step++;
  sample_clock++;
  if (++control >= CONTROL_SAMPLES) {
    control = 0;
    for (int i = 0; i < VOICES; i++) {
      if (voices[i].samples_left > 0 || voices[i].amp > 0) {
        animate_voice(&voices[i], 0);
      }
    }
  }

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
    if (v->instrument == INSTRUMENT_DRUMS) {
      uint32_t at = v->sample_pos >> 16;
      if (at + 1 >= v->sample_end) {
        v->samples_left = 0;
        v->amp = 0;
        v->held = 0;
        continue;
      }
      /* Fade out just before the end, which a trim can put mid-waveform. */
      if (((v->sample_end << 16) - v->sample_pos) <= v->sample_step * (VOICE_AMP / VOICE_FADE_PER_SAMPLE)) {
        v->samples_left = 0;
      }
      int32_t a = v->sample[at], b = v->sample[at + 1];
      int32_t blend = a * 256 + (b - a) * (int32_t)((v->sample_pos >> 8) & 0xff);
      mix += (blend * v->amp) >> 15;
      v->sample_pos += v->sample_step;
      continue;
    }
    int32_t tone = (sine_table[v->low_phase >> 24] + sine_table[v->high_phase >> 24]) / 2;
    mix += (tone * v->amp) >> 15;
    v->low_phase += v->low_step;
    v->high_phase += v->high_step;
  }
  return (int16_t)mix;
}

/* Start a sound. From the sequencer its length comes from the recording; a finger holds it.
 * A drum plays from and to these points in kit_data. */
static void start_voice_at(int inst, int s, int held, int plain, uint32_t from, uint32_t to)
{
  static int oldest;
  int use = -1;

  __disable_irq();
  for (int i = 0; i < VOICES; i++) {
    if (voices[i].sound == s && voices[i].instrument == inst) {
      use = i;
    }
  }
  if (use < 0) {
    use = oldest;
    oldest = (oldest + 1) % VOICES;
  }
  voice_t *v = &voices[use];
  v->sound = s;
  v->instrument = inst;
  v->plain = plain;
  if (v->instrument == INSTRUMENT_DRUMS) {
    v->sample = &kit_data[from];
    v->sample_end = to - from;
    v->sample_pos = 0;
  } else {
    v->low_base = low_steps[s];
    v->high_base = high_steps[s];
  }
  animate_voice(v, 1);
  if (held || plain) {
    v->samples_left = HELD_FOREVER; /* an audition ends with its sample */
  } else {
    int fraction;
    int point = position(&fraction);
    int kind = KIND(PARAM_LENGTH, inst);
    v->samples_left = length_samples(automation_value(pattern, s, kind, point, fraction), inst);
  }
  v->held = held;
  v->started_at = sample_clock;
  fired |= 1U << s;
  __enable_irq();
}

static void start_voice_on(int inst, int s, int held)
{
  start_voice_at(inst, s, held, 0, region_start[s], region_end[s]);
}

/* A finger plays the current instrument. */
static void start_voice(int s, int held)
{
  start_voice_on(instrument, s, held);
}

static void trigger(int s)
{
  start_voice(s, 0);
}

/* Recording a new length for a sound on the current step: change the note already playing
 * there too, so it's heard now and not a bar later. */
static void retime_voice(int s, int value)
{
  __disable_irq();
  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    if (v->sound == s && v->instrument == instrument && !v->held && v->samples_left > 0) {
      uint32_t elapsed = sample_clock - v->started_at;
      uint32_t length = length_samples(value, v->instrument);
      v->samples_left = length > elapsed ? length - elapsed : 0;
    }
  }
  __enable_irq();
}

static void release_voice(int s)
{
  __disable_irq();
  for (int i = 0; i < VOICES; i++) {
    if (voices[i].sound == s && voices[i].held) {
      voices[i].samples_left = 0;
      voices[i].held = 0;
    }
  }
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
  samples_this_step = (uint32_t)(((uint64_t)gap * SAMPLE_RATE) / (LF_HZ * 256U));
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
  samples_into_step = 0;
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    uint16_t bits = layers[inst][pattern][step] & (uint16_t)~skip_next_step[inst];
    skip_next_step[inst] = 0;
    for (int s = 0; s < SOUNDS; s++) {
      if (bits & (1U << s)) {
        start_voice_on(inst, s, 0);
      }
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
  /* Audio renders above this level, so it must never see the new step with the old position. */
  __disable_irq();
  step = (step + 1) % STEPS;
  if (step == 0) {
    chain_position = next_chain_position();
    chain_restart = 0;
    pattern = chain[chain_position];
  }
  samples_into_step = 0;
  __enable_irq();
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
  skip_next_step[0] = skip_next_step[1] = 0;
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
  NVIC_SetPriority(RTC_IRQn, APP_IRQ_PRIORITY);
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

/* Where each held live-recorded key went, so its release can set the note's length there. */
static struct {
  int pattern, step;
  uint32_t pressed_at;
} live_note[SOUNDS];
static uint16_t live_held;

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
    skip_next_step[instrument] |= (uint16_t)(1U << key);
  }
  patterns[target_pattern][target_step] |= (uint16_t)(1U << key);
  live_note[key].pattern = target_pattern;
  live_note[key].step = target_step;
  live_note[key].pressed_at = sample_clock;
  live_held |= (uint16_t)(1U << key);
  __enable_irq();
}

/* A live-recorded key came up: its note is as long as it was held. */
static void record_live_release(int key)
{
  if (!(live_held & (1U << key))) {
    return;
  }
  live_held &= (uint16_t)~(1U << key);
  int value = length_value(sample_clock - live_note[key].pressed_at, instrument);
  if (automation_write(live_note[key].pattern, key, KIND(PARAM_LENGTH, instrument),
                       live_note[key].step * AUTO_POINTS_PER_STEP, value)) {
    show_message(962);
  } else {
    show_message(length_percent(value, instrument));
  }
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
  if ((held & KEY_SOUND) && (held & KEY_PATTERN)) {
    return; /* picking an instrument */
  }
  if (playing && (held & KEY_WRITE)) {
    record_live(key);
    sound = key;
    start_voice(key, 1);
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
    start_voice(key, 1);
    show_message(key + 1);
  } else if (write_mode) {
    patterns[pattern][key] ^= 1U << sound;
    if (patterns[pattern][key] & (1U << sound)) {
      trigger(sound);
    }
  } else {
    sound = key;
    start_voice(key, 1);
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

  int drums = instrument == INSTRUMENT_DRUMS;
  lcd_cell(CELL_LH, !drums);
  lcd_cell(CELL_LB, !drums);
  lcd_cell(CELL_RH, drums);
  lcd_cell(CELL_R1, drums);
  lcd_cell(CELL_R2, drums);
  lcd_cell(CELL_EB, drums);
  lcd_cell(CELL_RM, drums);
  lcd_cell(CELL_W2, drums);
  lcd_cell(CELL_BR, drums);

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
    lcd_cell(CELL_MA, now & 2);
    lcd_cell(CELL_W1, now & 1);
    lcd_cell(CELL_SP, new_sounds != 0);
    lcd_cell(CELL_TP, beat & 1);
  }
  lcd_flush();
}

/* Knob position as a pitch deviation, -127 to 127. */
static int knob_to_deviation(int knob)
{
  int offset = knob - KNOB_CENTER;

  if (offset > -KNOB_DEADZONE && offset < KNOB_DEADZONE) {
    return 0;
  }
  offset += (offset > 0) ? -KNOB_DEADZONE : KNOB_DEADZONE;
  int value = offset * 127 / (KNOB_CENTER - KNOB_DEADZONE);
  return value > 127 ? 127 : (value < -127 ? -127 : value);
}

/* While a knob is being turned during playback, write its value at the cursor. In write mode it
 * goes to the selected sound, and with write held to whatever's on the current step. Fills in
 * any points passed since the last write, since knobs read slower than points can go by. */
static int last_knob[AUTO_PARAMS] = { -1, -1 };
static int knob_active_ms[AUTO_PARAMS];
static int last_point[AUTO_PARAMS] = { -1, -1 };

/* A knob only records once it moves from where it was when recording became possible. */
static void record_knob_disarm(void)
{
  for (int a = 0; a < AUTO_PARAMS; a++) {
    last_knob[a] = -1;
    knob_active_ms[a] = 0;
    last_point[a] = -1;
  }
}

static void record_knob(int param, int knob, int holding_write, int *write_used)
{
  int *active_ms = knob_active_ms;
  int fraction, point;

  if (last_knob[param] < 0) {
    last_knob[param] = knob;
  }
  int moved = knob - last_knob[param];
  if (moved > KNOB_NOISE || moved < -KNOB_NOISE) {
    last_knob[param] = knob;
    active_ms[param] = KNOB_ACTIVE_MS;
  } else if (active_ms[param] > 0) {
    active_ms[param] -= KNOB_MS;
  }
  if (active_ms[param] <= 0) {
    last_point[param] = -1;
    return;
  }

  __disable_irq();
  point = position(&fraction);
  uint16_t on_step = patterns[pattern][step];
  int this_pattern = pattern;
  int step_start = step * AUTO_POINTS_PER_STEP;
  __enable_irq();

  int value = knob_to_deviation(knob);
  int from = last_point[param] < 0 ? point : (last_point[param] + 1) % AUTO_POINTS;
  int count = (point - from + AUTO_POINTS) % AUTO_POINTS + 1;
  if (count > AUTO_POINTS_PER_STEP * 2) {
    from = point; /* it jumped, as when a bar wrapped: don't smear across the pattern */
    count = 1;
  }
  last_point[param] = point;

  uint16_t sounds = holding_write ? on_step : (uint16_t)(1U << sound);
  int full = 0;
  for (int s = 0; s < SOUNDS; s++) {
    if (sounds & (1U << s)) {
      for (int i = 0; i < count; i++) {
        full |= automation_write(this_pattern, s, KIND(param, instrument), from + i, value);
      }
      /* Length is read as a note starts, which the cursor has passed by the time the knob is
       * read: set it at this step's start, and on the note sounding now. */
      if (param == PARAM_LENGTH) {
        full |= automation_write(this_pattern, s, KIND(param, instrument), step_start, value);
        if (on_step & (1U << s)) {
          retime_voice(s, value);
        }
      }
    }
  }
  if (holding_write) {
    *write_used = 1;
  }
  if (full) {
    show_message(962);
  } else if (param == PARAM_LENGTH) {
    show_message(length_percent(value, instrument));
  } else {
    show_message(value < 0 ? -value : value);
  }
}

/* Trimming a drum. Knobs move its points relative to where they are, faster the faster they
 * turn, so slow turns can place a point to about half a millisecond. */
static struct {
  int key; /* -1 when not trimming */
  int start_knob[2], last[2], live[2], rest_ms[2], pending[2];
} trim = { .key = -1 };

static void trim_begin(int key)
{
  trim.key = key;
  for (int k = 0; k < 2; k++) {
    trim.start_knob[k] = trim.last[k] = knob_read(k ? KNOB_RIGHT : KNOB_LEFT);
    trim.live[k] = trim.pending[k] = 0;
    trim.rest_ms[k] = 0;
  }
}

static void trim_audition(int s, int knob)
{
  uint32_t from = region_start[s], to = region_end[s];

  if (knob == 0 && to - from > AUDITION_SAMPLES) {
    to = from + AUDITION_SAMPLES;
  } else if (knob == 1 && to - from > AUDITION_SAMPLES) {
    from = to - AUDITION_SAMPLES;
  }
  start_voice_at(INSTRUMENT_DRUMS, s, 0, 1, from, to);
}

static void trim_poll(void)
{
  int s = trim.key;
  uint32_t lo = kit_group_lo[s], hi = kit_group_hi[s];

  for (int k = 0; k < 2; k++) {
    int value = knob_read(k ? KNOB_RIGHT : KNOB_LEFT);
    int delta = value - trim.last[k];
    if (delta > KNOB_NOISE || delta < -KNOB_NOISE) {
      if (!trim.live[k]) {
        trim.live[k] = 1;
        release_voice(s); /* the held sound would drown out the audition */
      }
      int speed = delta < 0 ? -delta : delta;
      int32_t at = (int32_t)(k ? region_end[s] : region_start[s]) + delta * (1 + speed / TRIM_ACCEL);
      uint32_t point = at < (int32_t)lo ? lo : (at > (int32_t)hi ? hi : (uint32_t)at);
      trim.last[k] = value;
      trim.rest_ms[k] = KNOB_MS;
      trim.pending[k] = 1;
      if (k == 0) {
        region_start[s] = point + REGION_MIN > region_end[s] ? region_end[s] - REGION_MIN : point;
      } else {
        region_end[s] = point < region_start[s] + REGION_MIN ? region_start[s] + REGION_MIN : point;
      }
      show_message((int)(((k ? region_end[s] : region_start[s]) - lo) * 100 / KIT_RATE));
    } else if (trim.pending[k] && (trim.rest_ms[k] += KNOB_MS) >= AUDITION_REST_MS) {
      trim.pending[k] = 0;
      trim_audition(s, k);
    }
  }
}

static void regions_load(void)
{
  for (int s = 0; s < KIT_SOUNDS; s++) {
    uint32_t lo = kit_group_lo[s], hi = kit_group_hi[s];
    uint32_t start = store.settings[SETTING_TRIM + 2 * s], end = store.settings[SETTING_TRIM + 2 * s + 1];
    region_start[s] = kit_start[s];
    region_end[s] = kit_end[s];
    if (start && end && lo + start - 1 + REGION_MIN <= lo + end - 1 && lo + end - 1 <= hi) {
      region_start[s] = lo + start - 1;
      region_end[s] = lo + end - 1;
    }
  }
}

static void regions_store(void)
{
  for (int s = 0; s < KIT_SOUNDS; s++) {
    int trimmed = region_start[s] != kit_start[s] || region_end[s] != kit_end[s];
    store.settings[SETTING_TRIM + 2 * s] = trimmed ? (uint16_t)(region_start[s] - kit_group_lo[s] + 1) : 0;
    store.settings[SETTING_TRIM + 2 * s + 1] = trimmed ? (uint16_t)(region_end[s] - kit_group_lo[s] + 1) : 0;
  }
}

/* Saving stalls the CPU, so let tones finish and turn off the LEDs, whose scan would freeze. */
static void save_changes(void)
{
  store.settings[SETTING_BPM] = (uint16_t)bpm;
  store.settings[SETTING_SWING] = (uint16_t)swing;
  store.settings[SETTING_PATTERN] = chain[0];
  store.settings[SETTING_CHAIN_LENGTH] = (uint16_t)chain_length;
  store.settings[SETTING_INSTRUMENT] = (uint16_t)instrument;
  regions_store();
  for (int i = 0; i < CHAIN_MAX; i++) {
    store.settings[SETTING_CHAIN + i] = (i < chain_length) ? chain[i] : 0;
  }
  if (!patstore_changed(&store) && !automation_changed()) {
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
  if (patstore_save(&store) || (automation_changed() && automation_save())) {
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
  int picking = 0, pick_start = 0, pick_live = 0, pick_ms = 0;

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
  int legacy = patstore_load(&store);
  automation_load();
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
  instrument = store.settings[SETTING_INSTRUMENT] == INSTRUMENT_DRUMS ? INSTRUMENT_DRUMS : INSTRUMENT_TONES;
  regions_load();
  /* Saves from before layers had one set of notes, played on whichever instrument was picked. */
  if (legacy && instrument == INSTRUMENT_DRUMS) {
    for (int p = 0; p < PATTERNS; p++) {
      for (int i = 0; i < STEPS; i++) {
        layers[INSTRUMENT_DRUMS][p][i] = layers[INSTRUMENT_TONES][p][i];
        layers[INSTRUMENT_TONES][p][i] = 0;
      }
    }
    automation_move_to_instrument(INSTRUMENT_DRUMS);
  }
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
      if (released & (1UL << i)) {
        release_voice(i);
        record_live_release(i);
      }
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
        automation_clear_pattern(pattern, instrument);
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

    /* Holding sound and pattern, the left knob picks the instrument once it's really turned. */
    if ((keys & KEY_SOUND) && (keys & KEY_PATTERN)) {
      if (!picking) {
        picking = 1;
        pick_live = 0;
        pick_start = knob_read(KNOB_LEFT);
      }
      if (++pick_ms >= KNOB_MS) {
        int left = knob_read(KNOB_LEFT);
        pick_ms = 0;
        pick_live |= left > pick_start + KNOB_MOVED || left < pick_start - KNOB_MOVED;
        if (pick_live && left > KNOB_CENTER + INSTRUMENT_HYSTERESIS) {
          instrument = INSTRUMENT_DRUMS;
        } else if (pick_live && left < KNOB_CENTER - INSTRUMENT_HYSTERESIS) {
          instrument = INSTRUMENT_TONES;
        }
      }
    } else {
      picking = 0;
    }

    /* On B, holding one number key alone, the knobs trim it. */
    uint32_t numbers = keys & 0xffffU;
    int trimming = instrument == INSTRUMENT_DRUMS && numbers && !(numbers & (numbers - 1))
                   && !(keys & (KEY_BPM | KEY_SOUND | KEY_PATTERN | KEY_WRITE));
    if (!trimming) {
      trim.key = -1;
    } else {
      int key = __builtin_ctz(numbers);
      if (trim.key != key) {
        trim_begin(key);
      }
      static int trim_ms;
      if (++trim_ms >= KNOB_MS) {
        trim_ms = 0;
        trim_poll();
      }
    }

    if (playing && !trimming && !(keys & (KEY_BPM | KEY_SOUND | KEY_PATTERN))
        && (write_mode || (keys & KEY_WRITE))) {
      static int record_ms;
      if (++record_ms >= KNOB_MS) {
        record_ms = 0;
        record_knob(0, knob_read(KNOB_LEFT), (keys & KEY_WRITE) != 0, &write_used);
        record_knob(1, knob_read(KNOB_RIGHT), (keys & KEY_WRITE) != 0, &write_used);
      }
    } else {
      record_knob_disarm();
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
