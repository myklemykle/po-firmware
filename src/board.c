#include "board.h"
#include "lcdmap.h"

#ifndef LCD_BOOST
#define LCD_BOOST 0
#define LCD_CONTRAST 27
#endif

#define LF_CRYSTAL_TIMEOUT_MS 3000
#define KEY_PRESS_MS 3 /* a key must read down this long to count as pressed */
#define KEY_RELEASE_MS 30 /* and up this long to count as released: held domes can drop out briefly */

/* Each LED row gets a short pulse: only 47R limits the current, and a row can source 4 LEDs.
 * Pulse lengths set brightness: by level (board.h), close to the stock firmware's 3/16/42us for
 * dim, mid and bright, with steps between for fades. Max is the same drive, only longer. */
static const uint8_t led_us[LED_LEVELS] = { 0, 2, 4, 8, 16, 25, 40, 200 };
#define LED_INLINE_US 4 /* pulses this short end inside the row's first interrupt */
#define LED_ROW_US 250

uint32_t cpu_mhz = 14;
int lf_crystal_ok;
volatile uint8_t led_level[16];

/* row high + column low lights an LED; 47R on each column */
static const pin_t led_rows[4] = { {PC, 0}, {PA, 5}, {PB, 3}, {PB, 15} };
static const pin_t led_cols[4] = { {PB, 1}, {PA, 6}, {PA, 3}, {PA, 1} };

/* Keys pull low when pressed: PC14 is their common line. */
static const pin_t key_common = { PC, 14 };
static const pin_t keys[23] = {
  {PC, 2}, {PD, 15}, {PE, 0}, {PC, 7},
  {PC, 3}, {PB, 11}, {PD, 8}, {PC, 10},
  {PC, 4}, {PD, 13}, {PB, 10}, {PC, 8},
  {PC, 5}, {PB, 12}, {PB, 9}, {PC, 6},
  {PC, 1}, {PD, 14}, {PE, 1}, /* sound, pattern, bpm */
  {PC, 12}, {PC, 11}, {PC, 9}, {PE, 3}, /* solo, FX, play, write */
};

static volatile uint32_t *const lcd_data_low[4] = {
  &LCD->SEGD0L, &LCD->SEGD1L, &LCD->SEGD2L, &LCD->SEGD3L
};
static volatile uint32_t *const lcd_data_high[4] = {
  &LCD->SEGD0H, &LCD->SEGD1H, &LCD->SEGD2H, &LCD->SEGD3H
};
static uint32_t lcd_frame_low[4], lcd_frame_high[4];

/* A-G bits for 0-9 */
static const uint8_t digit_font[10] = {
  0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f
};

void pin_mode(pin_t p, uint32_t mode)
{
  uint32_t shift = (p.pin & 7) * 4;
  volatile uint32_t *reg = (p.pin < 8) ? &GPIO->P[p.port].MODEL : &GPIO->P[p.port].MODEH;
  *reg = (*reg & ~(0xfUL << shift)) | (mode << shift);
}

void delay_us(uint32_t us)
{
  uint32_t start = SysTick->VAL;
  uint32_t ticks = us * cpu_mhz;
  while (((start - SysTick->VAL) & SysTick_LOAD_RELOAD_Msk) < ticks) {
  }
}

void led_on(int led)
{
  pin_high(led_rows[led / 4]);
  pin_low(led_cols[led % 4]);
}

void led_off(int led)
{
  pin_high(led_cols[led % 4]);
  pin_low(led_rows[led / 4]);
}

void board_init(void)
{
  SysTick->LOAD = SysTick_LOAD_RELOAD_Msk;
  SysTick->VAL = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_GPIO;
  for (int i = 0; i < 4; i++) {
    pin_low(led_rows[i]);
    pin_high(led_cols[i]);
    pin_mode(led_rows[i], MODE_PUSHPULL);
    pin_mode(led_cols[i], MODE_PUSHPULL);
  }
}

void led_scan_start(void)
{
  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_TIMER1;
  TIMER1->TOP = LED_ROW_US * cpu_mhz;
  TIMER1->IEN = TIMER_IEN_OF;
  NVIC_SetPriority(TIMER1_IRQn, 1); /* above audio rendering, which runs long; pulses are 2us */
  NVIC_EnableIRQ(TIMER1_IRQn);
  TIMER1->CMD = TIMER_CMD_START;
}

/* Weakly, at 1mA: the PI can still be driving SWCLK low after a debug session, and the two shouldn't fight hard. (0.5mA
 * was bright enough to see, but too weak for the PI to read through the LED on pad 6.)
 *
 * Pulsed at 1kHz, half the time, from the LED scan (TIMER1_IRQHandler): the Pocket
 * Integrator watches this pin for rising edges and decides the PO has stopped when they stop coming, so a steadily lit LED
 * reads as stopped after one bar. */
static const pin_t swclk = { PF, 0 };
static volatile int play_led_pulsing;

void play_led(int on)
{
  if (on) {
    GPIO->P[PF].CTRL = (GPIO->P[PF].CTRL & ~_GPIO_P_CTRL_DRIVEMODE_MASK) | GPIO_P_CTRL_DRIVEMODE_LOW;
    pin_low(swclk);
    pin_mode(swclk, GPIO_P_MODEL_MODE0_PUSHPULLDRIVE);
    GPIO->ROUTE &= ~GPIO_ROUTE_SWCLKPEN;
    play_led_pulsing = 1;
  } else {
    play_led_pulsing = 0;
    pin_mode(swclk, GPIO_P_MODEL_MODE0_DISABLED);
    pin_low(swclk);
    GPIO->ROUTE |= GPIO_ROUTE_SWCLKPEN;
  }
}

void led_scan_stop(void)
{
  NVIC_DisableIRQ(TIMER1_IRQn);
  TIMER1->CMD = TIMER_CMD_STOP;
  TIMER1->IFC = TIMER_IFC_OF;
  for (int i = 0; i < 4; i++) {
    pin_low(led_rows[i]);
    pin_high(led_cols[i]);
  }
}

/* Interrupts can delay this past the new period, and the counter would then run all the way
 * around, leaving the row stuck for over a millisecond. Expire it instead. */
static void led_timer_next(uint32_t us)
{
  uint32_t ticks = us * cpu_mhz;

  TIMER1->TOP = ticks;
  if (TIMER1->CNT >= ticks) {
    TIMER1->CNT = ticks - 1;
  }
}

/* For a debugger: the scan's own cost, in CPU cycles (DWT, once audio has started it), and how
 * many interrupts that took. Entry and exit add about 24 cycles each that this doesn't see. */
volatile struct {
  uint32_t cycles, calls;
} led_timing;

static void led_scan_step(void);

void TIMER1_IRQHandler(void)
{
  uint32_t start = DWT->CYCCNT;
  led_scan_step();
  led_timing.cycles += DWT->CYCCNT - start;
  led_timing.calls++;
}

/* This row's lit columns whose pulses end by `us`, off. Returns the next end after it, or 0. */
static uint32_t led_cols_end(const uint8_t *ends, uint32_t us)
{
  uint32_t next = 0;

  for (int col = 0; col < 4; col++) {
    if (!ends[col]) {
      continue;
    }
    if (ends[col] <= us) {
      pin_high(led_cols[col]);
    } else if (!next || ends[col] < next) {
      next = ends[col];
    }
  }
  return next;
}

/* A row at a time: its lit columns start together and end by brightness, with an interrupt for
 * each distinct end past the first few microseconds, and one to start the next row. So a dark
 * or dim row takes one interrupt. */
static void led_scan_step(void)
{
  static int row, in_row;
  static uint32_t at; /* microseconds into the row */
  static uint8_t ends[4];
  uint32_t next;

  TIMER1->IFC = TIMER_IFC_OF;
  if (!in_row) {
    row = (row + 1) & 3;
    if (play_led_pulsing) {
      if (row < 2) {
        pin_high(swclk);
      } else {
        pin_low(swclk);
      }
    }
    uint32_t lit = 0, inline_us = 0;
    for (int col = 0; col < 4; col++) {
      uint8_t level = led_level[row * 4 + col];
      ends[col] = led_us[level < LED_LEVELS ? level : LED_LEVELS - 1];
      if (ends[col]) {
        lit = 1;
        pin_low(led_cols[col]);
        if (ends[col] <= LED_INLINE_US && ends[col] > inline_us) {
          inline_us = ends[col];
        }
      }
    }
    if (!lit) {
      led_timer_next(LED_ROW_US);
      return;
    }
    /* Short pulses are too short for their own interrupt, and mustn't be stretched by audio.
     * This masks interrupts for less than one I2S frame, so audio can't underrun. */
    __disable_irq();
    pin_high(led_rows[row]);
    if (inline_us) {
      delay_us(inline_us);
    }
    at = inline_us;
    next = led_cols_end(ends, at);
    __enable_irq();
  } else {
    next = led_cols_end(ends, at);
  }
  if (next) {
    led_timer_next(next - at);
    at = next;
    in_row = 1;
  } else {
    pin_low(led_rows[row]);
    led_timer_next(LED_ROW_US - at);
    in_row = 0;
  }
}

void keys_init(void)
{
  pin_low(key_common);
  pin_mode(key_common, MODE_PUSHPULL);
  for (int i = 0; i < 23; i++) {
    pin_high(keys[i]); /* with INPUTPULL, a high output register selects pull-up */
    pin_mode(keys[i], MODE_INPUT_PULL);
  }
}

uint32_t keys_raw(void)
{
  uint32_t raw = 0;

  for (int i = 0; i < 23; i++) {
    if (!pin_read(keys[i])) {
      raw |= 1UL << i;
    }
  }
  return raw;
}

/* Each key changes state once it has read the other way for long enough. Called once a ms. */
uint32_t keys_read(void)
{
  static uint32_t stable;
  static uint8_t count[23];

  for (int i = 0; i < 23; i++) {
    uint32_t bit = 1UL << i;
    int down = !pin_read(keys[i]);
    if (down == ((stable & bit) != 0)) {
      count[i] = 0;
    } else if (++count[i] >= (down ? KEY_PRESS_MS : KEY_RELEASE_MS)) {
      stable ^= bit;
      count[i] = 0;
    }
  }
  return stable;
}

/* 32Hz frame, 1/3 bias, quadruplex, boosted to about 3.26V: the page's measured stock setup.
 * LFACLK comes from the 32kHz watch crystal, or the LFRCO if the crystal won't start. */
void lcd_init(void)
{
  CMU->OSCENCMD = CMU_OSCENCMD_LFRCOEN | CMU_OSCENCMD_LFXOEN;
  while (!(CMU->STATUS & CMU_STATUS_LFRCORDY)) {
  }
  for (int ms = 0; ms < LF_CRYSTAL_TIMEOUT_MS && !lf_crystal_ok; ms++) {
    lf_crystal_ok = (CMU->STATUS & CMU_STATUS_LFXORDY) != 0;
    delay_us(1000);
  }
  CMU->HFCORECLKEN0 |= CMU_HFCORECLKEN0_LE;
  CMU->LFCLKSEL = (CMU->LFCLKSEL & ~_CMU_LFCLKSEL_LFA_MASK)
                  | (lf_crystal_ok ? CMU_LFCLKSEL_LFA_LFXO : CMU_LFCLKSEL_LFA_LFRCO);

  /* 32768 / 64 / 2 = 256Hz, so 8 x 4ms per frame */
  while (CMU->SYNCBUSY & CMU_SYNCBUSY_LFAPRESC0) {
  }
  CMU->LFAPRESC0 = (CMU->LFAPRESC0 & ~_CMU_LFAPRESC0_LCD_MASK) | CMU_LFAPRESC0_LCD_DIV64;
  CMU->LCDCTRL = (CMU->LCDCTRL & ~_CMU_LCDCTRL_FDIV_MASK) | (1UL << _CMU_LCDCTRL_FDIV_SHIFT);
  while (CMU->SYNCBUSY & CMU_SYNCBUSY_LFACLKEN0) {
  }
  CMU->LFACLKEN0 |= CMU_LFACLKEN0_LCD;
  while (CMU->SYNCBUSY & CMU_SYNCBUSY_LFACLKEN0) {
  }

  while (LCD->SYNCBUSY) {
  }
  LCD->CTRL &= ~LCD_CTRL_EN;
  /* At 1/3 bias an off segment still sees a third of the drive, so too much voltage shows the
   * off segments faintly. The lowest boost with contrast 27 of 31 hides them and keeps the on
   * segments solid, matching stock POs by eye. Each model sets its own in lcdmap.h. */
  LCD->DISPCTRL = (LCD->DISPCTRL & ~(_LCD_DISPCTRL_MUX_MASK | _LCD_DISPCTRL_BIAS_MASK
                                     | _LCD_DISPCTRL_WAVE_MASK | _LCD_DISPCTRL_VLCDSEL_MASK
                                     | _LCD_DISPCTRL_VBLEV_MASK | _LCD_DISPCTRL_CONLEV_MASK))
                  | LCD_DISPCTRL_MUX_QUADRUPLEX | LCD_DISPCTRL_BIAS_ONETHIRD
                  | LCD_DISPCTRL_WAVE_LOWPOWER | LCD_DISPCTRL_VLCDSEL_VEXTBOOST
                  | ((uint32_t)LCD_BOOST << _LCD_DISPCTRL_VBLEV_SHIFT)
                  | ((uint32_t)LCD_CONTRAST << _LCD_DISPCTRL_CONLEV_SHIFT);
  CMU->LCDCTRL |= CMU_LCDCTRL_VBOOSTEN;
  LCD->SEGEN = _LCD_SEGEN_SEGEN_MASK;
  while (LCD->SYNCBUSY) {
  }
  LCD->CTRL |= LCD_CTRL_EN;
}

void lcd_clear(void)
{
  for (int com = 0; com < 4; com++) {
    lcd_frame_low[com] = 0;
    lcd_frame_high[com] = 0;
  }
}

void lcd_cell(int com, int seg, int on)
{
  uint32_t *frame = (seg < 32) ? lcd_frame_low : lcd_frame_high;
  uint32_t bit = 1UL << (seg & 31);
  if (on) {
    frame[com] |= bit;
  } else {
    frame[com] &= ~bit;
  }
}

void lcd_digits(int value)
{
  int digits[3] = { value / 100 % 10, value / 10 % 10, value % 10 };

  for (int d = 0; d < 3; d++) {
    for (int s = 0; s < 7; s++) {
      lcd_cell(digit_map[d][s].com, digit_map[d][s].seg, digit_font[digits[d]] & (1 << s));
    }
  }
}

/* Raw segments for the three digits, bit 0 = a through bit 6 = g, as in digit_font. */
void lcd_glyphs(uint8_t a, uint8_t b, uint8_t c)
{
  const uint8_t glyphs[3] = { a, b, c };

  for (int d = 0; d < 3; d++) {
    for (int s = 0; s < 7; s++) {
      lcd_cell(digit_map[d][s].com, digit_map[d][s].seg, glyphs[d] & (1 << s));
    }
  }
}

uint8_t lcd_digit_glyph(int digit)
{
  return digit_font[digit % 10];
}

/* The leading 1 is the hour's tens; the three digits are its units and the minutes. */
void lcd_time(int hours, int minutes)
{
  lcd_digits((hours % 10) * 100 + minutes);
#ifdef LEADING_ONE
  lcd_cell(LEADING_ONE, hours >= 10);
#endif
}

void lcd_flush(void)
{
  while (LCD->SYNCBUSY) {
  }
  LCD->FREEZE = LCD_FREEZE_REGFREEZE_FREEZE;
  for (int com = 0; com < 4; com++) {
    *lcd_data_low[com] = lcd_frame_low[com];
    *lcd_data_high[com] = lcd_frame_high[com];
  }
  LCD->FREEZE = LCD_FREEZE_REGFREEZE_UPDATE;
}

void lcd_show(int value)
{
  lcd_clear();
  lcd_digits(value);
  lcd_flush();
}
