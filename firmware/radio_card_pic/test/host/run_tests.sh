#!/usr/bin/env bash
# Host tests for the PIC radio card (no XC8 needed):
#   test_si.c        the Si4737 driver's I2C bytes against a fake chip, and the RDS decoder
#   test_radio.cpp   the card (radio.c + the shared elc_can.c) on a fake bus with a fake tuner, everything it sends
#                    decoded, everything it is sent encoded, with the C++ protocol library the dash runs
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
src="$here/../../src"
common="$here/../../../pic_common"
lib="$here/../../../elc_can"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
san=(-fsanitize=address,undefined -fno-sanitize-recover=all)
cflags=(-std=c99 -Wall -Wextra -Wpedantic -Werror -O1 -g "${san[@]}" -I "$src" -I "$common" -DELC_CH_MAX_PAYLOAD=220)
cc "${cflags[@]}" "$src/si47xx.c" "$src/rds.c" "$here/test_si.c" -o "$out/test_si"
"$out/test_si"
for f in "$src/radio.c" "$src/rds.c" "$common/elc_can.c" "$here/harness.c"; do
  cc "${cflags[@]}" -c "$f" -o "$out/$(basename "$f" .c).o"
done
c++ -std=c++17 -Wall -Wextra -Werror -O1 -g "${san[@]}" -I "$lib/include" -I "$here" \
  "$here/test_radio.cpp" "$lib/src/elc_chan.cpp" "$lib/src/elc_chan_msg.cpp" "$lib/src/elc_can_codec.cpp" \
  "$out/radio.o" "$out/rds.o" "$out/elc_can.o" "$out/harness.o" -o "$out/test_radio"
"$out/test_radio"
