/* Pocket Operator audio: codec setup, volume and output switching, sample output. */
#ifndef AUDIO_H
#define AUDIO_H

#include "board.h"

/* MCLK / 512. The USART can't make 48kHz: CLKDIV drops the fractional bits it would need. */
#define SAMPLE_RATE 46875

void audio_init(void);

/* Before deep sleep: silence, hold the codec in reset, which also turns off its regulator. */
void audio_sleep(void);

/* After deep sleep, which stops the crystal: restart it and the codec, then audio resumes. */
void audio_wake(void);
void audio_set_volume(int step); /* 0-15, TE's steps 1-16 */
int audio_volume(void);
void audio_poll_plug(void); /* follows both jacks; call about once per ms */
int audio_line_in_plugged(void); /* something's in the line-in jack */
uint32_t audio_phase_step(uint32_t hz); /* for a 32-bit phase accumulator */

struct audio_in_stats {
  uint32_t frames, windows;
  int16_t lo[2], hi[2]; /* each line-in channel's range over the last quarter second */
  uint32_t pulses, pulse_gap; /* sync pulses on the left channel, and the last gap in samples */
  uint32_t sense, pf_model; /* line-in sense (PF1) as last read, and PF's pin modes */
  uint32_t late_renders; /* output halves that came round again before they were rendered */
};
extern volatile struct audio_in_stats audio_in_stats;
extern volatile uint32_t audio_codec_mailbox;

/* Sync in: called from the audio interrupt at each pulse's leading edge on the left channel, with
 * the time in samples (SAMPLE_RATE) since audio started. The program may define it. */
void audio_sync_pulse(uint32_t at);

/* Line in heard at line out, mixed with the program's sound, while something's in the jack. */
enum {
  AUDIO_THRU_OFF,    /* not at all: line in is sync only */
  AUDIO_THRU_STEREO, /* both channels, each to its own */
  AUDIO_THRU_RIGHT,  /* the right, sound beside sync on the left, to both */
};
void audio_set_thru(int how);

/* Line out's left carries sync pulses instead of sound, and the right everything else; the left
 * stays at full level whatever the volume. Talks to the codec: not from an interrupt. */
void audio_set_sync_out(int on);

/* Tone control for one output: bass and treble in 1.5dB steps, -7 (-10.5dB) to 8 (+12dB), and
 * their corners, 0-3 for 50, 100, 200 or 250Hz and for 5, 7, 10 or 15kHz. Both gains 0 turns tone
 * control off. Not from an interrupt. */
enum { AUDIO_SPEAKER, AUDIO_LINE_OUT };
void audio_set_tone(int output, int bass, int treble, int bass_corner, int treble_corner);

/* The codec's automatic level control on line in's channels, while something's in the jack.
 * Not from an interrupt. */
enum { AUDIO_ALC_LEFT = 1, AUDIO_ALC_RIGHT = 2 };
void audio_set_alc(int channels);

/* A sync pulse on line out's left, starting with the next block rendered, which is where sounds
 * started now begin too. Only while audio_set_sync_out is on. */
void audio_send_sync_pulse(void);

/* The program supplies one of these, called from PendSV: audio_render per sample, or
 * audio_render_block for a block of AUDIO_BLOCK samples at once, which saves per-sample overhead. */
#define AUDIO_BLOCK 64 /* samples: 1.4ms */
int16_t audio_render(void);
void audio_render_block(int16_t *out, int n);

/* Interrupt priorities: the I2S DMA, the LED scan's timed pulses, then audio_render in batches,
 * then anything an app adds, such as a step clock. Anything audio_render shares with lower
 * levels or the main loop needs masking there. */
#define AUDIO_RENDER_PRIORITY 2
#define APP_IRQ_PRIORITY 3

#endif
