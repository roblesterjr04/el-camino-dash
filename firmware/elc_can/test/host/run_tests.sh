#!/usr/bin/env bash
# Build and run host-side unit tests for the CAN frame codecs (no ESP32 toolchain needed).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
lib="$here/../.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

c++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-const-variable -Wno-unused-private-field -O1 -fsanitize=address,undefined \
  -I "$lib/include" \
  "$lib/src/elc_can_codec.cpp" "$lib/src/elc_can.cpp" "$lib/src/elc_chan.cpp" "$lib/src/elc_usb_link.cpp" "$here/test_elc_can_codec.cpp" \
  -o "$out/test_elc_can_codec"
"$out/test_elc_can_codec"

c++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-const-variable -O1 -fsanitize=address,undefined \
  -I "$lib/include" \
  "$lib/src/elc_chan.cpp" "$lib/src/elc_chan_msg.cpp" "$lib/src/accessory_can.cpp" "$lib/src/elc_can_codec.cpp" "$here/test_elc_chan.cpp" \
  -o "$out/test_elc_chan"
"$out/test_elc_chan"

c++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-const-variable -O1 -fsanitize=address,undefined \
  -I "$lib/include" \
  "$lib/src/elc_chan.cpp" "$lib/src/elc_chan_msg.cpp" "$lib/src/elc_alerts.cpp" "$lib/src/elc_can_codec.cpp" "$here/test_elc_alerts.cpp" \
  -o "$out/test_elc_alerts"
"$out/test_elc_alerts"

c++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-const-variable -O1 -fsanitize=address,undefined \
  -I "$lib/include" \
  "$lib/src/elc_chan.cpp" "$lib/src/elc_bulk.cpp" "$lib/src/elc_fw.cpp" "$lib/src/elc_can_codec.cpp" "$here/test_elc_bulk.cpp" \
  -o "$out/test_elc_bulk"
"$out/test_elc_bulk"

# the transmit queue: elc_can.cpp as built for the ESP32, on a fake TWAI driver
c++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-const-variable -O1 -fsanitize=address,undefined \
  -DARDUINO_ARCH_ESP32 -I "$here/fake_esp32" -I "$lib/include" \
  "$lib/src/elc_can_codec.cpp" "$lib/src/elc_can.cpp" "$lib/src/elc_chan.cpp" "$here/test_elc_can_tx.cpp" \
  -o "$out/test_elc_can_tx"
"$out/test_elc_can_tx"

c++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-const-variable -O1 -fsanitize=address,undefined \
  -I "$lib/include" \
  "$lib/src/elc_chan.cpp" "$lib/src/elc_chan_msg.cpp" "$lib/src/elc_can_codec.cpp" "$lib/src/elc_audio_stream.cpp" \
  "$here/test_elc_audio_stream.cpp" -o "$out/test_elc_audio_stream"
"$out/test_elc_audio_stream"
