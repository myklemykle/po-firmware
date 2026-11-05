# Test firmware for Pocket Operators. MODEL picks a digit map: PO24, PO16, PO14 or PO12.
MODEL ?= PO16
BUILD := build/$(MODEL)

CC := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
SIZE := arm-none-eabi-size
OPENOCD := ../openocd/src/openocd -s ../openocd/tcl -f interface/cmsis-dap.cfg -c "transport select swd" -f target/efm32.cfg

CFLAGS := -mcpu=cortex-m3 -mthumb -Os -g -Wall -Wextra -std=c11 -ffreestanding \
	-ffunction-sections -fdata-sections -DEFM32LG890F128 -DMODEL_$(MODEL) \
	-Isrc -Ivendor/silabs -Ivendor/cmsis
LDFLAGS := -nostdlib -Wl,--gc-sections -Wl,-Map=$(BUILD)/potest.map -T efm32lg890f128.ld

all: $(BUILD)/potest.bin

$(BUILD)/potest.elf: src/main.c src/startup.c src/lcdmap.h efm32lg890f128.ld Makefile
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(LDFLAGS) src/main.c src/startup.c -o $@
	$(SIZE) $@

$(BUILD)/potest.bin: $(BUILD)/potest.elf
	$(OBJCOPY) -O binary $< $@

# Read-only: is a PO there, and is it locked?
status:
	$(OPENOCD) -f openocd/status.cfg

# PERMANENTLY erases the PO's flash, stock firmware included. Refuses without CONFIRM=erase.
unlock:
	@[ "$(CONFIRM)" = erase ] || (echo "This destroys the stock firmware for good. Use: make unlock CONFIRM=erase"; false)
	$(OPENOCD) -f openocd/unlock.cfg

# Needs an unlocked chip.
flash: $(BUILD)/potest.elf
	$(OPENOCD) -c "set elf $(BUILD)/potest.elf" -f openocd/flash.cfg

clean:
	rm -rf build

.PHONY: all status unlock flash clean
