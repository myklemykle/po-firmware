/* Minimal vector table and reset handler. Nothing here uses interrupts. */
#include <stddef.h>
#include <stdint.h>

extern uint32_t __stack_top, __data_load, __data_start, __data_end, __bss_start, __bss_end;
int main(void);

/* GCC may call this even when freestanding. */
void *memset(void *dst, int value, size_t len)
{
  unsigned char *p = dst;
  while (len--) {
    *p++ = (unsigned char)value;
  }
  return dst;
}

void reset_handler(void)
{
  uint32_t *src = &__data_load, *dst = &__data_start;
  while (dst < &__data_end) {
    *dst++ = *src++;
  }
  for (dst = &__bss_start; dst < &__bss_end;) {
    *dst++ = 0;
  }
  main();
  for (;;) {
  }
}

/* A fault spins here, where a debugger can find it. */
static void fault_handler(void)
{
  for (;;) {
  }
}

__attribute__((section(".vectors"), used))
static void (*const vectors[16])(void) = {
  (void (*)(void))&__stack_top,
  reset_handler,
  fault_handler, /* NMI */
  fault_handler, /* HardFault */
  fault_handler, /* MemManage */
  fault_handler, /* BusFault */
  fault_handler, /* UsageFault */
  0, 0, 0, 0,
  fault_handler, /* SVCall */
  fault_handler, /* DebugMon */
  0,
  fault_handler, /* PendSV */
  fault_handler, /* SysTick */
};
