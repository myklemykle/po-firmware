/* Lanes live in RAM and save as a whole image to flash, into whichever of two banks is older.
 * The image's magic is written last, so losing power part way leaves the other bank in charge.
 * That's simpler than logging here, since one good sweep touches dozens of points anyway. */
#include "automation.h"
#include "patstore.h"

#ifdef STACK_PROBE /* a test build with 4KB more stack, to measure it: knob moves start empty and never save */
#define MAX_LANES 175
#else
#define MAX_LANES 231 /* 255 before the stack got its 2KB */
#endif
#define LANE_FREE 0xFFFF
#define NO_LANE 0xFF
#define MAGIC 0x504F4133UL /* "POA3": 231 lanes */
#define MAGIC_255 0x504F4132UL /* "POA2": 255 lanes, read and saved as POA3 */
#define LANES_255 255
#define HEADER_WORDS 2

typedef struct {
  uint16_t keys[MAX_LANES + 1]; /* pattern, sound and param of each lane; one spare for alignment */
  int8_t points[MAX_LANES][AUTO_POINTS];
} image_t;

static image_t image;
static uint8_t lane_of[16][16][AUTO_KINDS];
static int dirty;
static int active_bank = -1;
static uint32_t active_sequence;

#define IMAGE_WORDS (sizeof(image_t) / 4)

static uint32_t *bank_address(int bank)
{
  return (uint32_t *)((uintptr_t)patstore_area_start() - (uintptr_t)(2 - bank) * AUTOMATION_BANK_BYTES);
}

static uint16_t lane_key(int pattern, int sound, int param)
{
  return (uint16_t)((pattern << 8) | (sound << 4) | param);
}

/* Which instrument a kind belongs to */
static int kind_instrument(int kind)
{
  return kind < AUTO_KINDS ? kind / AUTO_PARAMS : 1;
}

/* A lane's index, or NO_LANE: from lane_of, or for the unindexed kinds by looking. */
static int find_lane(int pattern, int sound, int kind)
{
  if (kind < AUTO_KINDS) {
    return lane_of[pattern][sound][kind];
  }
  uint16_t key = lane_key(pattern, sound, kind);
  for (int i = 0; i < MAX_LANES; i++) {
    if (image.keys[i] == key) {
      return i;
    }
  }
  return NO_LANE;
}

static void forget_lane(int pattern, int sound, int kind, int lane)
{
  image.keys[lane] = LANE_FREE;
  if (kind < AUTO_KINDS) {
    lane_of[pattern][sound][kind] = NO_LANE;
  }
  dirty = 1;
}

static void rebuild_index(void)
{
  for (int p = 0; p < 16; p++) {
    for (int s = 0; s < 16; s++) {
      for (int a = 0; a < AUTO_KINDS; a++) {
        lane_of[p][s][a] = NO_LANE;
      }
    }
  }
  for (int i = 0; i < MAX_LANES; i++) {
    uint16_t key = image.keys[i];
    if (key != LANE_FREE && (key & 0xf) < AUTO_KINDS) {
      lane_of[key >> 8 & 0xf][key >> 4 & 0xf][key & 0xf] = (uint8_t)i;
    }
  }
}

/* Take a saved image's lanes, as many as fit and each key once. A stack overflowing into lane_of
 * used to lose lanes from the index, so a key could be saved many times over: the newest is the
 * last, which the index chose too. Anything dropped saves at the next stop. */
static void load_lanes(const uint16_t *keys, const int8_t *points, int lanes)
{
  int used = 0;

  for (int i = 0; i <= MAX_LANES; i++) {
    image.keys[i] = LANE_FREE;
  }
  for (int from = lanes - 1; from >= 0; from--) {
    uint16_t key = keys[from];
    int seen = key == LANE_FREE;
    for (int i = 0; !seen && i < used; i++) {
      seen = image.keys[i] == key;
    }
    if (seen) {
      dirty |= key != LANE_FREE;
      continue;
    }
    if (used == MAX_LANES) {
      dirty = 1;
      continue;
    }
    image.keys[used] = key;
    for (int i = 0; i < AUTO_POINTS; i++) {
      image.points[used][i] = points[from * AUTO_POINTS + i];
    }
    used++;
  }
}

void automation_load(void)
{
  uint32_t magic = 0;

  active_bank = -1;
  dirty = 0;
  for (int bank = 0; bank < 2; bank++) {
    uint32_t *p = bank_address(bank);
    if ((p[0] == MAGIC || p[0] == MAGIC_255) && (active_bank < 0 || p[1] - active_sequence < 0x80000000UL)) {
      active_bank = bank;
      active_sequence = p[1];
      magic = p[0];
    }
  }
#ifdef STACK_PROBE
  active_bank = -1;
#endif
  if (active_bank < 0) {
    load_lanes(0, 0, 0);
  } else {
    const uint16_t *keys = (const uint16_t *)(bank_address(active_bank) + HEADER_WORDS);
    int lanes = magic == MAGIC ? MAX_LANES : LANES_255;
    dirty = magic != MAGIC;
    load_lanes(keys, (const int8_t *)(keys + lanes + 1), lanes);
  }
  rebuild_index();
}

int automation_changed(void)
{
  return dirty;
}

/* On A a point never recorded reads as 0, so a lane of nothing else is the same as none: free it
 * rather than save it. (B's sounds have their own values, which a recorded 0 overrides.) */
static void free_empty_lanes(void)
{
  for (int lane = 0; lane < MAX_LANES; lane++) {
    uint16_t key = image.keys[lane];
    int kind = key & 0xf;
    if (key == LANE_FREE || kind_instrument(kind) != 0) {
      continue;
    }
    int empty = 1;
    for (int i = 0; empty && i < AUTO_POINTS; i++) {
      empty = image.points[lane][i] == 0 || image.points[lane][i] == AUTO_UNSET;
    }
    if (empty) {
      __disable_irq();
      forget_lane(key >> 8 & 0xf, key >> 4 & 0xf, kind, lane);
      __enable_irq();
    }
  }
}

int automation_save(void)
{
  free_empty_lanes();
#ifdef STACK_PROBE
  dirty = 0;
  return 0;
#endif
  int bank = active_bank < 0 ? 0 : !active_bank;
  uint32_t *to = bank_address(bank);
  uint32_t *from = (uint32_t *)&image;
  uint32_t sequence = active_sequence + 1;

  if (patstore_erase_area(to, AUTOMATION_BANK_BYTES)) {
    return -1;
  }
  for (uint32_t i = 0; i < IMAGE_WORDS; i++) {
    if (from[i] != 0xFFFFFFFFUL && patstore_write_word(to + HEADER_WORDS + i, from[i])) {
      return -1;
    }
  }
  if (patstore_write_word(to + 1, sequence) || patstore_write_word(to, MAGIC)) {
    return -1;
  }
  active_bank = bank;
  active_sequence = sequence;
  dirty = 0;
  return 0;
}

int automation_value(int pattern, int sound, int param, int point, int fraction, int base)
{
  int lane = find_lane(pattern, sound, param);

  if (lane == NO_LANE) {
    return base;
  }
  int a = image.points[lane][point % AUTO_POINTS];
  int b = image.points[lane][(point + 1) % AUTO_POINTS];
  a = a == AUTO_UNSET ? base : a;
  b = b == AUTO_UNSET ? base : b;
  return a + ((b - a) * fraction) / 256;
}

void automation_points(int pattern, int sound, int kind, int point, int8_t *out, int n)
{
  int lane = find_lane(pattern, sound, kind);

  for (int i = 0; i < n; i++) {
    out[i] = lane == NO_LANE ? AUTO_UNSET : image.points[lane][(point + i) % AUTO_POINTS];
  }
}

int automation_write(int pattern, int sound, int param, int point, int value)
{
  int lane = find_lane(pattern, sound, param);

  if (lane == NO_LANE) {
    for (lane = 0; lane < MAX_LANES && image.keys[lane] != LANE_FREE; lane++) {
    }
    if (lane == MAX_LANES) {
      return -1;
    }
    for (int i = 0; i < AUTO_POINTS; i++) {
      image.points[lane][i] = AUTO_UNSET;
    }
    image.keys[lane] = lane_key(pattern, sound, param);
    if (param < AUTO_KINDS) {
      lane_of[pattern][sound][param] = (uint8_t)lane;
    }
  }
  image.points[lane][point % AUTO_POINTS] = (int8_t)value;
  dirty = 1;
  return 0;
}

void automation_move_to_instrument(int instrument)
{
  __disable_irq();
  for (int i = 0; i < MAX_LANES; i++) {
    uint16_t key = image.keys[i];
    if (key != LANE_FREE && (key & 0xf) < AUTO_PARAMS) {
      image.keys[i] = (uint16_t)(key + AUTO_PARAMS * instrument);
      dirty = 1;
    }
  }
  rebuild_index();
  __enable_irq();
}

int automation_clear_lane(int pattern, int sound, int kind)
{
  int cleared = 0;
  __disable_irq();
  for (int s = sound < 0 ? 0 : sound; s < (sound < 0 ? 16 : sound + 1); s++) { /* -1: every sound */
    int lane = find_lane(pattern, s, kind);
    if (lane != NO_LANE) {
      forget_lane(pattern, s, kind, lane);
      cleared++;
    }
  }
  __enable_irq();
  return cleared;
}

int automation_copy_pattern(int from, int to, int instrument)
{
  if (from == to) {
    return 0;
  }
  automation_clear_pattern(to, instrument);
  for (int s = 0; s < 16; s++) {
    for (int a = 0; a < AUTO_ALL_KINDS; a++) {
      int lane = kind_instrument(a) == instrument ? find_lane(from, s, a) : NO_LANE;
      if (lane == NO_LANE) {
        continue;
      }
      for (int i = 0; i < AUTO_POINTS; i++) {
        if (automation_write(to, s, a, i, image.points[lane][i])) {
          return -1;
        }
      }
    }
  }
  return 0;
}

void automation_clear_pattern(int pattern, int instrument)
{
  __disable_irq();
  for (int s = 0; s < 16; s++) {
    for (int a = 0; a < AUTO_ALL_KINDS; a++) {
      int lane = kind_instrument(a) == instrument ? find_lane(pattern, s, a) : NO_LANE;
      if (lane != NO_LANE) {
        forget_lane(pattern, s, a, lane);
      }
    }
  }
  __enable_irq();
}
