/* First test firmware for a Pocket Operator (EFM32LG890F128):
 * chase the 16 sequencer LEDs and count 000-999 on the LCD.
 *
 * Pin map from https://hackingthepo.weebly.com/ (a PO-1x; unverified on the PO-24).
 *
 * Leave PF0 (SWCLK, also the Play LED), PF1 (SWDIO) and PC15 (SWO) alone:
 * taking them over would cut off the debugger we flash through.
 * The codec stays off, since its LDO enable (PC13) is never driven.
 */
#include "em_device.h"
#include "lcdmap.h"

#define HFRCO_MHZ 14 /* reset default clock */
#define LED_ON_US 100 /* the stock firmware pulses 16us per 1ms; 100 is for 2.3V USB power */

typedef struct { uint8_t port, pin; } pin_t;
enum { PA, PB, PC, PD, PE, PF };

/* row high + column low lights an LED; 47R on each column */
static const pin_t led_rows[4] = { {PC, 0}, {PA, 5}, {PB, 3}, {PB, 15} };
static const pin_t led_cols[4] = { {PB, 1}, {PA, 6}, {PA, 3}, {PA, 1} };

static volatile uint32_t *const lcd_data[4] = {
  &LCD->SEGD0L, &LCD->SEGD1L, &LCD->SEGD2L, &LCD->SEGD3L
};

/* A-G bits for 0-9 */
static const uint8_t digit_font[10] = {
  0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f
};

static void delay_us(uint32_t us)
{
  uint32_t start = SysTick->VAL;
  uint32_t ticks = us * HFRCO_MHZ;
  while (((start - SysTick->VAL) & SysTick_LOAD_RELOAD_Msk) < ticks) {
  }
}

static void pin_high(pin_t p) { GPIO->P[p.port].DOUTSET = 1UL << p.pin; }
static void pin_low(pin_t p) { GPIO->P[p.port].DOUTCLR = 1UL << p.pin; }

static void pin_output(pin_t p)
{
  uint32_t shift = (p.pin & 7) * 4;
  volatile uint32_t *mode = (p.pin < 8) ? &GPIO->P[p.port].MODEL : &GPIO->P[p.port].MODEH;
  *mode = (*mode & ~(0xfUL << shift)) | (GPIO_P_MODEL_MODE0_PUSHPULL << shift);
}

static void leds_init(void)
{
  for (int i = 0; i < 4; i++) {
    pin_low(led_rows[i]);
    pin_high(led_cols[i]);
    pin_output(led_rows[i]);
    pin_output(led_cols[i]);
  }
}

/* Light one LED (0-15) at a low duty cycle for about ms milliseconds. */
static void led_show(int led, uint32_t ms)
{
  pin_t row = led_rows[led / 4], col = led_cols[led % 4];
  while (ms--) {
    pin_high(row);
    pin_low(col);
    delay_us(LED_ON_US);
    pin_high(col);
    pin_low(row);
    delay_us(1000 - LED_ON_US);
  }
}

/* 32Hz frame, 1/3 bias, quadruplex, boosted to about 3.26V: the page's measured stock setup,
 * except for running from the LFRCO instead of the 32kHz crystal. */
static void lcd_init(void)
{
  CMU->OSCENCMD = CMU_OSCENCMD_LFRCOEN;
  while (!(CMU->STATUS & CMU_STATUS_LFRCORDY)) {
  }
  CMU->HFCORECLKEN0 |= CMU_HFCORECLKEN0_LE;
  CMU->LFCLKSEL = (CMU->LFCLKSEL & ~_CMU_LFCLKSEL_LFA_MASK) | CMU_LFCLKSEL_LFA_LFRCO;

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
  LCD->DISPCTRL = (LCD->DISPCTRL & ~(_LCD_DISPCTRL_MUX_MASK | _LCD_DISPCTRL_BIAS_MASK
                                     | _LCD_DISPCTRL_WAVE_MASK | _LCD_DISPCTRL_VLCDSEL_MASK
                                     | _LCD_DISPCTRL_VBLEV_MASK))
                  | LCD_DISPCTRL_MUX_QUADRUPLEX | LCD_DISPCTRL_BIAS_ONETHIRD
                  | LCD_DISPCTRL_WAVE_LOWPOWER | LCD_DISPCTRL_VLCDSEL_VEXTBOOST
                  | LCD_DISPCTRL_VBLEV_LEVEL3;
  CMU->LCDCTRL |= CMU_LCDCTRL_VBOOSTEN;
  LCD->SEGEN = _LCD_SEGEN_SEGEN_MASK;
  while (LCD->SYNCBUSY) {
  }
  LCD->CTRL |= LCD_CTRL_EN;
}

static void lcd_show(int value)
{
  int digits[3] = { value / 100 % 10, value / 10 % 10, value % 10 };
  uint32_t seg[4] = { 0, 0, 0, 0 };

  for (int d = 0; d < 3; d++) {
    for (int s = 0; s < 7; s++) {
      if (digit_font[digits[d]] & (1 << s)) {
        seg[digit_map[d][s].com] |= 1UL << digit_map[d][s].seg;
      }
    }
  }
  while (LCD->SYNCBUSY) {
  }
  LCD->FREEZE = LCD_FREEZE_REGFREEZE_FREEZE;
  for (int com = 0; com < 4; com++) {
    *lcd_data[com] = seg[com];
  }
  LCD->FREEZE = LCD_FREEZE_REGFREEZE_UPDATE;
}

int main(void)
{
  SysTick->LOAD = SysTick_LOAD_RELOAD_Msk;
  SysTick->VAL = 0;
  SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

  CMU->HFPERCLKEN0 |= CMU_HFPERCLKEN0_GPIO;
  leds_init();
  lcd_init();

  for (int count = 0;; count = (count + 1) % 1000) {
    lcd_show(count);
    led_show(count % 16, 250);
  }
}
