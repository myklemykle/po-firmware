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
#define AUTO_PARAMS 2

void automation_load(void);
int automation_changed(void);
int automation_save(void); /* 0 on success; stalls the CPU a few hundred ms, so only when silent */

/* Value at a position, -127 to 127: 0 if nothing's recorded. Blends between points. Safe in
 * interrupts. fraction is 0-255 of the way to the next point. */
int automation_value(int pattern, int sound, int param, int point, int fraction);

/* Record a point. Returns 0, or -1 if every lane is taken. */
int automation_write(int pattern, int sound, int param, int point, int value);

void automation_clear_pattern(int pattern);

#endif
