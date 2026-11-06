/* Minimal vector table and reset handler. */
#include <stddef.h>
#include <stdint.h>
#include "em_device.h"

extern uint32_t __stack_top, __data_load, __data_start, __data_end, __bss_start, __bss_end;
int main(void);

/* GCC may call these even when freestanding. */
void *memset(void *dst, int value, size_t len)
{
  unsigned char *p = dst;
  while (len--) {
    *p++ = (unsigned char)value;
  }
  return dst;
}

void *memcpy(void *dst, const void *src, size_t len)
{
  unsigned char *d = dst;
  const unsigned char *s = src;
  while (len--) {
    *d++ = *s++;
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

/* Programs that use an interrupt define its handler. */
void USART1_TX_IRQHandler(void) __attribute__((weak, alias("fault_handler")));
void TIMER1_IRQHandler(void) __attribute__((weak, alias("fault_handler")));
void RTC_IRQHandler(void) __attribute__((weak, alias("fault_handler")));
void PendSV_Handler(void) __attribute__((weak, alias("fault_handler")));

__attribute__((section(".vectors"), used))
static void (*const vectors[16 + EXT_IRQ_COUNT])(void) = {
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
  PendSV_Handler,
  fault_handler, /* SysTick */
  [16 + TIMER1_IRQn] = TIMER1_IRQHandler,
  [16 + USART1_TX_IRQn] = USART1_TX_IRQHandler,
  [16 + RTC_IRQn] = RTC_IRQHandler,
};
