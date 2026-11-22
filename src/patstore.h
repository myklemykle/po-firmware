/* Patterns and a few settings saved in internal flash, as a log of changes. */
#ifndef PATSTORE_H
#define PATSTORE_H

#include "board.h"

#define STORE_LAYERS 2 /* the program decides what these mean, such as one per instrument */
#define STORE_PATTERNS 16
#define STORE_STEPS 16
#define STORE_SETTINGS 149 /* the program decides what these mean; up to 256 */
#define STORE_FX_GROUPS (STORE_STEPS / 4) /* an effects track packs four steps a word, 4 bits each */

typedef struct {
  uint16_t patterns[STORE_LAYERS][STORE_PATTERNS][STORE_STEPS];
  uint16_t settings[STORE_SETTINGS];
  uint16_t fx[STORE_LAYERS][STORE_PATTERNS][STORE_FX_GROUPS]; /* step n in bits 4(n%4) of word n/4 */
} store_t;

/* At boot: fill this from flash. Anything never saved reads as zero. Returns 1 if it came from a
 * log from before layers, which only had layer 0. */
int patstore_load(store_t *store);

/* Whether this differs from what's saved. */
int patstore_changed(const store_t *store);

/* Save any changes. Returns 0 on success. Flash operations stall the CPU, up to about 22ms with
 * interrupts off, so only call this when a hiccup won't be heard. */
int patstore_save(const store_t *store);

/* Raw flash access for other saved data. Addresses below patstore_area_start() are free, down
 * to the firmware's limit in the linker script. */
#define AUTOMATION_BANK_BYTES (2048U * 9)
uint32_t *patstore_area_start(void);
int patstore_erase_area(uint32_t *start, uint32_t bytes);
int patstore_write_word(uint32_t *address, uint32_t value); /* 0 if it reads back right */

#endif
