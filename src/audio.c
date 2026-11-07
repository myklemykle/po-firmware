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
  { 0x02, 0x9e }, /* codec up; ADC and PGA stay down */
  { 0x26, 0xf0 }, /* PCM and ADC mix channel swap */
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
#define PLUG_DEBOUNCE_MS 50

static int volume = DEFAULT_VOLUME;
static int plugged;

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
  USART1->ROUTE = USART_ROUTE_TXPEN | USART_ROUTE_CSPEN | USART_ROUTE_CLKPEN
                  | USART_ROUTE_LOCATION_LOC1;
  USART1->CMD = USART_CMD_MASTEREN | USART_CMD_TXEN;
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

static void codec_set_volume(void)
{
  uint8_t value = plugged ? line_out_volume[volume] : speaker_volume[volume];
  codec_set(0x20, value);
  codec_set(0x21, value);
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
    codec_set(0x1f, 0x80); /* treble 0dB, bass +12dB */
    codec_set(0x0f, 0x02); /* unmuted */
  } else {
    codec_set(0x04, 0xff); /* headphone and speaker off */
    codec_set_volume();
    codec_set(0x27, 0x04); /* limiter thresholds 0dB */
    codec_set(0x0f, 0xf2); /* muted */
    codec_set(0x1f, 0x8f); /* treble 0dB, bass -10.5dB */
    codec_set(0x1e, 0x06); /* beep off, tone control off */
    codec_set(0x04, 0xfa); /* headphone off, speaker on */
    codec_set(0x0f, 0xc2); /* speaker unmuted */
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

void audio_poll_plug(void)
{
  static int ms;

  if (pin_read(line_out_sense) != plugged) {
    if (++ms >= PLUG_DEBOUNCE_MS) {
      plugged = !plugged;
      ms = 0;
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

/* The USART TX interrupt feeds I2S: at 16 bits per frame its buffer only lasts about 10us.
 * Underruns glitch the I2S clocks, which seems to silence the codec, so this only hands over
 * samples rendered ahead. Rendering happens in batches in PendSV, below the LED scan, so its
 * cost only has to fit on average rather than within every sample. */
#define RING 64 /* 1.4ms */
#define RING_MASK (RING - 1)
static int16_t ring[RING];
static volatile uint32_t ring_head, ring_tail;

void USART1_TX_IRQHandler(void)
{
  static int16_t sample;
  static int right;

  USART1->TXDOUBLE = (uint16_t)sample;
  right = !right;
  if (!right) {
    uint32_t tail = ring_tail;
    if (tail != ring_head) { /* if it ever runs dry, repeat a sample rather than stall I2S */
      sample = ring[tail];
      ring_tail = tail = (tail + 1) & RING_MASK;
    }
    if (((ring_head - tail) & RING_MASK) < RING / 2) {
      SCB->ICSR = SCB_ICSR_PENDSVSET_Msk;
    }
  }
}

void PendSV_Handler(void)
{
  uint32_t head = ring_head;

  while (((head + 1) & RING_MASK) != ring_tail) {
    ring[head] = audio_render(); /* the same sample goes to both channels */
    ring_head = head = (head + 1) & RING_MASK;
  }
}

void audio_sleep(void)
{
  codec_write(0x0f, 0xf2); /* muted, to soften the drop */
  NVIC_DisableIRQ(USART1_TX_IRQn);
  pin_low(codec_reset);
}

void audio_wake(void)
{
  clock_init();
  codec_init();
  plugged = pin_read(line_out_sense);
  codec_set_output();
  NVIC_EnableIRQ(USART1_TX_IRQn);
}

void audio_init(void)
{
  pin_high(line_out_sense);
  pin_mode(line_out_sense, MODE_INPUT_PULL);
  clock_init();
  mclk_init();
  i2s_init();
  USART1->IEN = USART_IEN_TXBL;
  NVIC_SetPriority(USART1_TX_IRQn, 0);
  NVIC_SetPriority(PendSV_IRQn, AUDIO_RENDER_PRIORITY);
  NVIC_EnableIRQ(USART1_TX_IRQn);
  i2c_init();
  codec_init();
  plugged = pin_read(line_out_sense);
  codec_set_output();
}
