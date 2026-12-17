# The sensor card (rev B) with its CAN bootloader. README.md, "Flashing".
#   make            build/sensor-card-b-full.hex (the bootloader + the app + its "app valid" record, for the ST-Link)
#                   and build/sensor-card-b.elcfw (the app alone, for updates over CAN: tools/fw_update.py)
#   make flash      program the full .hex over J6 SWD with an ST-Link, card powered
# `pio run` alone builds the app; `pio run -t upload` writes only the app (the bootloader, if there, starts it).
PIO_HOME ?= $(HOME)/.platformio
PIO ?= $(PIO_HOME)/penv/bin/pio
OPENOCD := $(PIO_HOME)/packages/tool-openocd/bin/openocd
OPENOCD_SCRIPTS := $(PIO_HOME)/packages/tool-openocd/openocd/scripts
FW := $(shell sed -n 's/^\#define CARD_FW_VERSION \([0-9]*\).*/\1/p' src/card_state.h)
VARIANT := $(shell sed -n 's/^\#define CARD_FW_VARIANT "\([^"]*\)".*/\1/p' src/card_state.h)
BOOT := ../stm32_boot/build/sensor-card-boot.bin
APP := .pio/build/sensorcard2/firmware.bin

all: build/sensor-card-b-full.hex

$(BOOT): $(wildcard ../stm32_boot/src/*) $(wildcard ../pic_boot/src/boot_core.*) ../pic_common/elc_can.c
	$(MAKE) -C ../stm32_boot

$(APP): FORCE
	$(PIO) run

build/sensor-card-b-full.hex: $(APP) $(BOOT) ../../tools/stm32_fw.py
	@mkdir -p build
	python3 ../../tools/stm32_fw.py --boot $(BOOT) --app $(APP) --product 0x0008 --variant $(VARIANT) --fw $(FW) \
	  --full $@ --elcfw build/sensor-card-b.elcfw

flash: build/sensor-card-b-full.hex
	$(OPENOCD) -s $(OPENOCD_SCRIPTS) -f interface/stlink.cfg -f target/stm32g0x.cfg \
	  -c "program $(CURDIR)/$< verify reset exit"

clean:
	rm -rf build
	$(PIO) run -t clean

FORCE:
.PHONY: all flash clean FORCE
