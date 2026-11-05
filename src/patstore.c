/* A log of pattern changes in the top pages of flash.
 *
 * Only the newest valid page counts. It starts with a magic word and a sequence number, then
 * holds a snapshot of every non-empty step, then a record for each later change. When a page
 * fills, the next one gets a fresh snapshot. Its magic is written last, so losing power part way
 * leaves the previous page in charge. Rotating through pages spreads out the wear: flash pages
 * are rated for 20,000 erases.
 *
 * Records are one word each: value (16 bits), pattern (4), step (4), CRC-8 of those. A record
 * cut short by power loss fails its CRC and is skipped.
 */
#include "patstore.h"

#define LOG_PAGES 8 /* the linker script keeps firmware out of these */
#define PAGE_BYTES 2048U
#define PAGE_WORDS (PAGE_BYTES / 4)
#define PAGE_MAGIC 0x504F4C47UL /* "POLG" */
#define HEADER_WORDS 2
#define BLANK 0xFFFFFFFFUL
#define FLASH_TIMEOUT 400000

#define RAMFUNC __attribute__((section(".ramfunc"), long_call, noinline))

static uint16_t saved[STORE_PATTERNS][STORE_STEPS];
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

static uint32_t record_crc(uint32_t body)
{
  uint32_t crc = 0;

  for (int bit = 31; bit >= 8; bit--) {
    uint32_t in = ((body >> bit) ^ (crc >> 7)) & 1;
    crc = (crc << 1) & 0xff;
    if (in) {
      crc ^= 0x07;
    }
  }
  return crc;
}

static uint32_t make_record(int pattern, int step, uint16_t value)
{
  uint32_t body = ((uint32_t)value << 16) | ((uint32_t)pattern << 12) | ((uint32_t)step << 8);
  return body | record_crc(body);
}

static int write_checked(uint32_t *address, uint32_t value)
{
  return (flash_write_word(address, value) == 0 && *address == value) ? 0 : -1;
}

void patstore_load(uint16_t patterns[STORE_PATTERNS][STORE_STEPS])
{
  active_page = -1;
  for (int page = 0; page < LOG_PAGES; page++) {
    uint32_t *p = log_page(page);
    if (p[0] == PAGE_MAGIC && (active_page < 0 || p[1] - active_sequence < 0x80000000UL)) {
      active_page = page;
      active_sequence = p[1];
    }
  }
  for (int i = 0; i < STORE_PATTERNS; i++) {
    for (int s = 0; s < STORE_STEPS; s++) {
      saved[i][s] = 0;
    }
  }
  if (active_page >= 0) {
    uint32_t *p = log_page(active_page);
    uint32_t word = HEADER_WORDS;
    for (; word < PAGE_WORDS && p[word] != BLANK; word++) {
      uint32_t record = p[word];
      if (record_crc(record & 0xFFFFFF00UL) == (record & 0xff)) {
        saved[(record >> 12) & 0xf][(record >> 8) & 0xf] = (uint16_t)(record >> 16);
      }
    }
    next_word = word;
  }
  for (int i = 0; i < STORE_PATTERNS; i++) {
    for (int s = 0; s < STORE_STEPS; s++) {
      patterns[i][s] = saved[i][s];
    }
  }
}

static int count_changes(uint16_t patterns[STORE_PATTERNS][STORE_STEPS])
{
  int changes = 0;

  for (int i = 0; i < STORE_PATTERNS; i++) {
    for (int s = 0; s < STORE_STEPS; s++) {
      changes += patterns[i][s] != saved[i][s];
    }
  }
  return changes;
}

int patstore_changed(uint16_t patterns[STORE_PATTERNS][STORE_STEPS])
{
  return count_changes(patterns) != 0;
}

static int start_new_page(uint16_t patterns[STORE_PATTERNS][STORE_STEPS])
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
      if (patterns[i][s] != 0) {
        if (write_checked(&p[word++], make_record(i, s, patterns[i][s]))) {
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
  next_word = word;
  return 0;
}

int patstore_save(uint16_t patterns[STORE_PATTERNS][STORE_STEPS])
{
  int changes = count_changes(patterns);

  if (changes == 0) {
    return 0;
  }
  if (active_page < 0 || next_word + (uint32_t)changes > PAGE_WORDS) {
    if (start_new_page(patterns)) {
      return -1;
    }
  } else {
    uint32_t *p = log_page(active_page);
    for (int i = 0; i < STORE_PATTERNS; i++) {
      for (int s = 0; s < STORE_STEPS; s++) {
        if (patterns[i][s] != saved[i][s]) {
          if (write_checked(&p[next_word++], make_record(i, s, patterns[i][s]))) {
            return -1;
          }
        }
      }
    }
  }
  for (int i = 0; i < STORE_PATTERNS; i++) {
    for (int s = 0; s < STORE_STEPS; s++) {
      saved[i][s] = patterns[i][s];
    }
  }
  return 0;
}
