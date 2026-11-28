/* For tools/celp_wasm.c, built with no C library: what celp.h uses of string.h (defined there). */
#ifndef WASM_STRING_H
#define WASM_STRING_H
void *memset(void *d, int c, unsigned long n);
void *memcpy(void *d, const void *s, unsigned long n);
void *memmove(void *d, const void *s, unsigned long n);
#endif
