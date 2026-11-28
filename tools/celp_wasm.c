/* src/celp.h's decoder as WebAssembly, so the dashboard can play a kit exactly as futel will: the
 * same code, postfilter and all, on a key at its default knobs.
 *
 *   make wasm      builds build/celp.wasm (needs LLVM's clang and wasm-ld: brew install llvm lld)
 *
 * From JavaScript: copy a kit's frames to celp_frames() (up to celp_max_frames() of them), then
 * celp_render(count, from, to, effect) decodes the timeline from 8kHz sample `from` to `to` with
 * futel's B effect `effect` (0 for none) into celp_out(), and returns how many samples it wrote:
 * 16-bit, full scale as the decoder makes it, before futel's voice level and compressor.
 */
#include <stdint.h>

void *memset(void *d, int c, unsigned long n)
{
  unsigned char *p = d;
  while (n--) *p++ = (unsigned char)c;
  return d;
}

void *memcpy(void *d, const void *s, unsigned long n)
{
  unsigned char *p = d;
  const unsigned char *q = s;
  while (n--) *p++ = *q++;
  return d;
}

void *memmove(void *d, const void *s, unsigned long n)
{
  unsigned char *p = d;
  const unsigned char *q = s;
  if (p < q) {
    while (n--) *p++ = *q++;
  } else {
    while (n--) p[n] = q[n];
  }
  return d;
}

/* celp.h's celp_prepare runs below the audio on the PO; here, nothing interrupts. */
static inline void __disable_irq(void) {}
static inline void __enable_irq(void) {}
#include "celp_kit.h"

#define EXPORT(name) __attribute__((export_name(#name)))
#define MAX_FRAMES (80 * 1024 / 26) /* the kit area's worth */
#define MAX_OUT (MAX_FRAMES * CELP_SUBS * CELP_SUB)

static celp_frame_t frames[MAX_FRAMES];
static int16_t out[MAX_OUT];
static celp_voice_t voice;

EXPORT(celp_frames) celp_frame_t *celp_frames_ptr(void) { return frames; }
EXPORT(celp_out) int16_t *celp_out_ptr(void) { return out; }
EXPORT(celp_max_frames) int celp_max(void) { return MAX_FRAMES; }

/* As futel starts a B voice going forwards: its first piece's excitation warmed up from the
 * pieces before, then a piece at a time. */
EXPORT(celp_render) int celp_render(int count, int from, int to, int effect)
{
  if (count < 1 || count > MAX_FRAMES || from < 0 || to <= from) return 0;
  int32_t pieces = count * CELP_SUBS;
  int32_t lo = from / CELP_SUB, hi = (to + CELP_SUB - 1) / CELP_SUB;
  hi = hi > pieces ? pieces : hi;
  if (lo >= hi) return 0;
  celp_fx_t fx;
  celp_voice_t *v = &voice;
  celp_start(v);
  celp_effect(effect, 0, &fx);
  v->frames = frames;
  v->frame_count = (uint32_t)count;
  v->fx = fx;
  v->want = lo;
  celp_excite_to(v, frames, lo, CELP_WARM);
  celp_prepare(v);
  int n = 0;
  uint32_t clock = 0;
  int32_t idx = lo;
  celp_advance(v, frames, (uint32_t)count, idx, idx + 1 < hi ? idx + 1 : idx, 0, &fx);
  for (;;) {
    if (v->at == CELP_SUB) {
      if (++idx >= hi) break;
      celp_effect(effect, clock, &fx);
      celp_advance(v, frames, (uint32_t)count, idx, idx + 1 < hi ? idx + 1 : idx, 0, &fx);
    }
    int32_t x = celp_sample(v, (int32_t)fx.saw_step, 0) * 8; /* Q12 to 16 bits */
    int32_t at = idx * CELP_SUB + v->at - 1;
    if (clock++ % 11 == 0) celp_prepare(v); /* about where futel's would come, an audio block apart */
    if (at >= from && at < to && n < MAX_OUT) {
      out[n++] = (int16_t)(x > 32767 ? 32767 : (x < -32768 ? -32768 : x));
    }
  }
  return n;
}
