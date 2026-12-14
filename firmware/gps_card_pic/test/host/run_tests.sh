#!/usr/bin/env bash
# Host tests for the PIC GPS card (no XC8 needed): the card's logic in test_gps.c, and the CAN bytes it sends checked
# against the C++ protocol library the other boards run (test_vs_elc_can.cpp, ../../../elc_can).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
src="$here/../../src"
common="$here/../../../pic_common"
lib="$here/../../../elc_can"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
san=(-fsanitize=address,undefined -fno-sanitize-recover=all)
cflags=(-std=c99 -Wall -Wextra -Wpedantic -Werror -O1 -g "${san[@]}" -I "$src" -I "$common")
cc "${cflags[@]}" "$common/elc_can.c" "$src/nmea.c" "$src/gps_out.c" "$here/test_gps.c" -o "$out/test_gps"
"$out/test_gps"
cc "${cflags[@]}" -c "$common/elc_can.c" -o "$out/elc_can.o"
for m in nmea gps_out gps_ui; do cc "${cflags[@]}" -c "$src/$m.c" -o "$out/$m.o"; done
c++ -std=c++17 -Wall -Wextra -Werror -O1 -g "${san[@]}" -I "$lib/include" \
  "$here/test_vs_elc_can.cpp" "$lib/src/elc_chan.cpp" "$lib/src/elc_chan_msg.cpp" "$lib/src/elc_can_codec.cpp" \
  "$out/elc_can.o" "$out/nmea.o" "$out/gps_out.o" "$out/gps_ui.o" -o "$out/test_vs_elc_can"
"$out/test_vs_elc_can"
