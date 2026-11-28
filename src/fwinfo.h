#ifndef FWINFO_H
#define FWINFO_H

/* Which firmware this is, at a fixed place in flash so tools can find it without knowing the
 * image: 0x100, just after the vector table. Readable over SWD from anything that can read
 * memory, e.g. OpenOCD's `mdw 0x100 32`, or the Pocket Integrator's `po info`.
 *
 * The layout only grows: tools check `magic`, and read `layout` and `size` to know which fields
 * there are. Strings are NUL-padded.
 */
#include <stdint.h>

#define FWINFO_ADDR 0x100
#define FWINFO_MAGIC 0x57464F50UL /* "POFW" as bytes */
#define FWINFO_LAYOUT 3

typedef struct {
  uint32_t magic;
  uint16_t layout;          /* 1 */
  uint16_t size;            /* sizeof(fwinfo_t) */
  char app[16];             /* "futel" */
  char model[8];            /* the PO it's built for: "PO24" */
  char version[40];         /* git describe of the build */
  char built[24];           /* __DATE__ " " __TIME__ */
  uint32_t image_bytes;     /* how much of flash, from 0, the image fills */
  uint32_t data_top_bytes;  /* its saved data (patterns etc.) is the top this many bytes of flash */
  uint32_t clock_addr;      /* layout 2: where its fw_clock_t is in RAM, or 0 if it keeps no clock */
  uint32_t kit_addr;        /* layout 3: where its sample kit's flash area is (src/kit.h), and */
  uint32_t kit_bytes;       /* how big; both 0 if it has none */
  uint32_t reserved[3];
} fwinfo_t;

/* Setting an app's clock from outside: write seconds (since midnight), then request =
 * FWCLOCK_SET. The app takes the time and sets request = FWCLOCK_DONE. A reset clears both, so a
 * tool that reads back 0 should write again once the app is up. */
#define FWCLOCK_SET 0x54455321UL  /* "!SET" */
#define FWCLOCK_DONE 0x454E4F44UL /* "DONE" */

typedef struct {
  volatile uint32_t request;
  volatile uint32_t seconds;
} fw_clock_t;

/* Defined by an app with a clock; for the others the info block says 0. */
extern fw_clock_t fw_clock __attribute__((weak));

#endif
