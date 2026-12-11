#!/usr/bin/env python3
"""Write the files to mill, drill and build BenchBoardTH at home into BenchBoardTH/mill:

    gerbers/BenchBoardTH-F_Cu.gtl          top copper: isolation-mill it (FlatCAM, pcb2gcode, CopperCAM, ...)
    gerbers/BenchBoardTH-B_Cu.gbl          bottom copper: the same, with the board flipped
    gerbers/BenchBoardTH-Edge_Cuts.gm1     outline: cut it out last
    gerbers/BenchBoardTH.drl               every hole in one Excellon file (mm): parts, vias, mounting holes
    gerbers/BenchBoardTH-F_Silkscreen.gto  parts' outlines and legends (optional: toner / UV ink)
    BenchBoardTH_top_copper_1to1.pdf       the top copper at 1:1, mirrored, for toner transfer (print it as is, lay it
                                           face down on the top side)
    BenchBoardTH_bottom_copper_1to1.pdf    the bottom copper at 1:1, seen from the top, i.e. already mirrored for the
                                           bottom side (print it as is, lay it face down on the bottom)
    BenchBoardTH_top_assembly.pdf          where every part goes, seen from the top
    BenchBoardTH_vias.csv                  every via (a wire rivet): its net and position (mm from the bottom-left
                                           corner, seen from the top)

Coordinates in the Gerbers and the drill file are from the board's bottom-left corner (the aux origin
gen_pcb.py sets), seen from the top. Line the two sides up on the four 3.2 mm mounting holes: drill them first, through
the blank into the spoil board, and pin the blank on them for both sides. Mill the top, then flip the blank about the
board's vertical centre line (its X mirror) onto the same pins and mill the bottom: most CAM tools mirror the bottom
layer for you (FlatCAM: Mirror, axis Y, around the board's centre; pcb2gcode: --mirror-axis).

    python3 generate/mill_export.py           (KiCad's python for the via table: it reads the board)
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
    run('pcb', 'export', 'gerbers', '--use-drill-file-origin', '-l', 'F.Cu,B.Cu,F.Silkscreen,Edge.Cuts', '-o', GBR, PCB)
    for f in glob.glob(os.path.join(GBR, '*.gbrjob')):
        os.remove(f)
    run('pcb', 'export', 'drill', '--drill-origin', 'plot', '--excellon-units', 'mm', '--generate-map', '--map-format', 'pdf',
        '-o', GBR + '/', PCB)
    run('pcb', 'export', 'pdf', '--mode-single', '-l', 'B.Cu,Edge.Cuts', '--black-and-white', '--drill-shape-opt', '2',
        '-o', os.path.join(OUT, 'BenchBoardTH_bottom_copper_1to1.pdf'), PCB)
    run('pcb', 'export', 'pdf', '--mode-single', '-l', 'F.Cu,Edge.Cuts', '--black-and-white', '--drill-shape-opt', '2',
        '--mirror', '-o', os.path.join(OUT, 'BenchBoardTH_top_copper_1to1.pdf'), PCB)
    run('pcb', 'export', 'pdf', '--mode-single', '-l', 'F.Silkscreen,F.Fab,Edge.Cuts', '--include-border-title',
        '-o', os.path.join(OUT, 'BenchBoardTH_top_assembly.pdf'), PCB)
    with zipfile.ZipFile(os.path.join(OUT, 'BenchBoardTH_mill.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
        for f in sorted(glob.glob(os.path.join(GBR, '*'))):
            z.write(f, os.path.basename(f))
    try:
        import pcbnew
    except ImportError:
        print('no pcbnew module: via table not written (run with KiCad\'s python)')
        return
    b = pcbnew.LoadBoard(PCB)
    o = b.GetDesignSettings().GetAuxOrigin()
    rows = sorted(((v.GetPosition().x - o.x) / 1e6, (o.y - v.GetPosition().y) / 1e6, v.GetNetname().lstrip('/'))
                  for v in b.GetTracks() if v.GetClass() == 'PCB_VIA')
    with open(os.path.join(OUT, 'BenchBoardTH_vias.csv'), 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['Via', 'Net', 'x (mm from the bottom-left corner, seen from the top)', 'y (mm)'])
        for k, (x, y, n) in enumerate(rows, 1):
            w.writerow(['V%d' % k, n, '%.2f' % x, '%.2f' % y])
    print('wrote %s: Gerbers, drill, PDFs, %d vias' % (OUT, len(rows)))


if __name__ == '__main__':
    main()
