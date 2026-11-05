/* Patterns saved in internal flash, as a log of changed steps. */
#ifndef PATSTORE_H
#define PATSTORE_H

#include "board.h"

#define STORE_PATTERNS 16
#define STORE_STEPS 16

/* At boot: fill patterns from flash. They're all zero if nothing's been saved. */
void patstore_load(uint16_t patterns[STORE_PATTERNS][STORE_STEPS]);

/* Whether patterns differ from what's saved. */
int patstore_changed(uint16_t patterns[STORE_PATTERNS][STORE_STEPS]);

/* Save any changes. Returns 0 on success. Flash operations stall the CPU, up to about 22ms with
 * interrupts off, so only call this when a hiccup won't be heard. */
int patstore_save(uint16_t patterns[STORE_PATTERNS][STORE_STEPS]);

#endif
