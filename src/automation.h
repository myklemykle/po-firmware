/* Parameter animation: recorded values that change over a pattern, smoothly between points.
 *
 * Storing every value for every sound in every pattern would take 32KB, all of the RAM. A lane
 * (one parameter of one sound in one pattern) takes 64 bytes and only exists once recorded into.
 */
#ifndef AUTOMATION_H
#define AUTOMATION_H

#include "board.h"

#define AUTO_POINTS_PER_STEP 4
#define AUTO_POINTS (16 * AUTO_POINTS_PER_STEP)
#define AUTO_PARAMS 2 /* per instrument */
#define AUTO_INSTRUMENTS 2
#define AUTO_KINDS (AUTO_PARAMS * AUTO_INSTRUMENTS) /* what a lane holds: param + AUTO_PARAMS * instrument */
/* And kinds after those, read only as notes start, so not indexed: found by looking through the
 * lanes, which is slower but takes no RAM. */
#define AUTO_KIND_B_LENGTH AUTO_KINDS /* instrument 1's note lengths, live recorded */
#define AUTO_ALL_KINDS (AUTO_KINDS + 1)

void automation_load(void);
int automation_changed(void);
int automation_save(void); /* 0 on success; stalls the CPU a few hundred ms, so only when silent */

/* Value at a position, -127 to 127: 0 if nothing's recorded. Blends between points. Safe in
 * interrupts. fraction is 0-255 of the way to the next point. kind is a lane kind, above. */
/* Recorded values replace base, the sound's own; where nothing's recorded, base. */
#define AUTO_UNSET (-128) /* a point never recorded */
int automation_value(int pattern, int sound, int kind, int point, int fraction, int base);

/* n points from point on, as recorded (AUTO_UNSET where not), with one look for the lane: for
 * the kinds after AUTO_KINDS, which are slow to find. */
void automation_points(int pattern, int sound, int kind, int point, int8_t *out, int n);

/* Record a point. Returns 0, or -1 if every lane is taken. */
int automation_write(int pattern, int sound, int kind, int point, int value);

/* Free one lane: a sound's recorded moves of one kind in one pattern. */
int automation_clear_lane(int pattern, int sound, int kind);

/* Free a pattern's lanes for one instrument. */
void automation_clear_pattern(int pattern, int instrument);

/* Replace one pattern's lanes for an instrument with another's. Returns -1 if lanes ran out,
 * leaving whatever was copied. */
int automation_copy_pattern(int from, int to, int instrument);

/* Move every lane recorded for instrument 0 to another, for saves from before instruments. */
void automation_move_to_instrument(int instrument);

#endif
