/* The Makefile writes memory.ld for the model's flash size, less 52K at the top for saved
 * patterns and knob animation. */
INCLUDE memory.ld

__stack_top = ORIGIN(RAM) + LENGTH(RAM);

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
    *(SORT_BY_ALIGNMENT(.bss*)) /* the most aligned first (dma_blocks, 512), so none pads */
    *(COMMON)
    . = ALIGN(4);
    __bss_end = .;
  } > RAM
}
