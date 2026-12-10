#!/usr/bin/env python3
"""LTECard_BOM.csv from the schematic's netlist (kicad-cli, KiCad 7 or later): one row per value + footprint, with the
designators, a suggested part where the value alone does not say it, and notes. Edit PART / NOTES for your sourcing."""
import csv
import os
import subprocess
import xml.etree.ElementTree as ET
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
CLI = os.environ.get('KICAD_CLI', 'kicad-cli')
TMP = os.environ.get('TMPDIR', '/tmp')

PART = {  # value -> suggested part (the schematic's values are descriptive)
    'ESP32-S3-WROOM-1-N16R8': 'Espressif ESP32-S3-WROOM-1-N16R8 (16 MB flash, 8 MB octal PSRAM, PCB antenna)',
    'AP7361C-33E': 'Diodes AP7361C-33E-13 (3.3 V, 1 A LDO, SOT-223)',
    'MCP2562-E/SN': 'Microchip MCP2562-E/SN',
    'USBLC6-2SC6': 'ST USBLC6-2SC6',
    'SN74LVC1T45DBV': 'TI SN74LVC1T45DBVR (1-bit dual-supply level shifter, SOT-23-6)',
    'TPS54560BDDA': 'TI TPS54560BDDAR',
    '6.8u': 'Bourns SRP7028A-6R8M (Isat >= 5 A, Irms >= 3 A: check)',
    'B360B': 'Diodes B360B-13-F (3 A, 60 V Schottky, SMB)',
    'BZT52C5V1': 'Nexperia BZT52C5V1 (5.1 V zener, SOD-123)',
    '470u 10V': 'Panasonic EEE-FT1A471AP or equal (470 uF, 10 V, 8 x 10 mm, low ESR)',
    'DigiDash slot': 'right-angle 2 x 15 pin header, 2.54 mm, 6 mm mating pins (e.g. Samtec TSW-115-08-G-D-RA)',
    'LTE core TO MCU': '1 x 7 right-angle male pin header, 2.54 mm',
    'USB-C': 'Amphenol 12401948E412A (USB 2.0 Type-C, mid-mount)',
    'Debug serial': '1 x 3 right-angle pin header, 2.54 mm',
    'RESET': 'C&K PTS810 SJM 250 SMTR LFS (SPST tactile)', 'BOOT': 'C&K PTS810 SJM 250 SMTR LFS (SPST tactile)',
    'LTE green': 'green LED, 0603', 'Wi-Fi blue': 'blue LED, 0603',
}
NOTES = {
    'LTE core TO MCU': 'Not on the BOM: the SIMCom A7670G-LABE core board with its cable (MX1.25 to Dupont), '
                       'an IPEX-to-SMA pigtail and an LTE antenna, foam tape',
    'TPS54560BDDA': 'Set to 3.8 V (R5 38.3k / R6 10.2k); the compensation is the main board\'s 5 V one: check the loop with the 470 uF and the real load',
    'SN74LVC1T45DBV': 'U6 / U7: the UART to the core board, directions set by the ESP32',
}


def main():
    xml = os.path.join(TMP, 'ltecard_bom_netlist.xml')
    subprocess.check_call([CLI, 'sch', 'export', 'netlist', '--format', 'kicadxml', '-o', xml,
                           os.path.join(ROOT, 'LTECard.kicad_sch')], stderr=subprocess.DEVNULL)
    groups = defaultdict(list)
    desc = {}
    for c in ET.parse(xml).getroot().find('components'):
        ref = c.get('ref')
        if ref.startswith('#'):
            continue
        fp = (c.findtext('footprint') or '').split(':')[-1]
        key = (c.findtext('value'), fp)
        groups[key].append(ref)
        f = {e.get('name'): (e.text or '') for e in c.find('fields')} if c.find('fields') is not None else {}
        desc.setdefault(key, []).append(f.get('Description', '') or c.findtext('value'))

    def sortkey(refs):
        return (refs[0].rstrip('0123456789'), int(''.join(ch for ch in refs[0] if ch.isdigit()) or 0))
    rows = []
    for (value, fp), refs in groups.items():
        refs.sort(key=lambda r: (r.rstrip('0123456789'), int(''.join(ch for ch in r if ch.isdigit()) or 0)))
        pkg = fp.split('_')[1] if fp.startswith(('R_', 'C_', 'LED_')) else fp
        smd = 'Mech' if 'MountingHole' in fp else 'THT' if any(k in fp for k in ('PinHeader', 'PinSocket')) else 'SMD'
        rows.append((refs, value, fp, pkg, smd))
    rows.sort(key=lambda r: sortkey(r[0]))
    with open(os.path.join(ROOT, 'LTECard_BOM.csv'), 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['Qty', 'Designators', 'Manufacturer part', 'Description', 'Package', 'Type', 'Side', 'Notes'])
        for refs, value, fp, pkg, smd in rows:
            part = PART.get(value)
            if part is None:  # passives: the value, with the voltage class where the schematic's value implies one
                part = value
            ds = list(dict.fromkeys(desc[(value, fp)]))
            w.writerow([len(refs), ' '.join(refs), part, '; '.join(ds[:4]) + (' ...' if len(ds) > 4 else ''), pkg, smd, 'Top', NOTES.get(value, '')])
    print('wrote LTECard_BOM.csv:', sum(len(r[0]) for r in rows), 'parts in', len(rows), 'lines')


if __name__ == '__main__':
    main()
