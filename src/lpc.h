/* LPC speech, the Speak & Spell kind: futel's B kit stored as frames of a few numbers each, and
 * resynthesized as it plays. Generated data in lpc_kit.h (tools/lpc_kit.py).
 *
 * A frame covers LPC_FRAME samples of the kit's 8kHz timeline and holds LPC_ORDER reflection
 * coefficients (the vocal tract, as a lattice filter), a loudness, a pitch (the period of the buzz
 * in samples, or 0 for a hiss), and how much of it is buzz rather than breath. Playing, the filter
 * runs on a mix of pulses at that pitch and noise (so a voice that's part breath, as in "v", "z"
 * or the end of a vowel, gets both at once), and a little de-emphasis puts back the treble the
 * encoder took out. Each frame describes the middle of its span; between those, the values glide
 * in quarter-frame steps. (Shaped glottal pulses were tried, and dulled it: the filter already
 * carries the voice's own tilt.)
 *
 * The 8kHz this makes comes up to the output rate through lpc_up_t: a Catmull-Rom curve, after a
 * small lift that makes up most of what the curve loses toward 4kHz.
 *
 * Because sound is made, not replayed, pitch and speed come apart: the buzz can go up or down
 * while the vowels stay where they are and the words keep their pace, and the words can go
 * faster or slower without the voice changing.
 *
 * Header-only, so the host can build the same decoder (tools/lpc_render.c) to listen to it.
 */
#ifndef LPC_H
#define LPC_H

#include <stdint.h>

#define LPC_ORDER 10
#define LPC_RATE 8000
#define LPC_FRAME 160 /* samples: 20ms */
#define LPC_QUARTER (LPC_FRAME / 4)

typedef struct {
  int8_t k[LPC_ORDER]; /* reflection coefficients, as lpc_k_table indexes (-127 to 127) */
  uint8_t gain;        /* lpc_gain_table index; 0 is silence */
  uint8_t period;      /* the buzz's period in samples, 0 for a hiss */
  uint8_t voicing;     /* how much of the loudness is buzz: its square root, 0-255 (0 for a hiss) */
} lpc_frame_t;


/* The tables come with the data, from lpc_kit.h. */
extern const int16_t lpc_k_table[256];   /* index + 128 -> Q15 */
extern const uint16_t lpc_gain_table[256]; /* -> Q12 */

/* Upsampling: each 8kHz sample is lifted, (1.2, -0.1 either side), then the output runs along a
 * Catmull-Rom curve between the middle two of the last four, a sample and a half behind. Flat to
 * within a dB to 3kHz, and 2-3dB down by 4kHz, where straight lines between samples lose 5-8dB. */
typedef struct {
  int32_t in[2];  /* the last two samples pushed, to lift the first of them */
  int32_t p[4];   /* lifted, oldest first */
  uint32_t clock; /* Q16: how far from p[1] to p[2] the output is */
} lpc_up_t;

static inline void lpc_up_push(lpc_up_t *u, int32_t x)
{
  int32_t lifted = (307 * u->in[1] - 26 * (u->in[0] + x)) >> 8;
  u->in[0] = u->in[1];
  u->in[1] = x;
  u->p[0] = u->p[1];
  u->p[1] = u->p[2];
  u->p[2] = u->p[3];
  u->p[3] = lifted;
}

/* The output at clock (Q16) of the way from p[1] to p[2]. Inputs up to about 500000 stay in 32 bits. */
static inline int32_t lpc_up_at(const lpc_up_t *u, uint32_t clock)
{
  int32_t t = (int32_t)(clock >> 9); /* Q7 */
  int32_t p0 = u->p[0], p1 = u->p[1], p2 = u->p[2], p3 = u->p[3];
  int32_t c = 3 * (p1 - p2) + p3 - p0;
  c = ((c * t) >> 7) + 2 * p0 - 5 * p1 + 4 * p2 - p3;
  c = ((c * t) >> 7) + p2 - p0;
  return p1 + ((c * t) >> 8);
}

typedef struct {
  /* Where the values are now, set at each quarter-frame */
  int32_t quarter;            /* the timeline quarter they're for, or -1 */
  uint32_t from, to;          /* the timeline positions that quarter covers: [from, to) */
  int16_t k[LPC_ORDER];       /* Q15 */
  int32_t pulse, hiss;        /* excitation levels, Q12 */
  uint32_t period;            /* Q16 samples, 0 for a hiss */
  /* The synthesizer */
  int32_t b[LPC_ORDER + 1];   /* lattice state, Q12 */
  int32_t emph;               /* de-emphasis state, Q12 */
  uint32_t phase;             /* Q16 samples since the last pulse */
  uint32_t noise;
  lpc_up_t up;                /* to the output rate, for lpc_next */
} lpc_voice_t;

/* sqrt(n) in Q8, for the pulse level: a pulse every n samples carries a hiss's power over them. */
static inline uint32_t lpc_sqrt_q8(uint32_t n)
{
  uint32_t x = n << 16, r = 0, bit = 1UL << 30;
  while (bit > x) {
    bit >>= 2;
  }
  while (bit) {
    if (x >= r + bit) {
      x -= r + bit;
      r = (r >> 1) + bit;
    } else {
      r >>= 1;
    }
    bit >>= 2;
  }
  return r;
}

static inline void lpc_start(lpc_voice_t *v)
{
  for (int i = 0; i <= LPC_ORDER; i++) {
    v->b[i] = 0;
  }
  v->emph = 0;
  v->quarter = -1;
  v->from = v->to = 0;
  v->phase = 0xffffffffUL; /* the first buzz pulse comes at once */
  v->noise = v->noise ? v->noise : 0x1234567UL;
  lpc_up_t silent = { { 0, 0 }, { 0, 0, 0, 0 }, 0 };
  v->up = silent;
}

/* The values at a timeline position: between the middles of the frames either side. */
static inline void lpc_values(lpc_voice_t *v, const lpc_frame_t *frames, uint32_t frame_count, uint32_t at)
{
  if (at >= v->from && at < v->to) { /* still the same quarter: most samples, with no divide */
    return;
  }
  uint32_t from_middle = at > LPC_FRAME / 2 ? at - LPC_FRAME / 2 : 0;
  int32_t quarter = (int32_t)(from_middle / LPC_QUARTER);
  v->from = quarter ? (uint32_t)quarter * LPC_QUARTER + LPC_FRAME / 2 : 0;
  v->to = (uint32_t)(quarter + 1) * LPC_QUARTER + LPC_FRAME / 2;
  if (quarter == v->quarter) {
    return;
  }
  v->quarter = quarter;
  uint32_t n = (uint32_t)quarter / 4, w = (uint32_t)quarter % 4; /* w quarters of the way to n + 1 */
  if (n >= frame_count) {
    n = frame_count - 1;
  }
  const lpc_frame_t *a = &frames[n], *b = n + 1 < frame_count ? &frames[n + 1] : a;
  for (int i = 0; i < LPC_ORDER; i++) {
    int32_t ka = lpc_k_table[a->k[i] + 128], kb = lpc_k_table[b->k[i] + 128];
    v->k[i] = (int16_t)(ka + (((kb - ka) * (int32_t)w) >> 2));
  }
  int32_t ga = lpc_gain_table[a->gain], gb = lpc_gain_table[b->gain];
  int32_t gain = ga + (((gb - ga) * (int32_t)w) >> 2);
  /* Next to a hiss, the buzz keeps the voiced frame's pitch and fades by its voicing. */
  uint32_t period;
  if (a->period && b->period) {
    period = (uint32_t)((int32_t)a->period * 65536 + ((int32_t)b->period - (int32_t)a->period) * 16384 * (int32_t)w);
  } else {
    period = (uint32_t)(a->period ? a->period : b->period) << 16;
  }
  int32_t voicing = a->voicing + (((b->voicing - a->voicing) * (int32_t)w) >> 2);
  v->period = period;
  /* The pulses' share of the power and the noise's add up to the gain's: voicing is the square
   * root of the first. sqrt(3) for the noise, since uniform noise of a level has a third its power. */
  int32_t breath = (int32_t)(lpc_sqrt_q8((uint32_t)(255 * 255 - voicing * voicing)) >> 8);
  v->pulse = period ? (int32_t)(((int64_t)gain * lpc_sqrt_q8(period >> 16) * voicing) >> 8) / 255 : 0;
  v->hiss = ((gain * 443) >> 8) * (period ? breath : 255) / 255;
}

#define LPC_LIMIT 32767 /* Q12: 8 times full scale (16 bits), so the lattice's products stay in 32 bits */

/* To 16 bits: on the PO one ssat instruction, where comparing would branch twice. */
static inline int32_t lpc_clamp(int32_t x)
{
#if defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7
  int32_t r;
  __asm__("ssat %0, #16, %1" : "=r"(r) : "r"(x));
  return r;
#else
  return x > LPC_LIMIT ? LPC_LIMIT : (x < -LPC_LIMIT - 1 ? -LPC_LIMIT - 1 : x);
#endif
}

/* The synthesizer is most of the PO's work while B talks, so it's built for speed where the rest
 * is built for size. */
#if defined(__GNUC__) && !defined(__clang__)
#define LPC_FAST __attribute__((noinline))
#else
#define LPC_FAST
#endif

/* One 8kHz sample, Q12, at timeline position `at`; the buzz runs pitch (Q16) times its speed. */
static LPC_FAST int32_t lpc_synth(lpc_voice_t *v, const lpc_frame_t *frames, uint32_t frame_count, uint32_t at,
                                uint32_t pitch)
{
  lpc_values(v, frames, frame_count, at);
  int32_t e = 0;
  if (v->period) {
    v->phase += pitch;
    if (v->phase >= v->period) {
      v->phase = v->phase >= v->period * 2 ? 0 : v->phase - v->period;
      e = v->pulse;
    }
  }
  if (v->hiss) {
    v->noise ^= v->noise << 13;
    v->noise ^= v->noise >> 17;
    v->noise ^= v->noise << 5;
    e += (v->hiss * (int32_t)(int16_t)v->noise) >> 15;
  }
  int32_t f = lpc_clamp(e);
  for (int j = LPC_ORDER - 1; j >= 0; j--) {
    f = lpc_clamp(f - ((v->k[j] * v->b[j]) >> 15));
    v->b[j + 1] = lpc_clamp(v->b[j] + ((v->k[j] * f) >> 15));
  }
  v->b[0] = f;
  v->emph = lpc_clamp(f + v->emph - (v->emph >> 4)); /* 1 / (1 - 0.9375 z^-1) */
  return v->emph;
}

/* The next output sample, as int16 times 256 would be (the kit's 8-bit samples' scale), with the
 * synthesizer stepped on by `step` (Q16 8kHz samples an output sample) at timeline position `at`. */
static inline int32_t lpc_next(lpc_voice_t *v, const lpc_frame_t *frames, uint32_t frame_count, uint32_t at,
                               uint32_t step, uint32_t pitch)
{
  v->up.clock += step;
  while (v->up.clock >= 0x10000UL) {
    v->up.clock -= 0x10000UL;
    lpc_up_push(&v->up, lpc_synth(v, frames, frame_count, at, pitch));
  }
  return lpc_up_at(&v->up, v->up.clock) * 8; /* Q12 full scale to 32768 */
}

#endif
