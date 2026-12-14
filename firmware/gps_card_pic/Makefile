# DigiDash GPS card rev B (GPSCard2/, PIC18F26Q83). Needs Microchip XC8 (free; v4 tested) and its PIC18F-Q DFP (from MPLAB X Tools > Packs).
#   make            build/gps_card.hex
#   make flash      program it with an MPLAB Snap (TOOL=PK4 / PK5 for a PICkit), card powered from its slot
#   make test       the host tests (no XC8 needed)
XC8 ?= $(or $(shell command -v xc8-cc),$(lastword $(sort $(wildcard /Applications/microchip/xc8/v*/bin/xc8-cc))))
# XC8 v3+ wants the device pack named: the newest PIC18F-Q DFP that MPLAB X downloaded, else the one it ships with
DFP ?= $(lastword $(sort $(wildcard $(HOME)/.mchp_packs/Microchip/PIC18F-Q_DFP/*/xc8) $(wildcard /Applications/microchip/mplabx/v*/packs/Microchip/PIC18F-Q_DFP/*/xc8)))
MPLABX ?= $(lastword $(sort $(wildcard /Applications/microchip/mplabx/v*)))
IPECMD ?= $(MPLABX)/mplab_platform/mplab_ipe/bin/ipecmd.sh
TOOL ?= SNAP

COMMON := ../pic_common
SRC := src/main.c src/hw_pic.c src/nmea.c src/gps_out.c src/gps_ui.c $(COMMON)/pic_base.c $(COMMON)/hw_can.c $(COMMON)/elc_can.c
EXTRA ?=
CFLAGS := -mcpu=18F26Q83 $(if $(DFP),-mdfp=$(DFP)) -std=c99 -O2 -Wall -mwarn=-3 -I src -I $(COMMON) $(EXTRA)

build/gps_card.hex: $(SRC) $(wildcard src/*.h) $(wildcard $(COMMON)/*.h)
	mkdir -p build
	$(XC8) $(CFLAGS) $(SRC) -o build/gps_card.elf
	@ls -l build/gps_card.hex

flash: build/gps_card.hex
	# -W is deliberately absent: the card is powered from its slot, never from the programmer
	"$(IPECMD)" -TP$(TOOL) -P18F26Q83 -M -F"$(CURDIR)/build/gps_card.hex" -OL

test:
	test/host/run_tests.sh

clean:
	rm -rf build

.PHONY: flash test clean
