/* A simple 16-step sequencer with two instruments: A plays DTMF tones, B plays speech samples.
 * Each pattern has a layer of notes for each. The two sides are independent sequencers sharing
 * a tempo and a step clock: each has its own selected pattern and chain, and can start and stop
 * on its own. Most controls work on the current instrument's side.
 *
 *   number keys          play a sound and select it
 *   write                toggle write mode, where number keys toggle that step for the sound
 *   write held + number  while playing, record that sound on the nearest step
 *   play                 start both sides, or stop everything
 *   sound + pattern + play
 *                        start or stop just the current side. It stops at once. It starts at
 *                        once if nothing's playing, or else at the top of the other side's bar,
 *                        with its little guy on the LCD flashing until then
 *   pattern + numbers    make a chain for the current side, up to 16: the first press in a hold
 *                        starts a new one, and each press adds a pattern. Playback loops the
 *                        chain. While playing, it takes over at the end of the bar. Picking one
 *                        pattern is a chain of one.
 *   solo + write         erase the current pattern, on the current instrument
 *   solo, on B           the resume modes, a press each: off, drift (ALT lit on the PO-24, the
 *                        bubble on the PO-33) and snippet (the diamond, or the ?). In either, a
 *                        sound played goes on from where it last stopped, rather than from its
 *                        start, until it reaches its end; the next goes from the start again.
 *                        Recorded live, a note keeps how long it was held and plays as it was
 *                        recorded, whatever the mode then. A drift note plays on from wherever
 *                        its sound has got to, so the pattern wanders through the sound; starting
 *                        B playing sends every sound back to its start. A snippet keeps where it
 *                        started too, and plays just that, whatever plays before it
 *   pattern + write + number
 *                        copy the current pattern there, on the current instrument
 *   sound + number       select a sound
 *   fx + number          play that effect on the current side while held, over its effects
 *                        track; fx + 16 plays none. In write mode or holding write, while
 *                        playing, it records onto each step it's held over, 16 clearing them.
 *                        Effects on B change the speech as it's made: 1-4 morph its vowels
 *                        toward "ah", "ee", "er" and "oo", 5-12 are talkboxes on the notes of
 *                        a scale (side A's, from C major: 9-12 C D E F, 5-8 G A B C), 13 a
 *                        talkbox playing side A, 14 whispers, and 15 freezes the vocal tract for
 *                        320ms at a time. On A, 1-12 quantize the tones to a key (9-12 C G D A,
 *                        5-8 E B F# C#, 1-4 Ab Eb Bb F) and 13-15 to major, pentatonic or blues,
 *                        each keeping the other's last choice, until FX + 16; pentatonic is on
 *                        the key's fourth and blues on its fifth, so 13-15 walk I, IV and V. The
 *                        screen shows the root, then maj, pen or bls, or oFF.
 *                        With B stopped, an effect on B stays, until FX + 16, and plays the
 *                        selected sound again under it for as long as the number's held: the
 *                        talkboxes, 5-12, play like a keyboard. While B plays, its track has
 *                        the say, and the effect comes back when it stops
 *                        Erasing and copying take the track along
 *   sound + write        the talking clock: announce the time as the Audichron did, starting
 *                        at once, with the pauses between words stretched so the beep lands
 *                        on the ten-second mark announced, up to 0.8s each, then the
 *                        words slowed to fill the rest. The beep is three DTMF keys at once.
 *                        Shows the time until a second after the beep.
 *                        Pressed again, it stops
 *   bpm                  cycle tempo presets
 *   bpm + right knob     set the tempo
 *   bpm + left knob      set the swing, shown as 0-50: 33 is a triplet feel, 50 dotted
 *   bpm + number         set the volume
 *   solo + bpm           sync mode, SY0-SY5 as stock, each a press. Sync is 2 pulses per beat
 *                        on the left channel; the other side of the jack is stereo sound, or
 *                        mono sound on the right:
 *                                 line in          line out
 *                          SY0    stereo           stereo        own clock
 *                          SY1    stereo           mono/sync     own clock, sent
 *                          SY2    sync             stereo        following
 *                          SY3    sync             mono/sync     following, passed on
 *                          SY4    mono/sync        stereo        following
 *                          SY5    mono/sync        mono/sync     following, passed on
 *                        Sound in comes out mixed with ours. The following modes are only
 *                        offered with something in the line-in jack, and pulling it out goes
 *                        to SY0 or SY1, whichever sends what this one did. Following, play waits
 *                        for the first pulse to start the bar. Pulses go out on the even steps
 *                        while playing
 *   sound + pattern      switch instrument, between A and B, on letting go unless play was
 *                        pressed meanwhile
 *   sound + knobs, on B  trim the selected sound: left moves its start, right its end, anywhere
 *                        on the timeline of every recording and the talking clock's words, so
 *                        a sound can be any window onto it. Shown in hundredths of a second
 *                        into the sound's own recording, or elsewhere in tenths of a second
 *                        along the whole timeline. Slow turns move finely and fast ones far. When a knob comes to rest the change plays:
 *                        the first moment from the start, or the last up to the end. Pressing a
 *                        number meanwhile selects and trims that sound instead. Trims are not
 *                        animated
 *   knobs, in write mode while playing
 *                        record the selected sound's parameters over the pattern. On A the left
 *                        knob sets note length, from 1/32 step to 8 steps, and the right bends
 *                        both tones up to an octave either way. On B, whose samples are CELP
 *                        speech (celp.h), the left is speed: from the middle, faster to the
 *                        right up to 16 times, and to the left slower down to a quarter, then
 *                        backwards from a quarter up to 16 times. The right moves the formants
 *                        down or up without the voice's pitch: a giant to a chipmunk
 *   knobs, holding write while playing
 *                        same, for every sound that's sounding; once turned, a knob keeps
 *                        recording where it rests until write is let go
 *   numbers + knobs, stopped, on A
 *                        clear those sounds' recorded moves for that knob in this pattern
 *   numbers + knobs, on B
 *                        while playing, change those sounds' speed and formants as they play, for
 *                        as long as the keys are held; with write held too, it records. While
 *                        stopped, set those sounds' own speed and formants, clearing the current
 *                        pattern's recorded moves of whichever the knob sets, so the setting
 *                        holds over the whole pattern. Recorded moves in other patterns go up
 *                        and down from it. These save when the keys are let go
 *
 * The tape deck on the LCD shows while trimming, and while knob moves are being recorded.
 * On B, the grid scrolls WELCOME TO FUTEL! a column a step.
 *
 * Sound + pattern + left knob mixes A against B: in the middle both are at full level, left of
 * it fades B out and right of it fades A out. The LCD shows the faded side's level, 0-100, and
 * the VU meters show both sides' levels while the knob is mixing.
 *
 * Stopped and untouched for SLEEP_MS, it saves and sleeps: LEDs and codec off, the CPU in deep
 * sleep, and the LCD showing only the time: counted from the build time until the Pocket
 * Integrator's potime sets it. Any key wakes it, without doing anything else.
 *   erasing and copying  take that instrument's recorded knob moves along
 *
 * Played sounds ring for as long as their key is held. A sound recorded live keeps that length.
 * On B, a sound always plays its whole region, at its speed.
 *
 * The VU meters show each instrument's level: A on the left, B on the right.
 *
 * Stopping everything saves any changes to the patterns, tempo, swing or chains to flash, with the
 * floppy disk lit on the LCD meanwhile. If saving fails, the LCD shows 960 for a moment, or 961 if
 * the supply is too low to write safely. Tempo comes from the 32kHz watch crystal. If it
 * won't start, the LCD shows 911 for a moment and tempo falls back to the less accurate LFRCO.
 */
#if !defined(MODEL_PO24) && !defined(MODEL_PO33)
#error "futel has LCD layouts for the PO-24 and the PO-33 only"
#endif

#include "audio.h"
#include "automation.h"
#include "celp_kit.h"  /* the clock's words, and the kit built in (kit.h) */
#include "fwinfo.h"
#include "font_table.h"
#include "patstore.h"
#include "pitch_table.h"
#ifdef MODEL_PO24
#include "po24_lcd.h"
#else
#include "po33_lcd.h"
#endif
#include "sine_table.h"
#include "up_table.h"
#include "time_voice.h"
_Static_assert(CELP_CLIPS == TV_CLIPS, "celp_kit.h is from another time_voice.h: run tools/celp_kit.mjs");

#define STEPS STORE_STEPS
#define PATTERNS STORE_PATTERNS
#define SOUNDS 16
#define VOICES 6 /* shared by both instruments */

#define LF_HZ 32768UL
#define BPM_MIN 60
#define BPM_MAX 240

#define FRAME_MS 33
#define SLEEP_MS 120000 /* stopped and untouched this long: 2 minutes */
#define SLEEP_POLL_TICKS (LF_HZ / 32) /* asleep, wake this often to look at the keys */
#define WAKE_RELEASE_MS 50 /* after waking, the waking key must be up this long */
#define SAVE_MIN_MV 2100 /* flash needs 1.98V and draws up to 74mA, so leave some margin */
#define SAVE_FADE_MS 20 /* for the last rendered audio to play out before the stall */
#define SAVE_SHOW_MS 300 /* the write is far quicker than the LCD could show */
#define MESSAGE_MS 1000
#define KNOB_MS 20
#define KNOB_MOVED 80 /* out of 4095, to ignore noise until it's really turned */
#define SWING_MAX 50 /* percent of a step that even-numbered steps get delayed: 33 triplet, 50 dotted */
#define MIN_STEP_TICKS 8 /* COMP0 takes a few ticks to sync, so never schedule closer than this */

#define SMOOTHING_SHIFT 3 /* each update moves 1/8 of the way, smoothing over about 11ms */
#define KNOB_CENTER 2048
#define KNOB_DEADZONE 60 /* so a roughly centered knob is exactly the default */
#define KNOB_ACTIVE_MS 200 /* a knob counts as being turned for this long after it moves */
#define KNOB_NOISE 12

/* Tones are flat and ring for half a step, with a fade of about 1.4ms at each end to avoid clicks. */
#define VOICE_AMP 8192
#define VOICE_FADE_PER_SAMPLE 128

/* Parameter A sets note length, read when a note starts; B bends both tones as it plays. */
#define PARAM_LENGTH 0 /* on A */
#define PARAM_FILTER 0 /* on B */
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
 * its recording plus 1, so 0 means untrimmed. A's chain kept the old chain's place, which used
 * to run to 63 entries, so B's went after the trims. */
enum { SETTING_BPM, SETTING_SWING, SETTING_PATTERN, SETTING_CHAIN_LENGTH, SETTING_CHAIN };
#define SETTING_KIT_ID 20 /* the kit the trims were made on */
#define SETTING_MIX 21 /* A against B, as int16: below 0 turns B down, above 0 turns A down */
#define SETTING_TONE_GAINS 22   /* the codec's tone control: fw_tone_t's gains, a nibble each */
#define SETTING_TONE_CORNERS 23 /* and its corners, two bits each, against stock's */
#define SETTING_TONE_END 24
#define SETTING_OLD_CHAIN_END 67
#define SETTING_INSTRUMENT 67
#define SETTING_TRIM 68
#define SETTING_B_CHAIN_LENGTH 100
#define SETTING_B_CHAIN 101
#define SETTING_B_BASE 117 /* each B sound's own filter and speed, as int16 */
static store_t store;
static uint16_t (*const layers)[STORE_PATTERNS][STORE_STEPS] = store.patterns;
#define patterns (layers[instrument]) /* the layer being edited */
static uint8_t sound;

enum { INSTRUMENT_TONES, INSTRUMENT_DRUMS };
static volatile int instrument;
#define HIFI_RATE (SAMPLE_RATE / 2) /* the kit's best rate, which trim speeds are tuned for */

/* B's kit: the one in its flash area if that's a good one, or the one built in. */
static const kit_header_t *kit = &celp_default_kit.h;
static const celp_frame_t *kit_frame = celp_default_kit.f;
static int32_t kit_pieces = (int32_t)(sizeof celp_default_kit.f / sizeof(celp_frame_t)) * CELP_SUBS;
#define KIT_STEP ((KIT_RATE * 65536U + SAMPLE_RATE / 2) / SAMPLE_RATE) /* 8kHz, Q16 an output sample */

static void kit_load(void)
{
  const kit_header_t *k = (const kit_header_t *)KIT_AREA;
  if (KIT_AREA_BYTES && kit_valid(k, KIT_AREA_BYTES)) {
    kit = k;
    kit_frame = kit_frames(k);
    kit_pieces = (int32_t)k->frames * CELP_SUBS;
  }
}

/* Where each drum plays from and to on the kit's timeline, in 8kHz samples. */
static uint32_t region_start[KIT_SOUNDS], region_end[KIT_SOUNDS];
#define REGION_MIN(s) (KIT_RATE / 100U) /* 10ms */
#define TIMELINE_END ((uint32_t)kit_pieces * CELP_SUB)
#define AUDITION_SAMPLES(s) (KIT_RATE * 6U / 10U) /* 600ms */
#define TRIM_ACCEL 16 /* knob counts per reading that double a trim's speed */
#define AUDITION_REST_MS 150 /* a knob this still has stopped moving */

/* Each instrument's side: its own pattern, chain and transport. */
#define CHAIN_MAX 16
typedef struct {
  uint8_t chain[CHAIN_MAX];
  int chain_length, chain_position;
  int chain_restart; /* a new chain starts at the end of this bar */
  volatile int playing;
  volatile int waiting; /* to start at the top of the next bar */
  volatile uint8_t pattern;
} side_t;
static side_t sides[STORE_LAYERS] = { { .chain_length = 1 }, { .chain_length = 1 } };
#define cur (sides[instrument]) /* the side being edited */
static const uint16_t chain_length_setting[STORE_LAYERS] = { SETTING_CHAIN_LENGTH, SETTING_B_CHAIN_LENGTH };
static const uint16_t chain_setting[STORE_LAYERS] = { SETTING_CHAIN, SETTING_B_CHAIN };

static volatile int playing; /* the step clock, running while either side plays or waits */
static volatile int step;
static volatile uint16_t fired; /* sounds triggered, for the display to pick up */
static volatile uint16_t led_fired[STORE_LAYERS]; /* and for the LEDs, by side */
static int write_mode;
static int bpm = 120;

static uint32_t step_start_tick, next_tick, tick_fraction;
static volatile uint16_t skip_next_step[STORE_LAYERS]; /* just tapped in, not to play again right away */
static volatile uint32_t ticks_per_step_q8;
static volatile uint32_t tone_samples;
static volatile int swing; /* percent */
static volatile uint32_t samples_into_step, samples_this_step;
static volatile uint32_t sample_clock;

/* Sync in (SY2-SY5): pulses on the line in's left channel, two a beat as Pocket Operators send them,
 * drive the even steps. The odd step between falls at half the last gap between pulses, with
 * swing. Without pulses the sequence holds where it is. Play arms it, and the first pulse after
 * starts the bar; the Play LED lights meanwhile, so a Pocket Integrator starts sending. */
#define SYNC_GAP_MIN (SAMPLE_RATE / 20) /* 50ms: 300 BPM */
#define SYNC_GAP_MAX (SAMPLE_RATE * 2)  /* 2s: 15 BPM */
static int sync_mode;                     /* SY0-SY5 */
#define FOLLOWING (sync_mode >= 2)        /* SY2-SY5: steps from sync in */
#define SENDING (sync_mode & 1)           /* SY1, SY3, SY5: sync out on line out's left */
static volatile int sync_waiting;         /* playing, until the first pulse starts the bar */
static volatile int sync_timer_armed;     /* the odd step between pulses is scheduled */
static volatile int sync_pulse_pending;   /* for the RTC interrupt to act on */
static volatile uint32_t sync_gap;        /* samples between the last two pulses, 0 until known */
/* For a debugger: how following has gone since boot. */
volatile struct {
  uint32_t starts, pulse_steps, timer_steps, early_pulses, short_pulses;
} sync_stats;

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
  /* B: the pieces of the CELP timeline it plays, [piece_lo, piece_hi), where it's got to (Q16
   * pieces), and how far it goes a piece (Q16, below 0 backwards) */
  int32_t piece_lo, piece_hi;
  int32_t piece_pos;
  int32_t speed;
  int32_t next_piece; /* B, forwards: the piece the last one said comes next, whose filter's ready */
  int8_t formant;     /* B: the right knob, -127 to 127 */
  int8_t started;     /* B: its first piece is under way */
  int8_t preparing;   /* being started, outside the audio's interrupt: not to be taken meanwhile */
  int8_t follows;     /* A, under effect 13 on B: started by a B note, and sounding while B does */
  int8_t pattern;     /* the pattern it started in, whose recorded moves it plays to its end */
  int32_t glide[2];   /* A: its low and high tones' way to a scale's notes, Q16 semitones */
  int32_t glide_from[2]; /* A: where that was as the scale last began to change */
  int16_t pick[2];    /* A: the notes they have, kept while they fit, or -1 */
  uint8_t morph_seen; /* A: the scale change glide_from is from */
  celp_voice_t celp;  /* B: the decoder */
} voice_t;
static voice_t voices[VOICES];

/* Each B sound's own value for each parameter, set with the knobs while stopped. Recorded moves
 * add to it. */
static volatile int8_t base_value[SOUNDS][AUTO_PARAMS];

/* B's resume modes, which solo steps through: in drift and snippet, a note played goes on from
 * where that sound last stopped, rather than from its start. Where each sound got to, as a piece
 * of the timeline, or -1 for its start: kept by the audio as B's voices play, back to -1 at the
 * region's end, and for every sound as B starts playing.
 * Recorded live, both keep the note's length plus B_RESUME (so above 0) in the first of its step's
 * points in B's length lane. A drift note leaves the next two unset, and plays on from wherever
 * its sound has got to then, so the pattern wanders through the sound. A snippet keeps where it
 * started there, in pieces from the region's start, 7 bits each (high first), and plays that. */
#define RESUME_OFF 0
#define RESUME_DRIFT 1
#define RESUME_SNIPPET 2
static int resume_mode;
static volatile int16_t resume_at[SOUNDS] = { -1, -1, -1, -1, -1, -1, -1, -1,
                                              -1, -1, -1, -1, -1, -1, -1, -1 };
#define B_RESUME 127 /* added to a resume note's length (-126 to 0), so it's above 0 */

static void resume_reset(void)
{
  for (int s = 0; s < SOUNDS; s++) {
    resume_at[s] = -1;
  }
}

static int trim_mode; /* the knobs are trimming, for the tape deck */
static int tape_ms; /* knob moves were recorded this recently */

/* The mix between A and B, -127 to 127, and each one's gain from it out of 256. In the middle
 * both are at full level; turning toward one fades the other out. */
static int mix_balance;
static volatile int16_t mix_gain[STORE_LAYERS] = { 256, 256 };
static int mixing; /* the knob is mixing: the VU meters show the mix instead of levels */

static void set_mix(int balance)
{
  mix_balance = balance;
  mix_gain[INSTRUMENT_TONES] = (int16_t)(balance > 0 ? 256 * (127 - balance) / 127 : 256);
  mix_gain[INSTRUMENT_DRUMS] = (int16_t)(balance < 0 ? 256 * (127 + balance) / 127 : 256);
}

/* Knob values played live onto sounds whose keys are held, overriding what's recorded. */
static volatile int8_t live_value[STORE_LAYERS][SOUNDS][AUTO_PARAMS];
static volatile uint8_t live_on[STORE_LAYERS][SOUNDS][AUTO_PARAMS];

/* A knob being recorded, as it is now, for the sounds it's recording onto: so they follow it at
 * once, rather than through the recording, which blends toward points still ahead of the cursor
 * that hold what was there before. */
static volatile int8_t recording_value[STORE_LAYERS][SOUNDS][AUTO_PARAMS];
static volatile uint8_t recording_on[STORE_LAYERS][SOUNDS][AUTO_PARAMS];

static uint8_t bar_heights[8];
static volatile int32_t peak[STORE_LAYERS]; /* each instrument's level, decaying */
#define PEAK_DECAY_SHIFT 11 /* falls by 1/2048 a sample: about 44ms to drop by 1/e */
static int message_ms, message_value;
static int saving;
static int write_held;
static volatile int supply_mv;

/* The talking clock: a list of words that audio_render plays in turn, then the beep, timed so the
 * beep falls on the time announced. talk_start fills it in and sets active last; audio_render
 * clears active when the beep is done. */
/* B's compressor, which the talking clock's words go through too: so speech, which comes and goes,
 * can stand up to A's steady tones. The level follows the peaks (at once up, slowly down) and the
 * gain brings them toward B_COMP_TARGET, by up to B_COMP_BOOST, and down for anything above. A
 * sample at 8kHz, at a drum voice's level. */
#define B_COMP_TARGET 16384 /* half full scale: B's peaks are brought toward it */
#define B_COMP_BOOST (4096 * 2) /* Q12: at most 6dB up: more lifts an S after a gap nearly to
                                    the vowels, buzzing */
#define B_COMP_RELEASE 10    /* and falls 1/1024 a sample: about 130ms */
typedef struct {
  int32_t env, gain; /* gain Q12 */
} comp_t;

/* B's bus has its own, which looks 1ms ahead: when a peak is coming, the gain ramps down to meet
 * it, rather than dropping on the peak itself, which clipped it. A talkbox's tone ringing in a
 * formant peaks at 3 times full scale. */
#define B_COMP_AHEAD 8 /* samples at 8kHz; a power of 2 */
typedef struct {
  int32_t env, gain, slope; /* gain Q12; slope, how far it's ramping down a sample */
  int32_t delayed[B_COMP_AHEAD];
  int16_t want[B_COMP_AHEAD];
  uint8_t at;
} comp_ahead_t;

/* B's bus runs these every 8kHz sample: for speed, not size (and no memmove: there's no libc) */
#define BUS_FAST __attribute__((optimize("O2", "no-tree-loop-distribute-patterns")))
static BUS_FAST int32_t compress_ahead(comp_ahead_t *c, int32_t x)
{
  if (!c->gain) { /* starting: zeroed, it's in .bss, not .data (see the linker script) */
    c->gain = 4096;
  }
  int32_t ax = x < 0 ? -x : x;
  c->env = ax > c->env ? ax : c->env - (c->env >> B_COMP_RELEASE) - (c->env > 0);
  int32_t want = c->env > B_COMP_TARGET / (B_COMP_BOOST / 4096) ? (int32_t)(((uint32_t)B_COMP_TARGET << 12) / (uint32_t)c->env)
                                                                : B_COMP_BOOST;
  int at = c->at;
  int32_t out = c->delayed[at]; /* in B_COMP_AHEAD samples ago, out now */
  c->delayed[at] = x;
  c->want[at] = (int16_t)want;
  c->at = (uint8_t)((at + 1) & (B_COMP_AHEAD - 1));
  int32_t least = want;
  for (int i = 0; i < B_COMP_AHEAD; i++) {
    least = c->want[i] < least ? c->want[i] : least;
  }
  if (want < c->gain) { /* reach it by the time it's out, keeping any steeper ramp already going */
    int32_t slope = (c->gain - want + B_COMP_AHEAD - 1) / B_COMP_AHEAD;
    c->slope = slope > c->slope ? slope : c->slope;
  }
  if (c->slope) {
    c->gain -= c->slope;
    if (c->gain <= least) {
      c->gain = least;
      c->slope = 0;
    }
  } else if (least > c->gain) {
    c->gain += (least - c->gain) >> 8; /* up gently */
  }
  return (int32_t)(((int64_t)out * c->gain) >> 12);
}

/* And a low-pass at 3.4kHz first (Butterworth, flat to 2.5kHz, -19dB at 3.8kHz): B is made at
 * 8kHz, and the curve that brings it up to the output rate mirrors whatever's near 4kHz into
 * 4-8kHz as fizz. Formants moved up put a lot there. Q14. */
typedef struct {
  int32_t x1, x2, y1, y2;
} lowpass_t;

static BUS_FAST int32_t lowpass(lowpass_t *f, int32_t x)
{
  int64_t acc = (int64_t)11727 * (x + 2 * f->x1 + f->x2) - (int64_t)22101 * f->y1 - (int64_t)8421 * f->y2;
  int32_t y = (int32_t)(acc >> 14);
  f->x2 = f->x1;
  f->x1 = x;
  f->y2 = f->y1;
  f->y1 = y;
  return y;
}

/* B's bus doubled to 16kHz (up_table.h), then a straight line between 16kHz samples to the
 * output rate. The cubic curve straight from 8kHz that this replaced mirrored B's band about 8kHz
 * only 11-21dB down at 2.4-3.1kHz, where formants moved up put a lot: metallic fizz. This keeps
 * them 24-29dB down there, and costs less. The last 2 * UP_HALF bus samples, oldest first, and
 * the 16kHz sample due halfway after the middle one. */
typedef struct {
  int16_t x[2 * UP_HALF];
  int32_t half;
} up_half_t;

/* A bus sample in: returns the 16kHz sample at the middle (UP_HALF samples ago), and keeps the
 * one halfway after it. */
static BUS_FAST int32_t up_half_push(up_half_t *u, int32_t in)
{
  for (int i = 0; i < 2 * UP_HALF - 1; i++) {
    u->x[i] = u->x[i + 1];
  }
  u->x[2 * UP_HALF - 1] = (int16_t)(in > 32767 ? 32767 : (in < -32768 ? -32768 : in));
  int32_t acc = 0;
  for (int k = 0; k < UP_HALF; k++) {
    acc += up_half[k] * (u->x[UP_HALF - 1 - k] + u->x[UP_HALF + k]);
  }
  u->half = acc >> 15;
  return u->x[UP_HALF - 1];
}

static inline int32_t compress(comp_t *c, int32_t x)
{
  int32_t ax = x < 0 ? -x : x;
  c->env = ax > c->env ? ax : c->env - (c->env >> B_COMP_RELEASE) - (c->env > 0);
  int32_t want = c->env > B_COMP_TARGET / (B_COMP_BOOST / 4096) ? (int32_t)(((uint32_t)B_COMP_TARGET << 12) / (uint32_t)c->env) /* 32 bits: one udiv */
                                                                : B_COMP_BOOST;
  /* down at once, so nothing gets past the target (a tone ringing in a formant under effect
   * 14 jumps faster than any attack), and up gently */
  c->gain = want < c->gain ? want : c->gain + ((want - c->gain) >> 8);
  return (int32_t)(((int64_t)x * c->gain) >> 12);
}

#define TALK_WORDS 12
/* The longest a pause between words stretches to; past that, the words slow down. */
#define TALK_GAP_MAX_MS 800
#define TALK_BEEP_SAMPLES (SAMPLE_RATE / 2) /* half a second of three DTMF keys at once */
#define TALK_BEEP_FADE (SAMPLE_RATE / 200) /* 5ms each end, so it doesn't click */
#define TALK_SHOW_MS 1000 /* the time stays on the LCD this long after the beep */
static int talk_show_ms;
#define TALK_STEP ((((uint32_t)TV_RATE << 16) + SAMPLE_RATE / 2) / SAMPLE_RATE) /* Q16 source a sample */
#define TALK_SHIFT 2 /* from full scale down to a drum voice's level */
static struct {
  volatile int active;
  uint8_t word[TALK_WORDS];
  uint32_t gap[TALK_WORDS]; /* output samples of silence after each */
  uint16_t fixed;           /* a bit per word whose pause after it doesn't stretch */
  int count, next;
  uint32_t wait;               /* output samples of silence before the next word */
  uint32_t step;               /* Q16 source samples an output sample: TALK_STEP or slower */
  uint32_t beep_left;          /* output samples of beep still to play */
  uint32_t beep_phase[6], beep_step[6];
  int playing;                 /* a word is under way */
  celp_voice_t word_clip;
  celp_up_t up;                /* its 8kHz to the output rate */
  comp_t comp;                 /* B's compressor, its own */
  uint32_t pos;                /* where we are in the word, in Q16 source samples */
  uint32_t at;                 /* the time announced, in seconds since midnight */
} talk;

/* Effects: each side's patterns have an effects track, a number a step: 0 for none, or 1-15.
 * FX + a number plays that effect on the current side while held, over whatever the track says;
 * FX + 16 plays none. Recording (write mode or write held, while playing) writes it to each step
 * that passes, 16 clearing them. What each effect does depends on the instrument. */
#define FX_OFF 16 /* the key that means no effect */
/* On B they change the speech as it's made (celp.h's celp_effect): 1-4 morph the vowels 60% toward
 * "ah", "ee", "er" and "oo", 5-12 are talkboxes (a sawtooth for the voice) on a scale's notes, 9-12
 * the first four from low to high and 5-8 the rest up to the octave, 13 is a talkbox playing side
 * A, 14 whispers (pink noise for the voice) and 15 holds the vocal tract for 320ms at a time. */
static volatile int live_fx; /* 0, or the effect FX + a number is playing, 1-16 */
static int live_fx_key = -1;
/* B's effect while it's stopped: FX + a number sets it, until FX + 16, and plays the selected
 * sound again under it, for as long as the number's held (fx_note_key). While B plays, its track
 * has the say, and this comes back when it stops. */
static volatile int b_fx_set;
static int fx_note_key = -1, fx_note_sound;

static int fx_get(int inst, int pattern, int at)
{
  return store.fx[inst][pattern][at / 4] >> (4 * (at % 4)) & 0xf;
}

static void fx_set(int inst, int pattern, int at, int value)
{
  uint16_t *word = &store.fx[inst][pattern][at / 4];
  *word = (uint16_t)((*word & ~(0xfU << (4 * (at % 4)))) | ((unsigned)value << (4 * (at % 4))));
}

/* The effect on a side now: what FX + a number is playing on the current side, or else the
 * track's, while that side plays. */
static int fx_now(int inst)
{
  int live = live_fx;
  if (live && inst == instrument) {
    return live == FX_OFF ? 0 : live;
  }
  if (sides[inst].playing) {
    return fx_get(inst, sides[inst].pattern, step);
  }
  return inst == INSTRUMENT_DRUMS ? b_fx_set : 0;
}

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

/* A parameter's value now, times 256: played live, recorded, or 0 for an audition. */
static int32_t param_target(const voice_t *v, int param, int point, int fraction)
{
  int base = v->instrument == INSTRUMENT_DRUMS ? base_value[v->sound][param] : 0;

  if (live_on[v->instrument][v->sound][param]) {
    return live_value[v->instrument][v->sound][param] * 256;
  }
  if (recording_on[v->instrument][v->sound][param]) { /* as the recording will play it */
    int value = recording_value[v->instrument][v->sound][param]; /* replacing base, as it records */
    return (value > 127 ? 127 : (value < -127 ? -127 : value)) * 256;
  }
  /* Recorded moves belong to a place in the pattern, which a stopped side doesn't have: stopped,
   * a sound plays as set, as auditions do. */
  if (v->plain || !sides[v->instrument].playing) {
    return base * 256;
  }
  int kind = KIND(param, v->instrument);
  int value = automation_value(v->pattern, v->sound, kind, point, fraction, base);
  return (value > 127 ? 127 : (value < -127 ? -127 : value)) * 256;
}

/* 2^x for x in Q16, Q16: pitch_ratio for the fraction of an octave, shifted for the rest. */
static int32_t exp2_q16(int32_t x)
{
  int32_t whole = x >> 16;
  int32_t r = (int32_t)pitch_ratio[127 + (((uint32_t)x & 0xffff) * 127 >> 16)];
  return whole >= 0 ? r << whole : r >> -whole;
}

/* B's left knob, -127 to 127, as pieces a piece (Q16): 0 as recorded; right of it faster, up to
 * 16 times; left of it slower down to a quarter, then backwards from a quarter up to 16 times,
 * skipping the crawl through stopped. */
static int32_t knob_speed(int value)
{
  if (value >= 0) {
    return exp2_q16(value * 4 * 65536 / 127);
  }
  if (value >= -32) {
    return exp2_q16(value * 4096);
  }
  return -exp2_q16(-2 * 65536 + (-value - 33) * 6 * 65536 / 94);
}

/* Back to -127 to 127, rounded so that smoothing settles on 0 rather than just below it. */
static int smoothed(int32_t value)
{
  return (value + 128) >> 8;
}

static uint32_t exp2_fine(int32_t x);

/* A's pitch knob, from its smoothed value (256 a step), in Q16 octaves: up to one up, and down one
 * octave over the first 48 steps as it always went, then faster, to four down at the end, for
 * bass. */
#define PITCH_KNEE 24770 /* 48 steps of 127, Q16 */
#define PITCH_CURVE 1985 /* Q8: what takes the rest down to four octaves */
static int32_t tone_octaves(int32_t smooth)
{
  int32_t x = (int32_t)(((int64_t)smooth * 132104) >> 16); /* / (127 * 256), Q16 */
  if (x >= -PITCH_KNEE) {
    return x;
  }
  int32_t past = -x - PITCH_KNEE;
  return x - (int32_t)(((((int64_t)past * past) >> 16) * PITCH_CURVE) >> 8);
}

static void animate_voice(voice_t *v, int snap)
{
  int fraction;
  int point = position(&fraction);
  int32_t target = param_target(v, PARAM_PITCH, point, fraction);
  int32_t *pitch = &v->smooth[PARAM_PITCH];

  *pitch = snap ? target : *pitch + ((target - *pitch) >> SMOOTHING_SHIFT);
  if (v->instrument == INSTRUMENT_DRUMS) {
    int32_t *filter = &v->smooth[PARAM_FILTER];
    target = param_target(v, PARAM_FILTER, point, fraction);
    *filter = snap ? target : *filter + ((target - *filter) >> SMOOTHING_SHIFT);
    /* The left knob is speed, the right the formants: neither moves the voice's pitch. */
    /* A little way either side of where speed turns round, it stays the way it's going: a glide
     * that wanders across it would otherwise start the decoder over, each way, every time. */
    int speed_knob = smoothed(*filter);
    if (!snap && v->speed >= 0 && speed_knob <= -33 && speed_knob >= -36) {
      speed_knob = -32;
    } else if (!snap && v->speed < 0 && speed_knob >= -32 && speed_knob <= -29) {
      speed_knob = -33;
    }
    v->speed = knob_speed(speed_knob);
    v->formant = (int8_t)smoothed(*pitch);
  } else {
    uint32_t ratio = exp2_fine(tone_octaves(*pitch));
    v->low_step = (uint32_t)(((uint64_t)v->low_base * ratio) >> 16);
    v->high_step = (uint32_t)(((uint64_t)v->high_base * ratio) >> 16);
  }
}

/* What a length of 0 means: half a step on A, a sound's whole region on B (at speed 1), in output
 * samples. */
static uint32_t length_base(int inst, int s)
{
  return inst == INSTRUMENT_DRUMS
             ? (uint32_t)(((uint64_t)(region_end[s] - region_start[s]) << 16) / KIT_STEP)
             : tone_samples;
}

/* Note length for a value of -127 to 127: the base times 2^(4 * value / 127). On B anything
 * longer than the region just plays all of it. */
static uint32_t length_samples(int value, int inst, int s)
{
  uint64_t r = pitch_ratio[value + 127];
  uint64_t r4 = ((r * r) >> 16) * ((r * r) >> 16) >> 16;
  uint32_t samples = (uint32_t)((length_base(inst, s) * r4) >> 16);
  return samples > 0 ? samples : 1;
}

/* The inverse, for a key held this long: the nearest value, by bisection since it only rises. */
static int length_value(uint32_t samples, int inst, int s)
{
  int lo = -127, hi = 127;

  while (lo < hi) {
    int mid = (lo + hi + 128 * 2) / 2 - 128; /* floor, for negatives too */
    if (length_samples(mid + 1, inst, s) <= samples) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  /* lo is the largest value not longer than held, unless held is shorter than all of them */
  if (lo < 127 && samples - length_samples(lo, inst, s) > length_samples(lo + 1, inst, s) - samples) {
    lo++;
  }
  return lo;
}

/* Length for the LCD: on A a percentage of a step, on B of the region, which is all it plays. */
static int length_percent(int value, int inst, int s)
{
  uint32_t base = length_base(inst, s);
  int percent = (int)((uint64_t)length_samples(value, inst, s) * (inst == INSTRUMENT_DRUMS ? 100 : 50)
                      / (base ? base : 1));
  return (inst == INSTRUMENT_DRUMS && percent > 100) ? 100 : percent;
}

/* A word's length in output samples: as long as talk_render takes over it. */
static uint32_t talk_samples(int word, uint32_t step)
{
  return ((((uint32_t)tv_samples[word] - 1) << 16) + step - 1) / step;
}

/* The talking clock's next output sample, from audio_render. */
static int32_t talk_render(void)
{
  if (!talk.active) {
    return 0;
  }
  if (talk.wait > 0) {
    talk.wait--;
    return 0;
  }
  if (!talk.playing && talk.next >= talk.count) {
    if (talk.beep_left == 0) {
      talk.active = 0;
      return 0;
    }
    uint32_t total = TALK_BEEP_SAMPLES, done = total - talk.beep_left--;
    int32_t sum = 0, env = TALK_BEEP_FADE;
    for (int i = 0; i < 6; i++) {
      sum += sine_table[talk.beep_phase[i] >> 24];
      talk.beep_phase[i] += talk.beep_step[i];
    }
    if (done < TALK_BEEP_FADE) {
      env = (int32_t)done;
    } else if (talk.beep_left < TALK_BEEP_FADE) {
      env = (int32_t)talk.beep_left;
    }
    return sum / 24 * env / TALK_BEEP_FADE; /* six sines, at most a drum voice's level */
  }
  int word = talk.word[talk.next];
  if (!talk.playing) {
    celp_start(&talk.word_clip);
    celp_up_t silent = { { 0, 0 }, { 0, 0, 0, 0 }, 0 };
    talk.up = silent;
    talk.pos = 0;
    talk.playing = 1;
  }
  /* Slowed to fill the time, pieces repeat to stretch the words, and the voice stays put. */
  static const celp_fx_t plain_fx;
  talk.up.clock += TALK_STEP;
  while (talk.up.clock >= 0x10000UL) {
    talk.up.clock -= 0x10000UL;
    if (talk.word_clip.at == CELP_SUB) {
      int32_t piece = (int32_t)((celp_clip_from[word] + (talk.pos >> 16)) / CELP_SUB);
      celp_advance(&talk.word_clip, celp_clip_frames, CELP_CLIP_FRAMES, piece, piece + 1, 0, &plain_fx);
    }
    /* Q12 to 16 bits, to a drum voice's level, and compressed as B is */
    celp_up_push(&talk.up, compress(&talk.comp, (celp_sample(&talk.word_clip, 0, 0) * 8) >> TALK_SHIFT));
  }
  int32_t out = celp_up_at(&talk.up, talk.up.clock);
  talk.pos += talk.step;
  if ((talk.pos >> 16) + 1 >= tv_samples[word]) {
    talk.playing = 0;
    talk.wait = talk.gap[talk.next];
    talk.next++;
  }
  return out;
}

/* For a debugger: CPU cycles spent rendering, by kind, since reset (or since zeroed), and how
 * many voice-samples of each: 0 B's voices, 1 A's, 2 animating, 3 mixing (and the talking clock);
 * then within B's, 4 the decoder moving on to its next piece (synth_steps of those) and 5 bringing
 * B's bus up to the output rate. */
volatile struct {
  uint32_t cycles[6], samples[2], synth_steps;
} render_profile;
static volatile uint32_t load_shed; /* for a debugger: voices faded out to keep within LOAD_BUDGET */
#ifdef RENDER_PROFILE
/* For a debugger: the slowest block since zeroed, and what each voice was doing in it. Built only with
 * EXTRA_CFLAGS="-DRENDER_PROFILE -DSTACK_PROBE", as RAM is short (the probe frees 4KB). */
volatile struct {
  uint32_t total, before, after; /* all of it; animating; the bus and mixing */
  uint32_t cycles[VOICES];
  int32_t speed[VOICES];
  int8_t formant[VOICES], instrument[VOICES], at[VOICES], effect;
  uint32_t warps_left;
} worst_block;
#endif


/* What a voice costs the audio a block, about, in cycles (from the CELP_BENCH figures): B's
 * depends on its speed and formants. 0 once it's fading out. */
#define B_VOICES 3 /* the most B plays at once, about what its CPU allows with long phrases */
#define A_VOICES (VOICES - 1) /* A leaves B one at least */
#define LOAD_BUDGET 36000 /* of 65536: room left for the mixing, and pieces starting together */
static int32_t voice_load(const voice_t *v)
{
  if (v->samples_left == 0) {
    return 0;
  }
  if (v->instrument != INSTRUMENT_DRUMS) {
    return 3200;
  }
  int32_t load;
  if (v->speed < 0) {
    load = 12800; /* each piece made from a little before it, and twice over for the filter */
  } else { /* a piece's excitation for each piece passed, up to a fresh start's worth */
    int32_t speed = v->speed < 0x10000 ? 0x10000 : (v->speed > 9 * 0x10000 ? 9 * 0x10000 : v->speed);
    load = 5800 + ((speed * 500) >> 16);
  }
  /* twice, for what the counts miss (pieces starting together, the bus): measured on the PO, the
   * long phrases' overlaps then keep two or three voices and nothing late */
  return (v->formant ? load + 2100 : load) * 2;
}

/* Over the budget, B's oldest voices fade out (all but keep, if that's one), so the rest play
 * clean rather than everything breaking up. Called with the audio's interrupt level or masked. */
static void shed_load(int keep)
{
  int32_t load = 0;
  for (int i = 0; i < VOICES; i++) {
    load += voice_load(&voices[i]);
  }
  while (load > LOAD_BUDGET) {
    int oldest = -1;
    for (int i = 0; i < VOICES; i++) {
      voice_t *v = &voices[i];
      if (i != keep && v->instrument == INSTRUMENT_DRUMS && v->samples_left > 0
          && (oldest < 0 || (int32_t)(v->started_at - voices[oldest].started_at) < 0)) {
        oldest = i;
      }
    }
    if (oldest < 0) {
      return;
    }
    load -= voice_load(&voices[oldest]);
    voices[oldest].samples_left = 0;
    voices[oldest].held = 0;
    load_shed++;
  }
}

/* B's voices are made together at the decoder's 8kHz, into one bus that's then brought up to the
 * output rate once: per voice, that's a decoder step every 6 output samples and no more. */
#define BUS_MAX (AUDIO_BLOCK / 5 + 2)
static uint32_t celp_clock; /* 8kHz steps since boot, for effects that move with time */

/* A B voice's next steps at 8kHz, added to bus, its envelope moving on as it would over the same
 * time at the output rate (outputs_per_step, Q16). At each piece's end the voice moves on by its
 * speed, and stops on leaving its region, having faded out just before. ext is side A at 8kHz,
 * for the talkbox that plays it. */
static void render_celp(voice_t *v, int32_t *bus, const int32_t *ext, int steps, uint32_t outputs_per_step,
                        int effect)
{
  uint32_t left = v->samples_left;
  int32_t amp = v->amp;
  int32_t fade = (int32_t)((VOICE_FADE_PER_SAMPLE * outputs_per_step) >> 16);
  uint32_t outputs = (outputs_per_step + 0x8000) >> 16, fade_steps = (uint32_t)(VOICE_AMP / fade);
  celp_voice_t *c = &v->celp;
  celp_fx_t fx;
  fx.formant = v->formant;
  celp_effect(effect, celp_clock, &fx);

  for (int j = 0; j < steps; j++) {
    if (left > 0) {
      left = left > outputs ? left - outputs : 0;
      amp = amp + fade < VOICE_AMP ? amp + fade : VOICE_AMP;
    } else if (amp > 0) {
      amp = amp > fade ? amp - fade : 0;
    } else {
      break;
    }
    if (c->at == CELP_SUB) {
      if (v->started) {
        v->piece_pos += v->speed;
        /* Forwards, the piece said last time, whose filter was worked out ahead (a speed that's
         * changing meanwhile lands a piece later): kept within it */
        int32_t said = v->next_piece;
        if (said >= 0 && v->speed >= 0) {
          int32_t lo = said << 16, hi = lo + 0xffff;
          v->piece_pos = v->piece_pos < lo ? lo : (v->piece_pos > hi ? hi : v->piece_pos);
        }
      }
      v->started = 1;
      int32_t piece = v->piece_pos >> 16, speed = v->speed;
      if (piece < v->piece_lo || piece >= v->piece_hi) {
        left = 0;
        amp = 0;
        v->held = 0;
        if (!v->plain) {
          resume_at[v->sound] = -1;
        }
        break;
      }
      if (left > 0 && !v->plain) {
        resume_at[v->sound] = (int16_t)piece;
      }
      int32_t next = (v->piece_pos + speed) >> 16;
      if (next < v->piece_lo || next >= v->piece_hi) {
        next = -1;
      }
      /* Fade out just before leaving the region, which a trim can put mid-word. */
      uint32_t pieces_left = (uint32_t)(speed >= 0 ? v->piece_hi - piece : piece - v->piece_lo + 1);
      uint32_t speed_abs = (uint32_t)(speed < 0 ? -speed : speed);
      if (((uint64_t)pieces_left * CELP_SUB << 16) <= (uint64_t)(fade_steps + CELP_SUB) * speed_abs) {
        left = 0;
        if (!v->plain) {
          resume_at[v->sound] = -1; /* at the end: the next resume starts over */
        }
      }
      v->next_piece = speed >= 0 ? next : -1;
      uint32_t t = DWT->CYCCNT;
      celp_advance(c, kit_frame, kit->frames, piece, next, speed < 0, &fx);
      render_profile.cycles[4] += DWT->CYCCNT - t;
      render_profile.synth_steps++;
    }
    int32_t x = celp_sample(c, (int32_t)fx.saw_step, ext ? ext[j] : 0) * 8; /* Q12 to 16 bits */
    bus[j] += (x * amp) >> 15;
  }
  v->samples_left = left;
  v->amp = amp;
}

/* A tone's next n samples, added to acc. */
static void render_tone(voice_t *v, int32_t *acc, int n)
{
  uint32_t left = v->samples_left, low = v->low_phase, high = v->high_phase;
  uint32_t low_step = v->low_step, high_step = v->high_step;
  int32_t amp = v->amp;

  for (int k = 0; k < n; k++) {
    if (left > 0) {
      left--;
      if (amp < VOICE_AMP) {
        amp += VOICE_FADE_PER_SAMPLE;
      }
    } else if (amp > 0) {
      amp -= VOICE_FADE_PER_SAMPLE;
    } else {
      break;
    }
    int32_t tone = (sine_table[low >> 24] + sine_table[high >> 24]) / 2;
    acc[k] += (tone * amp) >> 15;
    low += low_step;
    high += high_step;
  }
  v->samples_left = left;
  v->amp = amp;
  v->low_phase = low;
  v->high_phase = high;
}

/* Effects on A quantize its tones: 1-12 pick the key, 9 C and on round the circle of fifths (9-12
 * C G D A, 5-8 E B F# C#, 1-4 Ab Eb Bb F), in the kind of scale last picked; 13-15 pick the kind,
 * major, pentatonic or blues, in the key last picked. Played with FX, the scale holds until FX +
 * 16; on A's effects track, it's for those steps. Key and kind start as C major and stay picked.
 * Each tone moves to the nearest note of the scale; when an older tone has that, to the same note
 * an octave or more away, the nearer side first (so the low and high of a pair, and chords, never
 * land on each other), anywhere in the audible range; and back when it stops. A tone keeps its
 * note while it still fits, and its octave while that's free, so tones don't flicker between two
 * notes or jump octaves as others end. Changing key or kind while quantizing slides every tone to
 * the new scale over MORPH_STEPS; turning quantizing on or off moves them at once. B's talkboxes play the scale
 * last picked. */
static volatile int8_t scale_key, scale_kind; /* the scale last picked: C major to start */
static volatile int8_t scale_latched; /* FX + 1-15 on A quantize until FX + 16 */
static volatile int8_t scale_made = 1; /* B's talkboxes have the scale */
static const uint8_t effect_root[13] = { 0, 8, 3, 10, 5, 4, 11, 6, 1, 0, 7, 2, 9 }; /* by effect */
/* By semitone above the root: major 0 2 4 5 7 9 11, pentatonic 0 2 4 7 9, blues 0 2 3 4 7 9 (a
 * major key's: the same notes as its relative minor's blues scale) */
static const uint16_t scale_kinds[3] = { 0xab5, 0x295, 0x29d };
/* and each kind's root above the key: pentatonic on the fourth, blues on the fifth, so 13-15
 * walk I, IV and V */
static const uint8_t kind_root[3] = { 0, 5, 7 };
#define NOTE_LOWEST 16  /* E0, 21Hz: the scales run through the audible range */
#define NOTE_HIGHEST 135 /* D#10, 19.9kHz */
#define MORPH_STEPS 4 /* a change of scale slides every tone to it over this many steps */
#define PICK_HOLD (65536 / 4) /* a tone keeps its note until another's a quarter semitone nearer */
/* The DTMF pairs' pitches, low then high, in Q16 MIDI notes (69 is A440) */
static const int32_t dtmf_low_note[4] = { 5043904, 5156914, 5271729, 5384457 };
static const int32_t dtmf_high_note[4] = { 5668790, 5782119, 5895955, 6009874 };
#define C3_SAW_STEP 70229587U /* C3 at celp.h's 8kHz, Q32 cycles a sample */

/* 2^x for x in Q16 octaves, Q16, finer than exp2_q16: between pitch_ratio's entries */
static uint32_t exp2_fine(int32_t x)
{
  int32_t whole = x >> 16;
  uint32_t at = ((uint32_t)x & 0xffff) * 127;
  uint32_t i = at >> 16, f = at & 0xffff;
  uint32_t a = pitch_ratio[127 + i], b = pitch_ratio[128 + i];
  uint32_t r = a + (uint32_t)(((uint64_t)(b - a) * f) >> 16);
  return whole >= 0 ? r << whole : r >> -whole;
}

static uint32_t semitones_ratio(int32_t q16)
{
  return exp2_fine((int32_t)(((int64_t)q16 * 357913941 + (1LL << 31)) >> 32)); /* / 12, no divide */
}

/* Effect 1-15 on A: its key or kind becomes the scale's. */
static void scale_pick(int effect)
{
  int k = effect <= 12 ? effect_root[effect] : scale_key, s = effect <= 12 ? scale_kind : effect - 13;
  if (k != scale_key || s != scale_kind) {
    scale_key = (int8_t)k;
    scale_kind = (int8_t)s;
    scale_made = 0;
  }
}

static void quantize_tones(int n)
{
  int effect = fx_now(INSTRUMENT_TONES);
  if (effect >= 1 && effect <= 15) { /* the track's */
    scale_pick(effect);
  }
  int key = (scale_key + kind_root[scale_kind]) % 12;
  int root = scale_latched || (effect >= 1 && effect <= 15) ? key : -1;
  uint16_t scale = scale_kinds[scale_kind];
  if (!scale_made) { /* B's eight, from the root up, on into the next octave for the shorter scales */
    scale_made = 1;
    for (int d = 0, k = 0; k < 8; d++) {
      if ((scale >> (d % 12)) & 1) {
        celp_scale_step[k++] = (uint32_t)(((uint64_t)C3_SAW_STEP * semitones_ratio((key + d) << 16)) >> 16);
      }
    }
  }
  /* A change of key or kind while quantizing slides the tones there over MORPH_STEPS, all
   * together and arriving together, the way a gear-driven organ changes speed. */
  static int last_root = -1, last_kind;
  static uint32_t morph_left, morph_total;
  static uint8_t morph_id;
  if (root >= 0 && last_root >= 0 && (root != last_root || scale_kind != last_kind)) {
    morph_total = morph_left = (uint32_t)MORPH_STEPS * 2 * tone_samples; /* tone_samples: half a step */
    morph_id++;
  }
  last_root = root;
  last_kind = scale_kind;
  morph_left = morph_left > (uint32_t)n ? morph_left - (uint32_t)n : 0;
  int32_t progress = morph_left ? (int32_t)(65536 - (((uint64_t)morph_left << 16) / morph_total)) : 65536;

  /* oldest first, so a note keeps its place as others come */
  int order[VOICES], count = 0;
  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    if (v->instrument != INSTRUMENT_TONES || (v->samples_left == 0 && v->amp <= 0)) {
      continue;
    }
    int j = count++;
    for (; j > 0 && (int32_t)(voices[order[j - 1]].started_at - v->started_at) > 0; j--) {
      order[j] = order[j - 1];
    }
    order[j] = i;
  }
  uint32_t taken[5] = { 0 }; /* MIDI notes, to NOTE_HIGHEST */
  for (int o = 0; o < count; o++) {
    voice_t *v = &voices[order[o]];
    int32_t bend = tone_octaves(v->smooth[PARAM_PITCH]) * 12; /* the pitch knob's, Q16 semitones */
    int fresh = v->morph_seen != morph_id;
    v->morph_seen = morph_id;
    for (int t = 0; t < 2; t++) {
      int32_t want = 0;
      int pick = -1;
      if (root >= 0) {
        int32_t note = (t ? dtmf_high_note[v->sound % 4] : dtmf_low_note[v->sound / 4]) + bend;
        /* the scale's nearest note, or the one it has while that's in the scale and within
         * PICK_HOLD of as near, so a tone between two doesn't flicker */
        int lo = note >> 16, hi = lo + 1, near = -1;
        for (int tries = 0; tries < 24 && near < 0; tries++) {
          int m = (note - (lo << 16)) <= ((hi << 16) - note) ? lo-- : hi++;
          if (m >= NOTE_LOWEST && m <= NOTE_HIGHEST && ((scale >> ((m - root + 12) % 12)) & 1)) {
            near = m;
          }
        }
        int had = v->pick[t];
        if (had >= 0 && near >= 0 && ((scale >> ((had - root + 12) % 12)) & 1)) {
          int same = near + ((had - near) % 12 + 12) % 12; /* had's note, an octave of near's */
          same = same - near > 6 ? same - 12 : same;
          int32_t d_near = note - (near << 16), d_same = note - (same << 16);
          d_near = d_near < 0 ? -d_near : d_near;
          d_same = d_same < 0 ? -d_same : d_same;
          if (d_same <= d_near + PICK_HOLD && same >= NOTE_LOWEST && same <= NOTE_HIGHEST) {
            near = same;
          }
        }
        /* then if an older tone has it, the same note an octave away, the nearer side first, and
         * on through the audible range, but the octave it had while that's free; failing all
         * those, the nearest other note of the scale that's free */
        if (had >= 0 && near >= 0 && (had - near) % 12 == 0 && !(taken[had >> 5] & (1U << (had & 31)))) {
          pick = had;
        }
        for (int down = near, up = near + 12; near >= 0 && pick < 0 && (down >= NOTE_LOWEST || up <= NOTE_HIGHEST);) {
          int m = down >= NOTE_LOWEST && (up > NOTE_HIGHEST || note - (down << 16) <= (up << 16) - note) ? down : up;
          if (m == down) {
            down -= 12;
          } else {
            up += 12;
          }
          if (!(taken[m >> 5] & (1U << (m & 31)))) {
            pick = m;
          }
        }
        lo = note >> 16, hi = lo + 1;
        for (int tries = 0; tries < 48 && pick < 0; tries++) {
          int m = (note - (lo << 16)) <= ((hi << 16) - note) ? lo-- : hi++;
          if (m >= NOTE_LOWEST && m <= NOTE_HIGHEST && ((scale >> ((m - root + 12) % 12)) & 1) &&
              !(taken[m >> 5] & (1U << (m & 31)))) {
            pick = m;
          }
        }
        if (pick >= 0) {
          taken[pick >> 5] |= 1U << (pick & 31);
          want = (pick << 16) - note;
        }
      }
      int was = v->pick[t];
      v->pick[t] = (int16_t)pick;
      if (fresh) { /* where this change of scale slides it from */
        v->glide_from[t] = was >= 0 || v->glide[t] ? v->glide[t] : want;
      }
      if (was < 0 && pick >= 0 && !fresh && v->glide[t] == 0) {
        v->glide_from[t] = want; /* just quantized: at once */
      }
      v->glide[t] = morph_left && pick >= 0 && was >= 0
                        ? v->glide_from[t] + (int32_t)(((int64_t)(want - v->glide_from[t]) * progress) >> 16)
                        : want;
      if (v->glide[t]) {
        uint32_t *step = t ? &v->high_step : &v->low_step;
        *step = (uint32_t)(((uint64_t)*step * semitones_ratio(v->glide[t])) >> 16);
      }
    }
  }
}

/* A block of output, a voice at a time: per sample, everything around the voices cost more than
 * the voices did, a third of the CPU before playing anything. */
void audio_render_block(int16_t *out, int n)
{
  uint32_t t0 = DWT->CYCCNT;
  static int32_t part[STORE_LAYERS][AUDIO_BLOCK];
  int32_t level_peak[STORE_LAYERS] = { peak[0], peak[1] }, gain[STORE_LAYERS] = { mix_gain[0], mix_gain[1] };

  samples_into_step += n;
  sample_clock += n;
  for (int i = 0; i < VOICES; i++) { /* the animated parameters, a block at a time */
    if (voices[i].samples_left > 0 || voices[i].amp > 0) {
      animate_voice(&voices[i], 0);
    }
  }
  shed_load(-1); /* the knobs can take a voice somewhere dearer */
  int effect = fx_now(INSTRUMENT_DRUMS);
  int b_sounding = 0;
  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    b_sounding |= v->instrument == INSTRUMENT_DRUMS && (v->samples_left > 0 || v->amp > 0 || v->preparing);
  }
  for (int i = 0; i < VOICES; i++) { /* A following B ends with it */
    voice_t *v = &voices[i];
    if (v->follows && (!b_sounding || effect != CELP_FX_SIDE_A)) {
      v->follows = 0;
      v->samples_left = 0;
    }
  }
  quantize_tones(n);
  uint32_t t1 = DWT->CYCCNT;
  render_profile.cycles[2] += t1 - t0;
  uint32_t voice_cycles[VOICES] = { 0 }, t_voices = t1;
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    for (int k = 0; k < n; k++) {
      part[inst][k] = 0;
    }
  }
  for (int i = 0; i < VOICES; i++) { /* A first: B's talkbox can play it */
    voice_t *v = &voices[i];
    if (v->instrument == INSTRUMENT_DRUMS || (v->samples_left == 0 && v->amp <= 0)) {
      continue;
    }
    render_tone(v, part[INSTRUMENT_TONES], n);
    uint32_t t2 = DWT->CYCCNT;
    voice_cycles[i] = t2 - t1;
    render_profile.cycles[1] += t2 - t1;
    render_profile.samples[1] += n;
    t1 = t2;
  }
  static struct {
    int32_t last, next; /* 16kHz samples, the output between them */
    uint32_t clock;     /* Q16: how far between 8kHz samples */
  } bus_up;
  static up_half_t bus_half;
  static int32_t bus[BUS_MAX], side_a[BUS_MAX]; /* static: off the stack, which is short */
  uint32_t bus_step = KIT_STEP;
  static uint32_t outputs_per_step; /* and its inverse, Q16, worked out once */
  if (!outputs_per_step) {
    outputs_per_step = (uint32_t)(0x100000000ULL / bus_step);
  }
  int steps = (int)((bus_up.clock + (uint32_t)n * bus_step) >> 16);
  celp_warps_left = 2; /* formant moves this block, about 7500 cycles each; more wait a step */
  for (int j = 0; j < steps; j++) {
    bus[j] = 0;
  }
  if (effect == CELP_FX_SIDE_A) { /* A at 8kHz, the output sample nearest each step, and its level */
    static uint32_t side_a_energy; /* in 16ths, over about 4ms */
    for (int j = 0; j < steps; j++) {
      uint32_t k = ((uint32_t)j * outputs_per_step) >> 16;
      int32_t x = part[INSTRUMENT_TONES][k < (uint32_t)n ? k : (uint32_t)n - 1];
      int32_t a = (x < 0 ? -x : x) >> 4;
      side_a[j] = x;
      side_a_energy += (uint32_t)(a * a) / 32 - side_a_energy / 32;
    }
    celp_ext_rms = celp_isqrt(side_a_energy) << 4;
  }
  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    if (v->instrument != INSTRUMENT_DRUMS || (v->samples_left == 0 && v->amp <= 0)) {
      continue;
    }
    uint32_t t_in = DWT->CYCCNT;
    render_celp(v, bus, effect == CELP_FX_SIDE_A ? side_a : 0, steps, outputs_per_step, effect);
    voice_cycles[i] = DWT->CYCCNT - t_in;
    uint32_t t2 = DWT->CYCCNT;
    render_profile.cycles[0] += t2 - t1;
    render_profile.samples[0] += n;
    t1 = t2;
  }
  static comp_ahead_t b_comp;
  static lowpass_t b_lowpass;
  for (int j = 0; j < steps; j++) {
    bus[j] = compress_ahead(&b_comp, lowpass(&b_lowpass, bus[j]));
  }
  celp_clock += (uint32_t)steps;
  int32_t *drums = part[INSTRUMENT_DRUMS];
  for (int k = 0, j = 0; k < n; k++) { /* the bus, doubled, then up to the output rate */
    uint32_t was = bus_up.clock;
    bus_up.clock += bus_step;
    if (bus_up.clock >= 0x10000UL) {
      bus_up.clock -= 0x10000UL;
      bus_up.last = bus_up.next;
      bus_up.next = up_half_push(&bus_half, bus[j++]);
    }
    if (was < 0x8000UL && bus_up.clock >= 0x8000UL) { /* passing halfway (not after wrapping round) */
      bus_up.last = bus_up.next;
      bus_up.next = bus_half.half;
    }
    int32_t frac = (int32_t)((bus_up.clock << 1) & 0xffffUL) >> 4; /* Q12 of the way */
    drums[k] += bus_up.last + (((bus_up.next - bus_up.last) * frac) >> 12);
  }
  uint32_t t3 = DWT->CYCCNT;
  render_profile.cycles[0] += t3 - t1;
  render_profile.cycles[5] += t3 - t1;
  t1 = t3;
  int talking = talk.active;
  static int32_t a_dry = 256; /* under effect 13 A's heard only through B: fading out over 5ms */
  int32_t a_want = effect == CELP_FX_SIDE_A ? 0 : 256;
  for (int k = 0; k < n; k++) {
    int32_t mix = 0;
    a_dry += (a_want > a_dry) - (a_want < a_dry);
    part[INSTRUMENT_TONES][k] = (part[INSTRUMENT_TONES][k] * a_dry) >> 8;
    for (int inst = 0; inst < STORE_LAYERS; inst++) {
      int32_t p = (part[inst][k] * gain[inst]) >> 8;
      int32_t level = p < 0 ? -p : p, was = level_peak[inst];
      /* The +1 lets it fall the last bit of the way, which the shift alone never would. */
      level_peak[inst] = level > was ? level : was - (was >> PEAK_DECAY_SHIFT) - (was > 0);
      mix += p;
    }
    if (talking) {
      mix += talk_render();
    }
    out[k] = (int16_t)(mix > 32767 ? 32767 : (mix < -32768 ? -32768 : mix));
  }
  peak[0] = level_peak[0];
  peak[1] = level_peak[1];
  uint32_t t4 = DWT->CYCCNT;
  render_profile.cycles[3] += t4 - t1;
  NVIC_SetPendingIRQ(AES_IRQn); /* B's next filters, once this is done */
#ifdef RENDER_PROFILE
  if (t4 - t0 > worst_block.total) {
    uint32_t in_voices = 0;
    worst_block.total = t4 - t0;
    worst_block.before = t_voices - t0;
    for (int i = 0; i < VOICES; i++) {
      voice_t *v = &voices[i];
      worst_block.cycles[i] = voice_cycles[i];
      in_voices += voice_cycles[i];
      worst_block.speed[i] = v->samples_left > 0 || v->amp > 0 ? v->speed : 0;
      worst_block.formant[i] = v->formant;
      worst_block.instrument[i] = v->samples_left > 0 || v->amp > 0 ? (int8_t)v->instrument : -1;
      worst_block.at[i] = (int8_t)v->celp.at;
    }
    worst_block.after = t4 - t_voices - in_voices;
    worst_block.effect = (int8_t)effect;
    worst_block.warps_left = celp_warps_left;
  }
#else
  (void)voice_cycles;
  (void)t_voices;
  (void)effect;
#endif
}

/* Background work for B's decoders, below the audio and the sequencer: the AES interrupt, which
 * nothing else uses, pended at the end of each block. */
void AES_IRQHandler(void)
{
  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    if (v->instrument == INSTRUMENT_DRUMS && !v->preparing && (v->samples_left > 0 || v->amp > 0)) {
      celp_prepare(&v->celp);
    }
  }
}

/* Start a sound. From the sequencer its length comes from the recording; a finger holds it.
 * A drum plays from and to these points on the kit's timeline. Its decoder's first excitation
 * is made with interrupts on: called from the sequencer or the keys, that's below the audio's
 * level, so it doesn't make the audio late however many start at once. */
static int start_voice_at(int inst, int s, int held, int plain, uint32_t from, uint32_t to)
{
  int use = -1;

  __disable_irq();
  for (int i = 0; i < VOICES; i++) {
    if (voices[i].sound == s && voices[i].instrument == inst && !voices[i].preparing) {
      use = i;
    }
  }
  /* Otherwise a silent voice, while the side has fewer than its share sounding, and failing that
   * the side's own that started longest ago: cutting off a voice clicks, so never one still
   * sounding while another is free, and never the other side's, whose notes may be long. */
  int mine = 0;
  for (int i = 0; i < VOICES; i++) {
    mine += voices[i].instrument == inst && (voices[i].samples_left > 0 || voices[i].amp > 0 || voices[i].preparing);
  }
  for (int i = 0; use < 0 && mine < (inst == INSTRUMENT_DRUMS ? B_VOICES : A_VOICES) && i < VOICES; i++) {
    if (voices[i].samples_left == 0 && voices[i].amp <= 0 && !voices[i].preparing) {
      use = i;
    }
  }
  if (use < 0) {
    int oldest = -1;
    for (int i = 0; i < VOICES; i++) {
      if (voices[i].instrument == inst && !voices[i].preparing &&
          (oldest < 0 || (int32_t)(voices[i].started_at - voices[oldest].started_at) < 0)) {
        oldest = i;
      }
    }
    use = oldest;
  }
  for (int i = 0; use < 0 && i < VOICES; i++) { /* the side has none: any free one */
    if (voices[i].samples_left == 0 && voices[i].amp <= 0 && !voices[i].preparing) {
      use = i;
    }
  }
  if (use < 0) {
    __enable_irq();
    return -1; /* every voice taken by the other side's share, or being started */
  }
  voice_t *v = &voices[use];
  v->preparing = 1;
  v->follows = 0;
  v->samples_left = 0; /* silent, so the audio leaves it be */
  v->amp = 0;
  v->sound = s;
  v->instrument = inst;
  v->pattern = (int8_t)sides[inst].pattern;
  v->plain = plain;
  if (v->instrument == INSTRUMENT_DRUMS) {
    /* The pieces its region covers on the CELP timeline */
    int32_t lo = (int32_t)(from / CELP_SUB), hi = (int32_t)((to + CELP_SUB - 1) / CELP_SUB);
    hi = hi > kit_pieces ? kit_pieces : hi;
    v->piece_lo = lo < hi ? lo : hi - 1;
    v->piece_hi = hi;
    v->started = 0;
    celp_start(&v->celp);
  } else {
    v->low_base = low_steps[s];
    v->high_base = high_steps[s];
    v->glide[0] = v->glide[1] = 0; /* starting where it would unquantized */
    v->pick[0] = v->pick[1] = -1; /* and taking its notes at once */
  }
  animate_voice(v, 1);
  /* B from the sequencer: its recorded length, above 0 for a snippet, and where that starts */
  int8_t b_points[3] = { AUTO_UNSET, AUTO_UNSET, AUTO_UNSET };
  if (inst == INSTRUMENT_DRUMS && !held && !plain) {
    automation_points(sides[inst].pattern, s, AUTO_KIND_B_LENGTH, step * AUTO_POINTS_PER_STEP, b_points, 3);
  }
  int b_length = b_points[0] == AUTO_UNSET ? 0 : b_points[0];
  if (v->instrument == INSTRUMENT_DRUMS) { /* backwards, it starts from the end */
    int32_t at = -1;
    if (b_length > 0) { /* a snippet from where it was recorded, or a drift note on from here */
      b_length -= B_RESUME;
      at = b_points[1] == AUTO_UNSET || b_points[2] == AUTO_UNSET ? resume_at[s]
                                                                  : v->piece_lo + (b_points[1] << 7) + b_points[2];
    } else if (held && !plain && resume_mode != RESUME_OFF) {
      at = resume_at[s];
    }
    if (at >= v->piece_lo && at < v->piece_hi) {
      v->piece_pos = at << 16;
    } else {
      v->piece_pos = (v->speed < 0 ? v->piece_hi - 1 : v->piece_lo) << 16;
      if (!plain) {
        resume_at[s] = -1;
      }
    }
    if (v->speed >= 0) { /* (backwards, the first piece is quiet while the next is made) */
      celp_voice_t *c = &v->celp; /* and its first filter, which celp_advance then finds ready */
      c->frames = kit_frame;
      c->frame_count = kit->frames;
      c->fx.formant = v->formant;
      celp_effect(fx_now(INSTRUMENT_DRUMS), celp_clock, &c->fx);
      c->want = v->piece_pos >> 16;
      __enable_irq();
      celp_excite_to(c, kit_frame, v->piece_pos >> 16, CELP_WARM);
      celp_prepare(c);
      __disable_irq();
    }
  }
  if (held || plain) {
    v->samples_left = HELD_FOREVER;
  } else if (inst == INSTRUMENT_DRUMS) { /* its region, or as long as it was held live recording */
    v->samples_left = b_length < 0 ? length_samples(b_length, inst, s) : HELD_FOREVER;
  } else {
    int fraction;
    int point = position(&fraction);
    int kind = KIND(PARAM_LENGTH, inst);
    v->samples_left = length_samples(automation_value(sides[inst].pattern, s, kind, point, fraction, 0), inst, s);
  }
  v->held = held;
  v->started_at = sample_clock;
  v->preparing = 0;
  fired |= 1U << s;
  led_fired[inst] |= (uint16_t)(1U << s);
  shed_load(use);
  __enable_irq();
  return use;
}

static int start_voice_on(int inst, int s, int held)
{
  return start_voice_at(inst, s, held, 0, region_start[s], region_end[s]);
}

/* A finger plays the current instrument. */
static int start_voice(int s, int held)
{
  return start_voice_on(instrument, s, held);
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
      uint32_t length = length_samples(value, v->instrument, s);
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

/* Under effect 13 B's voices play A, so A's notes move to B's: each B note starts A's latest
 * notes (those on the last step of A's pattern with any, at or before this one, going round),
 * in place of the last B note's, and they sound as long as B does. A's own steps start nothing
 * meanwhile. */
static void fire_step(void)
{
  samples_into_step = 0;
  if (!(step & 1)) {
    audio_send_sync_pulse(); /* SY1, SY3 and SY5 send it */
  }
  int talkbox = sides[INSTRUMENT_TONES].playing && sides[INSTRUMENT_DRUMS].playing &&
                fx_now(INSTRUMENT_DRUMS) == CELP_FX_SIDE_A;
  int b_notes = 0;
  for (int inst = STORE_LAYERS - 1; inst >= 0; inst--) { /* B first, for A to follow */
    uint16_t bits = layers[inst][sides[inst].pattern][step] & (uint16_t)~skip_next_step[inst];
    skip_next_step[inst] = 0;
    if (!sides[inst].playing) {
      continue;
    }
    if (inst == INSTRUMENT_TONES && talkbox) {
      bits = 0;
      for (int k = 0; b_notes && !bits && k < STEPS; k++) {
        bits = layers[inst][sides[inst].pattern][(step + STEPS - k) % STEPS];
      }
      for (int i = 0; bits && i < VOICES; i++) { /* replacing those the last B note started */
        __disable_irq();
        if (voices[i].follows && !(bits & (1U << voices[i].sound))) {
          voices[i].follows = 0;
          voices[i].samples_left = 0;
        }
        __enable_irq();
      }
    }
    for (int s = 0; s < SOUNDS; s++) {
      if (bits & (1U << s)) {
        int use = start_voice_on(inst, s, 0);
        if (inst == INSTRUMENT_DRUMS) {
          b_notes = 1;
        } else if (talkbox && use >= 0) {
          __disable_irq();
          voices[use].samples_left = HELD_FOREVER;
          voices[use].follows = 1;
          __enable_irq();
        }
      }
    }
  }
}

/* Which chain position plays after this bar. */
static int next_chain_position(const side_t *d)
{
  return d->chain_restart ? 0 : (d->chain_position + 1) % d->chain_length;
}

/* From the audio interrupt, at each pulse: note the tempo, and have the RTC interrupt (where the
 * steps happen) take the step. */
void audio_sync_pulse(uint32_t at)
{
  static uint32_t last;
  uint32_t gap = at - last;

  if (gap < SYNC_GAP_MIN) {
    sync_stats.short_pulses++; /* the same pulse again: no step is that short */
    return;
  }
  last = at;
  if (gap <= SYNC_GAP_MAX) {
    sync_gap = gap;
  }
  if (FOLLOWING) {
    sync_pulse_pending = 1;
    NVIC_SetPendingIRQ(RTC_IRQn);
  }
}

/* The step clock, from the pulses: a step is a quarter of a beat, half the gap between pulses. */
static void follow_sync_tempo(void)
{
  uint32_t gap = sync_gap;

  if (gap) {
    ticks_per_step_q8 = (uint32_t)(((uint64_t)gap * LF_HZ * 256U) / (SAMPLE_RATE * 2U));
    tone_samples = gap / 4;
  }
}

static int sync_bpm(void)
{
  uint32_t gap = sync_gap;
  return gap ? (int)((SAMPLE_RATE * 30U + gap / 2) / gap) : bpm;
}

static void advance_step(void)
{
  /* Audio renders above this level, so it must never see the new step with the old position. */
  __disable_irq();
  step = (step + 1) % STEPS;
  if (step == 0) {
    for (int inst = 0; inst < STORE_LAYERS; inst++) {
      side_t *d = &sides[inst];
      if (d->waiting) {
        d->waiting = 0;
        d->playing = 1;
        d->chain_position = 0;
        if (inst == INSTRUMENT_DRUMS) {
          resume_reset(); /* so a drifting pattern starts the same each time */
        }
      } else if (d->playing) {
        d->chain_position = next_chain_position(d);
      }
      d->chain_restart = 0;
      d->pattern = d->chain[d->chain_position];
    }
  }
  samples_into_step = 0;
  __enable_irq();
}

/* A pulse: the next even step plays now (step 0 if it's the first since play), and the odd one
 * after it is scheduled. A pulse that comes before the odd step played plays that on the way. */
static void on_sync_pulse(void)
{
  if (sync_waiting) {
    sync_waiting = 0;
    sync_stats.starts++;
  } else {
    if (!(step & 1)) {
      advance_step();
      fire_step();
      sync_stats.early_pulses++;
    }
    advance_step();
  }
  sync_stats.pulse_steps++;
  fire_step();
  follow_sync_tempo();
  tick_fraction = 0;
  next_tick = RTC->CNT;
  schedule_next_step();
  sync_timer_armed = 1;
}

void RTC_IRQHandler(void)
{
  uint32_t flags = RTC->IF;

  RTC->IFC = flags & (RTC_IF_COMP0 | RTC_IF_COMP1); /* COMP1 only wakes the CPU from sleep */
  if (sync_pulse_pending) {
    sync_pulse_pending = 0;
    if (playing && FOLLOWING) {
      on_sync_pulse();
      return; /* any COMP0 seen here was for the old schedule */
    }
  }
  if (!(flags & RTC_IF_COMP0) || !playing) {
    return;
  }
  if (FOLLOWING) {
    if (!sync_timer_armed) {
      return;
    }
    sync_timer_armed = 0; /* the odd step; the even one after waits for its pulse */
    sync_stats.timer_steps++;
  }
  advance_step();
  fire_step();
  if (!FOLLOWING) {
    schedule_next_step();
  }
}

/* Start the clock from the top with these sides playing, a bit each. */
static void start(int which)
{
  NVIC_DisableIRQ(RTC_IRQn);
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    side_t *d = &sides[inst];
    d->playing = (which >> inst) & 1;
    d->waiting = 0;
    d->chain_position = 0;
    d->chain_restart = 0;
    d->pattern = d->chain[0];
  }
  step = 0;
  skip_next_step[0] = skip_next_step[1] = 0;
  if (sides[INSTRUMENT_DRUMS].playing) {
    resume_reset(); /* so a drifting pattern starts the same each time */
  }
  if (FOLLOWING) {
    /* Step 0 waits for the first pulse. */
    sync_waiting = 1;
    sync_timer_armed = 0;
    follow_sync_tempo();
    playing = 1;
    NVIC_EnableIRQ(RTC_IRQn);
    return;
  }
  tick_fraction = 0;
  next_tick = RTC->CNT;
  schedule_next_step();
  playing = 1;
  fire_step();
  NVIC_EnableIRQ(RTC_IRQn);
}

/* Silence what a side's sequence is playing; fingers keep what they hold. */
static void cut_voices(int inst)
{
  __disable_irq();
  for (int i = 0; i < VOICES; i++) {
    if (voices[i].instrument == inst && !voices[i].held) {
      voices[i].samples_left = 0;
    }
  }
  __enable_irq();
}

static void stop_all(void)
{
  NVIC_DisableIRQ(RTC_IRQn);
  playing = 0;
  sync_waiting = sync_timer_armed = 0;
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    sides[inst].playing = sides[inst].waiting = 0;
  }
  NVIC_EnableIRQ(RTC_IRQn);
}

/* SY0-SY5. Playing, going to our own clock carries on from here; following waits for the next
 * pulse. */
static void set_sync_mode(int mode)
{
  static const uint8_t thru[6] = {
    AUDIO_THRU_STEREO, AUDIO_THRU_STEREO, AUDIO_THRU_OFF, AUDIO_THRU_OFF, AUDIO_THRU_RIGHT, AUDIO_THRU_RIGHT,
  };
  /* the codec's level control on line in, as stock: on the sound, not on sync */
  static const uint8_t alc[6] = {
    AUDIO_ALC_LEFT | AUDIO_ALC_RIGHT, AUDIO_ALC_LEFT | AUDIO_ALC_RIGHT, 0, 0, AUDIO_ALC_RIGHT, AUDIO_ALC_RIGHT,
  };
  NVIC_DisableIRQ(RTC_IRQn);
  int was_following = FOLLOWING;
  sync_mode = mode;
  sync_timer_armed = 0;
  audio_set_thru(thru[mode]);
  if (!FOLLOWING) {
    set_bpm(bpm);
    if (playing && was_following) {
      sync_waiting = 0;
      tick_fraction = 0;
      next_tick = RTC->CNT;
      schedule_next_step();
    }
  }
  NVIC_EnableIRQ(RTC_IRQn);
  audio_set_sync_out(SENDING); /* the codec, over I2C: not with the step clock held */
  audio_set_alc(alc[mode]);
}

/* Start or stop one side. Returns 1 if that stopped everything. */
static int toggle_side(int inst)
{
  side_t *d = &sides[inst];
  int other = !inst;

  if (d->playing || d->waiting) {
    NVIC_DisableIRQ(RTC_IRQn);
    d->playing = d->waiting = 0;
    NVIC_EnableIRQ(RTC_IRQn);
    cut_voices(inst);
    if (sides[other].playing) {
      return 0;
    }
    if (sides[other].waiting) {
      start(1 << other); /* nothing left to wait for */
      return 0;
    }
    stop_all();
    return 1;
  }
  if (playing) {
    NVIC_DisableIRQ(RTC_IRQn);
    d->waiting = 1;
    NVIC_EnableIRQ(RTC_IRQn);
  } else {
    start(1 << inst);
  }
  return 0;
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

static uint32_t adc_input = 0xffffffffUL; /* the channel last converted, so knob_read knows */

static int supply_read_mv(void)
{
  adc_input = 0xffffffffUL;
  ADC0->SINGLECTRL = ADC_SINGLECTRL_INPUTSEL_VDDDIV3 | ADC_SINGLECTRL_RES_12BIT
                     | ADC_SINGLECTRL_REF_1V25 | ADC_SINGLECTRL_AT_32CYCLES;
  ADC0->CMD = ADC_CMD_SINGLESTART;
  while (!(ADC0->STATUS & ADC_STATUS_SINGLEDV)) {
  }
  return (int)(ADC0->SINGLEDATA * 3 * 1250 / 4095);
}

/* The pots are high impedance: in a short acquisition the sampling capacitor keeps some of the
 * last channel's voltage, so one knob dragged the other along. Sample for longer, and throw
 * away the first conversion after changing channel. */
static int knob_read(uint32_t knob)
{
  int conversions = knob == adc_input ? 1 : 2;

  adc_input = knob;
  ADC0->SINGLECTRL = knob | ADC_SINGLECTRL_RES_12BIT
                     | ADC_SINGLECTRL_REF_VDD | ADC_SINGLECTRL_AT_256CYCLES;
  while (conversions--) {
    ADC0->CMD = ADC_CMD_SINGLESTART;
    while (!(ADC0->STATUS & ADC_STATUS_SINGLEDV)) {
    }
    (void)ADC0->SINGLEDATA;
  }
  return (int)ADC0->SINGLEDATA;
}

/* The time of day, kept from the RTC's ticks. It starts at the firmware's build time, until the
 * Pocket Integrator sets it (potime, through fw_clock). */
static uint32_t clock_seconds, clock_ticks, clock_last_cnt;
fw_clock_t fw_clock; /* the Pocket Integrator's potime sets the clock through this */

static void clock_init_from_build(void)
{
  const char *t = __TIME__; /* "hh:mm:ss" */
  clock_seconds = (uint32_t)(((t[0] - '0') * 10 + t[1] - '0') * 3600 + ((t[3] - '0') * 10 + t[4] - '0') * 60
                             + (t[6] - '0') * 10 + t[7] - '0');
  clock_last_cnt = RTC->CNT;
}

/* Often enough that the 24-bit counter, 512s around, never wraps between calls. */
static void clock_update(void)
{
  uint32_t now = RTC->CNT;

  if (fw_clock.request == FWCLOCK_SET) {
    clock_seconds = fw_clock.seconds % 86400U;
    clock_ticks = 0;
    clock_last_cnt = now;
    fw_clock.request = FWCLOCK_DONE;
    return;
  }
  clock_ticks += (now - clock_last_cnt) & _RTC_CNT_MASK;
  clock_last_cnt = now;
  clock_seconds = (clock_seconds + clock_ticks / LF_HZ) % 86400U;
  clock_ticks %= LF_HZ;
}

static void show_time(void)
{
  int minutes = (int)(clock_seconds / 60), hours24 = minutes / 60 % 24, hours = hours24 % 12;

  lcd_clear();
  lcd_time(hours ? hours : 12, minutes % 60);
  lcd_cell(CELL_AM, hours24 < 12);
  lcd_cell(CELL_PM, hours24 >= 12);
#ifdef MODEL_PO33
  lcd_cell(CELL_KO_LEFT, 1); /* both boxers out cold */
  lcd_cell(CELL_KO_RIGHT, 1);
#endif
  lcd_flush();
}

/* The words for a time, as the Audichron said it: "At the tone, the time will be twelve oh five
 * and thirty seconds", then the beep. Hours and the tens before a digit rise; the minutes' last
 * word falls. Returns how long they take up to the start of the beep, in output samples. */
static uint32_t talk_build(uint32_t at)
{
  int hours = (int)(at / 3600 % 12), minutes = (int)(at / 60 % 60), seconds = (int)(at % 60);
  uint32_t gap = TV_GAP_SAMPLES * SAMPLE_RATE / TV_RATE, length = 0;

  talk.count = 0;
  talk.fixed = 0;
#define SAY(w, after) (talk.word[talk.count] = (uint8_t)(w), talk.gap[talk.count++] = (after))
  SAY(TV_INTRO, gap);
  SAY(tv_neutral[hours ? hours : 12], gap);
  if (minutes == 0) {
    SAY(TV_OCLOCK, gap);
  } else if (minutes < 10) {
    SAY(TV_N0, gap); /* "oh" */
    SAY(tv_falling[minutes], gap);
  } else if (minutes < 20 || minutes % 10 == 0) {
    SAY(tv_falling[minutes], gap);
  } else {
    SAY(tv_neutral[minutes - minutes % 10], gap);
    SAY(tv_falling[minutes % 10], gap);
  }
  if (seconds == 0) {
    SAY(TV_EXACTLY, gap);
  } else {
    talk.fixed |= (uint16_t)(1U << talk.count);
    SAY(TV_AND, talk_samples(TV_AND, TALK_STEP) / 2); /* a short catch before the seconds */
    SAY(tv_neutral[seconds], gap);
    SAY(TV_SECONDS, gap);
  }
#undef SAY
  for (int i = 0; i < talk.count; i++) {
    length += talk_samples(talk.word[i], TALK_STEP) + talk.gap[i];
  }
  return length;
}

/* Announce the next ten-second mark there's time to say, starting at once: the pauses between
 * words stretch evenly up to TALK_GAP_MAX_MS, and past that the words slow down, so the beep lands
 * on it. */
static void talk_start(void)
{
  talk.active = 0;
  clock_update();
  uint32_t now = clock_seconds, into = now % 10 * LF_HZ + clock_ticks; /* RTC ticks into this ten */
  uint32_t at, spare;

  for (uint32_t tens = 1;; tens++) {
    at = (now - now % 10 + 10 * tens) % 86400U;
    uint32_t length_ticks = (uint32_t)((uint64_t)talk_build(at) * LF_HZ / SAMPLE_RATE);
    uint32_t mark = tens * 10 * LF_HZ;
    if (mark >= into + length_ticks) {
      spare = (uint32_t)((uint64_t)(mark - into - length_ticks) * SAMPLE_RATE / LF_HZ);
      break;
    }
  }

  /* Stretch the pauses, each after a word, the last before the beep, except the fixed ones. */
  uint32_t cap = (uint32_t)((uint64_t)TALK_GAP_MAX_MS * SAMPLE_RATE / 1000), pauses = 0;
  for (int i = 0; i < talk.count; i++) {
    pauses += !(talk.fixed & (1U << i));
  }
  uint32_t share = spare / pauses, left = spare;
  for (int i = 0; i < talk.count; i++) {
    uint32_t room = talk.fixed & (1U << i) ? 0 : cap > talk.gap[i] ? cap - talk.gap[i] : 0;
    uint32_t add = share < room ? share : room;
    talk.gap[i] += add;
    left -= add;
  }
  /* Then slow the words to take up what's left, and put any rounding in the last pause. */
  talk.step = TALK_STEP;
  if (left > 0) {
    uint32_t words = 0, slowed = 0;
    for (int i = 0; i < talk.count; i++) {
      words += talk_samples(talk.word[i], TALK_STEP);
    }
    talk.step = (uint32_t)((uint64_t)TALK_STEP * words / (words + left));
    for (int i = 0; i < talk.count; i++) {
      slowed += talk_samples(talk.word[i], talk.step);
    }
    int32_t rest = (int32_t)(words + left) - (int32_t)slowed;
    uint32_t *last = &talk.gap[talk.count - 1];
    *last = rest < 0 && (uint32_t)-rest > *last ? 0 : *last + rest;
  }

  /* The beep: three different DTMF keys at once. */
  static uint32_t seed;
  uint16_t chosen = 0;
  for (int k = 0; k < 3;) {
    seed = seed * 1664525U + 1013904223U + RTC->CNT;
    int key = (int)(seed >> 16) % SOUNDS;
    if (chosen & (1U << key)) {
      continue;
    }
    chosen |= (uint16_t)(1U << key);
    talk.beep_step[2 * k] = low_steps[key];
    talk.beep_step[2 * k + 1] = high_steps[key];
    talk.beep_phase[2 * k] = talk.beep_phase[2 * k + 1] = 0;
    k++;
  }
  talk.beep_left = TALK_BEEP_SAMPLES;

  talk.at = at;
  talk.next = 0;
  talk.playing = 0;
  talk.wait = 0;
  talk.comp = (comp_t){ 0, 4096 };
  __asm volatile("" ::: "memory"); /* all that before audio_render sees active */
  talk.active = 1;
}

static int message_sync = -1; /* showing SY<n> instead of a number */
static uint8_t message_glyph[3][3]; /* or these, one after another */
static int message_glyphs;
static int flash_ms;          /* these keys' LEDs flash, briefly */
static uint16_t flash_keys;
#define FLASH_MS 16 /* at the edge of seeing it */
#define GLYPH_MESSAGE_MS 700 /* each */

static void show_message(int value)
{
  message_value = value;
  message_sync = -1;
  message_glyphs = 0;
  message_ms = MESSAGE_MS;
}

static void show_sync_mode(void)
{
  message_sync = sync_mode;
  message_glyphs = 0;
  message_ms = MESSAGE_MS;
}

/* A's scale: its root (a flat as a small b after the letter), then maj, pen or bls, and oFF after
 * those if asked, its key's and kind's keys flashing; or, not on, just oFF. */
static void show_scale(int on, int off_after)
{
  /* by key, C up: the letter and whether it's flat (C# and F# show as Db and Gb) */
  static const uint8_t letter[12] = { 0x39, 0x5e, 0x5e, 0x79, 0x79, 0x71, 0x3d, 0x3d, 0x77, 0x77, 0x7c, 0x7c };
  static const uint16_t flats = 0x54a; /* Db Eb Gb Ab Bb */
  static const uint8_t kinds[3][3] = { { 0x37, 0x77, 0x1e }, { 0x73, 0x79, 0x54 }, { 0x7c, 0x38, 0x6d } };
  message_sync = -1;
  if (!on) {
    message_glyph[0][0] = 0x5c; /* oFF */
    message_glyph[0][1] = message_glyph[0][2] = 0x71;
    message_glyphs = 1;
    message_ms = GLYPH_MESSAGE_MS;
    return;
  }
  int key = (scale_key + kind_root[scale_kind]) % 12; /* the root that sounds */
  flash_keys = (uint16_t)(1U << (12 + scale_kind));
  for (int e = 1; e <= 12; e++) {
    if (effect_root[e] == scale_key) {
      flash_keys |= (uint16_t)(1U << (e - 1));
    }
  }
  flash_ms = FLASH_MS;
  message_glyph[0][0] = letter[key];
  message_glyph[0][1] = (flats >> key) & 1 ? 0x7c : 0;
  message_glyph[0][2] = 0;
  for (int i = 0; i < 3; i++) {
    message_glyph[1][i] = kinds[scale_kind][i];
  }
  message_glyphs = 2;
  if (off_after) {
    message_glyph[2][0] = 0x5c;
    message_glyph[2][1] = message_glyph[2][2] = 0x71;
    message_glyphs = 3;
  }
  message_ms = message_glyphs * GLYPH_MESSAGE_MS;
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
static uint16_t live_resume; /* B: those held in resume mode */

/* Add a sound to the step nearest now, in time, so that this stays right with swing. A tap
 * rounded forward has already played, so the cursor skips it when it gets there. A tap between
 * two steps where the sound is already on the other one is that note, played early or late, and
 * adds nothing. */
static void record_live(int key)
{
  __disable_irq();
  uint32_t elapsed = (RTC->CNT - step_start_tick) & _RTC_CNT_MASK;
  uint32_t gap = (next_tick - step_start_tick) & _RTC_CNT_MASK;
  int next_step = (step + 1) % STEPS;
  int next_pattern = next_step == 0 && cur.playing ? cur.chain[next_chain_position(&cur)] : cur.pattern;
  int forward = elapsed * 2 >= gap;
  int target_step = forward ? next_step : step, target_pattern = forward ? next_pattern : cur.pattern;
  uint16_t bit = (uint16_t)(1U << key);
  if (forward ? (patterns[cur.pattern][step] & bit) : (patterns[next_pattern][next_step] & bit)) {
    forward = !forward; /* already there */
    target_step = forward ? next_step : step;
    target_pattern = forward ? next_pattern : cur.pattern;
  }
  if (forward) {
    skip_next_step[instrument] |= bit;
  }
  patterns[target_pattern][target_step] |= bit;
  live_note[key].pattern = target_pattern;
  live_note[key].step = target_step;
  live_note[key].pressed_at = sample_clock;
  live_held |= bit;
  live_resume = resume_mode != RESUME_OFF && instrument == INSTRUMENT_DRUMS ? live_resume | bit : live_resume & (uint16_t)~bit;
  __enable_irq();
}

/* A live-recorded key came up: its note is as long as it was held. */
static void record_live_release(int key)
{
  if (!(live_held & (1U << key))) {
    return;
  }
  live_held &= (uint16_t)~(1U << key);
  int value = length_value(sample_clock - live_note[key].pressed_at, instrument, key);
  int kind = KIND(PARAM_LENGTH, instrument), stored = value;
  if (instrument == INSTRUMENT_DRUMS) { /* B: 0 and over are the whole region, whatever the speed */
    kind = AUTO_KIND_B_LENGTH;
    value = value < 0 ? value : 0;
    stored = value;
    if (live_resume & (1U << key)) { /* a resume note: kept above 0 */
      value = value < -B_RESUME + 1 ? -B_RESUME + 1 : value;
      stored = value + B_RESUME;
    }
  }
  if (automation_write(live_note[key].pattern, key, kind, live_note[key].step * AUTO_POINTS_PER_STEP, stored)) {
    show_message(962);
  } else {
    show_message(length_percent(value, instrument, key));
  }
}

static void chain_add(int key, int starting_new)
{
  side_t *d = &cur;

  __disable_irq();
  if (starting_new) {
    d->chain_length = 0;
    d->chain_restart = 1;
  }
  if (d->chain_length < CHAIN_MAX) {
    d->chain[d->chain_length++] = (uint8_t)key;
  }
  if (d->chain_position >= d->chain_length) {
    d->chain_position = 0;
  }
  if (!d->playing) {
    d->chain_position = 0;
    d->chain_restart = 0;
    d->pattern = d->chain[0];
  }
  __enable_irq();
}

/* Copy and erase work on the current instrument's layer, and its knob moves. */
static void copy_pattern(int from, int to)
{
  for (int i = 0; i < STEPS; i++) {
    patterns[to][i] = patterns[from][i];
  }
  for (int g = 0; g < STORE_FX_GROUPS; g++) {
    store.fx[instrument][to][g] = store.fx[instrument][from][g];
  }
  show_message(automation_copy_pattern(from, to, instrument) ? 962 : to + 1);
}

static void erase_pattern(int p)
{
  for (int i = 0; i < STEPS; i++) {
    patterns[p][i] = 0;
  }
  for (int g = 0; g < STORE_FX_GROUPS; g++) {
    store.fx[instrument][p][g] = 0;
  }
  automation_clear_pattern(p, instrument);
}

static void number_key(int key, uint32_t held, int *write_used, int *chain_started)
{
  if (held & KEY_FX) {
    live_fx = key + 1;
    live_fx_key = key;
    if (instrument == INSTRUMENT_TONES) { /* the scale, held until FX + 16 */
      __disable_irq();
      if (key + 1 < FX_OFF) {
        scale_pick(key + 1);
      }
      scale_latched = key + 1 < FX_OFF;
      __enable_irq();
      show_scale(key + 1 < FX_OFF, 0);
    } else {
      show_message(key + 1);
      if (!sides[INSTRUMENT_DRUMS].playing) {
        b_fx_set = key + 1 < FX_OFF ? key + 1 : 0;
        if (fx_note_key >= 0) {
          release_voice(fx_note_sound);
        }
        fx_note_key = key;
        fx_note_sound = sound;
        start_voice(sound, 1);
      }
    }
    return;
  }
  if ((held & KEY_SOUND) && (held & KEY_PATTERN)) {
    return; /* switching instrument */
  }
  if ((held & KEY_PATTERN) && (held & KEY_WRITE)) {
    copy_pattern(cur.pattern, key);
    *write_used = 1;
    return;
  }
  if (playing && (held & KEY_WRITE)) {
    record_live(key);
    sound = key;
    int use = start_voice(key, 1);
    if (live_resume & (1U << key)) { /* where a snippet starts, or unset for drift; the release finishes it */
      int hi = AUTO_UNSET, lo = AUTO_UNSET;
      if (resume_mode == RESUME_SNIPPET) {
        int32_t from = 0;
        if (use >= 0) {
          __disable_irq();
          from = (voices[use].piece_pos >> 16) - voices[use].piece_lo;
          __enable_irq();
        }
        hi = (int)(from >> 7) & 127;
        lo = (int)from & 127;
      }
      int point = live_note[key].step * AUTO_POINTS_PER_STEP;
      automation_write(live_note[key].pattern, key, AUTO_KIND_B_LENGTH, point + 1, hi);
      automation_write(live_note[key].pattern, key, AUTO_KIND_B_LENGTH, point + 2, lo);
    }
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
    patterns[cur.pattern][key] ^= 1U << sound;
    if (patterns[cur.pattern][key] & (1U << sound)) {
      /* on B, a note set by hand plays its whole region, whatever was live recorded there */
      if (instrument == INSTRUMENT_DRUMS &&
          automation_value(cur.pattern, sound, AUTO_KIND_B_LENGTH, key * AUTO_POINTS_PER_STEP, 0, 0)) {
        automation_write(cur.pattern, sound, AUTO_KIND_B_LENGTH, key * AUTO_POINTS_PER_STEP, 0);
      }
      trigger(sound);
    }
  } else {
    sound = key;
    start_voice(key, 1);
  }
}

/* LEDs. Everyday levels are dim, mid and bright; max only strobes briefly (FX's key). */
#define NOTE_FLASH_MS 60 /* a triggered note's LED bright this long, then mid while it sounds */
#define SWEEP_MS 180     /* switching sides, the column crosses the grid in this long */
static int side_sweep_ms; /* counting down while the column sweeps */
static int side_sweep_to; /* the side it's sweeping to */

/* A side's column: 1-5-9-13 for A, 4-8-12-16 for B (the LEDs are 4 rows of 4). x is where it
 * stands across the grid in 256ths of a column, 0 to 3 * 256: between two columns it lights both,
 * shared by how near, so a slide looks smooth. */
static void led_column(uint8_t *levels, int x, int level, const int *shimmer)
{
  int col = x / 256, part = x % 256;
  for (int r = 0; r < 4; r++) {
    int l = shimmer ? shimmer[r] : level;
    int near = (l * (256 - part) + 128) / 256, far = (l * part + 128) / 256;
    levels[4 * r + col] = (uint8_t)(near > levels[4 * r + col] ? near : levels[4 * r + col]);
    if (col < 3) {
      levels[4 * r + col + 1] = (uint8_t)(far > levels[4 * r + col + 1] ? far : levels[4 * r + col + 1]);
    }
  }
}

/* Holding sound + pattern: the current side's column, shimmering. A wave runs up it, each LED
 * between dim and bright, a little out of step with the others. */
static void led_shimmer(int now_ms, int *out)
{
  for (int r = 0; r < 4; r++) {
    int t = (now_ms + (3 - r) * 110 + r * r * 37) % 600; /* 600ms around, rows offset */
    int tri = t < 300 ? t : 600 - t;                     /* 0-300 and back */
    out[r] = LED_DIM2 + tri * (LED_BRIGHT - LED_DIM2) / 300;
  }
}

/* What the 16 LEDs show, from the keys held and what's playing:
 *   bpm held        the volume
 *   pattern held    the chain, the selected pattern mid
 *   sound + pattern the side's column shimmering, or while mixing, a column standing at the mix
 *   sound held      the selected sound
 *   write mode      the pattern's steps for the selected sound, and the playhead
 *   otherwise       each sound in the pattern dim; playing, a note flashes bright as it starts,
 *                   is mid while it sounds, and the playhead is mid
 * Switching sides, the column sweeps across to the new side's edge. An FX key strobes at max. */
static void update_leds(uint32_t held)
{
  static int now_ms;
  static uint8_t flash[SOUNDS]; /* ms left of each note's bright flash */
  uint8_t levels[16] = { 0 };
  int now_step = step;

  now_ms++;
  __disable_irq();
  uint16_t started = led_fired[instrument];
  led_fired[0] = led_fired[1] = 0;
  __enable_irq();
  for (int s = 0; s < SOUNDS; s++) {
    flash[s] = (started & (1U << s)) ? NOTE_FLASH_MS : flash[s] > 0 ? flash[s] - 1 : 0;
  }

  if (side_sweep_ms > 0) {
    int from = side_sweep_to == INSTRUMENT_TONES ? 3 * 256 : 0, to = 3 * 256 - from;
    int done = (SWEEP_MS - side_sweep_ms) * 256 / SWEEP_MS;
    done = done * done / 256 * (3 * 256 - 2 * done) / 256; /* eased: slow, fast, slow */
    led_column(levels, from + (to - from) * done / 256, LED_BRIGHT, 0);
    side_sweep_ms--;
  } else if ((held & KEY_SOUND) && (held & KEY_PATTERN)) {
    if (mixing) { /* left of center favours A, at the left edge */
      led_column(levels, (mix_balance + 127) * 3 * 256 / 254, LED_BRIGHT, 0);
    } else {
      int shimmer[4];
      led_shimmer(now_ms, shimmer);
      led_column(levels, instrument == INSTRUMENT_TONES ? 0 : 3 * 256, 0, shimmer);
    }
  } else if (held & KEY_BPM) {
    for (int i = 0; i <= audio_volume(); i++) {
      levels[i] = LED_DIM;
    }
  } else if (held & KEY_PATTERN) {
    for (int i = 0; i < cur.chain_length; i++) {
      levels[cur.chain[i]] = LED_DIM;
    }
    levels[cur.pattern] = LED_MID;
  } else if (held & KEY_SOUND) {
    levels[sound] = LED_DIM;
  } else if (write_mode) {
    for (int i = 0; i < STEPS; i++) {
      if (patterns[cur.pattern][i] & (1U << sound)) {
        levels[i] = LED_DIM;
      }
    }
    if (playing) {
      levels[now_step] = LED_MID;
    }
  } else {
    uint16_t in_pattern = 0, sounding_now = 0;
    for (int i = 0; i < STEPS; i++) {
      in_pattern |= patterns[cur.pattern][i];
    }
    for (int i = 0; i < VOICES; i++) {
      const voice_t *v = &voices[i];
      if (v->instrument == instrument && v->sound >= 0 && (v->samples_left > 0 || v->amp > 0)) {
        sounding_now |= (uint16_t)(1U << v->sound);
      }
    }
    if (playing) {
      levels[now_step] = LED_MID;
    }
    for (int s = 0; s < SOUNDS; s++) {
      int l = flash[s] ? LED_BRIGHT : (sounding_now & (1U << s)) ? LED_MID : (in_pattern & (1U << s)) ? LED_DIM : 0;
      levels[s] = (uint8_t)(l > levels[s] ? l : levels[s]);
    }
  }
  for (int i = 0; flash_ms > 0 && i < 16; i++) {
    if (flash_keys & (1U << i)) {
      levels[i] = LED_MAX;
    }
  }
  for (int i = 0; i < 16; i++) {
    led_level[i] = levels[i];
  }
}

#ifdef MODEL_PO24
/* On B the grid is a ticker tape, scrolling this a column a step. */
#define TICKER_TEXT "WELCOME TO FUTEL!"
#define TICKER_GAP 8 /* blank columns between repeats, so it scrolls fully off before coming back */
#define TICKER_MAX (sizeof(TICKER_TEXT) * 4 + TICKER_GAP)
static uint8_t ticker[TICKER_MAX]; /* each column's pixels, bit r for row r from the top */
static int ticker_length, ticker_column;

/* Glyphs as narrow as they're drawn, a blank column after each; a space is two blank columns. */
static void ticker_init(void)
{
  for (const char *c = TICKER_TEXT; *c; c++) {
    uint16_t glyph = (*c >= FONT_FIRST && *c <= FONT_LAST) ? font_3x4[*c - FONT_FIRST] : 0;
    uint8_t columns[3];
    int first = 3, last = -1;
    for (int col = 0; col < 3; col++) {
      columns[col] = 0;
      for (int r = 0; r < 4; r++) {
        columns[col] |= (uint8_t)(((glyph >> (11 - 3 * r - col)) & 1) << r);
      }
      if (columns[col]) {
        first = first < col ? first : col;
        last = col;
      }
    }
    if (last < 0) {
      first = last = 0; /* a space: one blank column, then the gap */
    }
    for (int col = first; col <= last; col++) {
      ticker[ticker_length++] = columns[col];
    }
    ticker[ticker_length++] = 0;
  }
  ticker_length += TICKER_GAP - 1;
}

/* A column per step: in time with B while it plays, or at the tempo while it doesn't. */
static void ticker_draw(int now)
{
  static int last_step = -1, ms;

  if (sides[INSTRUMENT_DRUMS].playing) {
    if (now != last_step) {
      ticker_column++;
    }
    ms = 0;
  } else if ((ms += FRAME_MS) >= 15000 / bpm) {
    ms -= 15000 / bpm;
    ticker_column++;
  }
  last_step = now;
  ticker_column %= ticker_length;
  for (int col = 0; col < 8; col++) {
    uint8_t pixels = ticker[(ticker_column + col) % ticker_length];
    for (int r = 0; r < 4; r++) {
      lcd_cell(cell_grid[8 * r + col][0], cell_grid[8 * r + col][1], (pixels >> r) & 1);
    }
  }
}
#endif

/* Make the LCD dance. On A, the top two grid rows show the pattern with an inverted playhead and
 * the bottom two bounce when sounds fire; on B the grid is the ticker. The EQ bars bounce too,
 * and characters swap on the beat. The K.O. has no grid: its meter splits between the sides and
 * its boxers dance instead. */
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
    }
  }

  lcd_clear();
  if (message_ms > 0 && message_sync >= 0) {
    lcd_glyphs(GLYPH_S, GLYPH_Y, lcd_digit_glyph(message_sync));
  } else if (message_ms > 0 && message_glyphs) {
    int shown = message_glyphs - (message_ms + GLYPH_MESSAGE_MS - 1) / GLYPH_MESSAGE_MS;
    const uint8_t *g = message_glyph[shown < 0 ? 0 : shown];
    lcd_glyphs(g[0], g[1], g[2]);
  } else if (message_ms <= 0 && talk_show_ms > 0) {
    int minutes = (int)(clock_seconds / 60), hours24 = minutes / 60 % 24, hours = hours24 % 12;
    lcd_time(hours ? hours : 12, minutes % 60);
    lcd_cell(CELL_AM, hours24 < 12);
    lcd_cell(CELL_PM, hours24 >= 12);
  } else {
    lcd_digits(message_ms > 0 ? message_value : FOLLOWING ? sync_bpm() : bpm);
  }

  static int play_lit;
  if (playing != play_lit) {
    play_lit = playing;
    play_led(playing);
  }
  /* Each side's little guy shows when it's the one being edited, and flashes while waiting. */
  int guy[STORE_LAYERS];
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    guy[inst] = sides[inst].waiting ? (now & 1) : instrument == inst;
  }

#ifdef MODEL_PO24
  lcd_cell(CELL_BK, 1);
  lcd_cell(CELL_PL, playing);
  lcd_cell(CELL_RC, write_mode || write_held);
  lcd_cell(CELL_AL, resume_mode == RESUME_DRIFT && instrument == INSTRUMENT_DRUMS);
  lcd_cell(CELL_DM, resume_mode == RESUME_SNIPPET && instrument == INSTRUMENT_DRUMS);
  lcd_cell(CELL_DK, saving);
  lcd_cell(CELL_TP, trim_mode || tape_ms > 0);
  lcd_cell(CELL_HH, bpm < 100);
  lcd_cell(CELL_DC, bpm >= 100 && bpm < 130);
  lcd_cell(CELL_TH, bpm >= 130);

  lcd_cell(CELL_LH, guy[INSTRUMENT_TONES]);
  lcd_cell(CELL_LB, guy[INSTRUMENT_TONES]);
  lcd_cell(CELL_MA, guy[INSTRUMENT_TONES]);
  lcd_cell(CELL_RH, guy[INSTRUMENT_DRUMS]);
  lcd_cell(CELL_R1, guy[INSTRUMENT_DRUMS]);
  lcd_cell(CELL_R2, guy[INSTRUMENT_DRUMS]);
  lcd_cell(CELL_EB, guy[INSTRUMENT_DRUMS]);
  lcd_cell(CELL_RM, guy[INSTRUMENT_DRUMS]);
  lcd_cell(CELL_W2, guy[INSTRUMENT_DRUMS]);
  lcd_cell(CELL_BR, guy[INSTRUMENT_DRUMS]);
  lcd_cell(CELL_BT, guy[INSTRUMENT_DRUMS]);

  for (int i = 0; i < STEPS && instrument == INSTRUMENT_TONES; i++) {
    int on = patterns[cur.pattern][i] != 0;
    if (playing && i == now) {
      on = !on;
    }
    lcd_cell(cell_grid[i][0], cell_grid[i][1], on);
  }
  for (int col = 0; col < 8; col++) {
    int h = bar_heights[col];
    if (instrument == INSTRUMENT_TONES) {
      lcd_cell(cell_grid[24 + col][0], cell_grid[24 + col][1], h > 0);
      lcd_cell(cell_grid[16 + col][0], cell_grid[16 + col][1], h > 1);
    }
    if (h > 0) {
      bar_heights[col] = (uint8_t)(h - 1);
    }
  }
  if (instrument == INSTRUMENT_DRUMS) {
    ticker_draw(now);
  }
  /* 6dB a segment from -42dBFS, so one voice at full level lights six. */
  static const int32_t meter_steps[8] = { 261, 519, 1036, 2068, 4125, 7778, 13045, 20675 };
  for (int i = 0; i < 8; i++) {
    if (mixing) {
      /* Each side's gain, a segment per eighth: both full in the middle. */
      lcd_cell(cell_eq_a[i][0], cell_eq_a[i][1], mix_gain[INSTRUMENT_TONES] * 8 + 128 > 256 * i + 256);
      lcd_cell(cell_eq_b[i][0], cell_eq_b[i][1], mix_gain[INSTRUMENT_DRUMS] * 8 + 128 > 256 * i + 256);
      continue;
    }
    lcd_cell(cell_eq_a[i][0], cell_eq_a[i][1], peak[INSTRUMENT_TONES] >= meter_steps[i]);
    lcd_cell(cell_eq_b[i][0], cell_eq_b[i][1], peak[INSTRUMENT_DRUMS] >= meter_steps[i]);
  }

  if (playing) {
    lcd_cell(cell_keys[now / 2][0], cell_keys[now / 2][1], 1);
    lcd_cell(CELL_ML, beat & 1);
    lcd_cell(CELL_MR, !(beat & 1));
    lcd_cell(CELL_W1, now & 1);
    lcd_cell(CELL_SP, new_sounds != 0);
  }
#else
  lcd_cell(CELL_O, 1); /* the disco ball */
  lcd_cell(CELL_PLAY, playing);
  lcd_cell(CELL_WRITE, write_mode || write_held);
  lcd_cell(CELL_BUBBLE, resume_mode == RESUME_DRIFT && instrument == INSTRUMENT_DRUMS); /* no ALT here */
  lcd_cell(CELL_QUESTION, resume_mode == RESUME_SNIPPET && instrument == INSTRUMENT_DRUMS);
  lcd_cell(CELL_ARROW, saving);
  lcd_cell(CELL_HIPHOP, bpm < 100);
  lcd_cell(CELL_DISCO, bpm >= 100 && bpm < 130);
  lcd_cell(CELL_TENCHO, bpm >= 130);
  lcd_cell(CELL_BOXER1, guy[INSTRUMENT_TONES]);
  lcd_cell(CELL_BOXER4, guy[INSTRUMENT_DRUMS]);

  /* The meter splits: A grows right from IN, B grows left from OUT, 18 bars each at 3dB a bar,
   * topping out where the PO-24's does. The middle bar stays dark. */
  static const int32_t meter_steps[18] = { 58, 82, 116, 164, 232, 328, 463, 654, 924, 1305, 1843,
                                           2603, 3677, 5193, 7336, 10362, 14637, 20675 };
  for (int i = 0; i < 18; i++) {
    int a, b;
    if (mixing) {
      a = mix_gain[INSTRUMENT_TONES] * 18 + 128 > 256 * i + 256;
      b = mix_gain[INSTRUMENT_DRUMS] * 18 + 128 > 256 * i + 256;
    } else {
      a = peak[INSTRUMENT_TONES] >= meter_steps[i];
      b = peak[INSTRUMENT_DRUMS] >= meter_steps[i];
    }
    lcd_cell(cell_meter[i][0], cell_meter[i][1], a);
    lcd_cell(cell_meter[36 - i][0], cell_meter[36 - i][1], b);
  }

  /* The other figures take turns, one a beat, and the first holds still when stopped. */
  static const uint8_t dancers[][2] = { {CELL_BOXER2}, {CELL_HEAD}, {CELL_HAND}, {CELL_FACE},
                                        {CELL_BIRD}, {CELL_FACE2} };
  static int dancer, dance_beat = -1;
  if (!playing) {
    dancer = 0;
    dance_beat = -1;
  } else if (beat != dance_beat) {
    if (dance_beat >= 0) {
      dancer = (dancer + 1) % (int)(sizeof dancers / sizeof dancers[0]);
    }
    dance_beat = beat;
  }
  lcd_cell(dancers[dancer][0], dancers[dancer][1], 1);
  if (playing) {
    lcd_cell(CELL_BANG, new_sounds != 0);
    if (instrument == INSTRUMENT_TONES) {
      lcd_cell(CELL_DIZZY, (now & 3) < 2); /* the metronome: a blink on each beat */
    } else {
      lcd_cell(CELL_DASH2, beat & 1);
      lcd_cell(CELL_DASH3, !(beat & 1));
    }
  }
#endif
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

static int knob_read_steady(uint32_t knob);

/* The median of a knob's last three (averaged) readings, KNOB_MS apart: a glitch lasting a few
 * ms, as seen when notes start, never counts as a turn. */
static int knob_history[AUTO_PARAMS][3], knob_history_fresh[AUTO_PARAMS];

static int knob_filtered(int param)
{
  int v = knob_read_steady(param ? KNOB_RIGHT : KNOB_LEFT);
  int *h = knob_history[param];
  if (!knob_history_fresh[param]) {
    h[0] = h[1] = v;
    knob_history_fresh[param] = 1;
  }
  int a = h[0], b = h[1];
  h[0] = b;
  h[1] = v;
  return a > b ? (b > v ? b : (a > v ? v : a)) : (a > v ? a : (b > v ? v : b));
}

/* The knob's no longer recording: its sounds go back to what's recorded. */
static void recording_off(int param)
{
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    for (int s = 0; s < SOUNDS; s++) {
      recording_on[inst][s][param] = 0;
    }
  }
}

/* Turned while write is held, a knob keeps recording, still or not, until write is let go: as on
 * other POs, so holding write through a pattern sets every note that passes. */
static int knob_latched[AUTO_PARAMS];

/* A knob only records once it moves from where it was when recording became possible. */
static void record_knob_disarm(void)
{
  knob_history_fresh[0] = knob_history_fresh[1] = 0;
  for (int a = 0; a < AUTO_PARAMS; a++) {
    last_knob[a] = -1;
    knob_active_ms[a] = 0;
    last_point[a] = -1;
    knob_latched[a] = 0;
    recording_off(a);
  }
}

/* Sounds of an instrument with a note sounding now, by the pattern each started in, whose
 * recorded moves it plays (and so whose a knob records onto). */
static void sounding(int inst, uint16_t by_pattern[PATTERNS])
{
  for (int p = 0; p < PATTERNS; p++) {
    by_pattern[p] = 0;
  }
  for (int i = 0; i < VOICES; i++) {
    voice_t *v = &voices[i];
    if (v->instrument == inst && !v->plain && v->sound >= 0 && (v->samples_left > 0 || v->amp > 0)) {
      by_pattern[v->pattern] |= (uint16_t)(1U << v->sound);
    }
  }
}

/* sounds: by pattern, or 0 for the current pattern's `sounds` */
static void record_knob(int param, int knob, uint16_t sounds, const uint16_t *by_pattern,
                        int holding_write, int *write_used)
{
  int *active_ms = knob_active_ms;
  int fraction, point;

  if (last_knob[param] < 0) {
    last_knob[param] = knob;
  }
  if (!holding_write) {
    knob_latched[param] = 0;
  }
  int moved = knob - last_knob[param];
  if (moved > KNOB_NOISE || moved < -KNOB_NOISE) {
    last_knob[param] = knob;
    active_ms[param] = KNOB_ACTIVE_MS;
    knob_latched[param] = holding_write;
  } else if (active_ms[param] > 0 && !knob_latched[param]) {
    active_ms[param] -= KNOB_MS;
  }
  if (active_ms[param] <= 0) {
    last_point[param] = -1;
    recording_off(param);
    return;
  }

  __disable_irq();
  point = position(&fraction);
  uint16_t on_step = patterns[cur.pattern][step];
  int this_pattern = cur.pattern;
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

  int full = 0;
  for (int p = 0; p < PATTERNS; p++) {
    uint16_t these = by_pattern ? by_pattern[p] : (p == this_pattern ? sounds : 0);
    for (int s = 0; these && s < SOUNDS; s++) {
      if (!(these & (1U << s))) {
        continue;
      }
      recording_value[instrument][s][param] = (int8_t)value;
      recording_on[instrument][s][param] = 1;
      /* Through the point ahead too, which the sound is already blending toward: the next
       * reading writes from there on anyway. */
      for (int i = 0; i <= count; i++) {
        full |= automation_write(p, s, KIND(param, instrument), (from + i) % AUTO_POINTS, value);
      }
      /* Length is read as a note starts, which the cursor has passed by the time the knob is
       * read: set it at this step's start, and on the note sounding now. */
      if (param == PARAM_LENGTH && instrument == INSTRUMENT_TONES) {
        full |= automation_write(p, s, KIND(param, instrument), step_start, value);
        if (p == this_pattern && (on_step & (1U << s))) {
          retime_voice(s, value);
        }
      }
    }
  }
  if (holding_write) {
    *write_used = 1;
  }
  tape_ms = KNOB_ACTIVE_MS;
  if (full) {
    show_message(962);
  } else if (param == PARAM_LENGTH && instrument == INSTRUMENT_TONES) {
    show_message(length_percent(value, instrument, sound));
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

/* Averaged, since relative moves would otherwise follow the noise. */
static int knob_read_steady(uint32_t knob)
{
  int sum = 0;

  for (int i = 0; i < 8; i++) {
    sum += knob_read(knob);
  }
  return sum / 8;
}

static void trim_begin(int key)
{
  trim.key = key;
  for (int k = 0; k < 2; k++) {
    trim.start_knob[k] = trim.last[k] = knob_read_steady(k ? KNOB_RIGHT : KNOB_LEFT);
    trim.live[k] = trim.pending[k] = 0;
    trim.rest_ms[k] = 0;
  }
}

static void trim_audition(int s, int knob)
{
  uint32_t from = region_start[s], to = region_end[s];

  if (knob == 0 && to - from > AUDITION_SAMPLES(s)) {
    to = from + AUDITION_SAMPLES(s);
  } else if (knob == 1 && to - from > AUDITION_SAMPLES(s)) {
    from = to - AUDITION_SAMPLES(s);
  }
  start_voice_at(INSTRUMENT_DRUMS, s, 0, 1, from, to);
}

/* Where a trim point is, for the LCD: hundredths of a second into the sound's own recording, or
 * past its first 10 seconds or before it, tenths of a second along the whole timeline. */
static int trim_shown(int s, uint32_t point)
{
  uint32_t lo = kit->group_lo[s];
  if (point >= lo && (point - lo) * 100 / KIT_RATE < 1000) {
    return (int)((point - lo) * 100 / KIT_RATE);
  }
  return (int)(point * 10 / KIT_RATE);
}

static void trim_poll(void)
{
  int s = trim.key;
  uint32_t lo = 0, hi = TIMELINE_END; /* a sound can be any window onto the whole timeline */

  for (int k = 0; k < 2; k++) {
    int value = knob_read_steady(k ? KNOB_RIGHT : KNOB_LEFT);
    if (!trim.live[k]) {
      /* Holding a key just to hear it shouldn't trim it: wait for a real turn. */
      if (value > trim.start_knob[k] + KNOB_MOVED || value < trim.start_knob[k] - KNOB_MOVED) {
        trim.live[k] = 1;
        trim.last[k] = value;
        release_voice(s); /* the held sound would drown out the audition */
      }
      continue;
    }
    int delta = value - trim.last[k];
    if (delta > KNOB_NOISE || delta < -KNOB_NOISE) {
      int speed = delta < 0 ? -delta : delta;
      /* The same knob turn moves the same time whatever the sound's rate, by at least a sample. */
      int32_t move = delta * (1 + speed / TRIM_ACCEL) * (int32_t)KIT_RATE / HIFI_RATE;
      move = move ? move : (delta < 0 ? -1 : 1);
      int32_t at = (int32_t)(k ? region_end[s] : region_start[s]) + move;
      uint32_t point = at < (int32_t)lo ? lo : (at > (int32_t)hi ? hi : (uint32_t)at);
      trim.last[k] = value;
      trim.rest_ms[k] = KNOB_MS;
      trim.pending[k] = 1;
      if (k == 0) {
        region_start[s] = point + REGION_MIN(s) > region_end[s] ? region_end[s] - REGION_MIN(s) : point;
      } else {
        region_end[s] = point < region_start[s] + REGION_MIN(s) ? region_start[s] + REGION_MIN(s) : point;
      }
      show_message(trim_shown(s, k ? region_end[s] : region_start[s]));
    } else if (trim.pending[k] && (trim.rest_ms[k] += KNOB_MS) >= AUDITION_REST_MS) {
      trim.pending[k] = 0;
      trim_audition(s, k);
    }
  }
}

/* Trims save as 16-bit positions on the whole timeline, in 1ms steps, plus 1 (0 is untrimmed).
 * Those saved before trims could reach past their own recording were offsets into it, coarser for
 * a long one, under the kit's plain id; they still load. */
#define TRIM_SHIFT 3
#define TRIM_WHOLE_ID (kit->id ^ 0xa5a5U) /* the kit the trims were made on, saved the newer way */
_Static_assert(((KIT_AREA_BYTES / 26U * CELP_SUBS * CELP_SUB) >> TRIM_SHIFT) < 0xffffU &&
               ((sizeof celp_default_kit.f / 26U * CELP_SUBS * CELP_SUB) >> TRIM_SHIFT) < 0xffffU,
               "trims won't fit 16 bits");

static int trim_shift_old(int s)
{
  int shift = 0;

  while (((kit->group_hi[s] - kit->group_lo[s]) >> shift) >= 0xffffU) {
    shift++;
  }
  return shift;
}

/* Trims made on a different kit point at the wrong audio, so they're dropped. */
static void regions_load(void)
{
  int whole = store.settings[SETTING_KIT_ID] == TRIM_WHOLE_ID, old = store.settings[SETTING_KIT_ID] == kit->id;

  for (int s = 0; s < KIT_SOUNDS; s++) {
    uint32_t start = store.settings[SETTING_TRIM + 2 * s], end = store.settings[SETTING_TRIM + 2 * s + 1];
    region_start[s] = kit->start[s];
    region_end[s] = kit->end[s];
    if (!(whole || old) || !start || !end) {
      continue;
    }
    if (whole) {
      start = (start - 1) << TRIM_SHIFT;
      end = (end - 1) << TRIM_SHIFT;
    } else {
      start = kit->group_lo[s] + ((start - 1) << trim_shift_old(s));
      end = kit->group_lo[s] + ((end - 1) << trim_shift_old(s));
    }
    if (start + REGION_MIN(s) <= end && end <= TIMELINE_END) {
      region_start[s] = start;
      region_end[s] = end;
    }
  }
}

static void bases_store(void)
{
  for (int s = 0; s < SOUNDS; s++) {
    for (int a = 0; a < AUTO_PARAMS; a++) {
      store.settings[SETTING_B_BASE + AUTO_PARAMS * s + a] = (uint16_t)(int16_t)base_value[s][a];
    }
  }
}

static void bases_load(void)
{
  for (int s = 0; s < SOUNDS; s++) {
    for (int a = 0; a < AUTO_PARAMS; a++) {
      int16_t value = (int16_t)store.settings[SETTING_B_BASE + AUTO_PARAMS * s + a];
      base_value[s][a] = (int8_t)(value > 127 ? 127 : (value < -127 ? -127 : value));
    }
  }
}

static void regions_store(void)
{
  for (int s = 0; s < KIT_SOUNDS; s++) {
    int trimmed = region_start[s] != kit->start[s] || region_end[s] != kit->end[s];
    store.settings[SETTING_TRIM + 2 * s] = trimmed ? (uint16_t)((region_start[s] >> TRIM_SHIFT) + 1) : 0;
    store.settings[SETTING_TRIM + 2 * s + 1] = trimmed ? (uint16_t)((region_end[s] >> TRIM_SHIFT) + 1) : 0;
  }
  store.settings[SETTING_KIT_ID] = TRIM_WHOLE_ID;
}

/* The codec's tone control: fw_tone holds it, and a Pocket Integrator can change it there. Saved
 * as a nibble a gain, which 0 leaves flat, and two bits a corner, which 0 leaves at stock's 250Hz
 * for bass and 5kHz for treble. */
fw_tone_t fw_tone = { 0, 0, 0x00030003UL };

static uint16_t tone_gains_setting(void)
{
  uint16_t v = 0;
  for (int i = 0; i < 4; i++) {
    v |= (uint16_t)(((fw_tone.gains >> (8 * i)) & 0xf) << (4 * i));
  }
  return v;
}

static uint16_t tone_corners_setting(void)
{
  uint16_t v = 0;
  for (int i = 0; i < 4; i++) {
    v |= (uint16_t)((((fw_tone.corners >> (8 * i)) ^ (i & 1 ? 0 : 3)) & 3) << (2 * i));
  }
  return v;
}

static void tone_apply(void)
{
  int8_t g[4];
  uint8_t c[4];
  for (int i = 0; i < 4; i++) {
    g[i] = (int8_t)(fw_tone.gains >> (8 * i));
    c[i] = (uint8_t)(fw_tone.corners >> (8 * i)) & 3;
  }
  audio_set_tone(AUDIO_SPEAKER, g[0], g[1], c[0], c[1]);
  audio_set_tone(AUDIO_LINE_OUT, g[2], g[3], c[2], c[3]);
}

static void tone_load(uint16_t gains, uint16_t corners)
{
  uint32_t g = 0, c = 0;
  for (int i = 0; i < 4; i++) {
    int n = (gains >> (4 * i)) & 0xf;
    g |= (uint32_t)(uint8_t)(int8_t)(n > 8 ? n - 16 : n) << (8 * i);
    c |= (uint32_t)(((corners >> (2 * i)) ^ (i & 1 ? 0 : 3)) & 3) << (8 * i);
  }
  fw_tone.gains = g;
  fw_tone.corners = c;
  tone_apply();
}

/* Saving stalls the CPU, so let tones finish and turn off the LEDs, whose scan would freeze. */
static void save_changes(void)
{
  store.settings[SETTING_BPM] = (uint16_t)bpm;
  store.settings[SETTING_SWING] = (uint16_t)swing;
  store.settings[SETTING_PATTERN] = sides[INSTRUMENT_TONES].chain[0];
  store.settings[SETTING_INSTRUMENT] = (uint16_t)instrument;
  store.settings[SETTING_MIX] = (uint16_t)(int16_t)mix_balance;
  regions_store();
  bases_store();
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    side_t *d = &sides[inst];
    store.settings[chain_length_setting[inst]] = (uint16_t)d->chain_length;
    for (int i = 0; i < CHAIN_MAX; i++) {
      store.settings[chain_setting[inst] + i] = (i < d->chain_length) ? d->chain[i] : 0;
    }
  }
  store.settings[SETTING_TONE_GAINS] = tone_gains_setting();
  store.settings[SETTING_TONE_CORNERS] = tone_corners_setting();
  for (int i = SETTING_TONE_END; i < SETTING_OLD_CHAIN_END; i++) {
    store.settings[i] = 0; /* the old, longer chain's tail */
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

/* Saving stalls the CPU, and with it audio, so it waits for every sound to finish. */
static int save_wanted;
volatile uint32_t futel_mailbox; /* see the main loop */

static int all_silent(void)
{
  for (int i = 0; i < VOICES; i++) {
    if (voices[i].samples_left > 0 || voices[i].amp > 0) {
      return 0;
    }
  }
  return 1;
}

static void voices_silence(void)
{
  __disable_irq();
  for (int i = 0; i < VOICES; i++) {
    voices[i].samples_left = 0;
    voices[i].amp = 0;
    voices[i].held = 0;
  }
  __enable_irq();
}

/* Deep sleep until a key goes down, then wake everything and wait for it to come back up. Keys
 * only wake it, except sound + write, the talking clock, which starts as the second goes down. */
static void sleep_until_key(void)
{
  voices_silence();
  save_wanted = 0;
  save_changes();
  led_scan_stop();
  audio_sleep();

  int shown = -1;
  RTC->IFC = RTC_IFC_COMP1;
  RTC->IEN |= RTC_IEN_COMP1;
  SCB->SCR |= SCB_SCR_SLEEPDEEP_Msk;
  while (!keys_raw() && (futel_mailbox >> 24) != 0xC1 && (futel_mailbox >> 24) != 0xC2) {
    clock_update();
    if ((int)(clock_seconds / 60) != shown) {
      shown = (int)(clock_seconds / 60);
      show_time();
    }
    while (RTC->SYNCBUSY & RTC_SYNCBUSY_COMP1) {
    }
    RTC->COMP1 = (RTC->CNT + SLEEP_POLL_TICKS) & _RTC_CNT_MASK;
    __WFI();
  }
  SCB->SCR &= ~SCB_SCR_SLEEPDEEP_Msk;
  RTC->IEN &= ~RTC_IEN_COMP1;

  audio_wake();
  led_scan_start();
  int clock_asked = 0;
  for (int up_ms = 0; up_ms < WAKE_RELEASE_MS; up_ms++) {
    uint32_t held = keys_read();
    if (held) {
      up_ms = -1;
    }
    if (!clock_asked && (held & KEY_SOUND) && (held & KEY_WRITE) && !(held & (KEY_PATTERN | KEY_SOLO))) {
      clock_asked = 1;
      talk_start();
    }
    clock_update();
    delay_us(1000);
  }
  draw_frame();
}

#ifdef CELP_BENCH
/* For a debugger: cycles each part of the decoder takes, measured at boot with interrupts off. */
volatile struct {
  uint32_t excite, plan, plan_formant, postfilter_plan, advance, advance_back, sample, sample_back, sink;
  uint32_t cases[6][3]; /* per piece: cycles in all, the most at its start, the most in a sample */
} celp_bench;

static void celp_benchmark(void)
{
  static celp_voice_t v;
  celp_fx_t fx = { 0 };
  int32_t sink = 0;
  __disable_irq();
  celp_start(&v);
  celp_advance(&v, celp_clip_frames, CELP_CLIP_FRAMES, 2000, 2001, 0, &fx);
  uint32_t t = DWT->CYCCNT;
  for (int i = 0; i < 100; i++) {
    celp_excite(&v, celp_clip_frames, 2001 + i);
  }
  celp_bench.excite = (DWT->CYCCNT - t) / 100;
  t = DWT->CYCCNT;
  for (int i = 0; i < 100; i++) {
    celp_plan(&v, celp_clip_frames, CELP_CLIP_FRAMES, 2000 + i, &fx, &v.now);
  }
  celp_bench.plan = (DWT->CYCCNT - t) / 100;
  fx.formant = 60;
  t = DWT->CYCCNT;
  for (int i = 0; i < 100; i++) {
    celp_plan(&v, celp_clip_frames, CELP_CLIP_FRAMES, 2000 + i, &fx, &v.now);
  }
  celp_bench.plan_formant = (DWT->CYCCNT - t) / 100;
  fx.formant = 0;
  t = DWT->CYCCNT;
  for (int i = 0; i < 100; i++) {
    celp_postfilter_plan(&v, v.now.a);
  }
  celp_bench.postfilter_plan = (DWT->CYCCNT - t) / 100;
  celp_start(&v);
  uint32_t adv = 0, smp = 0;
  for (int i = 0; i < 200; i++) {
    t = DWT->CYCCNT;
    celp_advance(&v, celp_clip_frames, CELP_CLIP_FRAMES, 2000 + i, 2001 + i, 0, &fx);
    adv += DWT->CYCCNT - t;
    t = DWT->CYCCNT;
    for (int j = 0; j < CELP_SUB; j++) {
      sink += celp_sample(&v, 0, 0);
    }
    smp += DWT->CYCCNT - t;
  }
  celp_bench.advance = adv / 200;
  celp_bench.sample = smp / (200 * CELP_SUB);
  celp_start(&v);
  adv = smp = 0;
  for (int i = 0; i < 200; i++) {
    t = DWT->CYCCNT;
    celp_advance(&v, celp_clip_frames, CELP_CLIP_FRAMES, 2400 - i, 2399 - i, 1, &fx);
    adv += DWT->CYCCNT - t;
    t = DWT->CYCCNT;
    for (int j = 0; j < CELP_SUB; j++) {
      sink += celp_sample(&v, 0, 0);
    }
    smp += DWT->CYCCNT - t;
  }
  celp_bench.advance_back = adv / 200;
  celp_bench.sample_back = smp / (200 * CELP_SUB);
  /* What patterns can ask for: 16x either way (a jump every piece), and the formants moved. */
  static const struct { int8_t step, formant; } cases[6] = { { 1, 0 }, { 16, 0 }, { -1, 0 }, { -14, 0 }, { 1, -110 }, { -1, -110 } };
  for (int c = 0; c < 6; c++) {
    celp_start(&v);
    fx.formant = cases[c].formant;
    uint32_t all = 0, most_start = 0, most_sample = 0;
    int32_t at = cases[c].step > 0 ? 100 : CELP_CLIP_FRAMES * CELP_SUBS - 50; /* the clock's words */
    for (int i = 0; i < 100; i++) {
      t = DWT->CYCCNT;
      celp_advance(&v, celp_clip_frames, CELP_CLIP_FRAMES, at, at + cases[c].step, cases[c].step < 0, &fx);
      uint32_t d = DWT->CYCCNT - t;
      all += d;
      most_start = i > 2 && d > most_start ? d : most_start;
      for (int j = 0; j < CELP_SUB; j++) {
        t = DWT->CYCCNT;
        sink += celp_sample(&v, 0, 0);
        d = DWT->CYCCNT - t;
        all += d;
        most_sample = i > 2 && d > most_sample ? d : most_sample;
      }
      at += cases[c].step;
    }
    celp_bench.cases[c][0] = all / 100;
    celp_bench.cases[c][1] = most_start;
    celp_bench.cases[c][2] = most_sample;
  }
  celp_bench.sink = (uint32_t)sink;
  __enable_irq();
}
#endif

int main(void)
{
  uint32_t last_keys = 0;
  int frame_ms = 0, knob_ms = 0;
  int bpm_used = 0, write_used = 0, chain_started = 0, was_combo = 0, combo_used = 0;
  int left_start = 0, right_start = 0, left_live = 0, right_live = 0;

  board_init();
  lcd_init();
  keys_init();
  if (!lf_crystal_ok) {
    lcd_show(911);
    delay_us(1000000);
  }
  audio_init();
  audio_set_thru(AUDIO_THRU_STEREO); /* SY0's */
  audio_set_alc(AUDIO_ALC_LEFT | AUDIO_ALC_RIGHT);
#ifdef CELP_BENCH
  celp_benchmark();
#endif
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
  if (store.settings[SETTING_SWING] <= 95) { /* 95 was the most before the range was 0-50 */
    swing = store.settings[SETTING_SWING] < SWING_MAX ? store.settings[SETTING_SWING] : SWING_MAX;
  }
  /* A log from before chains has only the selected pattern, which makes a chain of one. One from
   * before sides had a single chain, which B starts with too. */
  sides[INSTRUMENT_TONES].chain[0] = (uint8_t)(store.settings[SETTING_PATTERN] % PATTERNS);
  for (int inst = 0; inst < STORE_LAYERS; inst++) {
    int from = inst;
    uint16_t length = store.settings[chain_length_setting[inst]];
    if (inst == INSTRUMENT_DRUMS && length == 0) {
      from = INSTRUMENT_TONES;
      length = store.settings[chain_length_setting[from]];
    }
    side_t *d = &sides[inst];
    if (length >= 1 && length <= CHAIN_MAX) {
      d->chain_length = length;
      for (int i = 0; i < length; i++) {
        d->chain[i] = (uint8_t)(store.settings[chain_setting[from] + i] % PATTERNS);
      }
    } else {
      d->chain_length = 1;
      d->chain[0] = sides[INSTRUMENT_TONES].chain[0];
    }
    d->pattern = d->chain[0];
  }
  instrument = store.settings[SETTING_INSTRUMENT] == INSTRUMENT_DRUMS ? INSTRUMENT_DRUMS : INSTRUMENT_TONES;
  int16_t balance = (int16_t)store.settings[SETTING_MIX];
  set_mix(balance > 127 ? 127 : (balance < -127 ? -127 : balance));
  tone_load(store.settings[SETTING_TONE_GAINS], store.settings[SETTING_TONE_CORNERS]);
  kit_load();
  regions_load();
  bases_load();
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
#ifdef MODEL_PO24
  ticker_init();
#endif
  clock_init_from_build();
  led_scan_start();
  NVIC_SetPriority(AES_IRQn, APP_IRQ_PRIORITY + 1); /* AES_IRQHandler: below everything but this */
  NVIC_EnableIRQ(AES_IRQn);

  for (;;) {
    uint32_t keys = keys_read();
    clock_update();
    static int idle_ms;
    if (keys || playing || talk.active) {
      idle_ms = 0;
    } else if (++idle_ms >= SLEEP_MS || (futel_mailbox >> 24) == 0xC3) {
      if ((futel_mailbox >> 24) == 0xC3) {
        futel_mailbox = 0x3CUL << 24; /* a debugger asked for sleep now: answered before it */
      }
      sleep_until_key();
      idle_ms = 0;
      continue;
    }
    uint32_t pressed = keys & ~last_keys;
    uint32_t released = last_keys & ~keys;
    last_keys = keys;

    for (int i = 0; i < 16; i++) {
      if (released & (1UL << i)) {
        if (i == live_fx_key) {
          live_fx = 0;
          live_fx_key = -1;
        }
        if (i == fx_note_key) { /* the note FX + this replayed */
          release_voice(fx_note_sound);
          fx_note_key = -1;
        } else if (fx_note_key < 0 || i != fx_note_sound) { /* not that note, now a later key's */
          release_voice(i);
        }
        record_live_release(i);
        for (int a = 0; a < AUTO_PARAMS; a++) {
          live_on[INSTRUMENT_DRUMS][i][a] = 0;
        }
      }
      if (pressed & (1UL << i)) {
        number_key(i, keys, &write_used, &chain_started);
        bpm_used |= (keys & KEY_BPM) != 0;
      }
    }
    if (pressed & KEY_PATTERN) {
      chain_started = 0;
    }
    if ((pressed & KEY_FX) && instrument == INSTRUMENT_TONES) {
      show_scale(scale_latched, 0); /* the scale, or oFF */
    }
    if (released & KEY_FX) {
      live_fx = 0;
      live_fx_key = -1;
    }
    /* FX + a number records onto each step it's held over, in write mode or holding write. */
    if (live_fx && cur.playing && (write_mode || (keys & KEY_WRITE))) {
      int value = live_fx == FX_OFF ? 0 : live_fx;
      if (fx_get(instrument, cur.pattern, step) != value) {
        fx_set(instrument, cur.pattern, step, value);
      }
      write_used |= (keys & KEY_WRITE) != 0;
    }
    int combo = (keys & KEY_SOUND) && (keys & KEY_PATTERN);
    if (pressed & KEY_PLAY) {
      if (combo) {
        combo_used = 1;
        if (toggle_side(instrument)) {
          save_wanted = 1;
        }
      } else if (playing) {
        stop_all();
        save_wanted = 1;
      } else {
        start((1 << STORE_LAYERS) - 1);
      }
    }
    if (pressed & KEY_WRITE) {
      write_used = (keys & KEY_PATTERN) != 0; /* about to copy */
    }
    /* Sound + write: the talking clock, or stop it if it's already going. */
    if ((pressed & (KEY_SOUND | KEY_WRITE)) && (keys & KEY_SOUND) && (keys & KEY_WRITE)
        && !(keys & (KEY_PATTERN | KEY_SOLO))) {
      write_used = 1;
      if (talk.active) {
        talk.active = 0;
        talk_show_ms = 0;
      } else {
        talk_start();
      }
    }
    if ((pressed & (KEY_SOLO | KEY_WRITE)) && (keys & KEY_SOLO) && (keys & KEY_WRITE)) {
      erase_pattern(cur.pattern);
      write_used = 1;
    }
    /* Solo alone, on B, steps through the resume modes when let go. */
    static int solo_used;
    if (pressed & KEY_SOLO) {
      solo_used = 0;
    }
    if ((keys & KEY_SOLO) && (keys & ~KEY_SOLO)) {
      solo_used = 1;
    }
    if ((released & KEY_SOLO) && !solo_used && instrument == INSTRUMENT_DRUMS) {
      resume_mode = (resume_mode + 1) % 3;
    }
    /* Sound + pattern with the left knob mixes A against B, once the knob is really turned:
     * left of center turns B down, right of it turns A down. The LCD shows the turned-down
     * side's level. Stopped, it saves when let go. */
    static int mix_start, mix_live, mix_ms, mix_changed;
    if (combo && !was_combo) {
      mix_start = knob_read(KNOB_LEFT);
      mix_live = 0;
    }
    if (combo && ++mix_ms >= KNOB_MS) {
      int value = knob_read(KNOB_LEFT);
      mix_ms = 0;
      mix_live |= value > mix_start + KNOB_MOVED || value < mix_start - KNOB_MOVED;
      if (mix_live) {
        int balance = knob_to_deviation(value);
        combo_used = 1;
        if (balance != mix_balance) {
          set_mix(balance);
          mix_changed = 1;
        }
        show_message((mix_gain[balance > 0 ? INSTRUMENT_TONES : INSTRUMENT_DRUMS] * 100 + 128) / 256);
      }
    }
    mixing = combo && mix_live;
    if (!combo && mix_changed && !playing) {
      mix_changed = 0;
      save_wanted = 1;
    } else if (playing) {
      mix_changed = 0; /* saves at stop with everything else */
    }

    /* Sound + pattern switches instrument when let go, unless it was used for something else. */
    if (combo && !was_combo) {
      combo_used = 0;
    } else if (!combo && was_combo && !combo_used) {
      instrument = !instrument;
      side_sweep_to = instrument;
      side_sweep_ms = SWEEP_MS;
    }
    was_combo = combo;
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
    /* Solo + bpm: the next sync mode, skipping those that follow sync in without something in
     * the line-in jack, as on stock firmware; pulling it out keeps what's sent. */
    if ((pressed & KEY_BPM) && (keys & KEY_SOLO)) {
      bpm_used = 1;
      int next = (sync_mode + 1) % 6;
      if (next >= 2 && !audio_line_in_plugged()) {
        next = 0;
      }
      set_sync_mode(next);
      show_sync_mode();
    }
    if (FOLLOWING && !audio_line_in_plugged()) {
      set_sync_mode(SENDING);
      show_sync_mode();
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
        /* Straight across the turn: past a dotted feel (50) it all sounds like flams. */
        swing = left * SWING_MAX / 4095;
        show_message(swing);
      }
    }
    if ((released & KEY_BPM) && !bpm_used) {
      cycle_bpm_preset();
      show_message(bpm);
    }

    /* On B, holding sound alone, the knobs trim the selected sound. */
    int trimming = instrument == INSTRUMENT_DRUMS && (keys & KEY_SOUND)
                   && !(keys & (KEY_BPM | KEY_PATTERN | KEY_WRITE | KEY_FX));
    trim_mode = trimming;
    if (!trimming) {
      trim.key = -1;
    } else {
      if (trim.key != sound) {
        trim_begin(sound);
      }
      static int trim_ms;
      if (++trim_ms >= KNOB_MS) {
        trim_ms = 0;
        trim_poll();
      }
    }

    /* On B, holding sample keys, the knobs play onto those sounds once really turned, and record
     * too with write held while playing. Stopped, on either side, a turn clears those sounds'
     * recorded moves for that knob in this pattern (and on B sets their own value). */
    uint32_t numbers = keys & 0xffffU;
    int tweaking = (instrument == INSTRUMENT_DRUMS || !playing) && numbers
                   && !(keys & (KEY_BPM | KEY_SOUND | KEY_PATTERN | KEY_FX));
    int tweak_records = tweaking && playing && (keys & KEY_WRITE);
    static int tweak_start[AUTO_PARAMS], tweak_live[AUTO_PARAMS];
    static uint16_t tweak_cleared[AUTO_PARAMS]; /* sounds whose lane this hold has cleared */
    static int tweak_was, tweak_ms, bases_changed;
    if (tweaking) {
      if (!tweak_was) {
        for (int k = 0; k < AUTO_PARAMS; k++) {
          tweak_start[k] = knob_read(k ? KNOB_RIGHT : KNOB_LEFT);
          tweak_live[k] = 0;
          tweak_cleared[k] = 0;
        }
      }
      if (++tweak_ms >= KNOB_MS) {
        tweak_ms = 0;
        for (int k = 0; k < AUTO_PARAMS; k++) {
          int value = knob_read_steady(k ? KNOB_RIGHT : KNOB_LEFT);
          tweak_live[k] |= value > tweak_start[k] + KNOB_MOVED || value < tweak_start[k] - KNOB_MOVED;
          if (!tweak_live[k]) {
            continue;
          }
          int deviation = knob_to_deviation(value);
          for (int n = 0; n < SOUNDS; n++) {
            if (!(numbers & (1U << n))) {
              continue;
            }
            if (playing) {
              live_value[INSTRUMENT_DRUMS][n][k] = (int8_t)deviation;
              live_on[INSTRUMENT_DRUMS][n][k] = 1;
            } else {
              if (!(tweak_cleared[k] & (1U << n))) {
                tweak_cleared[k] |= (uint16_t)(1U << n); /* once per hold, as its turn begins */
                automation_clear_lane(cur.pattern, n, KIND(k, instrument));
                bases_changed = 1;
              }
              if (instrument == INSTRUMENT_DRUMS && base_value[n][k] != deviation) {
                base_value[n][k] = (int8_t)deviation;
                bases_changed = 1;
              }
            }
          }
          if (tweak_records) {
            record_knob(k, value, (uint16_t)numbers, 0, 1, &write_used);
          } else if (instrument == INSTRUMENT_TONES) {
            show_message(0); /* cleared: A's sounds have no value of their own */
          } else {
            show_message(deviation < 0 ? -deviation : deviation);
          }
        }
      }
    }
    /* Stopped, the sounds' own values save once the keys are let go. */
    if (bases_changed && !tweaking && !playing) {
      bases_changed = 0;
      save_wanted = 1;
    }
    tweak_was = tweaking;

    if (playing && !trimming && !tweaking && !(keys & (KEY_BPM | KEY_SOUND | KEY_PATTERN | KEY_FX))
        && (write_mode || (keys & KEY_WRITE))) {
      static int record_ms;
      if (++record_ms >= KNOB_MS) {
        int holding = (keys & KEY_WRITE) != 0;
        uint16_t by_pattern[PATTERNS];
        if (holding) {
          sounding(instrument, by_pattern);
        }
        uint16_t sounds = (uint16_t)(1U << sound);
        record_ms = 0;
        /* Filtered: single readings jump past KNOB_NOISE every second or two, and further as
         * notes start, which would stamp a resting knob's position into the pattern. */
        record_knob(0, knob_filtered(0), sounds, holding ? by_pattern : 0, holding, &write_used);
        record_knob(1, knob_filtered(1), sounds, holding ? by_pattern : 0, holding, &write_used);
      }
    } else if (!tweak_records) {
      record_knob_disarm();
    }

    /* A debugger's way to edit patterns: write futel_mailbox over SWD while stopped.
     *   0xC3 << 24                             sleep now, as if left for SLEEP_MS; answers
     *                                          0x3C << 24. 0xC1 or 0xC2 wakes it
     *   0xC1 << 24 | params << 16 | patterns   clear B's recorded moves: params bit 0 speed,
     *                                          bit 1 formants; patterns a mask, bit 0 pattern 1
     * Answers 0x1C << 24 | lanes cleared, and saves. */
    if ((futel_mailbox >> 24) == 0xC1 && !playing) {
      uint32_t m = futel_mailbox;
      int cleared = 0;
      for (int p = 0; p < 16; p++) {
        for (int a = 0; a < AUTO_PARAMS && (m >> p & 1); a++) {
          if (m >> (16 + a) & 1) {
            cleared += automation_clear_lane(p, -1, KIND(a, INSTRUMENT_DRUMS));
          }
        }
      }
      futel_mailbox = 0x1CUL << 24 | (uint32_t)cleared;
      save_wanted = 1;
    }
    /*   0xC2 << 24 | sides << 16 | pattern << 8 | seconds   play (sides: bit 0 A, bit 1 B) from
     *                                                       pattern (1-16; 0, as chained) and stop */
    static uint32_t test_until, test_chain[STORE_LAYERS], test_length[STORE_LAYERS];
    if ((futel_mailbox >> 24) == 0xC2 && !playing) {
      uint32_t m = futel_mailbox;
      int pattern = (int)(m >> 8 & 0xff);
      for (int inst = 0; inst < STORE_LAYERS; inst++) {
        test_chain[inst] = sides[inst].chain[0];
        test_length[inst] = sides[inst].chain_length;
        if (pattern >= 1 && pattern <= PATTERNS) {
          sides[inst].chain[0] = (uint8_t)(pattern - 1);
          sides[inst].chain_length = 1;
        }
      }
      test_until = sample_clock + (m & 0xff) * SAMPLE_RATE;
      futel_mailbox = 0x2CUL << 24;
      start((int)(m >> 16 & 3));
    }
    if ((futel_mailbox >> 24) == 0x2C && (int32_t)(sample_clock - test_until) >= 0) {
      stop_all();
      cut_voices(INSTRUMENT_TONES);
      cut_voices(INSTRUMENT_DRUMS);
      for (int inst = 0; inst < STORE_LAYERS; inst++) {
        sides[inst].chain[0] = (uint8_t)test_chain[inst];
        sides[inst].chain_length = (uint8_t)test_length[inst];
      }
      futel_mailbox = 0x2DUL << 24; /* done */
    }
    if (fw_tone.request == FWTONE_SET) {
      tone_apply();
      fw_tone.request = FWTONE_DONE;
      save_wanted = 1;
    }
    if (save_wanted && !playing && all_silent() && !talk.active) { /* saving stalls audio */
      save_wanted = 0;
      save_changes();
    }
    update_leds(keys);
    audio_poll_plug();
    if (message_ms > 0) {
      message_ms--;
    }
    if (flash_ms > 0) {
      flash_ms--;
    }
    if (tape_ms > 0) {
      tape_ms--;
    }
    if (talk.active) {
      talk_show_ms = TALK_SHOW_MS;
    } else if (talk_show_ms > 0) {
      talk_show_ms--;
    }
    if (++frame_ms >= FRAME_MS) {
      frame_ms = 0;
      draw_frame();
    }
    delay_us(1000);
  }
}
