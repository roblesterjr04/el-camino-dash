#!/usr/bin/env python3
"""Printable hand-assembly placement sheet for a through-hole card.

Reads <Board>/<Board>.kicad_pcb (silkscreen, pads, outline, references, values) and <Board>/<Board>_BOM.csv
(descriptions, notes), writes <Board>/fab/<Board>_placement_sheet.html, and, when Google Chrome is installed,
<Board>/fab/<Board>_placement_sheet.pdf (Letter landscape: page 1 the board, then the checklist).

    python3 tools/placement_sheet.py GPSCard2
    python3 tools/placement_sheet.py RadioCard2

Per-board wording (titles, short labels, one role per part where a BOM row covers several) is in BOARDS below.
"""
import csv, html, math, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHROME = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"

BOARDS = {
    "GPSCard2": dict(
        title="GPSCard2 (GPS rev B)",
        short={"U3": "MCP1700 3V3", "JP1": "3V3 / 5V"},
        role={
            "R3": "Resistor, LED current limit", "R4": "Resistor, CAN RXD series",
            "C1": "Capacitor 10 uF ceramic, U3 input (5 V)", "C2": "Capacitor 10 uF ceramic, U3 output (3.3 V)",
            "C3": "Capacitor 100 nF X7R, U1 VDD (pin 20)", "C6": "Capacitor 100 nF X7R, MCP2562 VDD",
            "C7": "Capacitor 100 nF X7R, MCP2562 VIO",
        },
        extra_rows=[],
        tips=[],
    ),
    "RadioCard2": dict(
        title="RadioCard2 (radio rev B)",
        short={"U3": "MCP1700 3V3", "JP1": "Addr", "JP2": "AM whip", "J2": "SMA", "J5": "AM loop",
               "FB1": "Bead", "D2": "DNP", "R12": "DNP", "SG1": "gap", "D1": "TUNED", "D3": "ST/RDS"},
        role={
            "R1": "Resistor, slot ID pull-up", "R2": "Resistor, MCLR pull-up",
            "R14": "Resistor, holds the RET buffer off at reset",
            "R3": "Resistor, LED D1 current limit", "R4": "Resistor, LED D3 current limit",
            "R5": "Resistor, CAN RXD series",
            "R7": "Resistor, DFS series", "R8": "Resistor, DCLK series",
            "R9": "Resistor, rail BCK idle pull-down", "R10": "Resistor, rail WS idle pull-down",
            "R11": "Resistor, tuner reset pull-down", "R13": "Resistor, RCLK pull-down",
            "C1": "Capacitor 10 uF ceramic, slot 5 V / U3 input", "C2": "Capacitor 10 uF ceramic, U3 output (3.3 V)",
            "C3": "Capacitor 10 uF ceramic, tuner supply",
            "C4": "Capacitor 100 nF X7R, tuner 3.3 V (at J7 pin 3)", "C5": "Capacitor 100 nF X7R, U1 VDD (pin 20)",
            "C8": "Capacitor 100 nF X7R, MCP2562 VDD", "C9": "Capacitor 100 nF X7R, MCP2562 VIO",
            "C11": "Capacitor 100 nF X7R, 74HC125 VCC",
            "D1": "Status LED: TUNED", "D3": "Status LED: STEREO / RDS",
        },
        notes={"D4": "Stands up on 2.54 mm pads. Cathode band on the square pad (silk K). Any 1N5711.",
               "D5": "Stands up on 2.54 mm pads. Cathode band on the square pad (silk K). Any 1N5711. "
                     "D4 and D5 face opposite ways: that's correct (back to back)."},
        extra_rows=[("Tuner", "Si4737 breakout",
                     "Your OSH Park Si4737 module, plugged into J6 / J7 last",
                     "Upside down, headphone-jack end toward the slot (silk 'jack end'). Check its header pinout "
                     "against the chip by continuity before first power.")],
        tips=["Do not fit: D2 (no through-hole version; D4 / D5 and SG1 stand in), R12 (fallback clock link). "
              "SG1 is bare copper: keep it free of solder and flux.",
              "JP1 shunt on 1-2 (tuner address 0x11). JP2: no shunt."],
    ),
}

GROUPS = {"R": "res", "C": "cap", "U": "ic", "Y": "ic", "J": "con", "D": "misc", "F": "misc", "L": "misc"}


# ---- tiny s-expression reader -------------------------------------------
def parse(text):
    tok = re.compile(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+')
    stack, cur = [], []
    for m in tok.finditer(text):
        t = m.group(0)
        if t == "(":
            stack.append(cur); cur = []
        elif t == ")":
            done = cur; cur = stack.pop(); cur.append(done)
        else:
            cur.append(t[1:-1] if t.startswith('"') else t)
    return cur[0]


def kids(node, name):
    return [c for c in node if isinstance(c, list) and c and c[0] == name]


def kid(node, name):
    k = kids(node, name)
    return k[0] if k else None


def nums(node):
    return [float(v) for v in node[1:] if not isinstance(v, list)]


def layer(node):
    l = kid(node, "layer")
    return l[1] if l else None


# ---- geometry -------------------------------------------------------------
def xf(fx, fy, frot, lx, ly):
    r = math.radians(frot)
    return (fx + lx * math.cos(r) + ly * math.sin(r),
            fy - lx * math.sin(r) + ly * math.cos(r))


def arc_path(p1, pm, p2):
    (x1, y1), (xm, ym), (x2, y2) = p1, pm, p2
    d = 2 * (x1 * (ym - y2) + xm * (y2 - y1) + x2 * (y1 - ym))
    if abs(d) < 1e-9:
        return f"M{x1:.3f},{y1:.3f}L{x2:.3f},{y2:.3f}"
    ux = ((x1*x1+y1*y1)*(ym-y2) + (xm*xm+ym*ym)*(y2-y1) + (x2*x2+y2*y2)*(y1-ym)) / d
    uy = ((x1*x1+y1*y1)*(x2-xm) + (xm*xm+ym*ym)*(x1-x2) + (x2*x2+y2*y2)*(xm-x1)) / d
    r = math.hypot(x1 - ux, y1 - uy)
    cross = (xm - x1) * (y2 - y1) - (ym - y1) * (x2 - x1)
    sweep = 1 if cross < 0 else 0
    a1 = math.atan2(y1 - uy, x1 - ux); a2 = math.atan2(y2 - uy, x2 - ux)
    span = (a2 - a1) % (2 * math.pi)
    if sweep == 0:
        span = 2 * math.pi - span
    large = 1 if span > math.pi else 0
    return f"M{x1:.3f},{y1:.3f}A{r:.3f},{r:.3f} 0 {large} {sweep} {x2:.3f},{y2:.3f}"


def graphic(g, T):
    """SVG element for an fp_/gr_ line, arc, circle, rect, poly. T maps points."""
    kind = g[0].split("_")[1]
    if kind == "line":
        (x1, y1), (x2, y2) = T(*nums(kid(g, "start"))), T(*nums(kid(g, "end")))
        return f'<line x1="{x1:.3f}" y1="{y1:.3f}" x2="{x2:.3f}" y2="{y2:.3f}"/>'
    if kind == "arc":
        return f'<path d="{arc_path(T(*nums(kid(g,"start"))), T(*nums(kid(g,"mid"))), T(*nums(kid(g,"end"))))}"/>'
    if kind == "circle":
        c = T(*nums(kid(g, "center"))); e = T(*nums(kid(g, "end")))
        return f'<circle cx="{c[0]:.3f}" cy="{c[1]:.3f}" r="{math.dist(c, e):.3f}"/>'
    if kind == "rect":
        (sx, sy), (ex, ey) = nums(kid(g, "start")), nums(kid(g, "end"))
        pts = [T(sx, sy), T(ex, sy), T(ex, ey), T(sx, ey)]
    elif kind == "poly":
        pts = [T(*nums(p)) for p in kids(kid(g, "pts"), "xy")]
    else:
        return ""
    return '<polygon points="' + " ".join(f"{x:.3f},{y:.3f}" for x, y in pts) + '"/>'


def text_el(g, T, rot_extra=0):
    at = nums(kid(g, "at")); x, y = T(at[0], at[1])
    eff = kid(g, "effects") or []
    font = kid(eff, "font") or []
    size = nums(kid(font, "size"))[0] if kid(font, "size") else 1
    rot = (at[2] if len(at) > 2 else 0)
    just = kid(eff, "justify")
    anchor = "start" if just and "left" in just else "end" if just and "right" in just else "middle"
    return (f'<text x="{x:.3f}" y="{y:.3f}" font-size="{size*1.1:.2f}" text-anchor="{anchor}" '
            f'dominant-baseline="central" transform="rotate({-rot} {x:.3f} {y:.3f})">{html.escape(g[1])}</text>')


def refkey(r):
    m = re.match(r"([A-Z]+)(\d+)", r)
    return (m.group(1), int(m.group(2))) if m else (r, 0)


# ---- the sheet ------------------------------------------------------------
def build(name):
    cfg = BOARDS[name]
    bdir = os.path.join(ROOT, name)
    board = parse(open(os.path.join(bdir, f"{name}.kicad_pcb"), encoding="utf-8").read())
    ident = lambda x, y: (x, y)

    edge, silk_board, epts = [], [], []
    for g in board:
        if not (isinstance(g, list) and g and g[0].startswith("gr_")):
            continue
        if layer(g) == "Edge.Cuts":
            edge.append(graphic(g, ident))
            for key in ("start", "end", "mid"):
                if kid(g, key):
                    epts.append(nums(kid(g, key)))
        elif layer(g) == "F.SilkS":
            silk_board.append(text_el(g, ident) if g[0] == "gr_text" else graphic(g, ident))
    BX0, BX1 = min(p[0] for p in epts), max(p[0] for p in epts)
    BY0, BY1 = min(p[1] for p in epts), max(p[1] for p in epts)

    # BOM rows by reference
    notes = {}
    with open(os.path.join(bdir, f"{name}_BOM.csv"), encoding="utf-8") as f:
        for row in csv.DictReader(f):
            key = row["Designators"]
            for d in key.split():
                if re.fullmatch(r"[A-Z]+\d+", d):
                    notes.setdefault(d + "+", row) if key.endswith(("socket", "shunt")) else notes.__setitem__(d, row)

    parts = []
    for fp in kids(board, "footprint"):
        at = nums(kid(fp, "at")); fx, fy = at[0], at[1]; frot = at[2] if len(at) > 2 else 0
        props = {p[1]: p[2] for p in kids(fp, "property")}
        ref, val = props["Reference"], props["Value"]
        attr = kid(fp, "attr") or []
        b = notes.get(ref, {})
        dnp = ("dnp" in attr) or (b.get("Qty") == "0")
        T = lambda x, y, fx=fx, fy=fy, r=frot: xf(fx, fy, r, x, y)
        silk, cyd, pads = [], [], []
        for g in fp:
            if not (isinstance(g, list) and g and g[0].startswith("fp_")):
                continue
            if layer(g) == "F.SilkS" and g[0] != "fp_text":
                silk.append(graphic(g, T))
            elif layer(g) == "F.SilkS" and g[0] == "fp_text" and g[1] == "user" and len(g[2]) <= 3:
                silk.append(text_el([g[0], g[2]] + g[3:], T))
            elif layer(g) == "F.CrtYd":
                for key in ("start", "end", "center", "mid"):
                    if kid(g, key):
                        cyd.append(T(*nums(kid(g, key))))
                for p in kids(kid(g, "pts") or [], "xy"):
                    cyd.append(T(*nums(p)))
        for p in kids(fp, "pad"):
            num, kind, shape = p[1], p[2], p[3]
            pl = kid(p, "layers") or []
            if not any(l.startswith(("F.", "*.")) for l in pl[1:]):
                continue
            pat = nums(kid(p, "at")); px, py = T(pat[0], pat[1]); prot = pat[2] if len(pat) > 2 else 0
            w, h = nums(kid(p, "size"))[:2]
            drill = kid(p, "drill"); dr = 0
            if drill and len(drill) > 1:
                dr = float(drill[2] if drill[1] == "oval" else drill[1]) / 2 if not isinstance(drill[1], list) else 0
            tf = f' transform="rotate({-prot} {px:.3f} {py:.3f})"'
            sq = shape in ("rect", "roundrect") and kind == "thru_hole"
            if shape == "circle":
                el = f'<circle cx="{px:.3f}" cy="{py:.3f}" r="{w/2:.3f}"/>'
            else:
                rx = min(w, h) / 2 if shape == "oval" else (min(w, h) * 0.15 if shape == "roundrect" else 0)
                el = f'<rect x="{px-w/2:.3f}" y="{py-h/2:.3f}" width="{w:.3f}" height="{h:.3f}" rx="{rx:.3f}"{tf}/>'
            pads.append((num, sq, el, px, py, dr if kind == "thru_hole" else 0))
        pts = cyd or [(p[3], p[4]) for p in pads] or [(fx, fy)]
        box = (min(p[0] for p in pts), min(p[1] for p in pts), max(p[0] for p in pts), max(p[1] for p in pts))
        pre = refkey(ref)[0]
        grp = "dnp" if dnp else GROUPS.get(pre[0], "misc")
        parts.append(dict(ref=ref, val=val, silk=silk, pads=pads, box=box, grp=grp, dnp=dnp))
    parts.sort(key=lambda p: refkey(p["ref"]))

    # SVG
    M = 3
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{BX0-M} {BY0-M} {BX1-BX0+2*M} {BY1-BY0+2*M}" class="board">',
           '<defs><pattern id="hatch" width="1" height="1" patternUnits="userSpaceOnUse" patternTransform="rotate(45)">'
           '<line x1="0" y1="0" x2="0" y2="1" stroke="#bbb" stroke-width="0.4"/></pattern></defs>',
           f'<rect x="{BX0}" y="{BY0}" width="{BX1-BX0}" height="{BY1-BY0}" class="pcb"/>',
           '<g class="edge">' + "".join(edge) + "</g>",
           '<g class="bsilk">' + "".join(silk_board) + "</g>"]
    for p in parts:
        x0, y0, x1, y1 = p["box"]
        svg.append(f'<g class="part {p["grp"]}">')
        svg.append(f'<rect class="body" x="{x0:.3f}" y="{y0:.3f}" width="{x1-x0:.3f}" height="{y1-y0:.3f}" rx="0.4"/>')
        svg.append('<g class="silk">' + "".join(p["silk"]) + "</g>")
        for num, sq, el, px, py, dr in p["pads"]:
            svg.append(f'<g class="pad{" p1" if sq else ""}">{el}</g>')
            if dr:
                svg.append(f'<circle class="hole" cx="{px:.3f}" cy="{py:.3f}" r="{dr:.3f}"/>')
        svg.append("</g>")
    for p in parts:
        x0, y0, x1, y1 = p["box"]
        cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
        w, h = x1 - x0, y1 - y0
        vert = h > w * 1.6 and w < 6
        size = 1.5 if max(w, h) > 9 else 1.15
        val = cfg["short"].get(p["ref"], p["val"])
        if p["dnp"]:
            val = "DNP"
        tf = f' transform="rotate(-90 {cx:.3f} {cy:.3f})"' if vert else ""
        svg.append(f'<g class="lbl{" dnpl" if p["dnp"] else ""}"{tf}>'
                   f'<text x="{cx:.3f}" y="{cy - size*0.55:.3f}" font-size="{size:.2f}" class="ref">{html.escape(p["ref"])}</text>'
                   f'<text x="{cx:.3f}" y="{cy + size*0.65:.3f}" font-size="{size*0.92:.2f}" class="val">{html.escape(val)}</text>'
                   "</g>")
    svg.append("</svg>")

    # checklist, lowest parts first
    ORDER = ["R", "L", "FB", "D", "C", "Y", "F", "U", "JP", "J", "SG"]
    def build_key(p):
        pre = refkey(p["ref"])[0]
        return (1 if p["dnp"] else 0, ORDER.index(pre) if pre in ORDER else 99, refkey(p["ref"]))

    rows = []
    for p in sorted(parts, key=build_key):
        b = notes.get(p["ref"], {})
        desc = cfg["role"].get(p["ref"]) or re.sub(r"^[^:]{1,12}: ", "", b.get("Description", ""))
        note = cfg.get("notes", {}).get(p["ref"], b.get("Notes", ""))
        if re.search(r"\b[A-Z]+\d+ = ", note):  # a note that only lists which ref does what: the role says it
            note = ""
        extra = notes.get(p["ref"] + "+")
        if extra:
            note = note.replace(" (next line)", "").rstrip(".")
            note = (note + ". " if note else "") + f"Also: {extra['Description']} ({extra['Manufacturer part']})."
        val = ("nothing to fit" if b.get("Type") == "PCB" else "do not fit") if p["dnp"] else p["val"]
        rows.append(f'<tr class="{p["grp"]}"><td class="box">{"✕" if p["dnp"] else ""}</td>'
                    f'<td class="r">{html.escape(p["ref"])}</td><td class="v">{html.escape(val)}</td>'
                    f'<td>{html.escape(desc)}</td><td class="n">{html.escape(note)}</td></tr>')
    for ref, val, desc, note in cfg["extra_rows"]:
        rows.append(f'<tr class="ic"><td class="box"></td><td class="r">{html.escape(ref)}</td>'
                    f'<td class="v">{html.escape(val)}</td><td>{html.escape(desc)}</td><td class="n">{html.escape(note)}</td></tr>')
    tips = "".join(f"<li>{html.escape(t)}</li>" for t in cfg["tips"])
    n_fit = sum(not p["dnp"] for p in parts)
    n_dnp = len(parts) - n_fit

    out = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>{html.escape(cfg['title'])} placement sheet</title>
<style>{CSS}</style></head><body>
<div class="sheet">
<h1>{html.escape(cfg['title'])}: part placement</h1>
<p class="sub">Top side, as you look at the board with J1 (slot header) at the bottom. Black = reference, red = value.
Square / filled pad = pin 1 (on an LED: the cathode, short lead). {n_fit} parts to fit{f", {n_dnp} not fitted (hatched)" if n_dnp else ""}.</p>
{''.join(svg)}
<div class="legend"><b>{BX1-BX0:.0f} × {BY1-BY0:.0f} mm</b><span class="res">Resistors</span><span class="cap">Capacitors</span>
<span class="ic">ICs, regulator, crystal</span><span class="misc">LEDs, diodes, fuse, L, bead</span>
<span class="con">Connectors, headers</span>{'<span class="dnp">Do not fit</span>' if n_dnp else ''}</div>
</div>
<h1>Checklist</h1>
<p class="sub">In build order: lowest parts first, then crystal, ICs / sockets, headers last.</p>
<table><colgroup><col class="c1"><col class="c2"><col class="c3"><col class="c4"><col></colgroup><thead><tr><th>✓</th><th>Ref</th><th>Value</th><th>Part</th><th>Notes</th></tr></thead>
<tbody>{''.join(rows)}</tbody></table>
{f'<ul class="tips">{tips}</ul>' if tips else ''}
</body></html>
"""
    os.makedirs(os.path.join(bdir, "fab"), exist_ok=True)
    out_html = os.path.join(bdir, "fab", f"{name}_placement_sheet.html")
    open(out_html, "w", encoding="utf-8").write(out)
    print("wrote", out_html, f"({n_fit} to fit, {n_dnp} DNP)")
    if os.path.exists(CHROME):
        pdf = out_html[:-5] + ".pdf"
        subprocess.run([CHROME, "--headless=new", "--disable-gpu", "--no-pdf-header-footer",
                        f"--print-to-pdf={pdf}", out_html], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        print("wrote", pdf)


CSS = """
@page { size: letter landscape; margin: 10mm; }
* { box-sizing: border-box; }
body { font: 10pt/1.3 -apple-system, "Helvetica Neue", Arial, sans-serif; color: #111; margin: 0; padding: 12px; }
h1 { font-size: 15pt; margin: 0 0 2px; }
.sub { color: #555; margin: 0 0 8px; font-size: 9pt; }
.sheet { page-break-after: always; }
svg.board { width: 100%; max-height: 165mm; display: block; }
.pcb { fill: #fff; }
.edge line, .edge path, .edge polygon, .edge circle { stroke: #000; stroke-width: 0.25; fill: none; }
.bsilk line, .bsilk path, .bsilk polygon, .bsilk circle { stroke: #999; stroke-width: 0.12; fill: none; }
.bsilk text { fill: #888; font-family: Helvetica, Arial, sans-serif; }
.part .body { stroke: none; }
.res .body { fill: #fde7c8; } .cap .body { fill: #d7ecff; } .ic .body { fill: #e3dcf7; }
.con .body { fill: #dff3df; } .misc .body { fill: #fbd9de; } .dnp .body { fill: url(#hatch); stroke: #999; stroke-width: 0.15; stroke-dasharray: 0.5 0.4; }
.silk line, .silk path, .silk polygon, .silk circle { stroke: #555; stroke-width: 0.15; fill: none; }
.pad circle, .pad rect { fill: #fff; stroke: #333; stroke-width: 0.12; }
.pad.p1 rect { fill: #333; }
.dnp .pad circle, .dnp .pad rect { stroke: #aaa; } .dnp .pad.p1 rect { fill: #aaa; }
.hole { fill: #fff; }
.lbl text { text-anchor: middle; dominant-baseline: central; font-family: Helvetica, Arial, sans-serif;
            paint-order: stroke; stroke: #fff; stroke-width: 0.35; stroke-linejoin: round; }
.lbl .ref { font-weight: 700; fill: #000; }
.lbl .val { fill: #b00020; font-weight: 600; }
.lbl.dnpl .ref, .lbl.dnpl .val { fill: #888; }
.legend { display: flex; gap: 14px; font-size: 8.5pt; margin-top: 4px; flex-wrap: wrap; }
.legend span::before { content: ""; display: inline-block; width: 10px; height: 10px; margin-right: 4px; vertical-align: -1px; border: 1px solid #999; }
.legend .res::before { background: #fde7c8; } .legend .cap::before { background: #d7ecff; }
.legend .ic::before { background: #e3dcf7; } .legend .con::before { background: #dff3df; } .legend .misc::before { background: #fbd9de; }
.legend .dnp::before { background: repeating-linear-gradient(45deg, #fff 0 2px, #bbb 2px 3px); }
table { border-collapse: collapse; width: 100%; font-size: 8.5pt; table-layout: fixed; }
col.c1 { width: 22px; } col.c2 { width: 46px; } col.c3 { width: 125px; } col.c4 { width: 36%; }
th, td { border: 1px solid #bbb; padding: 2px 5px; line-height: 1.25; vertical-align: top; text-align: left; }
th { background: #eee; }
td.box { width: 18px; color: #888; text-align: center; }
td.r { font-weight: 700; white-space: nowrap; }
td.v { color: #b00020; font-weight: 600; overflow-wrap: anywhere; }
td.n { font-size: 8pt; color: #333; }
tr { page-break-inside: avoid; }
tr.res td.r { background: #fde7c8; } tr.cap td.r { background: #d7ecff; } tr.ic td.r { background: #e3dcf7; }
tr.con td.r { background: #dff3df; } tr.misc td.r { background: #fbd9de; }
tr.dnp td { color: #888; } tr.dnp td.v { color: #888; font-style: italic; }
.tips { font-size: 8.5pt; color: #333; margin: 6px 0 0; padding-left: 16px; }
@media screen { body { max-width: 1100px; margin: auto; } }
"""

if __name__ == "__main__":
    names = sys.argv[1:] or sorted(BOARDS)
    for n in names:
        if n not in BOARDS:
            sys.exit(f"unknown board {n}; known: {', '.join(sorted(BOARDS))}")
        build(n)
