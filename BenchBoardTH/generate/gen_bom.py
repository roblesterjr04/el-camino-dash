#!/usr/bin/env python3
"""Write BenchBoardTH_BOM.csv from the schematic's netlist (kicad-cli). Every part is through-hole, soldered by hand.

    python3 generate/gen_bom.py

Identical resistors and capacitors are grouped; everything else gets a row of its own. Every placed part has a maker
and a part number (a part without one stops the script). Mounting holes and net ties are not parts: they are left
out. The jumper shunts are loose parts (not placed): they are listed in the notes.
"""
import collections
import csv
import os
import re
import subprocess
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
KICAD = '/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli'
CLI = os.environ.get('KICAD_CLI', KICAD if os.path.exists(KICAD) else 'kicad-cli')
TMP = os.environ.get('TMPDIR', '/tmp')

MPN = {     # ref: (maker, part number)
    'U1': ('Traco Power', 'TSR 2-2450'), 'U2': ('STMicroelectronics', 'LD1117V33'), 'U3': ('Microchip', 'MCP2562-E/P'),
    'D1': ('onsemi', '1N5822RLG'), 'D2': ('Kingbright', 'WP710A10GD'), 'D3': ('Kingbright', 'WP710A10YD'),
    'J1': ('Phoenix Contact', 'MKDS 1,5/ 2-5,08 (1715721)'), 'J3': ('Sullins', 'PPTC152LFBN-RC'), 'J4': ('Sullins', 'PPTC152LFBN-RC'),
    'J9': ('Sullins', 'PRPC020DBAN-M71RC'), 'J12': ('JST', 'S4B-PH-K-S'), 'J14': ('Sullins', 'PRPC006SAAN-RC'),
}
BY_FP = {   # footprint name: (maker, part number), for the plain headers
    'PinHeader_1x02_P2.54mm_Vertical': ('Sullins', 'PRPC002SAAN-RC'),
    'PinHeader_1x03_P2.54mm_Vertical': ('Sullins', 'PRPC003SAAN-RC'),
}
BY_VALUE = {'2N7000': ('onsemi', '2N7000')}
FUSES = {   # radial PTCs, 5.1 mm leads. Bourns MF-R: 60 V up to MF-R090, 30 V above
    '0.5A': ('Bourns', 'MF-R050'), '0.1A': ('Bourns', 'MF-R010'), '0.2A': ('Bourns', 'MF-R020'), '1.5A': ('Bourns', 'MF-R150')}
CAPS = {'47u': ('Panasonic', 'EEU-FR1V470'),          # 47 uF 35 V, 6.3 x 11 mm, 2.5 mm leads, low ESR
        '100n': ('TDK', 'FG28X7R1H104KNT06')}         # 100 nF 50 V X7R, 5 mm leads
NOTES = {'J1': '12 V in: wire entry toward the top edge. A bench adapter: 12 V, 3 A (36 V at most: the module\'s limit)',
         'J3': 'Same socket as DigiDash2\'s slots', 'J4': 'Same socket as DigiDash2\'s slots',
         'J9': 'Right angle, on the bottom edge, pins pointing off the board (the screen plugs onto them)',
         'D1': 'Reverse-polarity diode', 'U1': '7805-pinout switching module: no heatsink',
         'U2': 'About 0.5 W at 0.3 A: no heatsink', 'J12': 'Right edge, opening off the board',
         'J15': 'Audio out: tip L, ring R, sleeve G to a 3.5 mm jack on flying leads'}
SHUNTS = 'Plus 6 loose 2.54 mm jumper shunts (Sullins QPC02SXGN-RC), not placed: IGN, LAMP, REV, TERM, ROLE, spare'


def split(ref):
    m = re.match(r'([A-Z]+)(\d+)', ref)
    return m.group(1), int(m.group(2))


def package(fp):
    n = fp.split(':')[1]
    return {'R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal': 'Axial DIN0207, 10.16 mm',
            'C_Disc_D5.0mm_W2.5mm_P5.00mm': 'Disc / MLCC, 5 mm', 'CP_Radial_D6.3mm_P2.50mm': 'Radial 6.3 mm, 2.5 mm',
            'PTC_Radial_P5.08mm': 'Radial, 5.08 mm'}.get(n, n)


def yageo(val):
    """Yageo MFR-25 metal film, 1/4 W 1 %: '4.7k' -> 4K7, '22k' -> 22K, '120' -> 120R."""
    if val[-1] in 'kK':
        code = val[:-1].replace('.', 'K') if '.' in val else val[:-1] + 'K'
    else:
        code = val + 'R'
    return ('Yageo', 'MFR-25FBF52-%s' % code)


def main():
    xml = os.path.join(TMP, 'benchboardth_bom_netlist.xml')
    subprocess.check_call([CLI, 'sch', 'export', 'netlist', '--format', 'kicadxml', '-o', xml,
                           os.path.join(ROOT, 'BenchBoardTH.kicad_sch')], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    root = ET.parse(xml).getroot()
    pin1 = {}
    for n in root.find('nets'):
        for node in n:
            if node.get('pin') == '1':
                pin1[node.get('ref')] = n.get('name')
    parts = []
    for c in root.find('components'):
        ref = c.get('ref')
        if ref.startswith('#') or re.match(r'(H|NT)\d', ref):
            continue
        parts.append((ref, c.findtext('value'), c.findtext('footprint'), c.findtext('description') or ''))
    groups = collections.OrderedDict()
    for ref, val, fp, descr in sorted(parts, key=lambda t: split(t[0])):
        pre = split(ref)[0]
        key = (pre, val, fp) if pre in ('R', 'C') else (ref,)
        groups.setdefault(key, []).append((ref, val, fp, descr))
    order = {'U': 0, 'L': 1, 'D': 2, 'Q': 3, 'J': 4, 'F': 5, 'R': 6, 'C': 7}
    rows = []
    for items in groups.values():
        ref, val, fp, descr = items[0]
        refs = [i[0] for i in items]
        pre, pkg = split(ref)[0], package(fp)
        if ref in MPN:
            mpn = MPN[ref]
        elif fp.split(':')[1] in BY_FP:
            mpn = BY_FP[fp.split(':')[1]]
        elif val in BY_VALUE:
            mpn = BY_VALUE[val]
        elif pre == 'F':
            mpn = FUSES[val]
        elif pre == 'R':
            mpn = yageo(val)
        elif pre == 'C':
            mpn = CAPS[val]
        else:
            raise SystemExit('no part number for %s (%s, %s)' % (ref, val, fp))
        if len(refs) > 1:
            descr = '%s %s' % (val, {'R': 'resistor, 1 %', 'C': 'capacitor'}[pre])
        note = NOTES.get(ref, '')
        rows.append((order.get(pre, 9), split(ref), [len(refs), ' '.join(refs), mpn, '%s: %s' % (val, descr) if pre in 'RC' and len(refs) == 1 else descr,
                                                   pkg, 'THT', 'Top', note]))
    rows.sort(key=lambda t: (t[0], t[1]))
    out = os.path.join(ROOT, 'BenchBoardTH_BOM.csv')
    with open(out, 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['Qty', 'Designators', 'Manufacturer part', 'Description', 'Package', 'Type', 'Side', 'Notes'])
        for r in rows:
            q, refs, (maker, part) = r[2][:3]
            w.writerow([q, refs, '%s %s' % (maker, part)] + r[2][3:])
        w.writerow(['', '', '', SHUNTS, '', '', '', ''])
        w.writerow(['', '', '', 'Plus insulated hook-up wire (0.5 mm / 24 AWG solid) for the wire links W1.. (see the README)', '', '', '', ''])
    print('wrote %s: %d rows, %d parts' % (out, len(rows), sum(r[2][0] for r in rows)))


if __name__ == '__main__':
    main()
