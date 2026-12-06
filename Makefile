# Firmware for Pocket Operators. APP picks the program in src/: potest, lcdtest, dtmf or futel.
# MODEL picks a digit map: PO24, PO33, PO16, PO14 or PO12.
APP ?= potest
MODEL ?= PO24
BUILD := build/$(MODEL)/$(APP)

# Flash size, from DEVINFO on the units we've had. Firmware stops 52K short of the top, where
# saved patterns and knob animation live; patstore finds the top from DEVINFO at run time.
FLASH_KB_PO24 := 256
FLASH_KB_PO33 := 256
FLASH_KB := $(or $(FLASH_KB_$(MODEL)),128)

CC := arm-none-eabi-gcc
OBJCOPY := arm-none-eabi-objcopy
SIZE := arm-none-eabi-size
OPENOCD := ../openocd/src/openocd -s ../openocd/tcl -f interface/cmsis-dap.cfg -c "transport select swd" -f target/efm32.cfg

# Saved patterns and knob animation live in the top DATA_TOP_KB of flash.
DATA_TOP_KB := 52
# And below them, on the 256K units, futel's B kit (src/kit.h), written apart from the firmware.
KIT_KB := $(if $(filter 256,$(FLASH_KB)),80,0)
KIT_AREA := $(shell echo $$((($(FLASH_KB) - $(DATA_TOP_KB) - $(KIT_KB)) * 1024)))
# What the firmware info block (src/fwinfo.h) says this build is.
FW_VERSION := $(shell git describe --always --dirty --tags --abbrev=7)

CFLAGS := -mcpu=cortex-m3 -mthumb -Os -g -Wall -Wextra -std=c11 -ffreestanding \
	-ffunction-sections -fdata-sections -DEFM32LG890F128 -DMODEL_$(MODEL) \
	-DFW_APP='"$(APP)"' -DFW_MODEL='"$(MODEL)"' -DFW_VERSION='"$(FW_VERSION)"' -DDATA_TOP_KB=$(DATA_TOP_KB) \
	-DKIT_AREA=$(KIT_AREA) -DKIT_AREA_BYTES=$(KIT_KB)*1024 \
	-Isrc -Ivendor/silabs -Ivendor/cmsis $(EXTRA_CFLAGS)
LDFLAGS := -nostdlib -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(APP).map -L$(BUILD) -T efm32lg890f128.ld

all: $(BUILD)/$(APP).bin

SOURCES := src/$(APP).c src/board.c src/startup.c src/fwinfo.c
ifeq ($(filter $(APP),potest lcdtest),)
SOURCES += src/audio.c
endif
ifeq ($(APP),futel)
SOURCES += src/patstore.c src/automation.c
CFLAGS += -DFW_KIT # it plays a kit from the kit area, so its info block says where that is
endif

$(BUILD)/memory.ld: Makefile
	mkdir -p $(BUILD)
	echo 'MEMORY { FLASH (rx) : ORIGIN = 0, LENGTH = $(shell echo $$(($(FLASH_KB) - $(DATA_TOP_KB) - $(KIT_KB))))K  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 32K }' > $@

# Rebuilds when the version changes (a commit, or uncommitted changes), not just the sources.
$(BUILD)/version.txt: FORCE
	@mkdir -p $(BUILD)
	@echo '$(FW_VERSION)' | cmp -s - $@ || echo '$(FW_VERSION)' > $@

$(BUILD)/$(APP).elf: $(SOURCES) $(wildcard src/*.h) efm32lg890f128.ld $(BUILD)/memory.ld $(BUILD)/version.txt Makefile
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

# The decoder for the dashboard (tools/celp_wasm.c), which copies build/celp.wasm into its js/.
LLVM ?= /opt/homebrew/opt/llvm/bin
WASM_LD ?= /opt/homebrew/opt/lld/bin/wasm-ld
wasm: build/celp.wasm
build/celp.wasm: tools/celp_wasm.c src/celp.h src/saw_table.h src/celp_kit.h src/kit.h Makefile
	mkdir -p build
	$(LLVM)/clang --target=wasm32 -O2 -ffreestanding -nostdlib -fno-builtin -Isrc -Itools/wasm_include \
		-Wall -Wno-unused-function -c tools/celp_wasm.c -o build/celp_wasm.o
	$(WASM_LD) --no-entry --strip-all -o $@ build/celp_wasm.o

clean:
	rm -rf build

.PHONY: all status unlock flash clean wasm

FORCE:
.PHONY: FORCE
