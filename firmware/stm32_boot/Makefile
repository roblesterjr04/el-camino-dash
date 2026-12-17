# The sensor card's CAN bootloader (STM32G0B1KBU6, rev B). README.md says how it is flashed and used.
#   make            build/sensor-card-boot.hex (and .bin, .elf)
#   make flash      the bootloader alone, over J6 SWD with an ST-Link (normally: `make flash` in ../sensor_card_stm32,
#                   which writes the bootloader and the app together)
# Built with PlatformIO's ARM toolchain and ST's CMSIS headers (no HAL); the transfer logic is ../pic_boot/src/boot_core.c,
# the same file the PIC cards' bootloader uses, and ../pic_common/elc_can.c.
PIO ?= $(HOME)/.platformio/packages
CC := $(PIO)/toolchain-gccarmnoneeabi/bin/arm-none-eabi-gcc
OBJCOPY := $(PIO)/toolchain-gccarmnoneeabi/bin/arm-none-eabi-objcopy
SIZE := $(PIO)/toolchain-gccarmnoneeabi/bin/arm-none-eabi-size
OPENOCD := $(PIO)/tool-openocd/bin/openocd
OPENOCD_SCRIPTS := $(PIO)/tool-openocd/openocd/scripts
CMSIS_DEV := $(PIO)/framework-arduinoststm32/system/Drivers/CMSIS/Device/ST/STM32G0xx/Include
CMSIS_CORE := $(PIO)/framework-cmsis/CMSIS/Core/Include

ROOT := $(abspath $(CURDIR)/..)
SRC := src/boot_main.c $(ROOT)/pic_boot/src/boot_core.c $(ROOT)/pic_common/elc_can.c
DEFS := -DSTM32G0B1xx -DBOOT_APP_BASE=0x08004000UL -DBOOT_BLOCK=256u -DBOOT_CAPACITY=0x1B800UL \
        -DBOOT_PRODUCT=0x0008u '-DBOOT_VARIANT="sensor-card-b"' -DBOOT_TYPE=3u '-DBOOT_NAME="Sensor card bootloader"' \
        -DELC_RX_KEEP=52 -DELC_RX_SLOTS=2
CFLAGS := -mcpu=cortex-m0plus -mthumb -std=c99 -Os -g -Wall -Wextra -Wno-unused-parameter -ffunction-sections \
          -fdata-sections -ffreestanding -I src -I $(ROOT)/pic_boot/src -I $(ROOT)/pic_common -I $(CMSIS_DEV) \
          -I $(CMSIS_CORE) $(DEFS)
LDFLAGS := -T src/boot.ld -nostartfiles -Wl,--gc-sections -Wl,-Map=build/sensor-card-boot.map --specs=nano.specs

all: build/sensor-card-boot.hex

build/sensor-card-boot.elf: $(SRC) src/stm32_boot.h src/boot.ld $(ROOT)/pic_boot/src/boot_core.h $(ROOT)/pic_common/elc_can.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) $(LDFLAGS) -o $@
	$(SIZE) $@

build/sensor-card-boot.hex: build/sensor-card-boot.elf
	$(OBJCOPY) -O ihex $< $@
	$(OBJCOPY) -O binary $< build/sensor-card-boot.bin

flash: build/sensor-card-boot.hex
	$(OPENOCD) -s $(OPENOCD_SCRIPTS) -f interface/stlink.cfg -f target/stm32g0x.cfg \
	  -c "program $< verify reset exit"

clean:
	rm -rf build

.PHONY: all flash clean
