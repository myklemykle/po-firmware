/* Render futel's LPC kit on the host with the PO's own decoder (src/lpc.h), to listen to it.
 *
 *   cc -O2 -Isrc tools/lpc_render.c -o build/lpc_render
 *   build/lpc_render out.wav [pitch] [speed] [kit|clips|backwards]
 *
 * Plays the 16 keys in turn at the PO's output rate, a moment apart, as futel does: the timeline
 * moving at speed (1 = as recorded) and the buzz at pitch (1 = as spoken). Or the talking clock's
 * clips, in time_voice.h's order, forwards or backwards (futel's effects 3 and 4). Reports any
 * clipping. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "drum_kit.h"
#include "lpc_kit.h"
#include "time_voice.h"

#define OUTPUT_RATE 46875

static void put16(FILE *f, int v) { fputc(v & 0xff, f); fputc((v >> 8) & 0xff, f); }
static void put32(FILE *f, uint32_t v) { put16(f, (int)(v & 0xffff)); put16(f, (int)(v >> 16)); }

int main(int argc, char **argv)
{
  if (argc < 2) {
    fprintf(stderr, "usage: %s out.wav [pitch] [speed]\n", argv[0]);
    return 1;
  }
  double pitch = argc > 2 ? atof(argv[2]) : 1.0, speed = argc > 3 ? atof(argv[3]) : 1.0;
  uint32_t pitch_q16 = (uint32_t)(pitch * 65536), synth_step = kit_step[0];
  uint32_t time_step = (uint32_t)(kit_step[0] * speed);
  const char *what = argc > 4 ? argv[4] : "kit";
  int clips = what[0] != 'k', backwards = what[0] == 'b';

  size_t cap = (size_t)OUTPUT_RATE * 120, n = 0;
  int16_t *out = calloc(cap, sizeof *out);
  long clipped = 0;
  int32_t peak = 0;
  static lpc_voice_t v;
  for (int s = 0; s < (clips ? TV_CLIPS : KIT_SOUNDS); s++) {
    uint32_t from = clips ? lpc_clip_from[s] : kit_start[s], length = clips ? tv_samples[s] : kit_end[s] - kit_start[s];
    lpc_start(&v);
    for (uint32_t pos = 0; (pos >> 16) + 1 < length && n < cap; pos += time_step) {
      uint32_t at = backwards ? length - 1 - (pos >> 16) : pos >> 16;
      int32_t x = lpc_next(&v, lpc_frames, LPC_FRAMES, from + at, synth_step, pitch_q16);
      if (x > peak) peak = x;
      if (-x > peak) peak = -x;
      if (x > 32767 || x < -32767) {
        clipped++;
        x = x > 0 ? 32767 : -32767;
      }
      out[n++] = (int16_t)x;
    }
    n += OUTPUT_RATE / 4;
  }

  FILE *f = fopen(argv[1], "wb");
  if (!f) {
    perror(argv[1]);
    return 1;
  }
  fwrite("RIFF", 1, 4, f);
  put32(f, (uint32_t)(36 + n * 2));
  fwrite("WAVEfmt ", 1, 8, f);
  put32(f, 16);
  put16(f, 1);
  put16(f, 1);
  put32(f, OUTPUT_RATE);
  put32(f, OUTPUT_RATE * 2);
  put16(f, 2);
  put16(f, 16);
  fwrite("data", 1, 4, f);
  put32(f, (uint32_t)(n * 2));
  fwrite(out, 2, n, f);
  fclose(f);
  printf("%s: %.1fs, peak %d of 32767, %ld samples clipped\n", argv[1], (double)n / OUTPUT_RATE, (int)peak, clipped);
  return 0;
}
