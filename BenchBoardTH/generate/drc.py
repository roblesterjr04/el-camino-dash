#!/usr/bin/env python3
"""Run KiCad's DRC (with the schematic parity check) on BenchBoardTH.kicad_pcb and print a summary.

Uses kicad-cli (KiCad 8+). Expected result: no errors, 0 unconnected; warnings only: silkscreen (J9 reaches past the
bottom edge on purpose) and footprints that differ from the library (gen_pcb.py enlarges the pads and rounds the
drills for milling).
"""
import collections
import os
import re
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
KICAD = '/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli'
CLI = os.environ.get('KICAD_CLI', KICAD if os.path.exists(KICAD) else 'kicad-cli')
PCB = os.path.join(HERE, '..', 'BenchBoardTH.kicad_pcb')
RPT = os.path.join(os.environ.get('TMPDIR', '/tmp'), 'benchboardth_drc.rpt')

subprocess.call([CLI, 'pcb', 'drc', '--severity-all', '--schematic-parity', '-o', RPT, PCB],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
txt = open(RPT).read()
print('\n'.join(re.findall(r'\*\* Found .*', txt)))
kinds = collections.Counter(re.findall(r'^\[(\w+)\]', txt, re.M))
for k, n in sorted(kinds.items()):
    print('%4d  %s' % (n, k))
print('errors:', len(re.findall(r'; error$', txt, re.M)), '(full report: %s)' % RPT)
