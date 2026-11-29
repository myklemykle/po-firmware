/* Codec, I2S and clocks for Pocket Operator audio.
 *
 * If something fails it stops and shows a code on the LCD:
 *   910      HFXO crystal didn't start (no sound without it)
 *   950      codec write failed after setup
 *   901-9xx  codec write failed at step N of the setup list, or 900 reading its ID
 *
 * Codec setup follows the stock firmware's I2C traffic captured at
 * https://hackingthepo.weebly.com/.
 */
#include "audio.h"

#define HFXO_HZ 48000000UL

#define CODEC_I2C_ADDR 0x94
#define CODEC_REG_ID 0x01

static const pin_t line_out_sense = { PC, 15 }; /* also the SWO pin, which nothing here enables */

static const pin_t codec_reset = { PC, 13 }; /* also enables its 2.5V LDO */
static const pin_t i2c_sda = { PD, 6 }, i2c_scl = { PD, 7 };
static const pin_t i2s_tx = { PD, 0 }, i2s_rx = { PD, 1 }, i2s_clk = { PD, 2 }, i2s_ws = { PD, 3 };
static const pin_t mclk = { PE, 2 };

static const uint8_t codec_setup[][2] = {
  { 0x05, 0xa1 }, /* auto-detect speed, MCLK / 2 */
  { 0x06, 0x27 }, /* slave, I2S, 16-bit */
  { 0x02, 0x00 }, /* everything up, the ADCs' charge pump included (line in: sync left, audio right) */
  { 0x26, 0xf0 }, /* PCM (output) channels swapped, ADCs straight */
  { 0x08, 0x81 }, /* AIN1A to ADCA */
  { 0x09, 0x81 }, /* AIN1B to ADCB */
  { 0x12, 0x00 }, /* ALCA soft ramp off */
  { 0x13, 0x00 }, /* ALCB soft ramp off */
  { 0x16, 0x0c }, /* ADCA volume */
  { 0x17, 0x0c }, /* ADCB volume */
  { 0x27, 0x04 }, /* limiter thresholds 0dB */
  { 0x1e, 0x06 }, /* beep off, tone control off */
};

/* Stock master volume for steps 1-16, which curves differently for each output. */
static const uint8_t speaker_volume[16] = {
  0x38, 0xc4, 0xd8, 0xe8, 0xf0, 0xf4, 0xf8, 0xfc, 0x00, 0x04, 0x08, 0x0c, 0x10, 0x14, 0x16, 0x18
};
static const uint8_t line_out_volume[16] = {
  0x38, 0x9c, 0xb0, 0xc4, 0xd8, 0xe0, 0xe8, 0xf0, 0xf8, 0xfc, 0x00, 0x04, 0x08, 0x0c, 0x10, 0x18
};

#define DEFAULT_VOLUME 8 /* step 9, counting from 0 */
#define UNPLUGGED_VOLUME 4 /* step 5: unplugging line out comes back to it, as stock does */
#define PLUG_DEBOUNCE_MS 50

static int volume = DEFAULT_VOLUME;
static int plugged;
static int line_in_plugged;
static volatile int sync_out;

/* Tone control for each output, AUDIO_SPEAKER and AUDIO_LINE_OUT: gains in the codec's 1.5dB
 * steps, and corners as its codes. Flat by default, which turns the codec's tone control off as
 * the stock firmware leaves it. */
static int8_t tone_bass[2], tone_treble[2];
static uint8_t tone_bass_corner[2] = { 3, 3 }, tone_treble_corner[2]; /* 250Hz and 5kHz, as stock */
static int alc_channels; /* AUDIO_ALC_LEFT | AUDIO_ALC_RIGHT */

static void dma_keep_running(void);

static void fail(int code)
{
  lcd_show(code);
  for (;;) {
  }
}

/* 48MHz needs flash wait states and a divided clock to the low-energy peripherals (the LCD). */
static void clock_init(void)
{
  CMU->OSCENCMD = CMU_OSCENCMD_HFXOEN;
  for (uint32_t tries = 1000; !(CMU->STATUS & CMU_STATUS_HFXORDY); tries--) {
    if (tries == 0) {
      fail(910);
    }
    delay_us(1000);
  }
  MSC->READCTRL = (MSC->READCTRL & ~_MSC_READCTRL_MODE_MASK) | MSC_READCTRL_MODE_WS2;
  CMU->CTRL |= CMU_CTRL_HFLE;
  CMU->HFCORECLKDIV = (CMU->HFCORECLKDIV & ~_CMU_HFCORECLKDIV_HFCORECLKLEDIV_MASK)
                      | CMU_HFCORECLKDIV_HFCORECLKLEDIV_DIV2;
  CMU->CMD = CMU_CMD_HFCLKSEL_HFXO;
  cpu_mhz = HFXO_HZ / 1000000;
}

/* 24MHz MCLK: TIMER3 CC2 on PE2, half of 48MHz. */
static void mclk_init(void)
{
  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_TIMER3;
  pin_mode(mclk, MODE_PUSHPULL);
  TIMER3->TOP = 1;
  TIMER3->CC[2].CCV = 1;
  TIMER3->CC[2].CTRL = TIMER_CC_CTRL_MODE_PWM;
  TIMER3->ROUTE = TIMER_ROUTE_CC2PEN | TIMER_ROUTE_LOCATION_LOC1;
  TIMER3->CMD = TIMER_CMD_START;
}

/* 16-bit stereo I2S on USART1, location 1. */
static void i2s_init(void)
{
  uint32_t bit_clock = SAMPLE_RATE * 32;

  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_USART1;
  pin_mode(i2s_tx, MODE_PUSHPULL);
  pin_mode(i2s_clk, MODE_PUSHPULL);
  pin_mode(i2s_ws, MODE_PUSHPULL);
  pin_mode(i2s_rx, MODE_INPUT);

  USART1->CTRL = USART_CTRL_SYNC | USART_CTRL_MSBF | USART_CTRL_AUTOCS;
  USART1->FRAME = USART_FRAME_DATABITS_SIXTEEN | USART_FRAME_STOPBITS_DEFAULT
                  | USART_FRAME_PARITY_DEFAULT;
  /* CLKDIV = 256 * (fHFPER / (2 * baud) - 1) */
  USART1->CLKDIV = (uint32_t)(256ULL * HFXO_HZ / (2 * bit_clock)) - 256;
  USART1->I2SCTRL = USART_I2SCTRL_FORMAT_W16D16 | USART_I2SCTRL_JUSTIFY_LEFT
                    | USART_I2SCTRL_DELAY | USART_I2SCTRL_EN;
  USART1->ROUTE = USART_ROUTE_TXPEN | USART_ROUTE_RXPEN | USART_ROUTE_CSPEN | USART_ROUTE_CLKPEN
                  | USART_ROUTE_LOCATION_LOC1;
  USART1->CMD = USART_CMD_MASTEREN | USART_CMD_TXEN | USART_CMD_RXEN;
}

/* Send a stop and report failure. */
static int i2c_abort(void)
{
  I2C0->CMD = I2C_CMD_STOP;
  return -1;
}

/* Wait for the next byte's ACK. Returns 0 on ACK. */
static int i2c_wait_ack(void)
{
  for (uint32_t t = 0; t < 100000; t++) {
    uint32_t flags = I2C0->IF;
    if (flags & I2C_IF_ACK) {
      I2C0->IFC = I2C_IF_ACK;
      return 0;
    }
    if (flags & (I2C_IF_NACK | I2C_IF_BUSERR | I2C_IF_ARBLOST)) {
      break;
    }
  }
  return i2c_abort();
}

static void i2c_wait_stop(void)
{
  for (uint32_t t = 0; t < 100000 && !(I2C0->IF & I2C_IF_MSTOP); t++) {
  }
  I2C0->IFC = I2C_IF_MSTOP;
}

static void i2c_init(void)
{
  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_I2C0;
  pin_high(i2c_sda);
  pin_high(i2c_scl);
  pin_mode(i2c_sda, MODE_WIREDAND_PULLUP);
  pin_mode(i2c_scl, MODE_WIREDAND_PULLUP);
  I2C0->ROUTE = I2C_ROUTE_SDAPEN | I2C_ROUTE_SCLPEN | I2C_ROUTE_LOCATION_LOC1;
  /* 100kHz = fHFPER / (8 * (CLKDIV + 1) + 8) */
  I2C0->CLKDIV = 58;
  I2C0->CTRL = I2C_CTRL_EN;
  I2C0->CMD = I2C_CMD_ABORT;
}

static int codec_write(uint8_t reg, uint8_t value)
{
  I2C0->IFC = _I2C_IFC_MASK;
  I2C0->CMD = I2C_CMD_START;
  I2C0->TXDATA = CODEC_I2C_ADDR;
  if (i2c_wait_ack()) {
    return -1;
  }
  I2C0->TXDATA = reg;
  if (i2c_wait_ack()) {
    return -1;
  }
  I2C0->TXDATA = value;
  if (i2c_wait_ack()) {
    return -1;
  }
  I2C0->CMD = I2C_CMD_STOP;
  i2c_wait_stop();
  return 0;
}

static int codec_read(uint8_t reg)
{
  I2C0->IFC = _I2C_IFC_MASK;
  I2C0->CMD = I2C_CMD_START;
  I2C0->TXDATA = CODEC_I2C_ADDR;
  if (i2c_wait_ack()) {
    return -1;
  }
  I2C0->TXDATA = reg;
  if (i2c_wait_ack()) {
    return -1;
  }
  I2C0->CMD = I2C_CMD_START;
  I2C0->TXDATA = CODEC_I2C_ADDR | 1;
  if (i2c_wait_ack()) {
    return -1;
  }
  for (uint32_t t = 0; t < 100000; t++) {
    if (I2C0->STATUS & I2C_STATUS_RXDATAV) {
      int value = I2C0->RXDATA;
      I2C0->CMD = I2C_CMD_NACK;
      I2C0->CMD = I2C_CMD_STOP;
      i2c_wait_stop();
      return value;
    }
  }
  return i2c_abort();
}

static void codec_init(void)
{
  pin_low(codec_reset);
  pin_mode(codec_reset, MODE_PUSHPULL);
  delay_us(1000);
  pin_high(codec_reset);
  delay_us(10000);

  /* The first access is always NAKed, per the captured stock traffic. */
  codec_write(0x00, 0x00);
  delay_us(100);
  if (codec_read(CODEC_REG_ID) < 0) {
    fail(900);
  }
  for (unsigned i = 0; i < sizeof(codec_setup) / sizeof(codec_setup[0]); i++) {
    if (codec_write(codec_setup[i][0], codec_setup[i][1])) {
      fail(901 + i);
    }
  }
}

static void codec_set(uint8_t reg, uint8_t value)
{
  if (codec_write(reg, value)) {
    fail(950);
  }
}

/* Both channels at the volume, except that sending sync, B (the jack's left, which carries it)
 * stays at 0dB so that the pulses reach what follows at any volume, as the stock firmware does. */
static void codec_set_volume(void)
{
  uint8_t value = plugged ? line_out_volume[volume] : speaker_volume[volume];
  codec_set(0x20, value);
  codec_set(0x21, sync_out && plugged ? 0x00 : value);
}

/* The codec's bass and treble shelves for the output in use: register 0x1f has treble then bass,
 * 0 for +12dB down to 15 for -10.5dB, 8 flat; 0x1e has the treble corner (5, 7, 10 or 15kHz) in
 * bits 4-3, the bass corner (50, 100, 200 or 250Hz) in bits 2-1, and tone control on in bit 0. */
static void codec_set_tone(void)
{
  int out = plugged ? AUDIO_LINE_OUT : AUDIO_SPEAKER;
  int on = tone_bass[out] || tone_treble[out];
  codec_set(0x1f, (uint8_t)((8 - tone_treble[out]) << 4 | (8 - tone_bass[out])));
  codec_set(0x1e, (uint8_t)(tone_treble_corner[out] << 3 | tone_bass_corner[out] << 1 | on));
}

/* The ALC on line in, as the stock firmware sets it for each sync mode: its gain rides between
 * -30dB and -3dB below full scale. Register 0x2a has B's enable in bit 7, A's in bit 6, and the
 * attack (fastest, 0) below. Only with something in the jack. */
static void codec_set_alc(void)
{
  int on = line_in_plugged ? alc_channels : 0;
  if (on) {
    codec_set(0x2c, 0x3c);
  }
  codec_set(0x2a, (uint8_t)((on & AUDIO_ALC_RIGHT ? 0x80 : 0) | (on & AUDIO_ALC_LEFT ? 0x40 : 0)));
}

/* TE's output settings, from the captured stock traffic. The stock firmware leaves line out
 * muted until playback starts; these tones can start any time, so unmute now. */
static void codec_set_output(void)
{
  if (plugged) {
    codec_set_volume();
    codec_set(0x04, 0xaa); /* headphone and speaker on */
    codec_set(0x0f, 0xf2); /* muted */
    codec_set(0x04, 0xaf); /* headphone on, speaker off */
    codec_set(0x28, 0x3f); /* limiter off */
    codec_set_tone();      /* stock writes treble 0dB, bass +12dB here, with tone control off */
    codec_set(0x0f, 0x02); /* unmuted */
  } else {
    codec_set(0x04, 0xff); /* headphone and speaker off */
    codec_set_volume();
    codec_set(0x27, 0x04); /* limiter thresholds 0dB */
    codec_set(0x0f, 0xf2); /* muted */
    codec_set_tone();      /* stock: treble 0dB, bass -10.5dB, tone control off */
    codec_set(0x04, 0xfa); /* headphone off, speaker on */
    codec_set(0x0f, 0xc2); /* speaker unmuted */
  }
  codec_set_alc();
}

void audio_set_tone(int output, int bass, int treble, int bass_corner, int treble_corner)
{
  output = output ? AUDIO_LINE_OUT : AUDIO_SPEAKER;
  tone_bass[output] = (int8_t)(bass < -7 ? -7 : (bass > 8 ? 8 : bass));
  tone_treble[output] = (int8_t)(treble < -7 ? -7 : (treble > 8 ? 8 : treble));
  tone_bass_corner[output] = (uint8_t)(bass_corner & 3);
  tone_treble_corner[output] = (uint8_t)(treble_corner & 3);
  if (output == (plugged ? AUDIO_LINE_OUT : AUDIO_SPEAKER)) {
    codec_set_tone();
  }
}

void audio_set_alc(int channels)
{
  if (channels != alc_channels) {
    alc_channels = channels;
    codec_set_alc();
  }
}

void audio_set_volume(int step)
{
  if (step != volume) {
    volume = step;
    codec_set_volume();
  }
}

int audio_volume(void)
{
  return volume;
}

/* Codec registers for a debugger to try out: write (1 << 31) | reg << 8 to read one, and also
 * (1 << 30) | value to write it first. Answered with (1 << 29) | reg << 8 | what it reads back. */
volatile uint32_t audio_codec_mailbox;

static void poll_codec_mailbox(void)
{
  uint32_t m = audio_codec_mailbox;
  if (m & (1UL << 31)) {
    uint8_t reg = (m >> 8) & 0xff;
    if (m & (1UL << 30)) {
      codec_write(reg, m & 0xff);
    }
    int value = codec_read(reg);
    audio_codec_mailbox = (1UL << 29) | (uint32_t)reg << 8 | (value & 0xff);
  }
}

static const pin_t line_in_sense = { PF, 1 }; /* also SWDIO */

int audio_line_in_plugged(void)
{
  return line_in_plugged;
}

void audio_poll_plug(void)
{
  dma_keep_running();
  poll_codec_mailbox();
  /* PF1 is SWDIO too, and left disabled so the debugger keeps it. Every 100ms, make it an input
   * just long enough to read, then give it back. */
  static int sense_ms;
  if (++sense_ms >= 100) {
    sense_ms = 0;
    __disable_irq();
    uint32_t model = GPIO->P[PF].MODEL;
    GPIO->P[PF].MODEL = (model & ~_GPIO_P_MODEL_MODE1_MASK) | GPIO_P_MODEL_MODE1_INPUT;
    __NOP(); __NOP(); __NOP(); __NOP();
    int sense = pin_read(line_in_sense);
    GPIO->P[PF].MODEL = model;
    __enable_irq();
    if (sense == (int)audio_in_stats.sense && sense != line_in_plugged) {
      line_in_plugged = sense; /* the same twice running */
      codec_set_alc();
    }
    audio_in_stats.sense = sense;
    audio_in_stats.pf_model = model;
  }
  static int ms;

  if (pin_read(line_out_sense) != plugged) {
    if (++ms >= PLUG_DEBOUNCE_MS) {
      plugged = !plugged;
      ms = 0;
      if (!plugged) {
        volume = UNPLUGGED_VOLUME; /* so whatever goes in next doesn't start at line out's level */
      }
      codec_set_output();
    }
  } else {
    ms = 0;
  }
}

uint32_t audio_phase_step(uint32_t hz)
{
  return (uint32_t)(((uint64_t)hz << 32) / SAMPLE_RATE);
}

/* I2S both ways by DMA, each a ping-pong between two halves of a buffer: while the DMA works
 * through one half, the other is rendered (out) or read (in), so the CPU hears from audio once
 * per BLOCK frames rather than per sample. Underruns glitch the I2S clocks, which seems to silence
 * the codec; the DMA never stops for long enough. */
#define BLOCK AUDIO_BLOCK /* frames */
#define DMA_OUT 0
#define DMA_IN 1

/* The control blocks: 16 primary then 16 alternate, aligned to their size as the PL230 wants. */
static DMA_DESCRIPTOR_TypeDef dma_blocks[32] __attribute__((aligned(512)));
static int16_t out_buffer[2][BLOCK * 2]; /* each half: left, right, left, right... */
static int16_t in_buffer[2][BLOCK * 2];
static volatile int16_t *render_into; /* the half PendSV fills next, or 0 when it's done */
volatile uint32_t audio_restarts; /* times the DMA had stopped and was started again */

static uint32_t dma_ctrl(int out)
{
  return (out ? DMA_CTRL_DST_INC_NONE | DMA_CTRL_SRC_INC_HALFWORD
              : DMA_CTRL_DST_INC_HALFWORD | DMA_CTRL_SRC_INC_NONE)
         | DMA_CTRL_DST_SIZE_HALFWORD | DMA_CTRL_SRC_SIZE_HALFWORD | DMA_CTRL_R_POWER_1
         | ((BLOCK * 2 - 1) << _DMA_CTRL_N_MINUS_1_SHIFT) | DMA_CTRL_CYCLE_CTRL_PINGPONG;
}

/* Point a control block at its half again; the end addresses are its last halfword. */
static void dma_arm(int ch, int alt)
{
  DMA_DESCRIPTOR_TypeDef *d = &dma_blocks[ch + (alt ? 16 : 0)];
  if (ch == DMA_OUT) {
    d->SRCEND = &out_buffer[alt][BLOCK * 2 - 1];
    d->DSTEND = (void *)&USART1->TXDOUBLE;
  } else {
    d->SRCEND = (void *)&USART1->RXDOUBLE;
    d->DSTEND = &in_buffer[alt][BLOCK * 2 - 1];
  }
  d->CTRL = dma_ctrl(ch == DMA_OUT);
}

/* Line in, measured for a debugger (or the Pocket Integrator's poread) to look at. */
volatile struct audio_in_stats audio_in_stats;

/* Sync pulses: a square pulse of a few ms, which this input (AC-coupled) shows as a jump to
 * near full scale that falls back below zero when the pulse ends. Arm low, fire high. */
#define SYNC_HIGH 8000
#define SYNC_LOW 2000

__attribute__((weak)) void audio_sync_pulse(uint32_t at)
{
  (void)at;
}

/* Line in on its way to line out: blocks as they arrive, which PendSV takes a couple behind. Both
 * DMA channels run off the one I2S clock, so the gap between them holds. */
#define THRU_BLOCKS 4
static int16_t thru[THRU_BLOCKS][BLOCK * 2];
static volatile uint32_t thru_written; /* blocks, since boot */
static volatile int thru_how, sync_pulse_wanted;

void audio_set_thru(int how)
{
  thru_how = how;
}

void audio_set_sync_out(int on)
{
  if (on != sync_out) {
    sync_out = on;
    codec_set_volume();
  }
}

void audio_send_sync_pulse(void)
{
  sync_pulse_wanted = 1;
}

/* A block of line in: sync on the left, audio on the right (or stereo audio, in SY0 and SY1). */
static void line_in(const int16_t *frames)
{
  static uint32_t now, last, windowed;
  static int armed;
  static int16_t lo[2], hi[2];

  int16_t *keep = thru[thru_written % THRU_BLOCKS];
  for (int i = 0; i < BLOCK * 2; i++) {
    keep[i] = frames[i];
  }
  thru_written++;

  for (int i = 0; i < BLOCK; i++, now++) {
    for (int c = 0; c < 2; c++) {
      int16_t s = frames[2 * i + c];
      if (s < lo[c]) lo[c] = s;
      if (s > hi[c]) hi[c] = s;
    }
    int16_t sync = frames[2 * i];
    if (armed && sync > SYNC_HIGH) {
      armed = 0;
      audio_in_stats.pulses++;
      audio_in_stats.pulse_gap = now - last;
      last = now;
      audio_sync_pulse(now);
    } else if (!armed && sync < SYNC_LOW) {
      armed = 1;
    }
  }
  audio_in_stats.frames += BLOCK;
  if ((windowed += BLOCK) >= SAMPLE_RATE / 4) { /* a quarter second */
    windowed = 0;
    for (int c = 0; c < 2; c++) {
      audio_in_stats.lo[c] = lo[c];
      audio_in_stats.hi[c] = hi[c];
      lo[c] = hi[c] = 0;
    }
    audio_in_stats.windows++;
  }
}

/* For a debugger: CPU cycles (48MHz) from a half being ready to render to its rendering
 * starting, and rendering it; the most of each since boot. A half lasts 65536. */
volatile struct {
  uint32_t wait_max, render_max, total_max, over_half;
  uint32_t render_cycles; /* the total, since reset */
} audio_timing;
static uint32_t render_wanted_at;

/* A half finished: re-arm it (the DMA has moved on to the other), then fill or read it. */
void DMA_IRQHandler(void)
{
  uint32_t done = DMA->IF;

  DMA->IFC = done;
  if (done & (1U << DMA_OUT)) {
    int alt = !(DMA->CHALTS & (1U << DMA_OUT)); /* the one it's not on now */
    dma_arm(DMA_OUT, alt);
    if (render_into) {
      audio_in_stats.late_renders++;
    }
    render_into = out_buffer[alt];
    render_wanted_at = DWT->CYCCNT;
    SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
  }
  if (done & (1U << DMA_IN)) {
    int alt = !(DMA->CHALTS & (1U << DMA_IN));
    dma_arm(DMA_IN, alt);
    line_in(in_buffer[alt]);
  }
}

/* Per sample, for programs that render that way. */
__attribute__((weak)) void audio_render_block(int16_t *out, int n)
{
  for (int i = 0; i < n; i++) {
    out[i] = audio_render();
  }
}

/* Line out's left is each frame's first sample, as line in's is, register 0x26's swap and all:
 * heard from a stock PO-33 in SY4, which played our pulses while they went second. */
#define OUT_LEFT 0
#define OUT_RIGHT 1
#define SYNC_PULSE_SAMPLES (SAMPLE_RATE / 200) /* 5ms, as the Pocket Integrator sends */
#define SYNC_PULSE_LEVEL 32767

static int16_t clip16(int32_t x)
{
  return (int16_t)(x > 32767 ? 32767 : (x < -32768 ? -32768 : x));
}

/* The program's sound on both sides of line out, or just the right beside sync pulses on the
 * left; and line in with it, as audio_set_thru says. */
static void mix_out(volatile int16_t *into, const int16_t *mono)
{
  static uint32_t thru_read;
  static int pulse_left;
  const int16_t *in = 0;

  if (thru_how != AUDIO_THRU_OFF && line_in_plugged) {
    uint32_t ahead = thru_written - thru_read;
    if (ahead < 1 || ahead > THRU_BLOCKS - 1) {
      thru_read = thru_written - 2; /* started, or slipped: back to two behind */
    }
    in = thru[thru_read++ % THRU_BLOCKS];
  }
  if (sync_pulse_wanted) {
    sync_pulse_wanted = 0;
    pulse_left = sync_out ? SYNC_PULSE_SAMPLES : 0;
  }
  for (int i = 0; i < BLOCK; i++) {
    int32_t left = mono[i], right = mono[i];
    if (in) {
      int32_t in_right = in[2 * i + 1];
      left += thru_how == AUDIO_THRU_STEREO ? in[2 * i] : in_right;
      right += in_right;
    }
    if (sync_out) {
      right = thru_how == AUDIO_THRU_STEREO && in ? (left + right) / 2 : right;
      left = pulse_left > 0 ? SYNC_PULSE_LEVEL : 0;
      pulse_left -= pulse_left > 0;
    }
    into[2 * i + OUT_LEFT] = clip16(left);
    into[2 * i + OUT_RIGHT] = clip16(right);
  }
}

void PendSV_Handler(void)
{
  volatile int16_t *into = render_into;

  if (into) {
    uint32_t start = DWT->CYCCNT, wait = start - render_wanted_at;
    static int16_t mono[BLOCK]; /* static: off the stack, and PendSV never interrupts itself */
    audio_render_block(mono, BLOCK);
    mix_out(into, mono);
    render_into = 0;
    uint32_t took = DWT->CYCCNT - start;
    audio_timing.render_cycles += took;
    audio_timing.wait_max = wait > audio_timing.wait_max ? wait : audio_timing.wait_max;
    audio_timing.render_max = took > audio_timing.render_max ? took : audio_timing.render_max;
    if (wait + took > audio_timing.total_max) {
      audio_timing.total_max = wait + took;
    }
    audio_timing.over_half += took > BLOCK * (HFXO_HZ / SAMPLE_RATE) / 2;
  }
}

static int dma_running;

/* Start both channels from the first half, the input on a left frame so that left stays even. */
static void dma_run(void)
{
  DMA->CHENC = (1U << DMA_OUT) | (1U << DMA_IN);
  DMA->CHALTC = (1U << DMA_OUT) | (1U << DMA_IN);
  for (int ch = 0; ch < 2; ch++) {
    dma_arm(ch, 0);
    dma_arm(ch, 1);
  }
  render_into = 0;
  DMA->IFC = (1U << DMA_OUT) | (1U << DMA_IN);
  NVIC_ClearPendingIRQ(DMA_IRQn);
  /* The USART afresh, as at boot: deep sleep stops its clock mid-stream, and woken it carried on
   * with right channels first about half the time, which put line in's sides the wrong way round. */
  USART1->CMD = USART_CMD_RXDIS | USART_CMD_TXDIS | USART_CMD_MASTERDIS | USART_CMD_CLEARRX
                | USART_CMD_CLEARTX;
  USART1->CMD = USART_CMD_MASTEREN | USART_CMD_TXEN | USART_CMD_RXEN;
  DMA->CHENS = 1U << DMA_OUT;
  /* The USART holds two frames and says whether the first is a right one: drop rights until a
   * left is first, and stop it moving on by starting the DMA before the next read. */
  __disable_irq();
  for (uint32_t t = 0; t < 100000; t++) {
    uint32_t status = USART1->STATUS;
    if (!(status & USART_STATUS_RXDATAV)) {
      continue;
    }
    if (!(status & USART_STATUS_RXDATAVRIGHT)) {
      break;
    }
    (void)USART1->RXDATAX; /* one frame: RXDOUBLE would take both, and leave the order as it was */
  }
  DMA->CHENS = 1U << DMA_IN;
  __enable_irq();
  dma_running = 1;
}

static void dma_start(void)
{
  CMU->HFCORECLKEN0 |= CMU_HFCORECLKEN0_DMA;
  DMA->CONFIG = DMA_CONFIG_EN;
  DMA->CTRLBASE = (uint32_t)dma_blocks;
  DMA->CH[DMA_OUT].CTRL = DMA_CH_CTRL_SOURCESEL_USART1 | DMA_CH_CTRL_SIGSEL_USART1TXBL;
  DMA->CH[DMA_IN].CTRL = DMA_CH_CTRL_SOURCESEL_USART1 | DMA_CH_CTRL_SIGSEL_USART1RXDATAV;
  DMA->CHUSEBURSTC = (1U << DMA_OUT) | (1U << DMA_IN);
  DMA->CHREQMASKC = (1U << DMA_OUT) | (1U << DMA_IN);
  DMA->IEN = (1U << DMA_OUT) | (1U << DMA_IN);
  NVIC_SetPriority(DMA_IRQn, 0);
  dma_run();
  NVIC_EnableIRQ(DMA_IRQn);
}

/* With interrupts off for longer than both halves take (a flash erase is about 20ms), the DMA
 * finishes the second half with nothing re-armed and stops, and I2S with it: start it again. */
static void dma_keep_running(void)
{
  if (dma_running && !(DMA->CHENS & (1U << DMA_OUT))) {
    audio_restarts++;
    dma_run();
  }
}

static void dma_stop(void)
{
  dma_running = 0;
  NVIC_DisableIRQ(DMA_IRQn);
  DMA->CHENC = (1U << DMA_OUT) | (1U << DMA_IN);
}

void audio_sleep(void)
{
  codec_write(0x0f, 0xf2); /* muted, to soften the drop */
  dma_stop();
  pin_low(codec_reset);
}

void audio_wake(void)
{
  clock_init();
  codec_init();
  plugged = pin_read(line_out_sense);
  codec_set_output();
  dma_start();
}

void audio_init(void)
{
  pin_high(line_out_sense);
  pin_mode(line_out_sense, MODE_INPUT_PULL);
  clock_init();
  mclk_init();
  i2s_init();
  NVIC_SetPriority(PendSV_IRQn, AUDIO_RENDER_PRIORITY);
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk; /* for audio_timing */
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  dma_start();
  i2c_init();
  codec_init();
  plugged = pin_read(line_out_sense);
  codec_set_output();
}
