/* The Makefile writes memory.ld for the model's flash size, less 52K at the top for saved
 * patterns and knob animation. */
INCLUDE memory.ld

__stack_top = ORIGIN(RAM) + LENGTH(RAM);
/* The stack grows down from the top into whatever .bss leaves, with nothing to stop it: futel
 * has been measured at 1248 bytes deep (tools/stackcheck.py), and once ran 700 past the end of
 * .bss into the knob moves' index. Keep this much clear. */
__stack_size = 2048;

SECTIONS
{
  .text :
  {
    KEEP(*(.vectors))
    /* The firmware info block (src/fwinfo.h) at a fixed address, for tools to find. */
    ASSERT(. <= 0x100, "the vector table runs into the firmware info block");
    . = 0x100;
    KEEP(*(.fwinfo))
    *(.text*)
    *(.rodata*)
  } > FLASH

  .data :
  {
    __data_start = .;
    *(.ramfunc*)
    *(.data*)
    . = ALIGN(4);
    __data_end = .;
  } > RAM AT > FLASH
  __data_load = LOADADDR(.data);
  __image_end = LOADADDR(.data) + SIZEOF(.data);

  .bss (NOLOAD) :
  {
    __bss_start = .;
    /* The most aligned first (dma_blocks, 512), so none pads. But that puts .bss on a 512-byte
     * boundary: .data a byte over 512 costs nearly 512 more. Keep initialised statics out of
     * .data (zero them, and set them on first use). */
    *(SORT_BY_ALIGNMENT(.bss*))
    *(COMMON)
    . = ALIGN(4);
    __bss_end = .;
  } > RAM
}
ASSERT(__bss_end + __stack_size <= __stack_top, "RAM: .bss leaves less than __stack_size for the stack")
