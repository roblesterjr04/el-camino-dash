#!/usr/bin/env python3
"""Write the files to mill, drill and build BenchBoardTH at home into BenchBoardTH/mill:

    gerbers/BenchBoardTH-B_Cu.gbl          bottom copper: isolation-mill it (FlatCAM, pcb2gcode, CopperCAM, ...)
    gerbers/BenchBoardTH-Edge_Cuts.gm1     outline: cut it out last
    gerbers/BenchBoardTH.drl               every hole in one Excellon file (mm), parts, wire links, mounting holes
    gerbers/BenchBoardTH-F_Silkscreen.gto  parts' outlines, legends and the wire links (optional: toner / UV ink)
    BenchBoardTH_bottom_copper_1to1.pdf    the bottom copper at 1:1, seen from the top, for toner transfer or etching
                                           (print it as is, lay it face down on the copper)
    BenchBoardTH_top_assembly.pdf          where every part and every wire link goes, seen from the top
    BenchBoardTH_wire_links.csv            every wire link: its net, its pads (mm from the bottom-left corner,
                                           seen from the top) and the wire's length

Coordinates in the Gerbers and the drill file are from the board's bottom-left corner (the aux origin
gen_pcb.py sets), seen from the top. Mill the bottom with the board flipped: most CAM tools mirror the bottom layer
for you (FlatCAM: Mirror, axis X, around the board's centre; pcb2gcode: --mirror-axis).

    python3 generate/mill_export.py           (KiCad's python for the wire-link table: it reads the board)
"""
import csv
import glob
import os
import subprocess
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
KICAD = '/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli'
CLI = os.environ.get('KICAD_CLI', KICAD if os.path.exists(KICAD) else 'kicad-cli')
PCB = os.path.join(ROOT, 'BenchBoardTH.kicad_pcb')
OUT = os.path.join(ROOT, 'mill')
GBR = os.path.join(OUT, 'gerbers')


def run(*args):
    subprocess.check_call([CLI, *args], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    os.makedirs(GBR, exist_ok=True)
    for f in glob.glob(os.path.join(GBR, '*')):
        os.remove(f)
    run('pcb', 'export', 'gerbers', '--use-drill-file-origin', '-l', 'B.Cu,F.Silkscreen,Edge.Cuts', '-o', GBR, PCB)
    for f in glob.glob(os.path.join(GBR, '*.gbrjob')):
        os.remove(f)
    run('pcb', 'export', 'drill', '--drill-origin', 'plot', '--excellon-units', 'mm', '--generate-map', '--map-format', 'pdf',
        '-o', GBR + '/', PCB)
    run('pcb', 'export', 'pdf', '--mode-single', '-l', 'B.Cu,Edge.Cuts', '--black-and-white', '--drill-shape-opt', '2',
        '-o', os.path.join(OUT, 'BenchBoardTH_bottom_copper_1to1.pdf'), PCB)
    run('pcb', 'export', 'pdf', '--mode-single', '-l', 'F.Silkscreen,F.Fab,Edge.Cuts', '--include-border-title',
        '-o', os.path.join(OUT, 'BenchBoardTH_top_assembly.pdf'), PCB)
    with zipfile.ZipFile(os.path.join(OUT, 'BenchBoardTH_mill.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
        for f in sorted(glob.glob(os.path.join(GBR, '*'))):
            z.write(f, os.path.basename(f))
    try:
        import pcbnew
    except ImportError:
        print('no pcbnew module: wire-link table not written (run with KiCad\'s python)')
        return
    b = pcbnew.LoadBoard(PCB)
    o = b.GetDesignSettings().GetAuxOrigin()
    rows = []
    for fp in b.GetFootprints():
        ref = fp.GetReference()
        if not ref.startswith('W'):
            continue
        pads = [p.GetPosition() for p in fp.Pads()]
        segs = [g for g in fp.GraphicalItems() if g.GetClass() == 'PCB_SHAPE']
        length = sum(((g.GetEnd().x - g.GetStart().x) ** 2 + (g.GetEnd().y - g.GetStart().y) ** 2) ** 0.5 for g in segs) / 1e6
        rows.append((int(ref[1:]), ref, fp.Pads()[0].GetNetname().lstrip('/'), len(pads),
                     '  '.join('(%.2f, %.2f)' % ((p.x - o.x) / 1e6, (o.y - p.y) / 1e6) for p in pads), '%.0f' % length))
    rows.sort()
    with open(os.path.join(OUT, 'BenchBoardTH_wire_links.csv'), 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['Link', 'Net', 'Pads', 'Pad positions (x, y mm from the bottom-left corner, seen from the top)', 'Wire length (mm)'])
        for r in rows:
            w.writerow(r[1:])
    print('wrote %s: Gerbers, drill, PDFs, %d wire links (%.0f mm of wire)' % (OUT, len(rows), sum(float(r[5]) for r in rows)))


if __name__ == '__main__':
    main()
