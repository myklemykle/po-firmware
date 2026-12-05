/* Shared Pocket Operator hardware: pins, LEDs and LCD digits.
 *
 * Pin map from https://hackingthepo.weebly.com/ (a PO-1x), so far confirmed on a PO-24 for
 * the LEDs, LCD and keys. Leave PF0 (SWCLK, also the Play LED) and PF1 (SWDIO, also line-in
 * sense) alone: taking them over would cut off the debugger we flash through. play_led() is the
 * exception, taking PF0 only while it's lit. PC15 (SWO, also line-out sense) is safe as an
 * input.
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
extern int lf_crystal_ok; /* set by lcd_init: LFACLK runs from the 32kHz crystal, else LFRCO */

void board_init(void);
void delay_us(uint32_t us);

static inline void pin_high(pin_t p) { GPIO->P[p.port].DOUTSET = 1UL << p.pin; }
static inline void pin_low(pin_t p) { GPIO->P[p.port].DOUTCLR = 1UL << p.pin; }
static inline int pin_read(pin_t p) { return (GPIO->P[p.port].DIN >> p.pin) & 1; }
void pin_mode(pin_t p, uint32_t mode);

/* One LED, 0-15. Keep the duty cycle low: only 47R limits the current. */
void led_on(int led);
void led_off(int led);

/* Or scan them from a timer interrupt, each at its own brightness. */
/* Dim, mid and bright for everyday; max only as a brief strobe (it's most of its row's time).
 * The levels between are for fades: brightness goes up level by level. */
enum { LED_OFF, LED_DIM, LED_DIM2, LED_DIM3, LED_MID, LED_MID2, LED_BRIGHT, LED_MAX, LED_LEVELS };
extern volatile uint8_t led_level[16];
void led_scan_start(void);
void led_scan_stop(void); /* and every LED off, as before sleeping */

/* The Play LED is on SWCLK: lighting it takes the pin from the debugger until it's turned off. */
void play_led(int on);

/* Keys, as bits: 0-15 are the numbered keys. */
#define KEY_SOUND (1UL << 16)
#define KEY_PATTERN (1UL << 17)
#define KEY_BPM (1UL << 18)
#define KEY_SOLO (1UL << 19)
#define KEY_FX (1UL << 20)
#define KEY_PLAY (1UL << 21)
#define KEY_WRITE (1UL << 22)
void keys_init(void);
uint32_t keys_read(void); /* debounced; call about once per ms */
uint32_t keys_raw(void); /* undebounced, for a quick look while asleep */

void lcd_init(void);
void lcd_show(int value); /* clear the screen and show 000-999 */
void lcd_time(int hours, int minutes); /* the digits as a 12-hour clock: 1-12, then minutes */
/* Or build up a frame: cells are COM, SEG pairs from po24_lcd.h. */
void lcd_clear(void);
void lcd_cell(int com, int seg, int on);
void lcd_digits(int value);
void lcd_glyphs(uint8_t a, uint8_t b, uint8_t c); /* raw segments, bit 0 = a ... bit 6 = g */
uint8_t lcd_digit_glyph(int digit);
#define GLYPH_S 0x6d
#define GLYPH_Y 0x6e
void lcd_flush(void);

#endif
