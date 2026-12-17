# DigiDash GPS card rev B (GPSCard2/, PIC18F26Q83). Needs Microchip XC8 (free; v4 tested) and its PIC18F-Q DFP (from MPLAB X Tools > Packs).
#   make            build/gps-card-full.hex (the CAN bootloader + the app, for the programmer) and
#                   build/gps-card.elcfw (the app alone, for updates over CAN: tools/fw_update.py)
#   make flash      program the full .hex with an MPLAB Snap (TOOL=PK4 / PK5 for a PICkit), card powered from its
#                   slot. Once per card: after that, updates go over CAN (../pic_boot/README.md)
#   make test       the host tests (no XC8 needed)
XC8 ?= $(or $(shell command -v xc8-cc),$(lastword $(sort $(wildcard /Applications/microchip/xc8/v*/bin/xc8-cc))))
# XC8 v3+ wants the device pack named: the newest PIC18F-Q DFP that MPLAB X downloaded, else the one it ships with
DFP ?= $(lastword $(sort $(wildcard $(HOME)/.mchp_packs/Microchip/PIC18F-Q_DFP/*/xc8) $(wildcard /Applications/microchip/mplabx/v*/packs/Microchip/PIC18F-Q_DFP/*/xc8)))
MPLABX ?= $(lastword $(sort $(wildcard /Applications/microchip/mplabx/v*)))
IPECMD ?= $(MPLABX)/mplab_platform/mplab_ipe/bin/ipecmd.sh
TOOL ?= SNAP

COMMON := ../pic_common
SRC := src/main.c src/hw_pic.c src/nmea.c src/gps_out.c src/gps_ui.c $(COMMON)/pic_base.c $(COMMON)/hw_can.c $(COMMON)/elc_can.c \
       $(COMMON)/pic_boot_app.c
EXTRA ?=
CFLAGS := -mcpu=18F26Q83 $(if $(DFP),-mdfp=$(DFP)) -std=c99 -O2 -Wall -mwarn=-3 -I src -I $(COMMON) \
          -mcodeoffset=0x4000 -mreserve=rom@0x4004:0x401B -DELC_RX_KEEP=52 $(EXTRA)

.DEFAULT_GOAL := all

build/gps_card.hex: $(SRC) $(wildcard src/*.h) $(wildcard $(COMMON)/*.h)
	mkdir -p build
	$(XC8) $(CFLAGS) $(SRC) -o build/gps_card.elf
	@ls -l build/gps_card.hex

FW := $(shell sed -n 's/^\#define FW_VERSION \([0-9]*\)u.*/\1/p' src/main.c)
BOOT := ../pic_boot/build/gps-card-boot.hex

all: build/gps-card-full.hex

$(BOOT): $(wildcard ../pic_boot/src/*) $(wildcard $(COMMON)/*)
	$(MAKE) -C ../pic_boot CARD=gps

build/gps-card-full.hex: build/gps_card.hex $(BOOT) ../../tools/pic_fw.py
	python3 ../../tools/pic_fw.py --boot $(BOOT) --app build/gps_card.hex --product 0x0005 --variant gps-card --fw $(FW) \
	  --full $@ --elcfw build/gps-card.elcfw

flash: build/gps-card-full.hex
	# -W is deliberately absent: the card is powered from its slot, never from the programmer
	"$(IPECMD)" -TP$(TOOL) -P18F26Q83 -M -F"$(CURDIR)/build/gps-card-full.hex" -OL

test:
	test/host/run_tests.sh

clean:
	rm -rf build

.PHONY: all flash test clean
