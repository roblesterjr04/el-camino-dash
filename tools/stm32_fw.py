#!/usr/bin/env python3
"""The STM32 sensor card's firmware files, from the CAN bootloader's and the app's .bin (firmware/stm32_boot/README.md).

    python3 tools/stm32_fw.py --boot sensor-card-boot.bin --app firmware.bin --product 8 --variant sensor-card-b \
        --fw 2 --full sensor-card-b-full.hex --elcfw sensor-card-b.elcfw

  <card>-full.hex   for the ST-Link, once per card (make flash): the bootloader (0x08000000-0x08003FFF), the app
                    (0x08004000-) and the bootloader's "app valid" record (0x0801F800), so the card starts the app.
  <card>.elcfw      for every update after that, over CAN (tools/fw_update.py, the console): the app's flash from
                    0x08004000 behind the .elcfw header, flagged as a card image.

Checks: the bootloader fits its 16 KB, the app fits below the record, and the app's vectors point into the app.
"""
from __future__ import annotations

import argparse
import os
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "firmware", "scripts"))
import elc_fw  # noqa: E402
from pic_fw import write_hex  # noqa: E402

FLASH = 0x08000000
APP_BASE = 0x08004000
MARK = 0x0801F800
MAGIC = 0x21505041  # firmware/stm32_boot/src/stm32_boot.h


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--boot", required=True, help="the bootloader's .bin (from 0x08000000)")
    ap.add_argument("--app", required=True, help="the app's firmware.bin (from 0x08004000)")
    ap.add_argument("--product", type=lambda s: int(s, 0), required=True)
    ap.add_argument("--variant", required=True)
    ap.add_argument("--fw", type=int, required=True)
    ap.add_argument("--full", required=True, help="the .hex to write for the ST-Link")
    ap.add_argument("--elcfw", required=True, help="the .elcfw to write for updates over CAN")
    a = ap.parse_args()

    boot, image = open(a.boot, "rb").read(), open(a.app, "rb").read()
    if len(boot) > APP_BASE - FLASH:
        sys.exit("%s: %d bytes, past the bootloader's %d" % (a.boot, len(boot), APP_BASE - FLASH))
    if not image or len(image) > MARK - APP_BASE:
        sys.exit("%s: %d bytes, the app has %d" % (a.app, len(image), MARK - APP_BASE))
    sp, pc = int.from_bytes(image[0:4], "little"), int.from_bytes(image[4:8], "little")
    if not (0x20000000 < sp <= 0x20024000 and APP_BASE <= pc < MARK):
        sys.exit("%s: vectors SP 0x%08X, reset 0x%08X: not linked at 0x%08X (board_build.flash_offset)" % (
            a.app, sp, pc, APP_BASE))
    crc = zlib.crc32(image) & 0xFFFFFFFF

    full = {FLASH + i: b for i, b in enumerate(boot)}
    full.update({APP_BASE + i: b for i, b in enumerate(image)})
    record = b"".join(v.to_bytes(4, "little") for v in (MAGIC, len(image), crc, MAGIC ^ 0xFFFFFFFF))
    full.update({MARK + i: b for i, b in enumerate(record)})
    write_hex(a.full, full)

    data = elc_fw.make_header(image, a.product, a.variant, a.fw, commit=elc_fw.git_commit(HERE),
                              flags=elc_fw.FLAG_CARD_IMAGE) + image
    elc_fw.check_file(data)
    open(a.elcfw, "wb").write(data)
    print("%s: bootloader %d bytes + app %d bytes of %d (%.0f%%)" % (
        os.path.basename(a.full), len(boot), len(image), MARK - APP_BASE, 100.0 * len(image) / (MARK - APP_BASE)))
    print("%s: %s" % (os.path.basename(a.elcfw), elc_fw.describe(elc_fw.parse_header(data))))


if __name__ == "__main__":
    main()
