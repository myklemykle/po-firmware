/* Plays src/celp.h's decoder on the host, driven the way futel drives it, for listening and checks.
 *
 *   cc -O2 -Isrc tools/celp_render.c -o celp_render -lm
 *   ./celp_render out.wav [what] [value]
 *
 * what is one of:
 *   all              the whole timeline at speed 1, plain (build with -DCELP_POSTFILTER=0 and give
 *                    tools/celp_kit.py's CELP_REF file as value to compare against the encoder's)
 *   speed V          the talking clock's clips with the left knob at V (-127 to 127)
 *   formant V        the same with the right knob at V
 *   fx N             the same with effect N (1-15)
 *   region LO HI [N] samples LO to HI of the timeline, twice, with effect N
 *   sweep            the left knob from one end to the other over 30 seconds
 * Writes 8kHz, 16-bit mono.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* celp.h's celp_prepare runs below the audio on the PO; here, nothing interrupts. */
static inline void __disable_irq(void) {}
static inline void __enable_irq(void) {}
#include "celp_kit.h"

/* The timeline as it was before the kit had a flash area of its own: the built-in kit, then the
 * clock's words, so CELP_REF still lines up with the encoder's decode. */
#define KIT_FRAMES ((int32_t)(sizeof celp_default_kit.f / sizeof(celp_frame_t)))
#define TL_FRAMES (KIT_FRAMES + CELP_CLIP_FRAMES)
#define TL_PIECES (TL_FRAMES * CELP_SUBS)
static celp_frame_t tl[TL_FRAMES];

static int prepare_every; /* CELP_PREPARE=n: celp_prepare every n samples, as the PO would */

/* futel's left knob on B: 0 is as recorded; right of it faster, to 16x; left of it slower to a
 * quarter, then backwards from a quarter to 16x. Pieces a piece, Q16. */
static int32_t knob_speed(int value)
{
  double s;
  if (value >= 0) {
    s = pow(2.0, 4.0 * value / 127);
  } else if (value >= -32) {
    s = pow(2.0, 2.0 * value / 32);
  } else {
    s = -0.25 * pow(2.0, 6.0 * (-value - 33) / 94);
  }
  return (int32_t)lrint(s * 65536);
}

static void put16(FILE *f, int v)
{
  fputc(v & 0xff, f);
  fputc((v >> 8) & 0xff, f);
}

static void put32(FILE *f, unsigned v)
{
  put16(f, (int)(v & 0xffff));
  put16(f, (int)(v >> 16));
}

static int16_t *out;
static long out_n, out_cap;

static void emit(int32_t x)
{
  if (out_n == out_cap) {
    out_cap = out_cap ? out_cap * 2 : 65536;
    out = realloc(out, (size_t)out_cap * sizeof *out);
  }
  int32_t s = x * 8; /* Q12 to 16 bits */
  out[out_n++] = (int16_t)(s > 32767 ? 32767 : (s < -32768 ? -32768 : s));
}

/* Play pieces [lo, hi) for `samples` 8kHz samples, looping, with the knobs and effect given by
 * the functions of time. */
static void play(int32_t lo, int32_t hi, long samples, int (*speed_at)(long), int formant, int effect)
{
  static celp_voice_t v;
  celp_fx_t fx = { 0 };
  int32_t span = hi - lo;
  celp_start(&v);
  int32_t speed = knob_speed(speed_at(0));
  int64_t pos = (int64_t)(speed >= 0 ? lo : hi - 1) << 16;
  fx.formant = (int8_t)formant;
  celp_effect(effect, 0, &fx);
  int32_t idx = (int32_t)(pos >> 16);
  int32_t after = lo + (int32_t)((((pos + speed) >> 16) - lo) % span + span) % span;
  celp_advance(&v, tl, TL_FRAMES, idx, after, speed < 0, &fx);
  for (long t = 0; t < samples; t++) {
    if (v.at == CELP_SUB) {
      speed = knob_speed(speed_at(t));
      pos += speed;
      idx = lo + (int32_t)((((pos >> 16) - lo) % span + span) % span);
      pos = ((int64_t)idx << 16) | (pos & 0xffff);
      after = lo + (int32_t)((((pos + speed) >> 16) - lo) % span + span) % span;
      celp_effect(effect, (uint32_t)t, &fx);
#ifdef CELP_EXC_HOOK
      hook_idx = idx;
#endif
      celp_advance(&v, tl, TL_FRAMES, idx, after, speed < 0, &fx);
    }
    int32_t ext = (int32_t)(8000 * sin(2 * M_PI * 440 * t / CELP_RATE)); /* side A, for effect 13 */
    static uint32_t ext_energy;
    int32_t ea = (ext < 0 ? -ext : ext) >> 4; /* its level, as futel keeps it: about 4ms of it */
    ext_energy += (uint32_t)(ea * ea) / 32 - ext_energy / 32;
    celp_ext_rms = celp_isqrt(ext_energy) << 4;
    int32_t x = celp_sample(&v, (int32_t)fx.saw_step, ext);
    if (prepare_every && t % prepare_every == 0) {
      celp_prepare(&v);
    }
    emit(x);
  }
}

static int fixed_value;
static int fixed(long t)
{
  (void)t;
  return fixed_value;
}

/* pattern 11's recorded move on sound 9 at 120bpm: as recorded for two steps, then toward -57
 * over the third */
static int ramp(long t)
{
  return t < 2000 ? 0 : (t < 3000 ? (int)(-57 * (t - 2000) / 1000) : -57);
}

static int sweep(long t)
{
  return -127 + (int)(254 * t / (30L * CELP_RATE));
}

int main(int argc, char **argv)
{
  if (argc < 2) {
    fprintf(stderr, "usage: %s out.wav [all [ref.f32] | speed V | formant V | fx N | sweep]\n", argv[0]);
    return 1;
  }
  const char *what = argc > 2 ? argv[2] : "all";
#ifdef CELP_EXC_HOOK
  if (getenv("NOISE")) sscanf(getenv("NOISE"), "%d-%d", &hook_lo, &hook_hi);
#endif
  prepare_every = getenv("CELP_PREPARE") ? atoi(getenv("CELP_PREPARE")) : 0;
  int value = argc > 3 ? atoi(argv[3]) : 0;
  memcpy(tl, celp_default_kit.f, sizeof celp_default_kit.f);
  memcpy(tl + KIT_FRAMES, celp_clip_frames, sizeof celp_clip_frames);
  int32_t clips = KIT_FRAMES * CELP_SUBS;
  long clip_samples = (long)(TL_PIECES - clips) * CELP_SUB;
  if (!strcmp(what, "all")) {
    fixed_value = 0;
    play(0, TL_PIECES, (long)TL_PIECES * CELP_SUB, fixed, 0, 0);
    if (argc > 3) { /* against the encoder's float decode */
      FILE *r = fopen(argv[3], "rb");
      double se = 0, sx = 0;
      float y;
      for (long i = 0; i < out_n && fread(&y, sizeof y, 1, r) == 1; i++) {
        double d = out[i] / 32768.0 - y;
        se += d * d;
        sx += (double)y * y;
      }
      fclose(r);
      printf("against the encoder's decode: %.1fdB\n", 10 * log10(sx / (se ? se : 1e-30)));
    }
  } else if (!strcmp(what, "speed")) {
    fixed_value = value;
    play(clips, TL_PIECES, 12L * CELP_RATE, fixed, 0, 0);
  } else if (!strcmp(what, "formant")) {
    fixed_value = 0;
    play(clips, TL_PIECES, clip_samples, fixed, value, 0);
  } else if (!strcmp(what, "fx")) {
    fixed_value = 0;
    play(clips, TL_PIECES, clip_samples, fixed, 0, value);
  } else if (!strcmp(what, "region")) { /* region LO HI [effect]: those 8kHz samples of the timeline, twice */
    fixed_value = 0;
    int32_t lo = atoi(argv[3]) / CELP_SUB, hi = atoi(argv[4]) / CELP_SUB;
    play(lo, hi, 2L * (hi - lo) * CELP_SUB, getenv("RAMP") ? ramp : fixed, 0, argc > 5 ? atoi(argv[5]) : 0);
  } else if (!strcmp(what, "sweep")) {
    play(clips, TL_PIECES, 30L * CELP_RATE, sweep, 0, 0);
  } else {
    fprintf(stderr, "what?\n");
    return 1;
  }
  FILE *f = fopen(argv[1], "wb");
  fwrite("RIFF", 1, 4, f);
  put32(f, (unsigned)(36 + out_n * 2));
  fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put16(f, 1);
  put16(f, 1);
  put32(f, CELP_RATE);
  put32(f, CELP_RATE * 2);
  put16(f, 2);
  put16(f, 16);
  fwrite("data", 1, 4, f);
  put32(f, (unsigned)(out_n * 2));
  fwrite(out, 2, (size_t)out_n, f);
  fclose(f);
  return 0;
}
