/* CELP speech: futel's B kit stored as the recipe for an excitation and a filter, and remade as it
 * plays. Generated data in celp_kit.h (tools/celp_kit.py).
 *
 * The timeline runs in 5ms pieces (40 samples at 8kHz), four to a 20ms frame. A frame has ten
 * reflection coefficients, the vocal tract as a lattice filter, which each piece takes between this
 * frame's and a neighbour's. A piece's excitation is the excitation from one pitch period back
 * (`lag` samples, which is what makes a voice buzz) times a gain, plus ten pulses from a fixed
 * codebook times another: the encoder chose both so that the filter's output matches the
 * recording. The excitation has to be made in order, since each piece copies from the last.
 *
 * Playing, a voice goes a piece at a time, and the caller says which piece is next: the same one
 * again to go slower, a later one to go faster, earlier ones to go backwards. Forwards, the
 * excitation is made in order up to the piece wanted (cheap: it's the filter that costs), or after
 * a jump, made from silence for CELP_WARM pieces first. Backwards, a piece is played from its end:
 * while one plays from a buffer, the next is made into the same buffer behind the reading, so it
 * costs a little more than forwards and no more memory than a piece.
 *
 * What can be changed as it plays (celp_fx_t), each piece:
 *   the filter   morphed toward a vowel, its vowels pushed away from the speaker's average, its
 *                higher coefficients' signs flipped, or held for a while; and its formants moved
 *                up or down without the pitch (the allpass warp, z^-1 -> (z^-1 - l)/(1 - l z^-1))
 *   the source   the excitation itself, or pink noise (a whisper), a sawtooth (a talkbox), or
 *                something from outside, each at the excitation's level
 * A changed filter keeps the loudness the real one would have had. Then a postfilter sharpens the
 * formants (G.729's short-term one, with its tilt fix and level control).
 *
 * Header-only, so the host can build the same decoder (tools/celp_render.c) to listen to it.
 */
#ifndef CELP_H
#define CELP_H

#include <stdint.h>
#include <string.h>

#define CELP_ORDER 10
#define CELP_RATE 8000
#define CELP_SUB 40 /* samples a piece: 5ms */
#define CELP_SUBS 4 /* pieces a frame */
#define CELP_LAG_MIN 20
#define CELP_LAG_MAX 147
#define CELP_BOOK 512
#define CELP_PULSES 10
#define CELP_VOWELS 5
#define CELP_WARM 8      /* pieces made from silence before a jump's target */
#define CELP_WARM_BACK 6 /* and before each backwards piece: fewer, as there's one every piece */
#define CELP_BACK_LIFT 6144 /* Q12: what a backwards piece's shorter warm-up leaves its level short by */
#define CELP_REV_WARM CELP_SUB /* samples of the piece before, to settle the filter for a backwards piece */
#define CELP_REV_STAGES 18 /* a backwards piece's first steps, for making the next one's excitation, a
                              piece every other step (an audio block is about 11 steps: one after another
                              they'd pile into one), and its plan (and a few to wait for a warp); its
                              samples come in the rest, each written after the one it replaces is read */
#define CELP_PLAN_LATE 24 /* forwards, the step after which the next piece's filter is worked out in
                             the audio if celp_prepare hasn't (backwards, CELP_REV_STAGES - 4) */
#define CELP_HIST CELP_LAG_MAX
#define CELP_PF_NUM 6 /* the postfilter's taps: A(z/0.55)'s, and A(z/0.7)'s */
#define CELP_PF_DEN 8
#ifndef CELP_POSTFILTER
#define CELP_POSTFILTER 1 /* 0 for the plain decode, to check against tools/celp_kit.py's */
#endif

enum { CELP_VOWEL_AH, CELP_VOWEL_EE, CELP_VOWEL_EH, CELP_VOWEL_OO, CELP_VOWEL_ER };

typedef struct {
  uint8_t lag;   /* the pitch codebook's, in samples */
  uint8_t gains; /* the pitch gain's index (celp_ga_table) above, the pulses' (celp_gc_table) below */
  uint16_t code; /* the codebook vector, and 0x8000 to negate it */
} celp_sub_t;

typedef struct {
  int8_t k[CELP_ORDER]; /* reflection coefficients, as celp_k_table indexes (-127 to 127) */
  celp_sub_t sub[CELP_SUBS];
} celp_frame_t;

/* The tables come with the data, from celp_kit.h. */
extern const int16_t celp_k_table[256];  /* index + 128 -> Q15 */
extern const uint16_t celp_ga_table[16]; /* Q14 */
extern const uint16_t celp_gc_table[16]; /* Q15, each pulse's height */
extern const int16_t celp_vowel_k[CELP_VOWELS][CELP_ORDER]; /* Q15 */
extern const int16_t celp_mean_k[CELP_ORDER];               /* the speaker's average vowel, Q15 */
extern const uint8_t celp_book[CELP_BOOK][CELP_PULSES];     /* place, and 0x80 for a negative pulse */

enum { CELP_FILTER_PLAIN, CELP_FILTER_MORPH, CELP_FILTER_EXAGGERATE, CELP_FILTER_FLIP, CELP_FILTER_FREEZE };
enum { CELP_SOURCE_CELP, CELP_SOURCE_PINK, CELP_SOURCE_SAW, CELP_SOURCE_EXT };

typedef struct {
  uint8_t filter;    /* CELP_FILTER_* */
  uint8_t vowel;     /* MORPH: toward which */
  uint8_t amount;    /* MORPH: how far, out of 256 */
  uint8_t hold;      /* FREEZE: pieces each filter is held for */
  uint8_t source;    /* CELP_SOURCE_* */
  int8_t formant;    /* -127 to 127: the formants down or up, about x0.55 to x1.7; 0 leaves them */
  uint32_t saw_step; /* SAW: Q32 cycles a sample */
} celp_fx_t;

/* A piece's filter and levels, worked out as it starts. */
typedef struct {
  int32_t a[CELP_ORDER]; /* the filter, effects and all, direct form (a1-a10; a0 is 1), Q16 */
  int32_t scale;         /* the source to the filter's input (Q16), times 2^16 */
  int32_t src_gain;      /* another source's, to the excitation's level and as voiced as the piece, Q16 */
  uint8_t source;
  uint8_t lag;
  uint8_t own;           /* how much of its own excitation plays with another source, of 256 */
} celp_piece_t;

typedef struct {
  int16_t hist[CELP_HIST]; /* the excitation, Q15, newest last */
  int32_t decoded;         /* the piece whose excitation ends hist, or -1 */
  celp_piece_t now;        /* the piece playing, or backwards, the piece being made */
  int at;                  /* samples into the piece playing */
  int backwards;           /* it plays from its end */
  int32_t y[CELP_ORDER];   /* the filter's last outputs, newest first, Q16 */
  /* The postfilter */
  int16_t pn[CELP_ORDER], pd[CELP_ORDER]; /* A(z/0.55) and A(z/0.7), Q11 */
  int16_t px[CELP_ORDER], py[CELP_ORDER]; /* their histories, newest first */
  int32_t tilt, tilt_prev;                /* Q15 */
  int32_t agc, agc_target;                /* Q12 */
  uint32_t e_in, e_out;                   /* this piece's levels in and out */
  uint32_t src_target; /* what e_in would come to with the speech's own excitation */
  /* Forward, the playing piece's excitation, which frees hist to be made ahead toward the next.
   * Backwards, the piece playing, reversed, with the next made into it behind the reading. */
  int16_t rev[CELP_SUB];
  int8_t rev_up;     /* reading it upward */
  int8_t rev_ready;  /* it holds the piece playing */
  int32_t rev_piece; /* the piece being made, or -1 */
  int rev_made;      /* samples of it made, warm-up included */
  int8_t rev_planned; /* its filter's worked out (into now) */
  int16_t src_fix;    /* a talkbox source's level, put right from the pieces played, Q12 */
  /* Work spread over a piece's samples rather than all at its start: the excitation made a piece a
   * step toward ahead (or -1), from silence at ahead_cold first if that's not -1. */
  int32_t ahead, ahead_cold;
  const celp_frame_t *frames; /* and the rest of what celp_advance was given, for that work */
  uint32_t frame_count;
  celp_fx_t fx;
  /* Forward, the next piece's filter worked out during this one: for want (or -1), into next_k
   * with its flatnesses, once next is want. */
  int32_t want, next; uint8_t gen; /* gen: counts advances, for celp_prepare */
  int16_t next_k[CELP_ORDER];
  uint32_t next_flat, next_real;
  /* Holding the filter: for how many more pieces, and its flatness, for its loudness */
  int held_left;
  uint32_t held_flat;
  /* The other sources */
  uint32_t noise, saw;
  int32_t pink[3];
} celp_voice_t;

/* The outside source's level (its rms, at its own scale), which the caller keeps up to date while
 * CELP_SOURCE_EXT is in use: it's the same for every voice. */
static uint32_t celp_ext_rms;

/* An upsampler: each 8kHz sample is lifted, (1.2, -0.1 either side), then the output runs along a
 * Catmull-Rom curve between the middle two of the last four, a sample and a half behind. Flat to
 * within a dB to 3kHz, and 2-3dB down by 4kHz. */
typedef struct {
  int32_t in[2];  /* the last two samples pushed, to lift the first of them */
  int32_t p[4];   /* lifted, oldest first */
  uint32_t clock; /* Q16: how far from p[1] to p[2] the output is */
} celp_up_t;

static inline void celp_up_push(celp_up_t *u, int32_t x)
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
static inline int32_t celp_up_at(const celp_up_t *u, uint32_t clock)
{
  int32_t t = (int32_t)(clock >> 9); /* Q7 */
  int32_t p0 = u->p[0], p1 = u->p[1], p2 = u->p[2], p3 = u->p[3];
  int32_t c = 3 * (p1 - p2) + p3 - p0;
  c = ((c * t) >> 7) + 2 * p0 - 5 * p1 + 4 * p2 - p3;
  c = ((c * t) >> 7) + p2 - p0;
  return p1 + ((c * t) >> 8);
}

#define CELP_LIMIT 32767 /* Q12: 8 times full scale (16 bits) */
#define CELP_K_LIMIT 32440 /* 0.99: a filter stays stable */

/* To 16 bits: on the PO one ssat instruction. */
static inline int32_t celp_clamp(int32_t x)
{
#if defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7
  int32_t r;
  __asm__("ssat %0, #16, %1" : "=r"(r) : "r"(x));
  return r;
#else
  return x > CELP_LIMIT ? CELP_LIMIT : (x < -CELP_LIMIT - 1 ? -CELP_LIMIT - 1 : x);
#endif
}

/* To 4 times full scale, Q12: where the postfilter keeps its histories. */
static inline int32_t celp_clamp_quarter(int32_t x)
{
#if defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7
  int32_t r;
  __asm__("ssat %0, #15, %1" : "=r"(r) : "r"(x));
  return r;
#else
  return x > 16383 ? 16383 : (x < -16384 ? -16384 : x);
#endif
}

static inline int32_t celp_clamp_k(int32_t k)
{
  return k > CELP_K_LIMIT ? CELP_K_LIMIT : (k < -CELP_K_LIMIT ? -CELP_K_LIMIT : k);
}

/* The synthesizer is most of the PO's work while B talks, so it's built for speed. */
#if defined(__GNUC__) && !defined(__clang__)
#define CELP_FAST __attribute__((noinline))
#else
#define CELP_FAST
#endif

static inline uint32_t celp_isqrt(uint32_t x)
{
  uint32_t r = 0, bit = 1UL << 30;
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

/* num / den in Q24, in 32-bit divides (the PO divides 32 bits in a few cycles, 64 in hundreds):
 * the numerator shifted up as far as it goes, the denominator down for the rest. */
static inline uint32_t celp_ratio_q24(uint32_t num, uint32_t den)
{
  int up = 0;
  while (up < 24 && !(num & 0x80000000UL)) {
    num <<= 1;
    up++;
  }
  den >>= 24 - up;
  return den ? num / den : 0xffffffffUL;
}

static inline void celp_start(celp_voice_t *v)
{
  uint32_t noise = v->noise ? v->noise : 0x1234567UL;
  memset(v, 0, sizeof *v);
  v->noise = noise;
  v->decoded = -1;
  v->rev_piece = -1;
  v->ahead = v->ahead_cold = -1;
  v->want = v->next = -1;
  v->agc = v->agc_target = 4096;
  v->src_fix = 4096;
  v->at = CELP_SUB; /* a piece is due: the caller's first celp_advance says which */
}

/* One piece's excitation onto the end of hist. */
static void celp_excite(celp_voice_t *v, const celp_frame_t *frames, int32_t idx)
{
  const celp_sub_t *s = &frames[idx >> 2].sub[idx & 3];
  int lag = s->lag;
  int32_t ga = celp_ga_table[s->gains >> 4], gc = celp_gc_table[s->gains & 15];
  const uint8_t *pulses = celp_book[s->code & 0x1ff];
  int16_t e[CELP_SUB], *h = v->hist;
  int j = CELP_HIST - lag;
  for (int n = 0; n < CELP_SUB; n++) {
    e[n] = (int16_t)celp_clamp((ga * h[j] + 8192) >> 14);
    if (++j == CELP_HIST) { /* a lag shorter than the piece repeats itself */
      j = CELP_HIST - lag;
    }
  }
  int32_t pulse = (s->code & 0x8000) ? -gc : gc;
  for (int p = 0; p < CELP_PULSES; p++) {
    int at = pulses[p] & 0x3f;
    e[at] = (int16_t)celp_clamp(e[at] + ((pulses[p] & 0x80) ? -pulse : pulse));
  }
  /* Along by a piece, two samples a word (hist starts the struct, so it's word-aligned, and a
   * piece is a whole number of words). */
  typedef uint32_t __attribute__((may_alias)) word_t;
  word_t *hw = (word_t *)h;
  for (int n = 0; n < (CELP_HIST - CELP_SUB) / 2; n++) {
    hw[n] = hw[n + CELP_SUB / 2];
  }
  h[CELP_HIST - CELP_SUB - 1] = h[CELP_HIST - 1];
  for (int n = 0; n < CELP_SUB; n++) {
    h[CELP_HIST - CELP_SUB + n] = e[n];
  }
  v->decoded = idx;
}

/* Make the excitation up to piece idx: on from where it is if that's close behind, or else from
 * silence `warm` pieces before. */
static void celp_excite_to(celp_voice_t *v, const celp_frame_t *frames, int32_t idx, int32_t warm)
{
  if (v->decoded >= 0 && idx >= v->decoded && idx - v->decoded <= warm + 1) {
    while (v->decoded < idx) {
      celp_excite(v, frames, v->decoded + 1);
    }
    return;
  }
  memset(v->hist, 0, sizeof v->hist);
  for (int32_t i = idx > warm ? idx - warm : 0; i <= idx; i++) {
    celp_excite(v, frames, i);
  }
}

/* Where the excitation must get to, planned at a piece's start the way celp_excite_to would go
 * there then, but made a piece at a time by celp_ahead_step as the piece plays. */
static void celp_ahead_plan(celp_voice_t *v, int32_t target, int32_t final, int32_t warm)
{
  int near = v->decoded >= 0 && final >= v->decoded && final - v->decoded <= warm + 1;
  v->ahead = target >= 0 && (target > v->decoded || !near) ? target : -1;
  v->ahead_cold = v->ahead >= 0 && !near ? (final > warm ? final - warm : 0) : -1;
}

static void celp_ahead_step(celp_voice_t *v)
{
  if (v->ahead_cold >= 0) {
    memset(v->hist, 0, sizeof v->hist);
    v->decoded = v->ahead_cold - 1;
    v->ahead_cold = -1;
  }
  celp_excite(v, v->frames, v->decoded + 1);
  if (v->decoded >= v->ahead) {
    v->ahead = -1;
  }
}

/* Direct form from reflection coefficients: a1-a10, Q16 (a0 is 1). In place, a pair at a time. */
static void celp_k_to_a(const int16_t *k, int32_t *a)
{
  for (int m = 1; m <= CELP_ORDER; m++) {
    int32_t km = k[m - 1];
    for (int i = 1; i <= (m - 1) / 2; i++) {
      int32_t lo = a[i - 1], hi = a[m - i - 1];
      a[i - 1] = lo + (int32_t)(((int64_t)km * hi) >> 15);
      a[m - i - 1] = hi + (int32_t)(((int64_t)km * lo) >> 15);
    }
    if ((m - 1) % 2) { /* the middle one, which pairs with itself */
      int mid = (m - 1) / 2 + 1;
      a[mid - 1] += (int32_t)(((int64_t)km * a[mid - 1]) >> 15);
    }
    a[m - 1] = km << 1;
  }
}

/* And back: a1-a10, Q16, to Q15 reflection coefficients, clamped stable. */
static void celp_a_to_k(int32_t *a, int16_t *k)
{
  for (int m = CELP_ORDER; m >= 1; m--) {
    int32_t km = celp_clamp_k(a[m - 1] >> 1);
    k[m - 1] = (int16_t)km;
    int32_t inv = (int32_t)((1UL << 30) / (uint32_t)(32768 - ((km * km) >> 15))); /* 1/(1 - k^2), Q15 */
    for (int i = 1; i <= (m - 1) / 2; i++) {
      int32_t lo = a[i - 1], hi = a[m - i - 1];
      a[i - 1] = (int32_t)(((int64_t)(lo - (int32_t)(((int64_t)km * hi) >> 15)) * inv) >> 15);
      a[m - i - 1] = (int32_t)(((int64_t)(hi - (int32_t)(((int64_t)km * lo) >> 15)) * inv) >> 15);
    }
    if ((m - 1) % 2) {
      int mid = (m - 1) / 2 + 1;
      int32_t x = a[mid - 1];
      a[mid - 1] = (int32_t)(((int64_t)(x - (int32_t)(((int64_t)km * x) >> 15)) * inv) >> 15);
    }
  }
}

/* The formants moved: every delay in A(z) replaced by an allpass, lam (Q15) above 0 moving them
 * down and below 0 up. Worked on the coefficients, by Horner's rule on (z^-1 - lam) with powers of
 * (1 - lam z^-1) to keep it a polynomial, so the filter itself costs no more. */
static void celp_warp(int16_t *k, int32_t lam)
{
  int32_t a[CELP_ORDER], s[CELP_ORDER + 1], q[CELP_ORDER + 1];
  celp_k_to_a(k, a);
  s[0] = a[CELP_ORDER - 1];
  int len = 1;
  q[0] = 32768; /* (1 - lam z^-1)^j, Q15 */
  for (int m = CELP_ORDER - 1; m >= 0; m--) {
    for (int i = CELP_ORDER - m; i >= 1; i--) { /* q times (1 - lam z^-1) */
      q[i] = (i < CELP_ORDER - m ? q[i] : 0) - (int32_t)(((int64_t)lam * q[i - 1]) >> 15);
    }
    s[len] = 0;
    for (int i = len; i >= 0; i--) { /* s times (z^-1 - lam) */
      s[i] = (i ? s[i - 1] : 0) - (int32_t)(((int64_t)lam * s[i]) >> 15);
    }
    len++;
    int32_t am = m ? a[m - 1] : 65536;
    for (int i = 0; i < len; i++) { /* plus a[m] times q */
      s[i] += (int32_t)(((int64_t)am * q[i]) >> 15);
    }
  }
  if (s[0] <= 0) {
    return; /* can't happen for a stable filter and |lam| < 1, but leave it be if it does */
  }
  int64_t inv = ((int64_t)1 << 46) / s[0];
  for (int i = 1; i <= CELP_ORDER; i++) {
    a[i - 1] = (int32_t)(((int64_t)s[i] * inv) >> 30);
  }
  celp_a_to_k(a, k);
}

/* The product of (1 - k^2), Q30: a filter's power gain is its inverse. */
static uint32_t celp_flatness(const int16_t *k)
{
  uint32_t p = 1UL << 30;
  for (int i = 0; i < CELP_ORDER; i++) {
    p = (uint32_t)(((uint64_t)p * (uint32_t)(32768 - ((k[i] * k[i]) >> 15))) >> 15);
  }
  return p ? p : 1;
}

#define CELP_SAW_RMS 18919  /* of a full-scale sawtooth: 32768 / sqrt(3) */
#define CELP_PINK_RMS 54109 /* of the pink noise below, measured */
#define CELP_EXT_FLOOR 64   /* an outside source quieter than this is silence */
/* A talkbox's source (the sawtooths, side A) through an unvoiced piece's filter, an S's, whistles:
 * there the speech's own excitation, noise, plays instead. Voiced speech's spectrum falls away,
 * which puts its first reflection coefficient (as a celp_k_table index) near -100; an S's is
 * nearer 0. All the source at CELP_VOICED and below, none at CELP_UNVOICED and above. */
#define CELP_VOICED (-80)
#define CELP_UNVOICED (-40)

/* A piece's filter: the frame's coefficients between its neighbours', and the effects, into k
 * with its flatness, and the real one's. 0 if it's being held: the last filter planned stays. */
static int celp_plan_k(celp_voice_t *v, const celp_frame_t *frames, uint32_t frame_count, int32_t idx,
                       const celp_fx_t *fx, int16_t *k, uint32_t *flat_out, uint32_t *real_out)
{
  static const uint8_t toward[CELP_SUBS] = { 3, 1, 1, 3 }; /* eighths of the way to the neighbour */
  uint32_t n = (uint32_t)idx >> 2, s = (uint32_t)idx & 3;
  uint32_t other = s < 2 ? (n ? n - 1 : 0) : (n + 1 < frame_count ? n + 1 : n);
  for (int i = 0; i < CELP_ORDER; i++) {
    int32_t a = celp_k_table[frames[n].k[i] + 128], b = celp_k_table[frames[other].k[i] + 128];
    k[i] = (int16_t)(a + (((b - a) * toward[s]) >> 3));
  }
  uint32_t real = celp_flatness(k), flat = real;
  *real_out = real;
  if (fx->filter != CELP_FILTER_FREEZE) {
    v->held_left = 0;
  }
  if (fx->filter == CELP_FILTER_FREEZE && v->held_left > 0) {
    v->held_left--;
    *flat_out = v->held_flat;
    return 0;
  }
  switch (fx->filter) {
  case CELP_FILTER_MORPH: {
    const int16_t *t = celp_vowel_k[fx->vowel < CELP_VOWELS ? fx->vowel : 0];
    for (int i = 0; i < CELP_ORDER; i++) {
      k[i] = (int16_t)(k[i] + (((t[i] - k[i]) * fx->amount) >> 8));
    }
    break;
  }
  case CELP_FILTER_EXAGGERATE: /* 1.6 times as far from the average, kept to 0.97: past that
                                  the resonances ring loud enough to clip */
    for (int i = 0; i < CELP_ORDER; i++) {
      int32_t x = celp_mean_k[i] + (((k[i] - celp_mean_k[i]) * 410) >> 8);
      k[i] = (int16_t)(x > 31785 ? 31785 : (x < -31785 ? -31785 : x));
    }
    break;
  case CELP_FILTER_FLIP:
    for (int i = 2; i < CELP_ORDER; i++) {
      k[i] = (int16_t)-k[i];
    }
    break;
  }
  if (fx->formant) {
    celp_warp(k, -(int32_t)fx->formant * 9830 / 127); /* up to 0.3 either way */
  }
  if (fx->filter != CELP_FILTER_PLAIN || fx->formant) {
    flat = celp_flatness(k);
  }
  if (fx->filter == CELP_FILTER_FREEZE) {
    v->held_left = fx->hold - 1;
    v->held_flat = flat;
  }
  *flat_out = flat;
  return 1;
}

/* The rest of a piece's plan, once its filter's in p->a: the scale its source goes into the
 * filter at, from the flatnesses celp_plan_k gave. The piece's excitation must end hist. */
static void celp_plan_levels(celp_voice_t *v, const celp_frame_t *frames, int32_t idx, const celp_fx_t *fx,
                             celp_piece_t *p, uint32_t flat, uint32_t real)
{
  /* A changed filter at the real one's loudness: the excitation times sqrt(flatness ratio). */
  int32_t gain = 4096;
  if (flat != real) {
    gain = (int32_t)celp_isqrt(celp_ratio_q24(flat, real));
    gain = gain < 64 ? 64 : (gain > 16384 ? 16384 : gain); /* 1/64 to 4 */
  }
  /* The excitation's level, for another source to come in at. */
  uint32_t energy = 0;
  for (int i = CELP_HIST - CELP_SUB; i < CELP_HIST; i++) {
    int32_t e = v->hist[i] >> 2;
    energy += (uint32_t)(e * e);
  }
  int32_t rms = (int32_t)celp_isqrt(energy / CELP_SUB) << 2; /* Q15 */
  p->scale = gain << 5; /* Q15 times Q12 gain to Q16, over 2^16 */
  p->source = fx->source;
  int32_t k1 = frames[idx >> 2].k[0];
  int32_t voiced = k1 <= CELP_VOICED ? 256 : (k1 >= CELP_UNVOICED ? 0 : (CELP_UNVOICED - k1) * 256 / (CELP_UNVOICED - CELP_VOICED));
  int64_t src = 0;
  switch (fx->source) {
  case CELP_SOURCE_PINK: /* the whisper's all noise anyway */
    src = celp_ratio_q24((uint32_t)rms, CELP_PINK_RMS) >> 8; /* (in 32 bits: no 64-bit divides) */
    voiced = 256;
    break;
  case CELP_SOURCE_SAW:
    src = celp_ratio_q24((uint32_t)rms, CELP_SAW_RMS) >> 8;
    break;
  case CELP_SOURCE_EXT:
    /* at the excitation's level (futel's compressor catches a tone ringing in a resonance) */
    src = celp_ext_rms >= CELP_EXT_FLOOR ? celp_ratio_q24((uint32_t)rms, celp_ext_rms) >> 8 : 0;
    break;
  }
  /* The plain speech's e_in for this piece, about: the excitation's energy through the filter,
   * whose power gain is 1/flatness: energy (gain/4096)^2 2^22 / flat, at e_in's scale, and
   * 1.4dB more, which over the kit it falls short by on average. */
  v->src_target = 0;
  if (fx->source == CELP_SOURCE_SAW || fx->source == CELP_SOURCE_EXT) {
    uint64_t target = ((uint64_t)celp_ratio_q24(energy, flat ? flat : 1) * (uint32_t)(gain * gain)) >> 26;
    target += (target * 3) >> 3;
    v->src_target = (uint32_t)(target > 0xffffffffULL ? 0xffffffffULL : target);
    src = (src * v->src_fix) >> 12;
  }
  src = (src * voiced) >> 8;
  p->src_gain = (int32_t)(src > 0x7fffffff ? 0x7fffffff : src);
  p->own = (uint8_t)(255 - (voiced > 255 ? 255 : voiced));
  p->lag = frames[idx >> 2].sub[idx & 3].lag;
}

/* A piece's filter and levels. Held, the filter is the last one planned. */
static void celp_plan(celp_voice_t *v, const celp_frame_t *frames, uint32_t frame_count, int32_t idx,
                      const celp_fx_t *fx, celp_piece_t *p)
{
  int16_t k[CELP_ORDER];
  uint32_t flat, real;
  if (celp_plan_k(v, frames, frame_count, idx, fx, k, &flat, &real)) {
    celp_k_to_a(k, p->a);
  }
  celp_plan_levels(v, frames, idx, fx, p, flat, real);
}

/* The next piece's filter (celp_plan_k, the dear part, with a formant move), worked out away from
 * the audio: from something running below it, between blocks. If the voice has moved on
 * meanwhile, it's dropped; if it isn't ready in time, the audio works it out itself. */
static void celp_prepare(celp_voice_t *v)
{
  __disable_irq();
  int32_t want = v->want;
  uint8_t gen = v->gen;
  celp_fx_t fx = v->fx;
  const celp_frame_t *frames = v->frames;
  uint32_t frame_count = v->frame_count;
  __enable_irq();
  if (want < 0 || v->next == want || fx.filter == CELP_FILTER_FREEZE) {
    return;
  }
  int16_t k[CELP_ORDER];
  uint32_t flat, real;
  celp_plan_k(v, frames, frame_count, want, &fx, k, &flat, &real);
  __disable_irq();
  if (v->gen == gen && v->want == want) {
    for (int i = 0; i < CELP_ORDER; i++) {
      v->next_k[i] = k[i];
    }
    v->next_flat = flat;
    v->next_real = real;
    v->next = want;
    v->want = -1;
  }
  __enable_irq();
}

/* Moving the formants costs a lot (celp_warp), so a block allows only so many, which the caller
 * sets as each block starts; a piece that's due one waits a step or two for it. 255: no limit. */
static uint8_t celp_warps_left = 255;
static inline int celp_may_warp(const celp_voice_t *v, int must)
{
  if (!v->fx.formant) {
    return 1;
  }
  if (celp_warps_left) {
    celp_warps_left--;
    return 1;
  }
  return must;
}

/* Whether the postfilter's taps (Q11) fit in 16 bits and its denominator, as many taps of it as run,
 * is stable: stepped down to reflection coefficients, each kept under 0.99. */
static int celp_pf_sound(const int32_t *n, const int32_t *d)
{
  int32_t a[CELP_PF_DEN];
  for (int i = 0; i < CELP_ORDER; i++) {
    if (n[i] > 32767 || n[i] < -32768 || d[i] > 32767 || d[i] < -32768) {
      return 0;
    }
  }
  for (int i = 0; i < CELP_PF_DEN; i++) {
    a[i] = d[i] << 4; /* Q15 */
  }
  for (int m = CELP_PF_DEN; m >= 1; m--) {
    int32_t km = a[m - 1];
    if (km > 32440 || km < -32440) {
      return 0;
    }
    int32_t inv = (int32_t)((1UL << 30) / (uint32_t)(32768 - ((km * km) >> 15))); /* Q15 */
    for (int i = 1; i <= m / 2; i++) {
      int32_t lo = a[i - 1], hi = a[m - i - 1];
      if (i == m - i) {
        a[i - 1] = (int32_t)(((int64_t)(lo - ((km * lo) >> 15)) * inv) >> 15);
      } else {
        a[i - 1] = (int32_t)(((int64_t)(lo - ((km * hi) >> 15)) * inv) >> 15);
        a[m - i - 1] = (int32_t)(((int64_t)(hi - ((km * lo) >> 15)) * inv) >> 15);
      }
    }
  }
  return 1;
}

/* The postfilter's coefficients for a piece's filter, and its tilt fix: how much the postfilter's
 * impulse response leans toward the bass, from its first autocorrelation. */
static void celp_postfilter_plan(celp_voice_t *v, const int32_t *a)
{
  static const int16_t gn[CELP_ORDER] = { 18022, 9912, 5452, 2998, 1649, 907, 499, 274, 151, 83 };
  static const int16_t gd[CELP_ORDER] = { 22938, 16056, 11239, 7868, 5507, 3855, 2699, 1889, 1322, 926 };
  /* Only the first CELP_PF_DEN taps run, in 16 bits: a filter whose formants were moved well down
   * has taps big enough that this can come out unstable, and ring as a loud sine. So it's checked,
   * and widened towards nothing (both gammas lowered) until it's sound. */
  int32_t n[CELP_ORDER], d[CELP_ORDER];
  for (int i = 0; i < CELP_ORDER; i++) {
    n[i] = (int32_t)(((int64_t)a[i] * gn[i]) >> 20);
    d[i] = (int32_t)(((int64_t)a[i] * gd[i]) >> 20);
  }
  for (int tries = 0; !celp_pf_sound(n, d); tries++) {
    for (int i = 0, g = 26214; i < CELP_ORDER; i++, g = (g * 26214) >> 15) { /* 0.8^(i+1) */
      n[i] = tries < 4 ? (n[i] * g) >> 15 : 0;
      d[i] = tries < 4 ? (d[i] * g) >> 15 : 0;
    }
  }
  for (int i = 0; i < CELP_ORDER; i++) {
    v->pn[i] = (int16_t)n[i];
    v->pd[i] = (int16_t)d[i];
  }
  /* The first 8 samples of the impulse response: h[n] = pn[n] - sum pd[i] h[n - i], Q12. */
  int32_t h[8];
  int32_t r0 = 4096 >> 3, r1 = 0;
  r0 *= r0;
  h[0] = 4096;
  for (int n = 1; n < 8; n++) {
    int32_t acc = v->pn[n - 1] * 2; /* Q11 to Q12 */
    for (int i = 1; i <= n; i++) {
      acc -= (v->pd[i - 1] * h[n - i]) >> 11;
    }
    h[n] = celp_clamp(acc);
    int32_t a = h[n] >> 3, b = h[n - 1] >> 3;
    r0 += a * a;
    r1 += a * b;
  }
  while (r0 >= 65536) { /* r1 is no bigger than r0, so then 0.8 r1 fits in 32 bits */
    r0 >>= 1;
    r1 >>= 1;
  }
  v->tilt = r1 > 0 ? -(r1 * 26214) / r0 : 0; /* 0.8 of -r1/r0 */
}

/* The piece playing becomes idx, and with it backwards, the piece after it is `after` (which the
 * reversed buffer needs to start making). The caller knows the speed, so it says. */
static void celp_advance(celp_voice_t *v, const celp_frame_t *frames, uint32_t frame_count, int32_t idx,
                         int32_t after, int backwards, const celp_fx_t *fx)
{
  /* The postfilter's level control, from the piece just played. */
  if (v->e_out > 0) {
    uint32_t g = celp_isqrt(celp_ratio_q24(v->e_in, v->e_out));
    v->agc_target = (int32_t)(g < 512 ? 512 : (g > 32767 ? 32767 : g));
  }
  /* A talkbox's level: a tone that lands on a formant comes out far louder than the speech
   * would, one between them far quieter. So each piece's source is put where the last piece would
   * have been at the speech's loudness, by up to 12dB a piece. (Forward only: backwards, a piece
   * plays a piece after it's planned.) */
  if (!v->backwards && (v->now.source == CELP_SOURCE_SAW || v->now.source == CELP_SOURCE_EXT)) {
    if (v->src_target > 0 && v->e_in > 0) {
      int32_t c = (int32_t)celp_isqrt(celp_ratio_q24(v->src_target, v->e_in));
      c = c < 1024 ? 1024 : (c > 16384 ? 16384 : c);
      int32_t f = (v->src_fix * c) >> 12;
      v->src_fix = (int16_t)(f < 256 ? 256 : (f > 16384 ? 16384 : f)); /* 1/16 to 4 */
    }
  } else {
    v->src_fix = 4096;
  }
#ifdef CELP_LEVEL_DEBUG
  CELP_LEVEL_DEBUG(v);
#endif
  v->e_in = v->e_out = 0;
  v->at = 0;
  v->gen++;
  v->frames = frames;
  v->frame_count = frame_count;
  v->fx = *fx;
  v->ahead = v->ahead_cold = -1; /* whatever's made ahead so far, decoded says how far */
  if (!backwards) {
    v->backwards = 0;
    v->rev_piece = -1;
    v->rev_ready = 0;
    celp_excite_to(v, frames, idx, CELP_WARM); /* a piece at most, if the last one made ahead */
    if (v->next == idx && fx->filter != CELP_FILTER_FREEZE) { /* its filter's ready */
      celp_k_to_a(v->next_k, v->now.a);
      celp_plan_levels(v, frames, idx, fx, &v->now, v->next_flat, v->next_real);
    } else {
      celp_plan(v, frames, frame_count, idx, fx, &v->now);
    }
    celp_postfilter_plan(v, v->now.a);
    v->next = -1;
    /* (Held, a filter is the one before, so it's not one to work out ahead.) */
    v->want = after >= 0 && fx->filter != CELP_FILTER_FREEZE ? after : -1;
    typedef uint32_t __attribute__((may_alias)) word_t;
    const word_t *from = (const word_t *)&v->hist[CELP_HIST - CELP_SUB];
    word_t *to = (word_t *)v->rev;
    if (((uintptr_t)from & 3) == 0) {
      for (int n = 0; n < CELP_SUB / 2; n++) {
        to[n] = from[n];
      }
    } else {
      for (int n = 0; n < CELP_SUB; n++) {
        v->rev[n] = v->hist[CELP_HIST - CELP_SUB + n];
      }
    }
    /* Up to the piece before the next, leaving that last one for its start: then a speed that's
     * changed by a piece either way still carries on from it. */
    if (after > idx) {
      celp_ahead_plan(v, after - 1, after, CELP_WARM);
    }
    return;
  }
  /* What was made into the buffer plays now (its plan is still in now, for the postfilter); if
   * nothing was, this piece is silent while the next is made. */
  v->rev_ready = v->backwards && v->rev_piece >= 0 && v->rev_made >= CELP_SUB + CELP_REV_WARM;
  if (v->rev_ready) {
    v->rev_up = (int8_t)!v->rev_up;
    celp_postfilter_plan(v, v->now.a);
  }
  v->backwards = 1;
  v->rev_piece = -1;
  v->want = v->next = -1;
  if (after >= 0 && fx->filter != CELP_FILTER_FREEZE) {
    v->want = after; /* for celp_prepare */
  }
  if (after >= 0) {
    celp_ahead_plan(v, after, after, CELP_WARM_BACK);
    v->rev_piece = after;
    v->rev_made = 0;
    v->rev_planned = 0;
    memset(v->y, 0, sizeof v->y);
  }
}

/* A sample of a piece's source, before its scale: another source's mixed with the excitation by
 * how voiced the piece is (celp_plan_levels). */
static inline int32_t celp_source(celp_voice_t *v, const celp_piece_t *p, int32_t e, int32_t ext)
{
  int32_t s;
  switch (p->source) {
  case CELP_SOURCE_PINK: { /* Paul Kellett's economy pink filter on white noise */
    v->noise ^= v->noise << 13;
    v->noise ^= v->noise >> 17;
    v->noise ^= v->noise << 5;
    int32_t w = (int16_t)v->noise;
    v->pink[0] = ((v->pink[0] * 32691) >> 15) + ((w * 3246) >> 15);
    v->pink[1] = ((v->pink[1] * 31556) >> 15) + ((w * 9716) >> 15);
    v->pink[2] = ((v->pink[2] * 18678) >> 15) + ((w * 34494) >> 15);
    s = v->pink[0] + v->pink[1] + v->pink[2] + ((w * 6056) >> 15);
    break;
  }
  case CELP_SOURCE_SAW:
    s = (int32_t)(v->saw >> 16) - 32768;
    break;
  case CELP_SOURCE_EXT:
    s = ext;
    break;
  default:
    return e;
  }
  return (int32_t)(((int64_t)s * p->src_gain) >> 16) + ((e * p->own) >> 8);
}

/* The filter, one sample: direct form, as the encoder assumed (where the coefficients change
 * between pieces, it carries on from the outputs, not from a lattice's insides), in Q16 with
 * 64-bit sums, so quiet speech keeps its detail through the feedback. Out Q12. */
static inline __attribute__((always_inline)) int32_t celp_filter(int32_t *y, const int32_t *a, int32_t e)
{
  int64_t acc = (int64_t)e << 16;
  int32_t older = y[CELP_ORDER - 1];
  acc -= (int64_t)a[CELP_ORDER - 1] * older;
  for (int i = CELP_ORDER - 1; i > 0; i--) { /* oldest first, each moving along as it's used */
    int32_t newer = y[i - 1];
    acc -= (int64_t)a[i - 1] * newer;
    y[i] = newer;
  }
  int32_t out = (int32_t)(acc >> 16);
#if defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7
  __asm__("ssat %0, #28, %0" : "+r"(out)); /* 2048 times full scale: for the unexpected */
#else
  out = out > 134217727 ? 134217727 : (out < -134217728 ? -134217728 : out);
#endif
  y[0] = out;
  return celp_clamp(out >> 4);
}

/* The next 8kHz sample, Q12 (full scale 4096). ext is the outside source's sample, for
 * CELP_SOURCE_EXT, at any scale. The caller calls celp_advance whenever at reaches CELP_SUB. */
static CELP_FAST int32_t celp_sample(celp_voice_t *v, int32_t saw_step, int32_t ext)
{
  int32_t x;
  v->saw += (uint32_t)saw_step;
  if (!v->backwards) {
    int32_t e = v->rev[v->at];
#ifdef CELP_EXC_HOOK
    e = CELP_EXC_HOOK(v, e);
#endif
    if (v->ahead >= 0 && (v->at & 3) == 1) { /* the next pieces' excitation, a step in four */
      celp_ahead_step(v);
    } else if (v->want >= 0 && v->at >= CELP_PLAN_LATE && celp_may_warp(v, v->at == CELP_SUB - 1)) {
      /* and the next one's filter, with the effects as they are now, if celp_prepare hasn't */
      celp_plan_k(v, v->frames, v->frame_count, v->want, &v->fx, v->next_k, &v->next_flat, &v->next_real);
      v->next = v->want;
      v->want = -1;
    }
    if (v->now.source != CELP_SOURCE_CELP) {
      e = celp_source(v, &v->now, e, ext);
    }
    x = celp_filter(v->y, v->now.a, (int32_t)(((int64_t)e * v->now.scale) >> 16));
  } else {
    x = v->rev_ready ? v->rev[v->rev_up ? v->at : CELP_SUB - 1 - v->at] : 0;
    if (v->rev_piece >= 0 && v->ahead >= 0) { /* make the next piece, behind the reading: its
                                                  excitation a piece every other step, then its filter, */
      if (!(v->at & 1)) {
        celp_ahead_step(v);
      }
    } else if (v->rev_piece >= 0 && !v->rev_planned) {
      if (v->next == v->rev_piece) { /* celp_prepare's */
        celp_k_to_a(v->next_k, v->now.a);
        celp_plan_levels(v, v->frames, v->rev_piece, &v->fx, &v->now, v->next_flat, v->next_real);
        v->now.scale = (int32_t)(((int64_t)v->now.scale * CELP_BACK_LIFT) >> 12);
        v->rev_planned = 1;
        v->next = -1;
      } else if (v->at >= CELP_REV_STAGES - 4 && celp_may_warp(v, v->at >= CELP_REV_STAGES - 1)) {
        v->want = -1; /* or wait a step for a warp */
        celp_plan(v, v->frames, v->frame_count, v->rev_piece, &v->fx, &v->now);
        v->now.scale = (int32_t)(((int64_t)v->now.scale * CELP_BACK_LIFT) >> 12);
        v->rev_planned = 1;
      }
    } else if (v->rev_piece >= 0) { /* then the samples, spread over the rest */
      int target = v->at < CELP_REV_STAGES ? 0
                   : (v->at + 1 - CELP_REV_STAGES) * (CELP_SUB + CELP_REV_WARM) / (CELP_SUB - CELP_REV_STAGES);
      while (v->rev_made < target) {
        int s = v->rev_made - CELP_REV_WARM;
        int32_t e = v->hist[CELP_HIST - CELP_SUB + s];
        if (v->now.source != CELP_SOURCE_CELP) {
          e = celp_source(v, &v->now, e, ext);
        }
        int32_t y = celp_filter(v->y, v->now.a, (int32_t)(((int64_t)e * v->now.scale) >> 16));
        if (s >= 0) {
          v->rev[v->rev_up ? s : CELP_SUB - 1 - s] = (int16_t)y;
        }
        v->rev_made++;
      }
    }
  }
  v->at++;
  if (!CELP_POSTFILTER) {
    return x;
  }
  /* The postfilter: A(z/0.55) / A(z/0.7), the tilt fix, and the level put back. In 32 bits: its
   * histories are kept within 4 times full scale, where 20 products of them can't overflow. */
  int32_t acc = x << 11;
  for (int i = CELP_PF_DEN - 1; i > 0; i--) { /* past these, 0.55^i and 0.7^i leave nothing much */
    int16_t ny = v->py[i - 1];
    acc -= v->pd[i] * v->py[i];
    v->py[i] = ny;
  }
  for (int i = CELP_PF_NUM - 1; i > 0; i--) {
    int16_t nx = v->px[i - 1];
    acc += v->pn[i] * v->px[i];
    v->px[i] = nx;
  }
  acc += v->pn[0] * v->px[0] - v->pd[0] * v->py[0];
  int32_t s = celp_clamp(acc >> 11);
  v->px[0] = (int16_t)celp_clamp_quarter(x);
  v->py[0] = (int16_t)celp_clamp_quarter(s);
  int32_t t = s + ((v->tilt * v->tilt_prev) >> 15);
  v->tilt_prev = s;
  int32_t xi = x >> 3, to = t >> 3;
  v->e_in += (uint32_t)(xi * xi);
  v->e_out += (uint32_t)(to * to);
  if (v->at == CELP_SUB / 4 && !v->backwards && v->src_target > 0 && v->e_in > 0 &&
      (v->now.source == CELP_SOURCE_SAW || v->now.source == CELP_SOURCE_EXT)) {
    /* A quarter in, a talkbox's level is put right for the rest of the piece too, so a note's
     * first piece, or a filter that's changed, isn't a burst (or a gap) for a whole piece. */
    int32_t c = (int32_t)celp_isqrt(celp_ratio_q24(v->src_target / 4, v->e_in));
    c = c < 1024 ? 1024 : (c > 16384 ? 16384 : c);
    int64_t g = ((int64_t)v->now.src_gain * c) >> 12;
    v->now.src_gain = (int32_t)(g > 0x7fffffff ? 0x7fffffff : g);
    int32_t f = (v->src_fix * c) >> 12;
    v->src_fix = (int16_t)(f < 256 ? 256 : (f > 16384 ? 16384 : f));
    v->src_target -= v->src_target / 4; /* the rest of the piece's, measured afresh */
    v->e_in = v->e_out = 0;
  }
  v->agc += (v->agc_target - v->agc) >> 3;
  return celp_clamp((t * v->agc) >> 12);
}

/* futel's effects on B, 1-15 (anything else is none). 11, the ring, is a comb on the whole bus
 * (celp_comb_t), so here it's none; 14 takes side A's sound as the source. clock is in samples. */
enum { CELP_FX_RING = 11, CELP_FX_SIDE_A = 14 };
static inline void celp_effect(int n, uint32_t clock, celp_fx_t *fx)
{
  static const uint8_t morphs[16] = { 0, CELP_VOWEL_AH + 1, CELP_VOWEL_EE + 1, CELP_VOWEL_EH + 1, CELP_VOWEL_OO + 1,
                                      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, CELP_VOWEL_ER + 1 };
  int8_t formant = fx->formant;
  memset(fx, 0, sizeof *fx);
  fx->formant = formant;
  n = n >= 1 && n <= 15 ? n : 0;
  if (morphs[n]) { /* 60% of the way to a vowel */
    fx->filter = CELP_FILTER_MORPH;
    fx->vowel = (uint8_t)(morphs[n] - 1);
    fx->amount = 154;
  }
  switch (n) {
  case 5:
    fx->filter = CELP_FILTER_EXAGGERATE;
    break;
  case 6:
    fx->filter = CELP_FILTER_FLIP;
    break;
  case 7: { /* wah: toward "oo" and back, twice a second, 0-70% */
    uint32_t phase = (clock * (uint32_t)((2ULL << 32) / CELP_RATE)) >> 16; /* Q16 cycles */
    int32_t x = (int32_t)(phase & 0xffff) - 32768;                          /* -1 to 1, Q15 */
    int32_t ax = x < 0 ? -x : x;
    int32_t sine = (int32_t)(((int64_t)4 * x * (32768 - ax)) >> 15);        /* a parabola's sine */
    fx->filter = CELP_FILTER_MORPH;
    fx->vowel = CELP_VOWEL_OO;
    fx->amount = (uint8_t)(90 + ((sine * 90) >> 15));
    break;
  }
  case 8:
    fx->filter = CELP_FILTER_FREEZE;
    fx->hold = 16; /* 80ms */
    break;
  case 9:
    fx->filter = CELP_FILTER_FREEZE;
    fx->hold = 64; /* 320ms */
    break;
  case 10:
    fx->source = CELP_SOURCE_PINK;
    break;
  case 12:
  case 13:
    fx->source = CELP_SOURCE_SAW;
    fx->saw_step = (uint32_t)(((n == 12 ? 55ULL : 220ULL) << 32) / CELP_RATE);
    break;
  case CELP_FX_SIDE_A:
    fx->source = CELP_SOURCE_EXT;
    break;
  }
}

/* The ring: a comb that feeds back at the pitch of the voice playing, at 8kHz. */
#define CELP_COMB 256
#define CELP_COMB_FEEDBACK 31130 /* 0.95 */
#define CELP_COMB_LEVEL 2600     /* what comes out, for about the loudness that went in */
typedef struct {
  int16_t y[CELP_COMB];
  uint32_t at;
} celp_comb_t;

static inline int32_t celp_comb(celp_comb_t *c, int32_t x, int lag)
{
  int32_t back = c->y[(c->at - (uint32_t)lag) & (CELP_COMB - 1)];
  int32_t y = celp_clamp(x + ((back * CELP_COMB_FEEDBACK) >> 15));
  c->y[c->at++ & (CELP_COMB - 1)] = (int16_t)y;
  return (y * CELP_COMB_LEVEL) >> 15;
}

#endif
