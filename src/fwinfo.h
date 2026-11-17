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

typedef struct {
  uint32_t magic;
  uint16_t layout;          /* 1 */
  uint16_t size;            /* sizeof(fwinfo_t) */
  char app[16];             /* "groove" */
  char model[8];            /* the PO it's built for: "PO24" */
  char version[40];         /* git describe of the build */
  char built[24];           /* __DATE__ " " __TIME__ */
  uint32_t image_bytes;     /* how much of flash, from 0, the image fills */
  uint32_t data_top_bytes;  /* its saved data (patterns etc.) is the top this many bytes of flash */
  uint32_t reserved[6];
} fwinfo_t;

#endif
