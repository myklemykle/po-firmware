#include "fwinfo.h"

/* The linker script puts this at FWINFO_ADDR. FW_APP, FW_MODEL, FW_VERSION, DATA_TOP_KB and the
 * kit area come from the Makefile. */
extern char __image_end[];

__attribute__((section(".fwinfo"), used))
static const fwinfo_t fwinfo = {
  .magic = FWINFO_MAGIC,
  .layout = FWINFO_LAYOUT,
  .size = sizeof(fwinfo_t),
  .app = FW_APP,
  .model = FW_MODEL,
  .version = FW_VERSION,
  .built = __DATE__ " " __TIME__,
  .image_bytes = (uint32_t)__image_end,
  .data_top_bytes = DATA_TOP_KB * 1024,
  .clock_addr = (uint32_t)&fw_clock,
  .tone_addr = (uint32_t)&fw_tone,
#if defined(FW_KIT) && KIT_AREA_BYTES
  .kit_addr = KIT_AREA,
  .kit_bytes = KIT_AREA_BYTES,
#endif
};
