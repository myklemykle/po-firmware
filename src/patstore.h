/* Patterns and a few settings saved in internal flash, as a log of changes. */
#ifndef PATSTORE_H
#define PATSTORE_H

#include "board.h"

#define STORE_PATTERNS 16
#define STORE_STEPS 16
#define STORE_SETTINGS 68 /* the program decides what these mean; up to 256 */

typedef struct {
  uint16_t patterns[STORE_PATTERNS][STORE_STEPS];
  uint16_t settings[STORE_SETTINGS];
} store_t;

/* At boot: fill this from flash. Anything never saved reads as zero. */
void patstore_load(store_t *store);

/* Whether this differs from what's saved. */
int patstore_changed(const store_t *store);

/* Save any changes. Returns 0 on success. Flash operations stall the CPU, up to about 22ms with
 * interrupts off, so only call this when a hiccup won't be heard. */
int patstore_save(const store_t *store);

#endif
