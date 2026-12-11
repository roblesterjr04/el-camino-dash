# DigiDash radio card rev B (RadioCard2/, PIC18F26Q83). Needs Microchip XC8 v2.x (free) and its PIC18F-Q DFP.
#   make            build/radio_card.hex
#   make flash      program it with a PICkit 4 (TOOL=PK5 for a PICkit 5), card powered from its slot
#   make test       the host tests (no XC8 needed)
XC8 ?= xc8-cc
MPLABX ?= $(lastword $(sort $(wildcard /Applications/microchip/mplabx/v*)))
IPECMD ?= $(MPLABX)/mplab_platform/mplab_ipe/bin/ipecmd.sh
TOOL ?= PK4

COMMON := ../pic_common
SRC := src/main.c src/hw_pic.c src/radio.c src/si47xx.c src/rds.c \
       $(COMMON)/pic_base.c $(COMMON)/hw_can.c $(COMMON)/elc_can.c
EXTRA ?=
# the menu page's preset list (ITEM with 12 options) needs 220-byte transfers, and more room to queue them
CFLAGS := -mcpu=18F26Q83 -std=c99 -O2 -Wall -mwarn=-3 -I src -I $(COMMON) \
          -DELC_CH_MAX_PAYLOAD=220 -DCAN_TX_RING=48 $(EXTRA)

build/radio_card.hex: $(SRC) $(wildcard src/*.h) $(wildcard $(COMMON)/*.h)
	mkdir -p build
	$(XC8) $(CFLAGS) $(SRC) -o build/radio_card.elf
	@ls -l build/radio_card.hex

flash: build/radio_card.hex
	# -W is deliberately absent: the card is powered from its slot, never from the programmer
	"$(IPECMD)" -TP$(TOOL) -P18F26Q83 -M -F"build/radio_card.hex" -OL

test:
	test/host/run_tests.sh

clean:
	rm -rf build

.PHONY: flash test clean
