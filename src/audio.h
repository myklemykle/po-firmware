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
void audio_poll_plug(void); /* follows the line-out jack; call about once per ms */
uint32_t audio_phase_step(uint32_t hz); /* for a 32-bit phase accumulator */

/* The program supplies this. It's called from the highest priority interrupt, per sample. */
int16_t audio_render(void);

/* Interrupt priorities: I2S output, the LED scan's timed pulses, then audio_render in batches,
 * then anything an app adds, such as a step clock. Anything audio_render shares with lower
 * levels or the main loop needs masking there. */
#define AUDIO_RENDER_PRIORITY 2
#define APP_IRQ_PRIORITY 3

#endif
