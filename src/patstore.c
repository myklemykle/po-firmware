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
 * fields for its number, low bits in the pattern field. The CRC seed tells settings and each
 * layer's patterns apart. Effects tracks have their own seeds, with four steps to a record and
 * the step field numbering the record; firmware from before them skips their records.
 *
 * A log page is two flash pages, so a full snapshot of every layer and setting fits in one.
 * Logs from before layers used single flash pages and one layer; they still load, and the
 * first save after starts a new log.
 */
#include "patstore.h"

#define FLASH_PAGE_BYTES 2048U
#define LOG_PAGE_BYTES (2 * FLASH_PAGE_BYTES)
#define LOG_PAGES 4 /* the linker script keeps firmware out of these */
#define PAGE_WORDS (LOG_PAGE_BYTES / 4)
#define PAGE_MAGIC 0x504F4C32UL /* "POL2" */
#define LEGACY_MAGIC 0x504F4C47UL /* "POLG": 8 single flash pages, layer 0 only */
#define LEGACY_PAGES 8
#define LEGACY_PAGE_WORDS (FLASH_PAGE_BYTES / 4)
#define HEADER_WORDS 2
#define BLANK 0xFFFFFFFFUL
#define FLASH_TIMEOUT 400000

static const uint32_t pattern_crc_seed[STORE_LAYERS] = { 0, 0x5A };
static const uint32_t fx_crc_seed[STORE_LAYERS] = { 0x3C, 0xC3 };
#define SETTING_CRC_SEED 0xA5

#define RAMFUNC __attribute__((section(".ramfunc"), long_call, noinline))

static store_t saved;
static int active_page = -1;
static uint32_t active_sequence;
static uint32_t next_word;

static uint32_t *area_start(void)
{
  uint32_t flash_bytes = ((DEVINFO->MSIZE & _DEVINFO_MSIZE_FLASH_MASK) >> _DEVINFO_MSIZE_FLASH_SHIFT)
                         * 1024U;
  return (uint32_t *)(flash_bytes - LOG_PAGES * LOG_PAGE_BYTES);
}

static uint32_t *log_page(int page)
{
  return area_start() + (uint32_t)page * (LOG_PAGE_BYTES / 4);
}

static uint32_t *legacy_page(int page)
{
  return area_start() + (uint32_t)page * (FLASH_PAGE_BYTES / 4);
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
  return area_start();
}

int patstore_erase_area(uint32_t *start, uint32_t bytes)
{
  for (uint32_t offset = 0; offset < bytes; offset += FLASH_PAGE_BYTES) {
    uint32_t *page = start + offset / 4;
    for (uint32_t i = 0; i < FLASH_PAGE_BYTES / 4; i++) {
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

/* The newest page with this magic, or -1. */
static int newest_page(uint32_t *(*page_at)(int), int pages, uint32_t magic, uint32_t *sequence)
{
  int newest = -1;

  for (int page = 0; page < pages; page++) {
    uint32_t *p = page_at(page);
    if (p[0] == magic && (newest < 0 || p[1] - *sequence < 0x80000000UL)) {
      newest = page;
      *sequence = p[1];
    }
  }
  return newest;
}

/* Replay a page's records into saved. Returns where the records end. */
static uint32_t replay(const uint32_t *p, uint32_t words)
{
  uint32_t word = HEADER_WORDS;

  for (; word < words && p[word] != BLANK; word++) {
    uint32_t record = p[word], body = record & 0xFFFFFF00UL, crc = record & 0xff;
    uint32_t field = (record >> 12) & 0xf, step = (record >> 8) & 0xf;
    uint16_t value = (uint16_t)(record >> 16);
    if (record_crc(body, SETTING_CRC_SEED) == crc) {
      uint32_t setting = field | (step << 4);
      if (setting < STORE_SETTINGS) {
        saved.settings[setting] = value;
      }
      continue;
    }
    for (int layer = 0; layer < STORE_LAYERS; layer++) {
      if (record_crc(body, pattern_crc_seed[layer]) == crc) {
        saved.patterns[layer][field][step] = value;
        break;
      }
      if (record_crc(body, fx_crc_seed[layer]) == crc) {
        if (step < STORE_FX_GROUPS) {
          saved.fx[layer][field][step] = value;
        }
        break;
      }
    }
  }
  return word;
}

int patstore_load(store_t *store)
{
  int legacy = 0;

  active_page = newest_page(log_page, LOG_PAGES, PAGE_MAGIC, &active_sequence);
  if (active_page >= 0) {
    next_word = replay(log_page(active_page), PAGE_WORDS);
  } else {
    uint32_t sequence = 0;
    int page = newest_page(legacy_page, LEGACY_PAGES, LEGACY_MAGIC, &sequence);
    if (page >= 0) {
      replay(legacy_page(page), LEGACY_PAGE_WORDS);
      active_sequence = sequence;
      legacy = 1;
    }
  }
  *store = saved;
  return legacy;
}

static int count_changes(const store_t *store)
{
  int changes = 0;

  for (int l = 0; l < STORE_LAYERS; l++) {
    for (int i = 0; i < STORE_PATTERNS; i++) {
      for (int s = 0; s < STORE_STEPS; s++) {
        changes += store->patterns[l][i][s] != saved.patterns[l][i][s];
      }
    }
  }
  for (int i = 0; i < STORE_SETTINGS; i++) {
    changes += store->settings[i] != saved.settings[i];
  }
  for (int l = 0; l < STORE_LAYERS; l++) {
    for (int i = 0; i < STORE_PATTERNS; i++) {
      for (int g = 0; g < STORE_FX_GROUPS; g++) {
        changes += store->fx[l][i][g] != saved.fx[l][i][g];
      }
    }
  }
  return changes;
}

int patstore_changed(const store_t *store)
{
  return count_changes(store) != 0;
}

/* Write a record if it's wanted, failing rather than running off the page. */
static int put(uint32_t *p, uint32_t record)
{
  if (next_word >= PAGE_WORDS) {
    return -1;
  }
  return write_checked(&p[next_word++], record);
}

static int start_new_page(const store_t *store)
{
  int page = (active_page + 1) % LOG_PAGES;
  uint32_t *p = log_page(page);
  uint32_t sequence = active_sequence + 1;

  if (patstore_erase_area(p, LOG_PAGE_BYTES)) {
    return -1;
  }
  next_word = HEADER_WORDS;
  for (int l = 0; l < STORE_LAYERS; l++) {
    for (int i = 0; i < STORE_PATTERNS; i++) {
      for (int s = 0; s < STORE_STEPS; s++) {
        uint16_t value = store->patterns[l][i][s];
        if (value != 0 && put(p, make_record(i, s, value, pattern_crc_seed[l]))) {
          return -1;
        }
      }
    }
  }
  for (int i = 0; i < STORE_SETTINGS; i++) {
    uint16_t value = store->settings[i];
    if (value != 0 && put(p, make_record(i & 0xf, i >> 4, value, SETTING_CRC_SEED))) {
      return -1;
    }
  }
  for (int l = 0; l < STORE_LAYERS; l++) {
    for (int i = 0; i < STORE_PATTERNS; i++) {
      for (int g = 0; g < STORE_FX_GROUPS; g++) {
        uint16_t value = store->fx[l][i][g];
        if (value != 0 && put(p, make_record(i, g, value, fx_crc_seed[l]))) {
          return -1;
        }
      }
    }
  }
  if (write_checked(&p[1], sequence) || write_checked(&p[0], PAGE_MAGIC)) {
    return -1;
  }
  active_page = page;
  active_sequence = sequence;
  return 0;
}

static int append_changes(const store_t *store)
{
  uint32_t *p = log_page(active_page);

  for (int l = 0; l < STORE_LAYERS; l++) {
    for (int i = 0; i < STORE_PATTERNS; i++) {
      for (int s = 0; s < STORE_STEPS; s++) {
        uint16_t value = store->patterns[l][i][s];
        if (value != saved.patterns[l][i][s] && put(p, make_record(i, s, value, pattern_crc_seed[l]))) {
          return -1;
        }
      }
    }
  }
  for (int i = 0; i < STORE_SETTINGS; i++) {
    uint16_t value = store->settings[i];
    if (value != saved.settings[i] && put(p, make_record(i & 0xf, i >> 4, value, SETTING_CRC_SEED))) {
      return -1;
    }
  }
  for (int l = 0; l < STORE_LAYERS; l++) {
    for (int i = 0; i < STORE_PATTERNS; i++) {
      for (int g = 0; g < STORE_FX_GROUPS; g++) {
        uint16_t value = store->fx[l][i][g];
        if (value != saved.fx[l][i][g] && put(p, make_record(i, g, value, fx_crc_seed[l]))) {
          return -1;
        }
      }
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
    uint32_t was = next_word;
    result = start_new_page(store);
    if (result) {
      next_word = was; /* the old page is still the one in charge */
    }
  } else {
    result = append_changes(store);
  }
  if (result == 0) {
    saved = *store;
  }
  return result;
}
