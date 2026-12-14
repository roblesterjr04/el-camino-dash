#!/usr/bin/env bash
# Build and run host-side unit tests for the shared gauge code (no ESP32 toolchain needed).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
common="$here/../.."
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

c++ -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined \
  -I "$here" -I "$common/include" -I "$common/../elc_can/include" \
  "$common/src/sensor_packet.cpp" "$here/test_sensor_packet.cpp" \
  -o "$out/test_sensor_packet"
"$out/test_sensor_packet"

c++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-const-variable -O1 -fsanitize=address,undefined \
  -I "$here" -I "$common/include" -I "$common/../elc_can/include" \
  "$common/src/sensor_packet.cpp" "$common/src/sensor_link.cpp" "$common/src/demo_drive.cpp" \
  "$common/../elc_can/src/elc_can_codec.cpp" "$here/test_sensor_link.cpp" \
  -o "$out/test_sensor_link"
"$out/test_sensor_link"
