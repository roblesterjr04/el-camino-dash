#!/usr/bin/env bash
# Host tests for the PIC cards' CAN bootloader (no XC8 needed):
#   test_app.c   which WRITEs make an app hand over to the bootloader (pic_boot_app.c)
#   the bootloader itself (boot_core.c) against the real writer: tools/fw_update.py --test drives boot_pipe.c
#   (lost frames, another card on the bus, another build, a corrupt image), next to the ESP32 targets
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
common="$here/../../../pic_common"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
cc -std=c99 -Wall -Wextra -Wpedantic -Werror -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all \
  -I "$common" "$here/test_app.c" "$common/pic_boot_app.c" "$common/elc_can.c" -o "$out/test_app"
"$out/test_app"
python3 "$here/../../../../tools/fw_update.py" --test
