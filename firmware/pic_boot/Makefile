# The CAN bootloader of the PIC18F26Q83 slot cards (README.md). Needs Microchip XC8 (v4 tested) and its PIC18F-Q DFP.
#   make                  both bootloaders: build/gps-card-boot.hex, build/radio-card-boot.hex
#   make CARD=radio       one of them
#   make test             the host tests (no XC8 needed)
# The cards' own Makefiles build the app above it and the files to flash (`make` there: <card>-full.hex for the
# programmer, <card>.elcfw for updates over CAN).
XC8 ?= $(or $(shell command -v xc8-cc),$(lastword $(sort $(wildcard /Applications/microchip/xc8/v*/bin/xc8-cc))))
MDB ?= $(lastword $(sort $(wildcard /Applications/microchip/mplabx/v*/mplab_platform/bin/mdb.sh)))
DFP ?= $(lastword $(sort $(wildcard $(HOME)/.mchp_packs/Microchip/PIC18F-Q_DFP/*/xc8) $(wildcard /Applications/microchip/mplabx/v*/packs/Microchip/PIC18F-Q_DFP/*/xc8)))

COMMON := $(abspath ../pic_common)
SRC := $(CURDIR)/src/boot_main.c $(CURDIR)/src/boot_core.c $(COMMON)/hw_can.c $(COMMON)/elc_can.c
DEPS := $(SRC) $(wildcard $(CURDIR)/src/*.h) $(wildcard $(COMMON)/*.h)
# 0x0000-0x3FFF only; the legacy interrupt vectors (0x08, 0x18) hold the jumps to the app's
CFLAGS := -mcpu=18F26Q83 $(if $(DFP),-mdfp=$(DFP)) -std=c99 -Os -Wall -mwarn=-3 -I $(CURDIR)/src -I $(COMMON) \
          -mrom=0-3FFF -mreserve=rom@0x8:0x1F -DELC_RX_KEEP=52 -DELC_RX_SLOTS=2 -DCAN_TX_RING=16

GPS_DEFS := -DBOOT_PRODUCT=0x0005 -DBOOT_VARIANT='"gps-card"' -DBOOT_TYPE=3 -DBOOT_NAME='"GPS card bootloader"'
RADIO_DEFS := -DBOOT_PRODUCT=0x0009 -DBOOT_VARIANT='"radio-card"' -DBOOT_TYPE=9 -DBOOT_NAME='"Radio card bootloader"'

CARD ?= all
ifeq ($(CARD),all)
all: build/gps-card-boot.hex build/radio-card-boot.hex
else
all: build/$(CARD)-card-boot.hex
endif

build/gps-card-boot.hex: $(DEPS)
	mkdir -p build/gps
	cd build/gps && $(XC8) $(CFLAGS) $(GPS_DEFS) $(SRC) -o gps-card-boot.elf
	cp build/gps/gps-card-boot.hex $@
	@ls -l $@

build/radio-card-boot.hex: $(DEPS)
	mkdir -p build/radio
	cd build/radio && $(XC8) $(CFLAGS) $(RADIO_DEFS) $(SRC) -o radio-card-boot.elf
	cp build/radio/radio-card-boot.hex $@
	@ls -l $@

test:
	test/host/run_tests.sh

# the NVM side in the MPLAB simulator: a page erased, written and read back, the EEPROM marker (mdb, no hardware)
sim-test: $(DEPS)
	mkdir -p build/sim
	cd build/sim && $(XC8) $(CFLAGS) $(RADIO_DEFS) -DBOOT_SIM_NVM_TEST $(SRC) -o sim.elf
	sed 's|@HEX@|$(CURDIR)/build/sim/sim.elf|' test/sim_nvm.mdb > build/sim/run.mdb
	"$(MDB)" build/sim/run.mdb | grep -E "Stop at|address:|Breakpoint|function|sim_" 

clean:
	rm -rf build

.PHONY: all test sim-test clean
