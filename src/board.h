/* Shared Pocket Operator hardware: pins, LEDs and LCD digits.
 *
 * Pin map from https://hackingthepo.weebly.com/ (a PO-1x), so far confirmed on a PO-24 for
 * the LEDs, LCD and keys. Leave PF0 (SWCLK, also the Play LED) and PF1 (SWDIO, also line-in
 * sense) alone: taking them over would cut off the debugger we flash through. PC15 (SWO, also
 * line-out sense) is safe as an input.
 */
#ifndef BOARD_H
#define BOARD_H

#include "em_device.h"

typedef struct { uint8_t port, pin; } pin_t;
enum { PA, PB, PC, PD, PE, PF };

#define MODE_INPUT GPIO_P_MODEL_MODE0_INPUT
#define MODE_INPUT_PULL GPIO_P_MODEL_MODE0_INPUTPULL
#define MODE_PUSHPULL GPIO_P_MODEL_MODE0_PUSHPULL
#define MODE_WIREDAND_PULLUP GPIO_P_MODEL_MODE0_WIREDANDPULLUP

extern uint32_t cpu_mhz; /* for delay_us; 14 at reset */

void board_init(void);
void delay_us(uint32_t us);

static inline void pin_high(pin_t p) { GPIO->P[p.port].DOUTSET = 1UL << p.pin; }
static inline void pin_low(pin_t p) { GPIO->P[p.port].DOUTCLR = 1UL << p.pin; }
static inline int pin_read(pin_t p) { return (GPIO->P[p.port].DIN >> p.pin) & 1; }
void pin_mode(pin_t p, uint32_t mode);

/* One LED, 0-15. Keep the duty cycle low: only 47R limits the current. */
void led_on(int led);
void led_off(int led);

void lcd_init(void);
void lcd_show(int value); /* 000-999 on the three digits */

#endif
