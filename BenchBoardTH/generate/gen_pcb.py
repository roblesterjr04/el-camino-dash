#!/usr/bin/env python3
"""Build BenchBoardTH.kicad_pcb from the schematic's netlist with KiCad's pcbnew module (KiCad 10).

Run with KiCad's python:  $KIPY generate/gen_pcb.py [--route FREEROUTING_JAR]
  macOS: KIPY=/Applications/KiCad/KiCad.app/Contents/Frameworks/Python.framework/Versions/Current/bin/python3

The bench board (BenchBoard/) with every part through-hole, laid out to be milled at home: 140 x 100 mm, copper on the
BOTTOM side only (B.Cu), every part on the top. Where the bottom copper cannot get across, a wire link on the top side
does: two drilled pads (W1, W2, ...) joined by a short insulated wire, the way single-sided boards have always been
made. Nothing needs plated holes, and nothing is finer than a hobby mill does reliably:

  - tracks 0.6 mm (signals), 0.8 mm (slot power), 1.2 mm (12 V, 5 V, AUX), 1.0 mm (GND); 0.4 mm clearance everywhere
  - pads at least 1.9 mm (2.54 mm pitch) and up to 2.4 mm where there is room; drills rounded up to 0.8 / 1.0 / 1.2 /
    1.5 mm, so five bits drill the board (3.2 mm for the mounting holes)
  - no track between the pins of a 2.54 mm header or IC (a 0.6 mm track and two 0.4 mm gaps do not fit)

Layout as the bench board's: slot 1 and slot 2 in the middle (2x15 sockets, 25.4 mm apart, cards on edge with their
parts side toward the top edge), the screen's right-angle 2x20 header on the bottom edge, its pins past the edge; the
power stage and the jumper / CAN header row along the top edge; the I2S probe, audio and serial on the right.

With --route: Freerouting routes on two layers, the top one priced high and only reachable through vias (the DSN
it gets has the parts' pads on the bottom layer only, and no via under a part). Every run of top-layer track is then
turned into a wire link: its vias become the link's pads (one footprint per link, pads that KiCad treats as joined),
the track itself a line on the silkscreen showing where the wire goes. Then the bottom GND pour.
"""
import json
import os
import re
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET

import numpy as np
import pcbnew
from pcbnew import FromMM, VECTOR2I, EDA_ANGLE

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..'))
KICAD = '/Applications/KiCad/KiCad.app/Contents'
FPDIR = os.environ.get('KICAD_FOOTPRINTS', next((d for d in (KICAD + '/SharedSupport/footprints', '/usr/share/kicad/footprints')
                                                  if os.path.isdir(d)), ''))
LOCAL_FP = os.path.join(ROOT, 'BenchBoardTH.pretty')
CLI = os.environ.get('KICAD_CLI', KICAD + '/MacOS/kicad-cli' if os.path.exists(KICAD + '/MacOS/kicad-cli') else 'kicad-cli')
TMP = os.environ.get('TMPDIR', '/tmp')
SCH = os.path.join(ROOT, 'BenchBoardTH.kicad_sch')
PCB = os.path.join(ROOT, 'BenchBoardTH.kicad_pcb')
mm = FromMM

W, H = 140.0, 100.0         # fits a 100 x 160 mm (Eurocard) copper-clad blank with room to clamp it
SLOT1_Y = 38.0              # slot 1 socket: odd-pin row (the row toward the cards' parts side, north)
SLOT_PITCH = 25.4           # slot 2 is 25.4 mm south of slot 1, as on DigiDash2
SLOT_X = W / 2 - 17.78      # pin 1 at the west end: a card's pin 1 is on its right, seen from its parts side
SCR_X = W / 2 + 24.13       # screen header pad 1 (its pads count westward)
SCR_BODY = 6.58             # 2xN right-angle header: the body's outer face is 6.58 mm past the pad-1 row
HDR_Y = 5.5                 # the top row of jumper / CAN headers
OX, OY = 100.0, 80.0        # board origin on the sheet

# home-milling rules
CLEAR = 0.4                 # copper to copper
EDGE = 0.6                  # copper to the board edge
DRILLS = (0.8, 1.0, 1.2, 1.5, 2.0)
PAD_MAX = 2.4
LINK_PAD, LINK_DRILL = 2.0, 1.0     # wire-link pads (the vias Freerouting places)
TOP_COST = 40.0             # Freerouting's price of a top-layer (wire) track against a bottom one


def P(x, y):
    return VECTOR2I(mm(OX + x), mm(OY + y))


def netlist():
    xml = os.path.join(TMP, 'benchboardth_netlist.xml')
    subprocess.check_call([CLI, 'sch', 'export', 'netlist', '--format', 'kicadxml', '-o', xml, SCH],
                          stderr=subprocess.DEVNULL)
    r = ET.parse(xml).getroot()
    comps = {}
    for c in r.find('components'):
        f = {e.get('name'): (e.text or '') for e in c.find('fields')} if c.find('fields') is not None else {}
        comps[c.get('ref')] = (c.findtext('value'), c.findtext('footprint'), f.get('Datasheet', ''), f.get('Description', ''))
    nets = {}
    for n in r.find('nets'):
        for node in n:
            nets[(node.get('ref'), node.get('pin'))] = n.get('name')
    return comps, nets


def load(fpid):
    lib, name = fpid.split(':')
    path = LOCAL_FP if lib == 'BenchBoardTH' else os.path.join(FPDIR, lib + '.pretty')
    fp = pcbnew.FootprintLoad(path, name)
    assert fp, fpid
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def mill_pads(fp):
    """Pads a hobby mill and a hand drill manage: drills rounded up to the next of DRILLS, pads as large as the pitch
    allows (CLEAR + 0.2 mm between neighbours, at most PAD_MAX), never smaller than they were."""
    pads = [p for p in fp.Pads() if p.GetAttribute() == pcbnew.PAD_ATTRIB_PTH]
    pos = {id(p): (p.GetPosition().x / 1e6, p.GetPosition().y / 1e6) for p in pads}
    for p in pads:
        d = p.GetDrillSize().x / 1e6
        if p.GetDrillShape() == pcbnew.PAD_DRILL_SHAPE_CIRCLE:
            nd = next((x for x in DRILLS if x >= d - (0.1 if d >= 1.5 else 0) - 1e-3), d)   # 1N5822: 1.6 -> 1.5 (1.3 mm leads)
            p.SetDrillSize(VECTOR2I(mm(nd), mm(nd)))
        x, y = pos[id(p)]
        dn = float(min([np.hypot(x - q[0], y - q[1]) for k, q in pos.items() if k != id(p)] or [10.0]))
        t = min(PAD_MAX, dn - CLEAR - 0.2)
        s = p.GetSize(pcbnew.F_Cu)
        w, h = s.x / 1e6, s.y / 1e6
        if abs(w - h) < 1e-3:
            n = max(w, t)
            nw = nh = n
        elif w < h:
            nw = max(w, t)
            nh = max(h, nw)
        else:
            nh = max(h, t)
            nw = max(w, nh)
        p.SetSize(pcbnew.F_Cu, VECTOR2I(mm(nw), mm(nh)))
        if p.GetShape(pcbnew.F_Cu) == pcbnew.PAD_SHAPE_ROUNDRECT:
            p.SetShape(pcbnew.F_Cu, pcbnew.PAD_SHAPE_RECTANGLE)      # pin 1 stays square


# ---------------------------------------------------------------------------------------------- placement plan
# (ref: (x, y, rotation, side)). The slots (J3, J4) and the screen header (J9) are placed and checked in main().
FIXED = {
    'H1': (4.0, 4.0, 0, 'F'), 'H2': (W - 4.0, 4.0, 0, 'F'), 'H3': (4.0, H - 4.0, 0, 'F'), 'H4': (W - 4.0, H - 4.0, 0, 'F'),
    'J1': (19.0, 7.0, 180, 'F'),       # 12 V screw terminal, its wire entry toward the top edge (pad 1 = +12 V east)
    'D1': (41.0, 15.0, 180, 'F'),      # 1N5822, anode (pad 2) west toward the terminal
    'U1': (48.0, 6.5, 90, 'F'),        # TSR 2 module: pins Vin, GND, Vout west to east, its face toward the top edge
    'U2': (66.0, 7.0, 0, 'F'),         # LD1117V33, TO-220 standing, tab toward the top edge: GND, OUT, IN west to east
    'J7': (85.0, HDR_Y, 90, 'F'),      # USB-CAN: H L G, left to right
    'J8': (95.5, HDR_Y, 90, 'F'),      # TERM
    'J2': (102.5, HDR_Y, 90, 'F'),     # IGN
    'J5': (109.5, HDR_Y, 90, 'F'),     # LAMP
    'J6': (116.5, HDR_Y, 90, 'F'),     # REV
    'D3': (124.0, 4.5, 0, 'F'),        # WAKE LED
    'D2': (76.0, 4.5, 0, 'F'),         # power LED
    'J14': (W - 7.0, 30.0, 0, 'F'),    # I2S probe, top to bottom: BCK WS MIC RET MCLK GND
    'J15': (W - 7.0, 50.0, 0, 'F'),    # audio out, top to bottom: L R G
    'J10': (16.0, 82.0, 90, 'F'),      # ROLE: L C R
    'J11': (26.0, 82.0, 90, 'F'),      # sensor serial in
    'J13': (34.0, 82.0, 90, 'F'),      # cluster I2C
    'U3': (98.0, 74.0, 0, 'F'),        # the screen's CAN transceiver, near the screen's CAN pins
    'J12': (W - 6.3, 80.0, 90, 'F'),   # serial port: rotation 90 puts the JST opening on the right edge
}
SIDE = {g: 'F' for g in ('power', 'slot', 'ctrl', 'can', 'screen', 'audio', 'misc')}
ANCHOR = {'power': ['U1', 'U2', 'D2'], 'slot': ['J3', 'J4'], 'ctrl': ['J5', 'J6', 'D3'], 'can': ['U3', 'J7', 'J8'],
          'screen': ['J9', 'J10', 'J11', 'J13'], 'audio': ['J14', 'J15']}
GROUP_ORDER = ['power', 'can', 'screen', 'ctrl', 'slot', 'audio', 'misc']
POWER_NETS = {'+5V', '+3V3', '/VIN', '/VIN_RAW', '/SW12V', '/AUX_12V', '/AUX_GND', '/S1_5V', '/S2_5V', '/S1_12V', '/S2_12V',
              '/S1_3V3', '/S2_3V3', '/S1_BATT', '/S2_BATT'}   # local labels carry the sheet path
HIGH_CURRENT = ('/VIN_RAW', '/VIN', '+5V', '/SW12V', '/AUX_12V', '/AUX_GND')
KEEP_SILK = {'J1', 'J3', 'J4', 'J12', 'J14', 'J15'}   # J9: the SCREEN legend names it
HOLES = [(4.0, 4.0), (W - 4.0, 4.0), (4.0, H - 4.0), (W - 4.0, H - 4.0)]
HOLE_KEEP = 3.6                          # radius kept free of parts around them (M3 standoff)

GRID = 0.2
LOW = re.compile(r'(R|NT)\d')     # parts low enough to sit under a card's parts side
NX, NY = int(round(W / GRID)), int(round(H / GRID))

class Occ:
    """Occupancy grid of one board side (True = taken)."""

    def __init__(self):
        self.a = np.zeros((NY, NX), bool)
        m = int(round(0.3 / GRID))
        self.a[:m, :] = self.a[-m:, :] = True
        self.a[:, :m] = self.a[:, -m:] = True

    def rect(self, x1, y1, x2, y2, pad=0.0):
        i1, i2 = max(0, int(np.floor((x1 - pad) / GRID))), min(NX, int(np.ceil((x2 + pad) / GRID)))
        j1, j2 = max(0, int(np.floor((y1 - pad) / GRID))), min(NY, int(np.ceil((y2 + pad) / GRID)))
        self.a[j1:j2, i1:i2] = True

    def circle(self, cx, cy, r):
        ys, xs = np.mgrid[0:NY, 0:NX]
        self.a |= ((xs + 0.5) * GRID - cx) ** 2 + ((ys + 0.5) * GRID - cy) ** 2 <= r * r

    def free_mask(self, w, h):
        """free[j, i]: a w x h (cells) box with its top-left cell at (i, j) touches nothing."""
        s = np.zeros((NY + 1, NX + 1), np.int32)
        s[1:, 1:] = self.a.cumsum(0).cumsum(1)
        out = np.zeros((NY, NX), bool)
        if w > NX or h > NY:
            return out
        tot = s[h:, w:] - s[:-h, w:] - s[h:, :-w] + s[:-h, :-w]
        out[:NY - h + 1, :NX - w + 1] = tot == 0
        return out


def bb_mm(box):
    return (box.GetLeft() / 1e6 - OX, box.GetTop() / 1e6 - OY, box.GetRight() / 1e6 - OX, box.GetBottom() / 1e6 - OY)


def courtyard(fp, side):
    fp.BuildCourtyardCaches()
    c = fp.GetCourtyard(pcbnew.F_CrtYd if side == 'F' else pcbnew.B_CrtYd)
    if c.OutlineCount() == 0:          # no courtyard on this side: use the pins
        bx = [bb_mm(p.GetBoundingBox()) for p in fp.Pads() if not p.GetNumber().startswith('MP')]
        return (min(v[0] for v in bx) - 0.25, min(v[1] for v in bx) - 0.25,
                max(v[2] for v in bx) + 0.25, max(v[3] for v in bx) + 0.25)
    return bb_mm(c.BBox())


def main():
    route = sys.argv[sys.argv.index('--route') + 1] if '--route' in sys.argv else None
    comps, nets = netlist()
    groups = json.load(open(os.path.join(HERE, 'refs.json')))
    b = pcbnew.BOARD()
    b.SetCopperLayerCount(2)
    ds = b.GetDesignSettings()
    ds.m_CopperEdgeClearance = mm(0.2)
    netobj = {}

    def net(name):
        if name not in netobj:
            n = pcbnew.NETINFO_ITEM(b, name)
            b.Add(n)
            netobj[name] = n
        return netobj[name]

    fps = {}
    side_of = {}
    for ref in sorted(r for r in comps if not r.startswith('#')):
        value, fpid, sheet, descr = comps[ref]
        fp = load(fpid)
        mill_pads(fp)
        fp.SetReference(ref)
        fp.SetValue(value)
        fp.GetField(pcbnew.FIELD_T_DATASHEET).SetText(sheet)     # as in the schematic, so the parity check is clean
        fp.GetField(pcbnew.FIELD_T_DESCRIPTION).SetText(descr)
        fp.SetAttributes(fp.GetAttributes() & ~pcbnew.FP_EXCLUDE_FROM_BOM)
        if not re.match(r'(H|NT)\d', ref):           # every real part goes to the assembler (the audio jack's footprint says not)
            fp.SetAttributes(fp.GetAttributes() & ~pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        for item in list(fp.GraphicalItems()):       # the audio jack's footprint marks the board edge on Edge.Cuts
            if item.GetLayer() == pcbnew.Edge_Cuts:
                fp.Remove(item)
        b.Add(fp)
        for pad in fp.Pads():
            n = nets.get((ref, pad.GetNumber()))
            if n:
                pad.SetNet(net(n))
        fps[ref] = fp
        g = groups.get(ref, {}).get('group', 'misc')
        side_of[ref] = FIXED[ref][3] if ref in FIXED else SIDE[g]

    occ = {'F': Occ(), 'B': Occ()}
    for hx, hy in HOLES:
        occ['F'].circle(hx, hy, HOLE_KEEP)
        occ['B'].circle(hx, hy, HOLE_KEEP)

    def put(ref, x, y, rot, side):
        fp = fps[ref]
        if side == 'B' and not fp.IsFlipped():
            fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        fp.SetOrientation(EDA_ANGLE(rot, pcbnew.DEGREES_T))
        fp.SetPosition(P(x, y))

    def mark(ref):
        """Occupy every courtyard outline of the part (separately: J1's are two hole circles), and for through-hole
        parts their pins on both sides plus the other side's courtyard."""
        fp = fps[ref]
        side = side_of[ref]
        fp.BuildCourtyardCaches()
        tht = fp.GetAttributes() & pcbnew.FP_THROUGH_HOLE
        for s_, lay in (('F', pcbnew.F_CrtYd), ('B', pcbnew.B_CrtYd)):
            if s_ != side and not tht:
                continue
            c = fp.GetCourtyard(lay)
            for k in range(c.OutlineCount()):
                occ[s_].rect(*bb_mm(c.Outline(k).BBox()), pad=0.5)
        if tht:
            for pad in fp.Pads():       # plated pins and locating pegs (non-plated holes) go through both sides
                if pad.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH) and not pad.GetNumber().startswith('MP'):
                    for s_ in ('F', 'B'):
                        occ[s_].rect(*bb_mm(pad.GetBoundingBox()), pad=1.2)

    # the slots: a card's header (right angle, pins off its bottom edge) has pin 1 on its right and pin 3 to its left,
    # seen from its parts side, and its odd row sits farther toward the parts side. With the parts side toward the top
    # edge (north), the socket must have pad 3 east of pad 1 and pad 2 south of pad 1.
    for rot in (0, 90, 180, 270):
        put('J3', 0, 0, rot, 'F')
        q = {p.GetNumber(): p.GetPosition() for p in fps['J3'].Pads()}
        d2 = (q['2'].x - q['1'].x, q['2'].y - q['1'].y)
        d3 = (q['3'].x - q['1'].x, q['3'].y - q['1'].y)
        if d3[0] > 0 and abs(d3[1]) < 1000 and d2[1] > 0 and abs(d2[0]) < 1000:
            break
    else:
        raise SystemExit('no orientation of the slot socket puts pad 3 east of pad 1 and pad 2 south of it')
    for k, ref in enumerate(('J3', 'J4')):
        side_of[ref] = 'F'
        put(ref, SLOT_X, SLOT1_Y + k * SLOT_PITCH, rot, 'F')
        mark(ref)
    # the screen: right-angle 2x20, pins off the bottom edge, its odd row (pad 1's) the upper row of pins, the pads
    # counting westward. That is how the screen's socket meets it standing up (gen_sch.py maps the pads to its pins).
    side_of['J9'] = 'F'
    put('J9', SCR_X, H - SCR_BODY, 270, 'F')
    q = {p.GetNumber(): p.GetPosition() for p in fps['J9'].Pads()}
    assert q['2'].y > q['1'].y and abs(q['2'].x - q['1'].x) < 1000, 'screen header: pad 2 must be south of pad 1'
    assert q['3'].x < q['1'].x and abs(q['3'].y - q['1'].y) < 1000, 'screen header: pad 3 must be west of pad 1'
    mark('J9')
    for ref, (x, y, rot, side) in FIXED.items():
        put(ref, x, y, rot, side)
        mark(ref)
    occ['F'].rect(82.0, 8.4, 121.0, 11.2)           # the header row's legends
    occ['F'].rect(13.0, 85.4, 42.0, 88.4)           # and the screen-side headers'
    occ['F'].rect(4.0, 89.0, 42.0, 94.0)            # the board's name

    # ------------------------------------------------------------------ passives: closest free spot to their pins
    def placed_pads():
        out = {}
        for r in placed:
            for pad in fps[r].Pads():
                n = pad.GetNetname()
                if n:
                    p = pad.GetPosition()
                    out.setdefault(n, []).append((r, p.x / 1e6 - OX, p.y / 1e6 - OY))
        return out

    placed = set(FIXED) | {'J3', 'J4', 'J9'}
    rest = [r for r in fps if r not in placed]

    def prio(r):
        g = groups.get(r, {}).get('group', 'misc')
        nn = {p.GetNetname() for p in fps[r].Pads()}
        return (GROUP_ORDER.index(g), 0 if r.startswith('U') else 1, 0 if (nn & POWER_NETS and 'GND' in nn) else 1,
                0 if fps[r].GetValue() == '100n' else 1, r)

    rest.sort(key=prio)
    xs = (np.arange(NX) + 0.5) * GRID
    ys = (np.arange(NY) + 0.5) * GRID
    # a card stands in each slot, parts side north: from the socket's top up, its parts reach about 12 mm north of
    # the socket. Only low parts (axial resistors, net ties) go in that band.
    band = Occ()
    band.a[:] = False
    for k in range(2):
        y0 = SLOT1_Y + k * SLOT_PITCH
        band.rect(SLOT_X - 3.0, y0 - 12.5, SLOT_X + 35.56 + 3.0, y0)

    def band_free(wc, hc):
        return band.free_mask(wc, hc)

    for ref in rest:
        fp = fps[ref]
        side = side_of[ref]
        g = groups.get(ref, {}).get('group', 'misc')
        anchors = set(ANCHOR.get(g, []))
        pads_by_net = placed_pads()
        best = None
        for rot in (0, 90, 180, 270):
            put(ref, 0, 0, rot, side)
            x1, y1, x2, y2 = courtyard(fp, side)
            x1 -= 0.1
            y1 -= 0.1
            x2 += 0.1
            y2 += 0.1
            wc, hc = int(np.ceil((x2 - x1) / GRID)), int(np.ceil((y2 - y1) / GRID))
            free = occ[side].free_mask(wc, hc)
            if not LOW.match(ref):
                free &= band_free(wc, hc)
            if fp.GetAttributes() & pcbnew.FP_THROUGH_HOLE:
                free &= occ['B' if side == 'F' else 'F'].free_mask(wc, hc)   # its pins come through
            # candidate origin for top-left cell (i, j): x = i*GRID - x1
            cx = xs[None, :] - GRID / 2 - x1
            cy = ys[:, None] - GRID / 2 - y1
            cost = np.zeros((NY, NX))
            for pad in fp.Pads():
                n = pad.GetNetname()
                if not n:
                    continue
                px, py = pad.GetPosition().x / 1e6 - OX, pad.GetPosition().y / 1e6 - OY
                tg = pads_by_net.get(n, [])
                wgt = 1.0
                if n == 'GND':
                    tg = [t for t in tg if side_of[t[0]] == side or fps[t[0]].GetAttributes() & pcbnew.FP_THROUGH_HOLE]
                    wgt = 0.25
                elif n in POWER_NETS:
                    near = [t for t in tg if t[0] in anchors]
                    tg = near or tg
                else:
                    near = [t for t in tg if t[0] in anchors]
                    if near:
                        tg = near
                if not tg:
                    continue
                d = None
                for (_, tx, ty) in tg:
                    dd = np.hypot(cx + px - tx, cy + py - ty)
                    d = dd if d is None else np.minimum(d, dd)
                cost += wgt * d
            cost = np.where(free, cost, np.inf)
            j, i = np.unravel_index(np.argmin(cost), cost.shape)
            if np.isfinite(cost[j, i]) and (best is None or cost[j, i] < best[0]):
                best = (cost[j, i], float(cx[0, i]), float(cy[j, 0]), rot)
        if best is None:
            a = occ[side].a
            for jj in range(0, NY, 3): print("".join("#" if a[jj, ii] else "." for ii in range(0, NX, 2)))
            raise SystemExit("no room for %s (%s) %s" % (ref, side, courtyard(fp, side)))
        _, x, y, rot = best
        put(ref, round(x, 2), round(y, 2), rot, side)
        mark(ref)
        placed.add(ref)

    # ------------------------------------------------------------------ text
    for ref, fp in fps.items():
        t = fp.Reference()
        side = side_of[ref]
        if ref in KEEP_SILK:
            t.SetLayer(pcbnew.F_SilkS if side == 'F' else pcbnew.B_SilkS)
        else:
            t.SetLayer(pcbnew.F_Fab if side == 'F' else pcbnew.B_Fab)
        t.SetTextSize(VECTOR2I(mm(1.0), mm(1.0)))
        t.SetTextThickness(mm(0.15))
        fp.Value().SetVisible(False)
    for ref, dx, dy in [('J3', -6.5, 1.3), ('J4', -6.5, 1.3), ('J1', -2.5, 6.5), ('J15', -4.0, -2.0),
                        ('J14', -4.0, -2.0), ('J12', -4.0, 2.0)]:
        fp = fps[ref]
        t = fps[ref].Reference()
        t.SetTextAngle(EDA_ANGLE(0, pcbnew.DEGREES_T))
        t.SetPosition(P(fp.GetPosition().x / 1e6 - OX + dx, fp.GetPosition().y / 1e6 - OY + dy))

    def silk(s, x, y, size=1.0, layer=pcbnew.F_SilkS, rot=0):
        t = pcbnew.PCB_TEXT(b)
        t.SetText(s)
        t.SetLayer(layer)
        t.SetPosition(P(x, y))
        t.SetTextSize(VECTOR2I(mm(size), mm(size)))
        t.SetTextThickness(mm(0.15 if size < 1.2 else 0.2))
        t.SetTextAngle(EDA_ANGLE(rot, pcbnew.DEGREES_T))
        t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)
        if layer == pcbnew.B_SilkS or layer == pcbnew.B_Cu:
            t.SetMirrored(True)
            t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_RIGHT)
        b.Add(t)

    def legend(ref, names, size=0.9, dy=3.2):
        """Pin names under a header whose pads run left to right (rotation 90)."""
        p1 = fps[ref].GetPosition()
        for k, s in enumerate(names):
            silk(s, p1.x / 1e6 - OX + 2.54 * k - 0.4 * len(s), p1.y / 1e6 - OY + dy, size)

    legend('J7', ['H', 'L', 'G'])
    silk('CAN', 85.0, 10.6)
    silk('TERM', 95.0, 10.6)
    silk('IGN', 102.5, 10.6)
    silk('LAMP', 108.5, 10.6)
    silk('REV', 116.0, 10.6)
    silk('WAKE', 122.0, 8.0)
    silk('PWR', 74.5, 8.0)
    silk('+12V  GND', 12.0, 13.8)
    legend('J10', ['L', 'C', 'R'])
    silk('ROLE: L / R jumper, none = C', 13.0, 87.6, 0.9)
    silk('SENS', 25.0, 85.6, 0.9)
    legend('J13', ['SCL', 'SDA', 'G'])
    for k, s in enumerate(['BCK', 'WS', 'MIC', 'RET', 'MCLK', 'G']):
        silk(s, W - 4.8, 30.0 + 2.54 * k, 0.9)
    for k, s in enumerate(['L', 'R', 'G']):
        silk(s, W - 4.8, 50.0 + 2.54 * k, 0.9)
    silk('AUDIO', W - 9.5, 47.0, 0.9)
    silk('I2S', W - 8.5, 27.0, 0.9)
    for k, s in enumerate(['3V3', 'TX', 'RX', 'G']):          # the serial port's pins, pad 1 lowest
        silk(s, W - 14.5, 80.0 - 2.0 * k, 0.9)
    silk('SLOT 1  (parts side up)', SLOT_X, SLOT1_Y - 4.5, 1.0)
    silk('SLOT 2', SLOT_X, SLOT1_Y + SLOT_PITCH - 4.5, 1.0)
    silk('SCREEN: stands up, facing away', SCR_X - 46.0, H - 10.6, 1.0)
    silk('DIGIDASH BENCH BOARD  rev TH-A', 5.0, 90.5, 1.2)
    silk('through-hole, single-sided: wires W1.. on top', 5.0, 92.8, 0.9)
    # on the copper itself, so it is milled with the tracks: reads right way round from the bottom
    silk('DIGIDASH BENCH TH-A', W - 9.0, H - 2.2, 1.5, pcbnew.B_Cu)

    # ------------------------------------------------------------------ outline
    for a_, e_ in (((0, 0), (W, 0)), ((W, 0), (W, H)), ((W, H), (0, H)), ((0, H), (0, 0))):
        sh = pcbnew.PCB_SHAPE(b)
        sh.SetShape(pcbnew.SHAPE_T_SEGMENT)
        sh.SetLayer(pcbnew.Edge_Cuts)
        sh.SetWidth(mm(0.1))
        sh.SetStart(P(*a_))
        sh.SetEnd(P(*e_))
        b.Add(sh)

    # a ring inside the outline with no tracks or vias (Freerouting only keeps its trace clearance from the edge),
    # and no copper at all around the mounting holes (a standoff and a screw head sit there)
    def rule_area(outline, holes=(), fills=True):
        k = pcbnew.ZONE(b)
        k.SetIsRuleArea(True)
        k.SetDoNotAllowTracks(True)
        k.SetDoNotAllowVias(True)
        k.SetDoNotAllowZoneFills(not fills)
        k.SetDoNotAllowPads(False)
        k.SetDoNotAllowFootprints(False)
        k.SetLayerSet(pcbnew.LSET.AllCuMask(2))
        o = k.Outline()
        o.NewOutline()
        for (x, y) in outline:
            o.Append(mm(OX + x), mm(OY + y))
        for h_ in holes:
            o.NewHole()
            for (x, y) in h_:
                o.Append(mm(OX + x), mm(OY + y), 0, 0)
        b.Add(k)
    e = 1.0
    rule_area([(0, 0), (W, 0), (W, H), (0, H)], [[(e, e), (W - e, e), (W - e, H - e), (e, H - e)]])
    for hx, hy in HOLES:
        rule_area([(float(hx + 3.8 * np.cos(a)), float(hy + 3.8 * np.sin(a))) for a in np.linspace(0, 2 * np.pi, 24, endpoint=False)],
                  fills=False)

    rules(b)
    pcbnew.SaveBoard(PCB, b)
    print('placed', len(fps), 'footprints; wrote', PCB)
    if route:
        freeroute(route)


def fab_origin(b):
    """Fab outputs (Gerbers, drill) measure from the board's bottom-left corner (seen from the top)."""
    b.GetDesignSettings().SetAuxOrigin(VECTOR2I(mm(OX), mm(OY + H)))


NETCLASSES = (('Default', 0.6), ('Power', 0.8), ('HighCurrent', 1.2), ('Ground', 1.0))


def rules(b):
    """Net classes and constraints for a hobby mill, set on the board (SaveBoard writes them to the project file)."""
    fab_origin(b)
    ds = b.GetDesignSettings()
    ds.m_CopperEdgeClearance = mm(EDGE)
    ds.m_MinClearance = mm(CLEAR)
    ds.m_TrackMinWidth = mm(0.5)
    ds.m_MinThroughDrill = mm(0.8)
    ds.m_ViasMinSize = mm(LINK_PAD)
    ds.m_MinViaAnnularWidth = mm(0.4)
    ds.m_MinSilkTextHeight = mm(0.8)
    ds.m_HoleClearance = mm(0.3)
    ds.m_HoleToHoleMin = mm(0.5)
    ds.m_MinResolvedSpokes = 1          # a pin a track already reaches needs only one spoke to the pour
    ns = ds.m_NetSettings
    d = ns.GetDefaultNetclass()
    classes = {'Default': d}
    for name, w in NETCLASSES:
        nc = classes.get(name) or pcbnew.NETCLASS(name)
        nc.SetClearance(mm(CLEAR))
        nc.SetTrackWidth(mm(w))
        nc.SetViaDiameter(mm(LINK_PAD))
        nc.SetViaDrill(mm(LINK_DRILL))
        if name != 'Default':
            nc.SetPriority(0)
            ns.SetNetclass(name, nc)
    ns.ClearNetclassPatternAssignments()
    ns.SetNetclassPatternAssignment('GND', 'Ground')
    for n in sorted(POWER_NETS - set(HIGH_CURRENT)):
        ns.SetNetclassPatternAssignment(n, 'Power')
    for n in HIGH_CURRENT:
        ns.SetNetclassPatternAssignment(n, 'HighCurrent')
    ns.RecomputeEffectiveNetclasses()
    b.SynchronizeNetsAndNetClasses(True)


def via_keepouts(b):
    """No via (a wire link's pad) under a part or a screw head: rule areas over every courtyard, vias only."""
    out = []
    boxes = []
    for fp in b.GetFootprints():
        fp.BuildCourtyardCaches()
        c = fp.GetCourtyard(pcbnew.F_CrtYd)
        for k in range(c.OutlineCount()):
            boxes.append(c.Outline(k).BBox())
    for bb in boxes:
        z = pcbnew.ZONE(b)
        z.SetIsRuleArea(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowTracks(False)
        z.SetDoNotAllowZoneFills(False)
        z.SetDoNotAllowPads(False)
        z.SetDoNotAllowFootprints(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask(2))
        o = z.Outline()
        o.NewOutline()
        for x, y in ((bb.GetLeft(), bb.GetTop()), (bb.GetRight(), bb.GetTop()), (bb.GetRight(), bb.GetBottom()),
                     (bb.GetLeft(), bb.GetBottom())):
            o.Append(x, y)
        b.Add(z)
        out.append(z)
    return out


def strip_top_pads(dsn):
    """The parts' pads exist on the bottom layer only, for the router: a top-layer track (a wire) starts and ends at a
    via (a wire link's pad), never at a part's pin. Vias keep both layers. Adds the layer costs (autoroute_settings)."""
    t = open(dsn).read()
    out, i = [], 0
    for m in re.finditer(r'\(padstack ("[^"]*"|\S+)', t):
        pass
    lines = t.split('\n')
    cur = None
    for ln in lines:
        m = re.match(r'\s*\(padstack ("?)([^"\s]+)', ln)
        if m:
            cur = m.group(2)
        if cur and '[A]' in cur and re.match(r'\s*\(shape \(\w+ F\.Cu', ln):
            continue
        out.append(ln)
    t = '\n'.join(out)
    settings = '''    (autoroute_settings
      (fanout off)
      (autoroute on)
      (postroute on)
      (vias on)
      (via_costs 30)
      (plane_via_costs 5)
      (start_ripup_costs 100)
      (start_pass_no 1)
      (layer_rule F.Cu (active on) (preferred_direction horizontal)
        (preferred_direction_trace_costs %.1f) (against_preferred_direction_trace_costs %.1f))
      (layer_rule B.Cu (active on) (preferred_direction vertical)
        (preferred_direction_trace_costs 1.0) (against_preferred_direction_trace_costs 1.0))
    )
''' % (TOP_COST, TOP_COST)
    i = t.index('    (boundary', t.index('(structure'))        # after the layers: the layer rules name them
    t = t[:i] + settings + t[i:]
    open(dsn, 'w').write(t)


def wire_links(b):
    """Every connected run of top-layer track becomes a wire link: a board-only footprint W<n> whose pads (the run's
    vias, LINK_PAD / LINK_DRILL) KiCad treats as joined (duplicate pad numbers are jumpers), with the run drawn on the
    silkscreen. Vias left without a top track (Freerouting's spares) go too."""
    tracks = [t for t in b.GetTracks() if t.GetClass() == 'PCB_TRACK' and t.GetLayer() == pcbnew.F_Cu]
    vias = [t for t in b.GetTracks() if t.GetClass() == 'PCB_VIA']

    def key(p):
        return (round(p.x / 1e4), round(p.y / 1e4))      # 10 um

    parent = list(range(len(tracks)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    ends = {}
    for i, t in enumerate(tracks):
        for p in (t.GetStart(), t.GetEnd()):
            ends.setdefault(key(p), []).append(i)
    for idx in ends.values():
        for j in idx[1:]:
            parent[find(j)] = find(idx[0])
    runs = {}
    for i in range(len(tracks)):
        runs.setdefault(find(i), []).append(tracks[i])
    via_at = {key(v.GetPosition()): v for v in vias}
    n = 0
    used = set()
    for run in runs.values():
        pts = {key(p) for t in run for p in (t.GetStart(), t.GetEnd())}
        vs = [via_at[k] for k in pts if k in via_at]
        net = run[0].GetNet()
        for t in run:
            b.Delete(t)
        if len(vs) < 2:
            continue            # a stub: its via (if any) goes with the spares below
        n += 1
        add_link(b, n, net, [v.GetPosition() for v in vs])
    for k, v in via_at.items():
        b.Delete(v)
    return n


def add_link(b, n, net, where):
    """Wire link W<n>: a board-only footprint whose pads (at `where`) KiCad treats as joined, the wire on the
    silkscreen as the shortest tree through them."""
    fp = pcbnew.FOOTPRINT(b)
    fp.SetReference('W%d' % n)
    fp.SetValue('wire')
    fp.SetFPID(pcbnew.LIB_ID('BenchBoardTH', 'WireLink'))
    fp.SetAttributes(pcbnew.FP_BOARD_ONLY | pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES | pcbnew.FP_THROUGH_HOLE)
    fp.SetDuplicatePadNumbersAreJumpers(True)
    fp.SetPosition(where[0])
    b.Add(fp)
    for w_ in where:
        pad = pcbnew.PAD(fp)
        pad.SetNumber('1')
        pad.SetAttribute(pcbnew.PAD_ATTRIB_PTH)
        pad.SetShape(pcbnew.F_Cu, pcbnew.PAD_SHAPE_CIRCLE)
        pad.SetSize(pcbnew.F_Cu, VECTOR2I(mm(LINK_PAD), mm(LINK_PAD)))
        pad.SetDrillSize(VECTOR2I(mm(LINK_DRILL), mm(LINK_DRILL)))
        pad.SetLayerSet(pad.PTHMask())
        pad.SetPosition(w_)
        pad.SetNet(net)
        fp.Add(pad)
    pts_ = [(w_.x, w_.y) for w_ in where]
    inside, rest = [pts_[0]], pts_[1:]
    while rest:
        d, a_, e_ = min((np.hypot(p[0] - q[0], p[1] - q[1]), p, q) for p in inside for q in rest)
        s = pcbnew.PCB_SHAPE(fp)
        s.SetShape(pcbnew.SHAPE_T_SEGMENT)
        s.SetLayer(pcbnew.F_SilkS)
        s.SetWidth(mm(0.4))
        s.SetStart(VECTOR2I(int(a_[0]), int(a_[1])))
        s.SetEnd(VECTOR2I(int(e_[0]), int(e_[1])))
        fp.Add(s)
        inside.append(e_)
        rest.remove(e_)
    mx = sum(p[0] for p in pts_) / len(pts_)
    my = sum(p[1] for p in pts_) / len(pts_)
    r = fp.Reference()
    r.SetLayer(pcbnew.F_SilkS)
    r.SetTextSize(VECTOR2I(mm(1.0), mm(1.0)))
    r.SetTextThickness(mm(0.15))
    r.SetPosition(VECTOR2I(int(mx), int(my) - mm(1.0)))
    fp.Value().SetVisible(False)
    fp.Value().SetLayer(pcbnew.F_Fab)
    return fp


def _geo(b):
    """Bottom copper and drills as (kind, geometry, net): 'c' circle (x, y, r), 's' segment (x1, y1, x2, y2, half width),
    'r' rectangle; all in mm on the sheet."""
    out = []
    for t in b.GetTracks():
        if t.GetClass() == 'PCB_VIA':
            p = t.GetPosition()
            out.append(('c', (p.x / 1e6, p.y / 1e6, t.GetWidth(pcbnew.B_Cu) / 2e6), t.GetNetname()))
        elif t.GetLayer() == pcbnew.B_Cu:
            a, e = t.GetStart(), t.GetEnd()
            out.append(('s', (a.x / 1e6, a.y / 1e6, e.x / 1e6, e.y / 1e6, t.GetWidth() / 2e6), t.GetNetname()))
    for fp in b.GetFootprints():
        for pad in fp.Pads():
            if not pad.IsOnLayer(pcbnew.B_Cu) and pad.GetDrillSize().x == 0:
                continue
            bb = pad.GetBoundingBox()
            out.append(('r', (bb.GetLeft() / 1e6, bb.GetTop() / 1e6, bb.GetRight() / 1e6, bb.GetBottom() / 1e6), pad.GetNetname()))
        for g in fp.GraphicalItems():           # the net ties' bridges
            if g.GetLayer() == pcbnew.B_Cu:
                bb = g.GetBoundingBox()
                out.append(('r', (bb.GetLeft() / 1e6, bb.GetTop() / 1e6, bb.GetRight() / 1e6, bb.GetBottom() / 1e6),
                            fp.Pads()[0].GetNetname()))
    return out


def _clear(items, net, x, y, r, gap=CLEAR):
    if not (OX + EDGE + 1.0 + r < x < OX + W - EDGE - 1.0 - r and OY + EDGE + 1.0 + r < y < OY + H - EDGE - 1.0 - r):
        return False
    if any(np.hypot(x - OX - hx, y - OY - hy) < 3.8 + r for hx, hy in HOLES):
        return False
    for kind, g, n in items:
        if n == net:
            continue
        if kind == 'c':
            if np.hypot(x - g[0], y - g[1]) < r + g[2] + gap:
                return False
        elif kind == 's':
            ax, ay, ex, ey, hw = g
            dx, dy = ex - ax, ey - ay
            L = dx * dx + dy * dy
            u = 0 if L == 0 else max(0, min(1, ((x - ax) * dx + (y - ay) * dy) / L))
            if np.hypot(x - ax - u * dx, y - ay - u * dy) < r + hw + gap:
                return False
        elif g[0] - r - gap < x < g[2] + r + gap and g[1] - r - gap < y < g[3] + r + gap:
            return False
    return True


def _seg_clear(items, net, ax, ay, ex, ey, hw):
    n = max(2, int(np.hypot(ex - ax, ey - ay) / 0.1))
    return all(_clear(items, net, ax + (ex - ax) * k / n, ay + (ey - ay) * k / n, hw) for k in range(n + 1))


def close_with_links(b, start):
    """What the router left open: join each stray piece of a net to the rest with a wire link. Each end gets a link
    pad (LINK_PAD) on free bottom copper outside every part's outline, tied to the nearest point of its piece by a short
    straight bottom track; the wire goes across the top."""
    b.BuildConnectivity()
    c = b.GetConnectivity()
    crt = []
    for fp in b.GetFootprints():
        fp.BuildCourtyardCaches()
        o = fp.GetCourtyard(pcbnew.F_CrtYd)
        for k in range(o.OutlineCount()):
            bb = o.Outline(k).BBox()
            crt.append((bb.GetLeft() / 1e6, bb.GetTop() / 1e6, bb.GetRight() / 1e6, bb.GetBottom() / 1e6))
    n_links = start
    failed = []
    for ni in list(b.GetNetInfo().NetsByName().values()):
        net = ni.GetNetname()
        if not net or net.startswith('unconnected') or net == 'GND':      # the bottom pour joins GND
            continue
        for _ in range(20):
            b.BuildConnectivity()
            c = b.GetConnectivity()
            members = [t for t in b.GetTracks() if t.GetNetname() == net and (t.GetClass() == 'PCB_VIA' or t.GetLayer() == pcbnew.B_Cu)] + \
                      [p for fp in b.GetFootprints() for p in fp.Pads() if p.GetNetname() == net]
            clusters, seen = [], set()
            for m in members:
                k = m.m_Uuid.AsString()
                if k in seen:
                    continue
                cl = {k: m}
                for o in c.GetConnectedItems(m):
                    cl[o.m_Uuid.AsString()] = o
                seen |= set(cl)
                clusters.append(list(cl.values()))
            # pads of one wire link (jumpers) join their clusters
            if len(clusters) < 2:
                break

            def pts(cl):
                out = []
                for it in cl:
                    if it.GetClass() in ('PAD', 'PCB_VIA'):
                        p = it.GetPosition()
                        out.append((p.x / 1e6, p.y / 1e6))
                    elif it.GetClass() == 'PCB_TRACK' and it.GetLayer() == pcbnew.B_Cu:
                        a_, e_ = it.GetStart(), it.GetEnd()
                        k_ = max(1, int(it.GetLength() / 1e6 / 0.5))
                        out += [((a_.x + (e_.x - a_.x) * i / k_) / 1e6, (a_.y + (e_.y - a_.y) * i / k_) / 1e6) for i in range(k_ + 1)]
                return out
            # merge clusters joined through a wire link's pads (duplicate pad numbers are jumpers)
            refs = {}
            for i, cl in enumerate(clusters):
                for it in cl:
                    if it.GetClass() == 'PAD' and it.GetParentFootprint().GetReference().startswith('W'):
                        refs.setdefault(it.GetParentFootprint().GetReference(), set()).add(i)
            parent = list(range(len(clusters)))

            def find(i):
                while parent[i] != i:
                    i = parent[i]
                return i
            for s_ in refs.values():
                s_ = list(s_)
                for j in s_[1:]:
                    parent[find(j)] = find(s_[0])
            groups = {}
            for i, cl in enumerate(clusters):
                groups.setdefault(find(i), []).extend(cl)
            groups = list(groups.values())
            if len(groups) < 2:
                break
            A = pts(groups[0])
            best = None
            for g_ in groups[1:]:
                Bp = pts(g_)
                d, a_, e_ = min((np.hypot(p[0] - q[0], p[1] - q[1]), p, q) for p in A for q in Bp)
                if best is None or d < best[0]:
                    best = (d, a_, e_, Bp)
            d, a_, e_, Bp = best
            items = _geo(b)
            hw = 0.3

            def link_spot(p, toward, others):
                """A free spot for a link pad near point p (of the net), its track to p clear; nearest to `toward`."""
                cands = []
                for r in np.arange(0.0, 12.0, 0.25):
                    for ang in np.arange(0, 2 * np.pi, np.pi / 16) if r else [0]:
                        x, y = float(p[0] + r * np.cos(ang)), float(p[1] + r * np.sin(ang))
                        if any(x1 - 0.2 < x < x2 + 0.2 and y1 - 0.2 < y < y2 + 0.2 for x1, y1, x2, y2 in crt):
                            continue
                        if any(np.hypot(x - q[0], y - q[1]) < LINK_PAD + CLEAR for q in others):
                            continue
                        if _clear(items, net, x, y, LINK_PAD / 2) and (r == 0 or _seg_clear(items, net, p[0], p[1], x, y, hw)):
                            cands.append((r + 0.3 * np.hypot(x - toward[0], y - toward[1]), x, y))
                    if len(cands) > 40:
                        break
                return min(cands)[1:] if cands else None
            ends = None
            for _, pa, pb in sorted(((np.hypot(p[0] - q[0], p[1] - q[1]), p, q) for p in A for q in Bp))[:400:8]:
                s1 = link_spot(pa, pb, [])
                if not s1:
                    continue
                s2 = link_spot(pb, s1, [s1])
                if s2:
                    ends = (pa, s1, pb, s2)
                    break
            if not ends:
                failed.append(net)
                break
            pa, s1, pb, s2 = ends
            for p0, p1 in ((pa, s1), (pb, s2)):
                if np.hypot(p0[0] - p1[0], p0[1] - p1[1]) > 0.01:
                    t = pcbnew.PCB_TRACK(b)
                    t.SetStart(VECTOR2I(mm(p0[0]), mm(p0[1])))
                    t.SetEnd(VECTOR2I(mm(p1[0]), mm(p1[1])))
                    t.SetWidth(mm(hw * 2))
                    t.SetLayer(pcbnew.B_Cu)
                    t.SetNet(ni)
                    b.Add(t)
            n_links += 1
            add_link(b, n_links, ni, [VECTOR2I(mm(s1[0]), mm(s1[1])), VECTOR2I(mm(s2[0]), mm(s2[1]))])
    if failed:
        print('  no room for a link on', ', '.join(failed))
    return n_links - start


def bottom_pour(b):
    z = pcbnew.ZONE(b)
    z.SetLayer(pcbnew.B_Cu)
    z.SetNet(b.FindNet('GND'))
    z.SetMinThickness(mm(0.5))
    z.SetLocalClearance(mm(0.6))
    z.SetThermalReliefGap(mm(0.6))
    z.SetThermalReliefSpokeWidth(mm(0.8))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    z.SetAssignedPriority(0)
    o = z.Outline()
    o.NewOutline()
    for (x, y) in ((0, 0), (W, 0), (W, H), (0, H)):
        o.Append(mm(OX + x), mm(OY + y))
    b.Add(z)


def unrouted(b):
    b.BuildConnectivity()
    return b.GetConnectivity().GetUnconnectedCount(False)


def freeroute(jar):
    """Freerouting 1.9.0 (Java 17+; it opens a window, so a machine without a display runs it under xvfb-run).
    About 3 minutes. -da: no usage statistics sent home."""
    dsn, ses = os.path.join(TMP, 'benchboardth.dsn'), os.path.join(TMP, 'benchboardth.ses')
    b = pcbnew.LoadBoard(PCB)
    rules(b)
    via_keepouts(b)
    pcbnew.ExportSpecctraDSN(b, dsn)
    strip_top_pads(dsn)
    if os.path.exists(ses):
        os.remove(ses)
    java = [os.environ.get('JAVA', 'java')]
    if not os.environ.get('DISPLAY') and shutil.which('xvfb-run'):
        java = ['xvfb-run', '-a'] + java
    subprocess.check_call(java + ['-jar', jar, '-de', dsn, '-do', ses, '-mp', os.environ.get('FR_PASSES', '30'), '-mt', '1', '-da'],
                          cwd=TMP, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    import_ses(ses)


def import_ses(ses):
    """The routed session onto the placed board: wire links for the top-layer runs, then the bottom GND pour."""
    b = pcbnew.LoadBoard(PCB)
    rules(b)
    assert pcbnew.ImportSpecctraSES(b, ses)
    n = wire_links(b)
    n += close_with_links(b, n)
    bottom_pour(b)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    left = unrouted(b)
    pcbnew.SaveBoard(PCB, b)
    print('routed: %d tracks, %d wire links, %d unrouted' % (len(b.GetTracks()), n, left))


if __name__ == '__main__':
    if '--import-ses' in sys.argv:                  # a session routed separately (Freerouting run by hand)
        import_ses(sys.argv[sys.argv.index('--import-ses') + 1])
    else:
        main()
