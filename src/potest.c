/* First test firmware: chase the 16 sequencer LEDs and count 000-999 on the LCD. */
#include "board.h"

#define LED_ON_US 100 /* the stock firmware pulses 16us per 1ms; 100 is for 2.3V USB power */

/* Light one LED at a low duty cycle for about ms milliseconds. */
static void led_show(int led, uint32_t ms)
{
  while (ms--) {
    led_on(led);
    delay_us(LED_ON_US);
    led_off(led);
    delay_us(1000 - LED_ON_US);
  }
}

int main(void)
{
  board_init();
  lcd_init();

  for (int count = 0;; count = (count + 1) % 1000) {
    lcd_show(count);
    led_show(count % 16, 250);
  }
}
