/* B's kit: sixteen sounds as windows onto one CELP timeline (celp.h's frames), in a flash area of
 * its own that the dashboard can write through the Pocket Integrator (its poflash command), apart
 * from the firmware and the saved patterns. Without a good kit there, futel plays the one built in.
 *
 * The area holds a header, then the frames, all little-endian as the EFM32 lays these structs out:
 *
 *   offset  size  field
 *   0       4     magic, "POK1"
 *   4       4     bytes: the header and frames
 *   8       4     crc: CRC-32 (zlib's) of bytes 12 to `bytes`
 *   12      2     id: anything that changes with the audio or the windows, for saved trims; not 0
 *   14      2     frames
 *   16      64    start[16]: where each sound starts, in 8kHz samples along the timeline
 *   80      64    end[16]
 *   144     64    group_lo[16]: how far its trims can reach (its recording, in the built-in kit)
 *   208     64    group_hi[16]
 *   272     384   name[16][24]: for the dashboard, NUL-padded UTF-8
 *   656     26n   frames: celp_frame_t, k[10] (int8) then four of lag (u8), gains (u8), code (u16)
 */
#ifndef KIT_H
#define KIT_H

#include <stdint.h>
#include "celp.h"

#define KIT_MAGIC 0x314b4f50UL /* "POK1" */
#define KIT_SOUNDS 16
#define KIT_NAME 24
#define KIT_RATE CELP_RATE

typedef struct {
  uint32_t magic, bytes, crc;
  uint16_t id, frames;
  uint32_t start[KIT_SOUNDS], end[KIT_SOUNDS], group_lo[KIT_SOUNDS], group_hi[KIT_SOUNDS];
  char name[KIT_SOUNDS][KIT_NAME];
} kit_header_t;

_Static_assert(sizeof(kit_header_t) == 656, "kit_header_t isn't the documented layout");
_Static_assert(sizeof(celp_frame_t) == 26, "celp_frame_t isn't the documented layout");

/* CRC-32, as zlib's crc32(): reflected, polynomial 0xedb88320. */
static inline uint32_t kit_crc32(const uint8_t *p, uint32_t n)
{
  uint32_t crc = 0xffffffffUL;
  while (n--) {
    crc ^= *p++;
    for (int b = 0; b < 8; b++) {
      crc = (crc >> 1) ^ (0xedb88320UL & (0UL - (crc & 1)));
    }
  }
  return ~crc;
}

/* Is what's at area (up to area_bytes) a whole, unbroken kit? */
static inline int kit_valid(const kit_header_t *k, uint32_t area_bytes)
{
  if (k->magic != KIT_MAGIC || k->bytes > area_bytes || k->id == 0 || k->frames == 0 ||
      k->bytes != sizeof(kit_header_t) + (uint32_t)k->frames * sizeof(celp_frame_t)) {
    return 0;
  }
  uint32_t timeline = (uint32_t)k->frames * CELP_SUBS * CELP_SUB;
  for (int s = 0; s < KIT_SOUNDS; s++) {
    if (k->start[s] >= k->end[s] || k->end[s] > timeline || k->group_lo[s] > k->start[s] ||
        k->group_hi[s] < k->end[s] || k->group_hi[s] > timeline) {
      return 0;
    }
  }
  return kit_crc32((const uint8_t *)k + 12, k->bytes - 12) == k->crc;
}

static inline const celp_frame_t *kit_frames(const kit_header_t *k)
{
  return (const celp_frame_t *)(k + 1);
}

#endif
