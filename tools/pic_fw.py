#!/usr/bin/env python3
"""The PIC slot cards' firmware files, from the CAN bootloader's and the app's .hex (firmware/pic_boot/README.md).

    python3 tools/pic_fw.py --boot BOOT.hex --app APP.hex --product 9 --variant radio-card --fw 2 \
        --full radio-card-full.hex --elcfw radio-card.elcfw

  <card>-full.hex   for the programmer, once per card (make flash): the bootloader (0x0000-0x3FFF), the app
                    (0x4000-), the configuration bits, and the bootloader's "app valid" marker in the EEPROM, so the
                    card starts the app at once.
  <card>.elcfw      for every update after that, over CAN (tools/fw_update.py, the console): the app's flash from
                    0x4000 behind the .elcfw header, flagged as a card image.

Checks: the bootloader stays below 0x4000, the app above it, and both carry the same configuration bits.
"""
from __future__ import annotations

import argparse
import os
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "firmware", "scripts"))
import elc_fw  # noqa: E402

APP_BASE = 0x4000
FLASH_END = 0x10000
CONFIG = range(0x300000, 0x300024)
EEPROM = 0x380000
EE_MARK, EE_SIZE, EE_CRC = 0x3F0, 0x3F2, 0x3F6


def read_hex(path: str) -> dict[int, int]:
    mem: dict[int, int] = {}
    base = 0
    for n, line in enumerate(open(path), 1):
        line = line.strip()
        if not line:
            continue
        if line[0] != ":":
            raise ValueError("%s:%d: not Intel hex" % (path, n))
        raw = bytes.fromhex(line[1:])
        if sum(raw) & 0xFF:
            raise ValueError("%s:%d: bad checksum" % (path, n))
        count, addr, kind, data = raw[0], (raw[1] << 8) | raw[2], raw[3], raw[4:4 + raw[0]]
        if kind == 0:
            for i, b in enumerate(data):
                mem[base + addr + i] = b
        elif kind == 1:
            break
        elif kind == 4:
            base = ((data[0] << 8) | data[1]) << 16
        elif kind == 2:
            base = ((data[0] << 8) | data[1]) << 4
        del count
    return mem


def write_hex(path: str, mem: dict[int, int]) -> None:
    out = []
    upper = -1
    addrs = sorted(mem)
    i = 0
    while i < len(addrs):
        a = addrs[i]
        if a >> 16 != upper:
            upper = a >> 16
            rec = bytes([2, 0, 0, 4, upper >> 8, upper & 0xFF])
            out.append(":" + (rec + bytes([-sum(rec) & 0xFF])).hex().upper())
        run = [mem[a]]
        while (i + len(run) < len(addrs) and addrs[i + len(run)] == a + len(run) and len(run) < 16
               and (a + len(run)) >> 16 == upper):
            run.append(mem[a + len(run)])
        rec = bytes([len(run), (a >> 8) & 0xFF, a & 0xFF, 0]) + bytes(run)
        out.append(":" + (rec + bytes([-sum(rec) & 0xFF])).hex().upper())
        i += len(run)
    out.append(":00000001FF")
    open(path, "w").write("\n".join(out) + "\n")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--boot", required=True)
    ap.add_argument("--app", required=True)
    ap.add_argument("--product", type=lambda s: int(s, 0), required=True)
    ap.add_argument("--variant", required=True)
    ap.add_argument("--fw", type=int, required=True)
    ap.add_argument("--full", required=True, help="the .hex to write for the programmer")
    ap.add_argument("--elcfw", required=True, help="the .elcfw to write for updates over CAN")
    a = ap.parse_args()

    boot, app = read_hex(a.boot), read_hex(a.app)
    bad = [x for x in boot if APP_BASE <= x < FLASH_END]
    if bad:
        sys.exit("%s: the bootloader reaches 0x%04X, past 0x%04X" % (a.boot, max(bad), APP_BASE - 1))
    # XC8 moves the reset vector with -mcodeoffset but leaves the interrupt vectors (0x08 high, 0x18 low: the IVT
    # chips with MVECEN = OFF) where they are. The bootloader's vectors jump to APP_BASE + 0x08 / + 0x18, which the
    # app keeps free (-mreserve=rom@0x4004:0x401B): its own vector instructions go there.
    for vec in (0x08, 0x18):
        for i in range(4):
            if vec + i in app:
                if APP_BASE + vec + i in app:
                    sys.exit("%s: 0x%04X is in use; build the app with -mreserve=rom@0x%04X:0x%04X" % (
                        a.app, APP_BASE + vec + i, APP_BASE + 4, APP_BASE + 0x1B))
                app[APP_BASE + vec + i] = app.pop(vec + i)
    bad = [x for x in app if x < APP_BASE]
    if bad:
        sys.exit("%s: the app has code at 0x%04X, below 0x%04X (built without -mcodeoffset=0x%X?)" % (
            a.app, min(bad), APP_BASE, APP_BASE))
    diff = [x for x in CONFIG if x in boot and x in app and boot[x] != app[x]]
    if diff:
        sys.exit("configuration bits differ between the bootloader and the app at 0x%06X (pic_config.h)" % diff[0])

    code = [x for x in app if APP_BASE <= x < FLASH_END]
    if not code:
        sys.exit("%s: no app code" % a.app)
    end = max(code) + 1
    end += end & 1  # whole words
    image = bytes(app.get(x, 0xFF) for x in range(APP_BASE, end))
    crc = zlib.crc32(image) & 0xFFFFFFFF

    full = {x: b for x, b in boot.items() if x < APP_BASE or x in CONFIG}
    full.update({x: b for x, b in app.items() if APP_BASE <= x < FLASH_END})
    full.update({x: b for x, b in app.items() if EEPROM <= x < EEPROM + EE_MARK})  # the app's own EEPROM data, if any
    marker = bytes([0x5A, 0xA5]) + len(image).to_bytes(4, "little") + crc.to_bytes(4, "little")
    for i, b in enumerate(marker):
        full[EEPROM + EE_MARK + i] = b
    write_hex(a.full, full)

    data = elc_fw.make_header(image, a.product, a.variant, a.fw, commit=elc_fw.git_commit(HERE),
                              flags=elc_fw.FLAG_CARD_IMAGE) + image
    elc_fw.check_file(data)
    open(a.elcfw, "wb").write(data)
    used = sum(1 for x in boot if x < APP_BASE)
    print("%s: bootloader %d bytes + app %d bytes of %d (%.0f%%)" % (
        os.path.basename(a.full), used, len(image), FLASH_END - APP_BASE, 100.0 * len(image) / (FLASH_END - APP_BASE)))
    print("%s: %s" % (os.path.basename(a.elcfw), elc_fw.describe(elc_fw.parse_header(data))))


if __name__ == "__main__":
    main()
