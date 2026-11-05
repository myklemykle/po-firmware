/* Button and audio test: the 16 numbered keys play DTMF tones through the codec.
 *
 * At boot it beeps once to prove the audio path. The LCD shows the last key pressed, and that
 * key's LED lights while it's held. If something fails it stops and shows a code:
 *   910      HFXO crystal didn't start (no sound without it)
 *   901-9xx  codec write failed at step N of the setup list, or 900 reading its ID
 *
 * Codec setup follows the stock firmware's I2C traffic captured at
 * https://hackingthepo.weebly.com/.
 */
#include "board.h"
#include "sine_table.h"

/* MCLK / 512. The USART can't make 48kHz: CLKDIV drops the fractional bits it would need. */
#define SAMPLE_RATE 46875
#define HFXO_HZ 48000000UL

#define CODEC_I2C_ADDR 0x94
#define CODEC_REG_ID 0x01

/* Keys pull low when pressed: PC14 is their common line. */
static const pin_t key_common = { PC, 14 };
static const pin_t keys[16] = {
  {PC, 2}, {PD, 15}, {PE, 0}, {PC, 7},
  {PC, 3}, {PB, 11}, {PD, 8}, {PC, 10},
  {PC, 4}, {PD, 13}, {PB, 10}, {PC, 8},
  {PC, 5}, {PB, 12}, {PB, 9}, {PC, 6},
};

static const pin_t codec_reset = { PC, 13 }; /* also enables its 2.5V LDO */
static const pin_t i2c_sda = { PD, 6 }, i2c_scl = { PD, 7 };
static const pin_t i2s_tx = { PD, 0 }, i2s_rx = { PD, 1 }, i2s_clk = { PD, 2 }, i2s_ws = { PD, 3 };
static const pin_t mclk = { PE, 2 };

/* Keys are laid out 4x4 like a DTMF keypad. */
static const uint16_t dtmf_low[4] = { 697, 770, 852, 941 };
static const uint16_t dtmf_high[4] = { 1209, 1336, 1477, 1633 };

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
  { 0x20, 0xf0 }, /* master volume A, -6dB */
  { 0x21, 0xf0 }, /* master volume B, -6dB */
  { 0x27, 0x04 }, /* limiter thresholds 0dB */
  { 0x0f, 0x02 }, /* headphone and speaker unmuted, speaker mono */
  { 0x1f, 0x8f }, /* treble 0dB, bass -10.5dB */
  { 0x1e, 0x06 }, /* beep off, tone control off */
  { 0x04, 0x0a }, /* headphone and speaker on */
  { 0x0f, 0x02 },
};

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

static void keys_init(void)
{
  pin_low(key_common);
  pin_mode(key_common, MODE_PUSHPULL);
  for (int i = 0; i < 16; i++) {
    pin_high(keys[i]); /* with INPUTPULL, a high output register selects pull-up */
    pin_mode(keys[i], MODE_INPUT_PULL);
  }
}

/* Lowest numbered key held, or -1. */
static int keys_read(void)
{
  for (int i = 0; i < 16; i++) {
    if (!pin_read(keys[i])) {
      return i;
    }
  }
  return -1;
}

static inline uint32_t phase_step(uint32_t hz)
{
  return (uint32_t)(((uint64_t)hz << 32) / SAMPLE_RATE);
}

/* Audio runs in the USART TX interrupt: at 16 bits per frame the buffer only lasts about 10us,
 * too short to share a loop with key scanning or LCD updates. Underruns glitch the I2S clocks,
 * which seems to silence the codec. */
static volatile uint32_t low_step, high_step;
static volatile int gate;

void USART1_TX_IRQHandler(void)
{
  static uint32_t low_phase, high_phase;
  static int32_t envelope; /* 0-256, ramps to avoid clicks */
  static int16_t sample;
  static int right;

  USART1->TXDOUBLE = (uint16_t)sample;
  right = !right;
  if (right) {
    return; /* the same sample goes to both channels */
  }
  if (gate && envelope < 256) {
    envelope++;
  } else if (!gate && envelope > 0) {
    envelope--;
  }
  int32_t mix = (sine_table[low_phase >> 24] + sine_table[high_phase >> 24]) / 4;
  sample = (int16_t)(mix * envelope / 256);
  low_phase += low_step;
  high_phase += high_step;
}

static void audio_start(void)
{
  USART1->IEN = USART_IEN_TXBL;
  NVIC_EnableIRQ(USART1_TX_IRQn);
}

static void play(uint32_t low_hz, uint32_t high_hz)
{
  low_step = phase_step(low_hz);
  high_step = phase_step(high_hz);
  gate = 1;
}

static void beep(void)
{
  play(1000, 1000);
  delay_us(250000);
  gate = 0;
}

int main(void)
{
  int held = -1;

  board_init();
  lcd_init();
  lcd_show(0);
  keys_init();
  clock_init();
  mclk_init();
  i2s_init();
  audio_start();
  i2c_init();
  codec_init();
  beep();

  for (;;) {
    int key = keys_read();
    if (key != held) {
      held = key;
      if (held >= 0) {
        play(dtmf_low[held / 4], dtmf_high[held % 4]);
        lcd_show(held + 1);
      } else {
        gate = 0;
      }
    }
    /* About 1ms per scan, with a 10% LED pulse. */
    if (held >= 0) {
      led_on(held);
      delay_us(100);
      led_off(held);
      delay_us(900);
    } else {
      delay_us(1000);
    }
  }
}
