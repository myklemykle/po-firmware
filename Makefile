# Firmware for Pocket Operators. APP picks the program in src/: potest, dtmf or groove.
# MODEL picks a digit map: PO24, PO16, PO14 or PO12.
APP ?= potest
MODEL ?= PO24
BUILD := build/$(MODEL)/$(APP)

# Flash size, from DEVINFO on the units we've had. Firmware stops 52K short of the top, where
# saved patterns and knob animation live; patstore finds the top from DEVINFO at run time.
FLASH_KB_PO24 := 256
FLASH_KB := $(or $(FLASH_KB_$(MODEL)),128)

CC := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
SIZE := arm-none-eabi-size
OPENOCD := ../openocd/src/openocd -s ../openocd/tcl -f interface/cmsis-dap.cfg -c "transport select swd" -f target/efm32.cfg

CFLAGS := -mcpu=cortex-m3 -mthumb -Os -g -Wall -Wextra -std=c11 -ffreestanding \
	-ffunction-sections -fdata-sections -DEFM32LG890F128 -DMODEL_$(MODEL) \
	-Isrc -Ivendor/silabs -Ivendor/cmsis
LDFLAGS := -nostdlib -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(APP).map -L$(BUILD) -T efm32lg890f128.ld

all: $(BUILD)/$(APP).bin

SOURCES := src/$(APP).c src/board.c src/startup.c
ifneq ($(APP),potest)
SOURCES += src/audio.c
endif
ifeq ($(APP),groove)
SOURCES += src/patstore.c src/automation.c
endif

$(BUILD)/memory.ld: Makefile
	mkdir -p $(BUILD)
	echo 'MEMORY { FLASH (rx) : ORIGIN = 0, LENGTH = $(shell echo $$(($(FLASH_KB) - 52)))K  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 32K }' > $@

$(BUILD)/$(APP).elf: $(SOURCES) $(wildcard src/*.h) efm32lg890f128.ld $(BUILD)/memory.ld Makefile
	$(CC) $(CFLAGS) $(LDFLAGS) $(SOURCES) -lgcc -o $@
	$(SIZE) $@

$(BUILD)/$(APP).bin: $(BUILD)/$(APP).elf
	$(OBJCOPY) -O binary $< $@

# Read-only: is a PO there, and is it locked?
status:
	$(OPENOCD) -f openocd/status.cfg

# PERMANENTLY erases the PO's flash, stock firmware included. Refuses without CONFIRM=erase.
unlock:
	@[ "$(CONFIRM)" = erase ] || (echo "This destroys the stock firmware for good. Use: make unlock CONFIRM=erase"; false)
	$(OPENOCD) -f openocd/unlock.cfg

# Needs an unlocked chip.
flash: $(BUILD)/$(APP).elf
	$(OPENOCD) -c "set elf $(BUILD)/$(APP).elf" -f openocd/flash.cfg

clean:
	rm -rf build

.PHONY: all status unlock flash clean
