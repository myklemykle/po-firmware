/* A log of pattern changes in the top pages of flash.
 *
 * Only the newest valid page counts. It starts with a magic word and a sequence number, then
 * holds a snapshot of every non-empty step, then a record for each later change. When a page
 * fills, the next one gets a fresh snapshot. Its magic is written last, so losing power part way
 * leaves the previous page in charge. Rotating through pages spreads out the wear: flash pages
 * are rated for 20,000 erases.
 *
 * Records are one word each: value (16 bits), pattern (4), step (4), CRC-8 of those. A record
 * cut short by power loss fails its CRC and is skipped. A setting uses the pattern and step
 * fields for its number, low bits in the pattern field, and a different CRC seed tells the two
 * kinds apart.
 */
#include "patstore.h"

#define LOG_PAGES 8 /* the linker script keeps firmware out of these */
#define PAGE_BYTES 2048U
#define PAGE_WORDS (PAGE_BYTES / 4)
#define PAGE_MAGIC 0x504F4C47UL /* "POLG" */
#define HEADER_WORDS 2
#define BLANK 0xFFFFFFFFUL
#define FLASH_TIMEOUT 400000

#define PATTERN_CRC_SEED 0
#define SETTING_CRC_SEED 0xA5

#define RAMFUNC __attribute__((section(".ramfunc"), long_call, noinline))

static store_t saved;
static int active_page = -1;
static uint32_t active_sequence;
static uint32_t next_word;

static uint32_t *log_page(int page)
{
  uint32_t flash_bytes = ((DEVINFO->MSIZE & _DEVINFO_MSIZE_FLASH_MASK) >> _DEVINFO_MSIZE_FLASH_SHIFT)
                         * 1024U;
  return (uint32_t *)(flash_bytes - LOG_PAGES * PAGE_BYTES + (uint32_t)page * PAGE_BYTES);
}

/* These run from RAM, with interrupts off because their handlers live in flash. */
static RAMFUNC int flash_finish(void)
{
  int timeout = FLASH_TIMEOUT;

  while ((MSC->STATUS & MSC_STATUS_BUSY) && --timeout > 0) {
  }
  return (timeout > 0 && !(MSC->STATUS & MSC_STATUS_LOCKED)) ? 0 : -1;
}

static RAMFUNC int flash_erase_page(uint32_t *page)
{
  int result = -1;

  __disable_irq();
  MSC->LOCK = MSC_UNLOCK_CODE;
  MSC->WRITECTRL |= MSC_WRITECTRL_WREN;
  MSC->ADDRB = (uint32_t)page;
  MSC->WRITECMD = MSC_WRITECMD_LADDRIM;
  if (!(MSC->STATUS & MSC_STATUS_INVADDR)) {
    MSC->WRITECMD = MSC_WRITECMD_ERASEPAGE;
    result = flash_finish();
  }
  MSC->WRITECTRL &= ~MSC_WRITECTRL_WREN;
  __enable_irq();
  return result;
}

static RAMFUNC int flash_write_word(uint32_t *address, uint32_t value)
{
  int result = -1;
  int timeout = FLASH_TIMEOUT;

  __disable_irq();
  MSC->LOCK = MSC_UNLOCK_CODE;
  MSC->WRITECTRL |= MSC_WRITECTRL_WREN;
  MSC->ADDRB = (uint32_t)address;
  MSC->WRITECMD = MSC_WRITECMD_LADDRIM;
  if (!(MSC->STATUS & MSC_STATUS_INVADDR)) {
    while (!(MSC->STATUS & MSC_STATUS_WDATAREADY) && --timeout > 0) {
    }
    if (timeout > 0) {
      MSC->WDATA = value;
      MSC->WRITECMD = MSC_WRITECMD_WRITEONCE;
      result = flash_finish();
    }
  }
  MSC->WRITECTRL &= ~MSC_WRITECTRL_WREN;
  __enable_irq();
  return result;
}

static uint32_t record_crc(uint32_t body, uint32_t seed)
{
  uint32_t crc = seed;

  for (int bit = 31; bit >= 8; bit--) {
    uint32_t in = ((body >> bit) ^ (crc >> 7)) & 1;
    crc = (crc << 1) & 0xff;
    if (in) {
      crc ^= 0x07;
    }
  }
  return crc;
}

static uint32_t make_record(int pattern, int step, uint16_t value, uint32_t seed)
{
  uint32_t body = ((uint32_t)value << 16) | ((uint32_t)pattern << 12) | ((uint32_t)step << 8);
  return body | record_crc(body, seed);
}

static int write_checked(uint32_t *address, uint32_t value)
{
  return (flash_write_word(address, value) == 0 && *address == value) ? 0 : -1;
}

uint32_t *patstore_area_start(void)
{
  return log_page(0);
}

int patstore_erase_area(uint32_t *start, uint32_t bytes)
{
  for (uint32_t offset = 0; offset < bytes; offset += PAGE_BYTES) {
    uint32_t *page = start + offset / 4;
    for (uint32_t i = 0; i < PAGE_WORDS; i++) {
      if (page[i] != BLANK) {
        if (flash_erase_page(page)) {
          return -1;
        }
        break;
      }
    }
  }
  return 0;
}

int patstore_write_word(uint32_t *address, uint32_t value)
{
  return write_checked(address, value);
}

void patstore_load(store_t *store)
{
  active_page = -1;
  for (int page = 0; page < LOG_PAGES; page++) {
    uint32_t *p = log_page(page);
    if (p[0] == PAGE_MAGIC && (active_page < 0 || p[1] - active_sequence < 0x80000000UL)) {
      active_page = page;
      active_sequence = p[1];
    }
  }
  if (active_page >= 0) {
    uint32_t *p = log_page(active_page);
    uint32_t word = HEADER_WORDS;
    for (; word < PAGE_WORDS && p[word] != BLANK; word++) {
      uint32_t record = p[word], body = record & 0xFFFFFF00UL, crc = record & 0xff;
      uint32_t field = (record >> 12) & 0xf;
      uint16_t value = (uint16_t)(record >> 16);
      if (record_crc(body, PATTERN_CRC_SEED) == crc) {
        saved.patterns[field][(record >> 8) & 0xf] = value;
      } else if (record_crc(body, SETTING_CRC_SEED) == crc) {
        uint32_t setting = field | (((record >> 8) & 0xf) << 4);
        if (setting < STORE_SETTINGS) {
          saved.settings[setting] = value;
        }
      }
    }
    next_word = word;
  }
  *store = saved;
}

static int count_changes(const store_t *store)
{
  int changes = 0;

  for (int i = 0; i < STORE_PATTERNS; i++) {
    for (int s = 0; s < STORE_STEPS; s++) {
      changes += store->patterns[i][s] != saved.patterns[i][s];
    }
  }
  for (int i = 0; i < STORE_SETTINGS; i++) {
    changes += store->settings[i] != saved.settings[i];
  }
  return changes;
}

int patstore_changed(const store_t *store)
{
  return count_changes(store) != 0;
}

static int start_new_page(const store_t *store)
{
  int page = (active_page + 1) % LOG_PAGES;
  uint32_t *p = log_page(page);
  uint32_t sequence = active_sequence + 1;
  uint32_t word = HEADER_WORDS;

  for (uint32_t i = 0; i < PAGE_WORDS; i++) {
    if (p[i] != BLANK) {
      if (flash_erase_page(p)) {
        return -1;
      }
      break;
    }
  }
  for (int i = 0; i < STORE_PATTERNS; i++) {
    for (int s = 0; s < STORE_STEPS; s++) {
      uint16_t value = store->patterns[i][s];
      if (value != 0 && write_checked(&p[word++], make_record(i, s, value, PATTERN_CRC_SEED))) {
        return -1;
      }
    }
  }
  for (int i = 0; i < STORE_SETTINGS; i++) {
    uint16_t value = store->settings[i];
    if (value != 0
        && write_checked(&p[word++], make_record(i & 0xf, i >> 4, value, SETTING_CRC_SEED))) {
      return -1;
    }
  }
  if (write_checked(&p[1], sequence) || write_checked(&p[0], PAGE_MAGIC)) {
    return -1;
  }
  active_page = page;
  active_sequence = sequence;
  next_word = word;
  return 0;
}

static int append_changes(const store_t *store)
{
  uint32_t *p = log_page(active_page);

  for (int i = 0; i < STORE_PATTERNS; i++) {
    for (int s = 0; s < STORE_STEPS; s++) {
      uint16_t value = store->patterns[i][s];
      if (value != saved.patterns[i][s]
          && write_checked(&p[next_word++], make_record(i, s, value, PATTERN_CRC_SEED))) {
        return -1;
      }
    }
  }
  for (int i = 0; i < STORE_SETTINGS; i++) {
    uint16_t value = store->settings[i];
    if (value != saved.settings[i]
        && write_checked(&p[next_word++], make_record(i & 0xf, i >> 4, value, SETTING_CRC_SEED))) {
      return -1;
    }
  }
  return 0;
}

int patstore_save(const store_t *store)
{
  int changes = count_changes(store);
  int result;

  if (changes == 0) {
    return 0;
  }
  if (active_page < 0 || next_word + (uint32_t)changes > PAGE_WORDS) {
    result = start_new_page(store);
  } else {
    result = append_changes(store);
  }
  if (result == 0) {
    saved = *store;
  }
  return result;
}
