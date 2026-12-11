#!/usr/bin/env python3
"""Generate LTECard2.kicad_sch (KiCad 7 file format, opens in 7/8/9/10). Same pattern as AudioCarrier/generate.

Needs the stock KiCad symbol libraries (KICAD_SYMBOLS, default /usr/share/kicad/symbols).
Every connection is a net label or power symbol on a short stub at the pin, so the file is
a netlist you can read; move things around in eeschema as you like.

The LTE board is a breakout of a SIMCom A7670G (the A7670G-LABE mini core board, on the 7-wire cable of its kit) or a
SIM7600 (a SIM7600G-H breakout), or another board with a UART, on J2: a 1 x 12 pin header that offers every signal the
card can use, each named on the silkscreen, so a cable's wires go on by name. The card adapts to the board:
- supply (LTE_V on J2 VIN): JP1 sets the buck to 3.3 V (open), 3.8 V (A: a bare module's VBAT) or 5.0 V (B: a breakout
  with its own regulator). GPIO6 reads LTE_V.
- logic level: every signal goes through a level translator (U6 out, U7 in, SN74AVC4T245) whose module side runs from
  J2 VREF (LTE_VIO): the board's own I/O reference (1.8 V or 3.3 V) or, with JP2 bridged, the card's 3.3 V. GPIO7 reads
  it. GPIO8 (LTE_OE) keeps both translators off until the firmware has powered the board.
- PWRKEY: open-drain to AUX GND through Q3 (JP3 as made, pads A-C: bare modules and most breakouts, active low) or
  push-pull from U6 (JP3 B-C: boards whose input is active high). RST: open-drain through Q4.
"""
import os
import re
import sys
import uuid

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sexp import parse, grab_symbol  # noqa: E402

# ----------------------------------------------------------------------------- LTE mini board header (J2)
# The A7670G-LABE mini core board comes with a 7-pin cable (connector on the board end, one Dupont socket per wire on
# the other). J2 is a 1 x 12 male header carrying everything the card can give or use, so whatever 7 signals the mini
# board has, each wire goes on the pin of the same name (silkscreen labels beside J2). Pin 1 is at the bottom, by the
# 470 uF bulk. Names are from the module's side: TXD is its output (to the ESP32's RX), RXD its input.
# VREF is the card's 3.3 V for a board with a level-shifter reference pin (VTTL / VIO / VREF): it is NOT a supply.
# PWRKEY / RST / STA go through 1k series resistors; PWRKEY has a 100k pull-down (low while the ESP32 is in reset).
J2_PINS = ['VIN', 'GND', 'TXD', 'RXD', 'PWRKEY', 'RST', 'DTR', 'RI', 'STA', 'RTS', 'CTS', 'VREF']
J2_NETS = {'VIN': 'LTE_V', 'GND': 'AUX_GND', 'TXD': 'LTE_TXD', 'RXD': 'LTE_RXD', 'PWRKEY': 'LTE_PWRKEY',
           'RST': 'LTE_RST', 'DTR': 'LTE_DTR', 'RI': 'LTE_RI', 'STA': 'LTE_STA', 'RTS': 'LTE_RTS', 'CTS': 'LTE_CTS',
           'VREF': 'LTE_VIO'}
assert len(J2_PINS) == 12 and set(J2_PINS) == set(J2_NETS)

SYMDIR = os.environ.get('KICAD_SYMBOLS', next((d for d in ('/Applications/KiCad/KiCad.app/Contents/SharedSupport/symbols',
                                                               '/usr/share/kicad/symbols') if os.path.isdir(d)), ''))
LEGACY_SYMDIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools', 'kicad_symbols')
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'LTECard2.kicad_sch')
NS = uuid.UUID('3f1c2d64-8a7e-4c55-b0e2-6c1a7d2e4b10')
SHEET = str(uuid.uuid5(NS, 'sheet'))
PROJECT = 'LTECard2'
_n = 0


def uid(tag=''):
    global _n
    _n += 1
    return str(uuid.uuid5(NS, '%s#%d' % (tag, _n)))


def f(v):
    return ('%.4f' % v).rstrip('0').rstrip('.')


# ----------------------------------------------------------------------------- symbols
lib_text = {}   # lib_id -> text (top-level name prefixed)
lib_pins = {}   # lib_id -> {number: (x, y, angle, name, type)}
lib_props = {}  # lib_id -> {prop: (x, y)}


def register(lib_id, text):
    lib_text[lib_id] = text
    t = parse(text)
    pins = {}
    props = {}

    def walk(node, unit=0):
        if not isinstance(node, list) or not node:
            return
        if node[0] == 'symbol' and len(node) > 1 and isinstance(node[1], str):
            m = re.match(r'.*_(\d+)_\d+$', node[1])
            if m:
                unit = int(m.group(1))
        if node[0] == 'pin' and len(node) > 3:
            at = [x for x in node if isinstance(x, list) and x[0] == 'at'][0]
            nm = [x for x in node if isinstance(x, list) and x[0] == 'name'][0][1]
            nu = [x for x in node if isinstance(x, list) and x[0] == 'number'][0][1]
            pins[nu] = (float(at[1]), float(at[2]), int(float(at[3])), nm, node[1], unit)
        elif node[0] == 'property' and len(node) > 2:
            at = [x for x in node if isinstance(x, list) and x[0] == 'at']
            if at:
                props[node[1]] = (float(at[0][1]), float(at[0][2]))
        else:
            for c in node[1:]:
                walk(c, unit)

    walk(t)
    lib_pins[lib_id] = pins
    lib_props[lib_id] = props


def stock(lib, name, as_name=None, value=None):
    """A stock symbol; with as_name, a stock symbol (or the parent of one that extends another) under a new id."""
    try:
        txt = grab_symbol(os.path.join(SYMDIR, lib + '.kicad_sym'), name).strip()
    except KeyError:
        # KiCad 10.0.8's library dropped the pin-ordered FETs (Q_PMOS_GSD, ...): use the repo's copy of them
        txt = grab_symbol(os.path.join(LEGACY_SYMDIR, lib + '_legacy.kicad_sym'), name).strip()
    if as_name is None:
        lib_id = '%s:%s' % (lib, name)
        txt = re.sub(r'^\(symbol "%s"' % re.escape(name), '(symbol "%s"' % lib_id, txt, count=1)
    else:
        lib_id = 'LTECard2:' + as_name
        txt = txt.replace('(symbol "%s"' % name, '(symbol "%s"' % lib_id, 1)
        txt = txt.replace('"%s_' % name, '"%s_' % as_name)
        if value:
            txt = re.sub(r'(\(property "Value" )"[^"]*"', r'\1"%s"' % value, txt, count=1)
    assert txt.startswith('(symbol "%s"' % lib_id), lib_id
    register(lib_id, txt)
    return lib_id


# ----------------------------------------------------------------------------- placement
body = []
pwr_n = [0]
refs_seen = set()
refs_info = {}
cur_group = ['misc']


def G(name):
    cur_group[0] = name


drawn = set()


def stub(x, y, angle_toward_body, net):
    """Draw a 2.54 stub outward from a pin end and end it with a label / power symbol."""
    out = (angle_toward_body + 180) % 360
    dx, dy = {0: (2.54, 0), 180: (-2.54, 0), 90: (0, -2.54), 270: (0, 2.54)}[out]
    x2, y2 = x + dx, y + dy
    body.append('  (wire (pts (xy %s %s) (xy %s %s)) (stroke (width 0) (type default)) (uuid "%s"))' % (
        f(x), f(y), f(x2), f(y2), uid('w')))
    if net in POWER:
        power(net, x2, y2, out)
    else:
        rot, just = (180, 'right') if out == 180 else (0, 'left')
        body.append('  (label "%s" (at %s %s %d) (effects (font (size 1.27 1.27)) (justify %s bottom)) (uuid "%s"))' % (
            net, f(x2), f(y2), rot, just, uid('l')))


POWER = {'GND': ('power:GND', 'down'), '+5V': ('power:+5V', 'up'), '+3V3': ('power:+3V3', 'up')}


def power(net, x, y, outward=None):
    lib_id, nat = POWER[net]
    rot = 0
    if outward == 90 and nat == 'down':      # stub leaves upward, symbol would hang over it
        rot = 180
    if outward == 270 and nat == 'up':
        rot = 180
    pwr_n[0] += 1
    ref = '#PWR%02d' % pwr_n[0]
    body.append('''  (symbol (lib_id "%s") (at %s %s %d) (unit 1) (in_bom no) (on_board no) (dnp no) (uuid "%s")
    (property "Reference" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) hide))
    (property "Value" "%s" (at %s %s 0) (effects (font (size 1.27 1.27))))
    (property "Footprint" "" (at %s %s 0) (effects (font (size 1.27 1.27)) hide))
    (property "Datasheet" "" (at %s %s 0) (effects (font (size 1.27 1.27)) hide))
    (pin "1" (uuid "%s"))
    (instances (project "%s" (path "/%s" (reference "%s") (unit 1))))
  )''' % (lib_id, f(x), f(y), rot, uid('p'), ref, f(x), f(y), net, f(x + 2.54), f(y), f(x), f(y), f(x), f(y), uid('pp'),
          PROJECT, SHEET, ref))


def place(lib_id, ref, value, footprint, x, y, nets, descr=None, show_value=True, unit=1, first=True):
    """nets: {pin number: net name | None (unconnected -> no-connect flag)}; every pin must be listed."""
    if first:
        assert ref not in refs_seen, ref
        refs_seen.add(ref)
        refs_info[ref] = {'group': cur_group[0], 'fp': footprint, 'value': value}
    pins = {k: v for k, v in lib_pins[lib_id].items() if v[5] in (0, unit)}
    props = lib_props[lib_id]

    def pos(k, dflt):
        px, py = props.get(k, dflt)
        return f(x + px), f(y - py)

    rp, vp = pos('Reference', (0, 3)), pos('Value', (0, -3))
    lines = ['  (symbol (lib_id "%s") (at %s %s 0) (unit %d) (in_bom yes) (on_board yes) (dnp no) (uuid "%s")' % (
        lib_id, f(x), f(y), unit, uid('s' + ref + str(unit))),
        '    (property "Reference" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) (justify left)))' % (ref, rp[0], rp[1]),
        '    (property "Value" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) (justify left)%s))' % (
            value, vp[0], vp[1], '' if show_value else ' hide'),
        '    (property "Footprint" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) hide))' % (footprint, f(x), f(y)),
        '    (property "Datasheet" "~" (at %s %s 0) (effects (font (size 1.27 1.27)) hide))' % (f(x), f(y))]
    if descr:
        lines.append('    (property "Description" "%s" (at %s %s 0) (effects (font (size 1.27 1.27)) hide))' % (descr, f(x), f(y)))
    for num in pins:
        lines.append('    (pin "%s" (uuid "%s"))' % (num, uid('pin' + ref + str(unit) + num)))
    lines.append('    (instances (project "%s" (path "/%s" (reference "%s") (unit %d))))' % (PROJECT, SHEET, ref, unit))
    lines.append('  )')
    body.append('\n'.join(lines))
    for num, net in nets.items():
        px, py, ang, _, _, _ = pins[num]
        sx, sy = x + px, y - py
        if (round(sx, 2), round(sy, 2)) in drawn:
            continue
        drawn.add((round(sx, 2), round(sy, 2)))
        if net is None:
            body.append('  (no_connect (at %s %s) (uuid "%s"))' % (f(sx), f(sy), uid('nc')))
        else:
            stub(sx, sy, ang, net)
    missing = set(pins) - set(nets)
    assert not missing, (ref, unit, missing)


def text(x, y, s, size=1.6):
    s = s.replace('"', "'").replace('\n', '\\n')
    body.append('  (text "%s" (at %s %s 0) (effects (font (size %s %s)) (justify left top)) (uuid "%s"))' % (
        s, f(x), f(y), f(size), f(size), uid('t')))


# ----------------------------------------------------------------------------- parts
R = stock('Device', 'R')
C = stock('Device', 'C')
CP = stock('Device', 'C_Polarized')
L = stock('Device', 'L')
LED = stock('Device', 'LED')
DS = stock('Device', 'D_Schottky')
DZ = stock('Device', 'D_Zener')
HDR2x15 = stock('Connector_Generic', 'Conn_02x15_Odd_Even')
HDR = {n: stock('Connector_Generic', 'Conn_01x%02d' % n) for n in (3, 12)}
SW = stock('Switch', 'SW_Push')
CAN = stock('Interface_CAN_LIN', 'MCP2562-E-SN')
ESP = stock('RF_Module', 'ESP32-S3-WROOM-1')
USBC = stock('Connector', 'USB_C_Receptacle_USB2.0_16P')
ESD = stock('Power_Protection', 'USBLC6-2P6', 'USBLC6-2SC6', 'USBLC6-2SC6')
BUCK = stock('Regulator_Switching', 'TPS54560BDDA')
QP = stock('Device', 'Q_PMOS_GSD')
QN = stock('Device', 'Q_NMOS_GSD')
LVT = stock('Logic_LevelTranslator', 'SN74AVC4T245PW')
JP2 = stock('Jumper', 'SolderJumper_2_Open')
JP3 = stock('Jumper', 'SolderJumper_3_Open')
JP3B = stock('Jumper', 'SolderJumper_3_Bridged12')
LDO = stock('Regulator_Linear', 'SPX2920M3-3.3_SOT223', 'AP7361C-33E', 'AP7361C-33E')
for n in ('GND', '+5V', '+3V3', 'PWR_FLAG'):
    stock('power', n)

FP_R = 'Resistor_SMD:R_0603_1608Metric'
FP_C = 'Capacitor_SMD:C_0603_1608Metric'
FP_C0805 = 'Capacitor_SMD:C_0805_2012Metric'
FP_C1210 = 'Capacitor_SMD:C_1210_3225Metric'
FP_LED = 'LED_SMD:LED_0603_1608Metric'
FP_SOT23 = 'Package_TO_SOT_SMD:SOT-23'
FP_TSSOP16 = 'Package_SO:TSSOP-16_4.4x5mm_P0.65mm'
FP_JP2_OPEN = 'Jumper:SolderJumper-2_P1.3mm_Open_Pad1.0x1.5mm'
FP_JP3_OPEN = 'Jumper:SolderJumper-3_P1.3mm_Open_Pad1.0x1.5mm_NumberLabels'
FP_JP3_B12 = 'Jumper:SolderJumper-3_P1.3mm_Bridged12_Pad1.0x1.5mm_NumberLabels'

cnt = {}


def nid(prefix):
    cnt[prefix] = cnt.get(prefix, 0) + 1
    return '%s%d' % (prefix, cnt[prefix])


def r_(v, a, b, x, y, d=None):
    ref = nid('R')
    place(R, ref, v, FP_R, x, y, {'1': a, '2': b}, descr=d)
    return ref


def c_(v, a, b, x, y, fp=None, d=None):
    ref = nid('C')
    if fp is None:
        fp = FP_C1210 if v in ('2.2u 100V', '47u 10V') else FP_C0805 if v in ('10u', '22u') else FP_C
    place(C, ref, v, fp, x, y, {'1': a, '2': b}, descr=d)
    return ref


text(15, 12, 'LTE GATEWAY CARD  -  ESP32-S3-WROOM-1-N16R8 + an A7670G / SIM7600 LTE breakout (on a cable) + MCP2562 CAN', 3)
text(15, 20, 'Card for a DigiDash slot, 80 x 60 mm, standing on edge (docs/hardware/accessory_ports.md, docs/hardware/lte_card.md). '
     'Any slot. CAN node 0x06. ESP32 and CAN from the slot 5 V; the LTE board from AUX 12 V through the card\'s buck.', 1.6)

# --- slot
G('port')
place(HDR2x15, 'J1', 'DigiDash slot', 'Connector_PinHeader_2.54mm:PinHeader_2x15_P2.54mm_Horizontal', 45, 60,
      {'1': '+5V', '2': '+5V', '3': 'GND', '4': 'GND', '5': 'CANH', '6': 'CANL', '7': 'GND', '8': None,
       '9': None, '10': None, '11': 'SLOT_ID', '12': None, '13': None, '14': None,
       '15': None, '16': None, '17': None, '18': None, '19': 'GND', '20': 'GND',
       '21': None, '22': None, '23': None, '24': None,
       '25': 'AUX12', '26': 'AUX12', '27': 'AUX12', '28': 'AUX_GND', '29': 'AUX_GND', '30': 'AUX_GND'},
      descr='Right-angle 2x15 header on the bottom edge (the slot pinout, docs/hardware/accessory_ports.md). Used: 5 V, GND, CAN, '
            'slot ID, AUX 12 V / AUX GND (25-30). Not used: switched / constant 12 V, 3.3 V, WAKE, LAMP, REV, links, audio bus')
text(75, 40, 'Slot ID (pin 11): 10k to 3.3 V here, the slot\'s own resistor to GND on the main board, read on GPIO4 (ADC1).\n'
     'AUX GND (28-30) is NOT joined to GND on this card: on the main board the two meet only at NT1, at the power entry.\n'
     'Joining them here too would put a loop through NT1 and send AUX return current (this card\'s and other cards\') through the logic ground.\n'
     'So the LTE side (buck, 470 uF, LTE board) is all on AUX_GND, the ESP32 / CAN side on GND, and only logic signals cross between them.', 1.4)
r_('10k', '+3V3', 'SLOT_ID', 25, 45, 'Slot ID pull-up (the main board has one resistor to GND per slot)')
place('power:PWR_FLAG', '#FLG01', 'PWR_FLAG', '', 25, 95, {'1': '+5V'}, show_value=False)
place('power:PWR_FLAG', '#FLG02', 'PWR_FLAG', '', 40, 95, {'1': 'GND'}, show_value=False)
place('power:PWR_FLAG', '#FLG03', 'PWR_FLAG', '', 55, 95, {'1': 'AUX12'}, show_value=False)
place('power:PWR_FLAG', '#FLG04', 'PWR_FLAG', '', 70, 95, {'1': 'AUX_GND'}, show_value=False)

# --- 3.3 V
G('power')
text(15, 105, '3.3 V: AP7361C-33 (1 A) from the slot 5 V: the ESP32-S3 (about 500 mA peak with Wi-Fi), the MCP2562 I/O side, '
     'the level translators\' card side, and J2 VREF when JP2 is bridged.', 1.4)
c_('10u', '+5V', 'GND', 25, 125, d='U3 in')
place(LDO, 'U3', 'AP7361C-33E', 'Package_TO_SOT_SMD:SOT-223-3_TabPin2', 55, 120, {'1': '+5V', '2': 'GND', '3': '+3V3'},
      descr='3.3 V 1 A LDO, from the slot 5 V')
c_('22u', '+3V3', 'GND', 85, 125, d='U3 out')

# --- ESP32-S3
G('esp')
# GPIO map. Avoided: strapping pins GPIO0 (BOOT only), 3, 45, 46; GPIO35-37 (octal PSRAM on the N16R8);
# GPIO19 / 20 are the native USB; GPIO43 / 44 (TXD0 / RXD0) the debug serial.
ESP_NETS = {
    'IO41': 'LTE_RXD_A',      # UART1 TX  -> LTE board RXD
    'IO42': 'LTE_TXD_A',      # UART1 RX  <- LTE board TXD
    'IO40': 'LTE_RTS_A',      # UART1 RTS -> LTE board RTS (module input)
    'IO39': 'LTE_CTS_A',      # UART1 CTS <- LTE board CTS (module output)
    'IO38': 'LTE_DTR_A',      # DTR, held low (awake)
    'IO21': 'LTE_RI_A',       # RI in (can wake the ESP32: RTC-capable is not needed, GPIO wake works from light sleep)
    'IO11': 'PWRKEY_IO',    # PWRKEY: Q3 gate (high = PWRKEY pulled low) and U6 (push-pull, for an active-high board)
    'IO12': 'RST_IO',       # RST: Q4 gate (high = RST pulled low)
    'IO13': 'STA_IO',       # STA in, through U7
    'IO14': 'BUCK_ON',      # high enables the LTE buck (fail-safe: low or high-Z = off)
    'IO6': 'LTE_VSENSE',    # ADC1_CH5: LTE_V through 100k / 47k (1.6 V at 5.0 V, 1.2 V at 3.8 V, 1.07 V at 3.34 V)
    'IO7': 'VIO_SENSE',     # ADC1_CH6: LTE_VIO through 100k / 100k (0 = no reference: bridge JP2 or check the cable)
    'IO8': 'LTE_OE',        # low enables the level translators (100k pull-up: off while the ESP32 is in reset)
    'IO9': 'CAN_TXD', 'IO10': 'CAN_RX',
    'IO4': 'SLOT_ID',       # ADC1_CH3
    'IO5': 'AUX_SENSE',     # ADC1_CH4: AUX 12 V through 220k / 47k (2.5 V at 14.4 V)
    'IO1': 'LED_LTE', 'IO2': 'LED_WIFI',
    'USB_D-': 'USB_DN', 'USB_D+': 'USB_DP',
    'IO0': 'BOOT', 'EN': 'EN', 'TXD0': 'TXD0', 'RXD0': 'RXD0', '3V3': '+3V3', 'GND': 'GND'}
en = {}
for num, (px, py, ang, nm, typ, u) in lib_pins[ESP].items():
    en[num] = ESP_NETS.get(nm)
assert set(ESP_NETS) <= {v[3] for v in lib_pins[ESP].values()}
place(ESP, 'U1', 'ESP32-S3-WROOM-1-N16R8', 'RF_Module:ESP32-S3-WROOM-1', 230, 90, en,
      descr='Espressif ESP32-S3-WROOM-1-N16R8 (16 MB flash, 8 MB octal PSRAM), PCB antenna on the top edge at the left corner')
c_('22u', '+3V3', 'GND', 195, 140, d='Module supply, at pin 2')
c_('100n', '+3V3', 'GND', 210, 140, d='Module supply, at pin 2')
text(190, 40, 'ESP32-S3: UART1 to the LTE board (through U6 / U7) TX GPIO41, RX GPIO42, RTS GPIO40, CTS GPIO39; DTR GPIO38 (out), RI GPIO21 (in).\n'
     'LTE control: PWRKEY GPIO11 (Q3, or U6 by JP3), RST GPIO12 (Q4), STA GPIO13 (in, U7). LTE power: BUCK_ON GPIO14. Translators on: LTE_OE GPIO8 low.\n'
     'CAN (TWAI) TX GPIO9, RX GPIO10. ADC1: slot ID GPIO4, AUX present GPIO5, LTE_V GPIO6, LTE_VIO GPIO7. LEDs GPIO1 (LTE), GPIO2 (Wi-Fi).\n'
     'Native USB GPIO19 / 20 (USB-C), debug serial TXD0 / RXD0. Not used: straps GPIO3 / 45 / 46, PSRAM GPIO35-37.', 1.4)

G('boot')
text(15, 160, 'PROGRAMMING: USB-C (native USB, GPIO19 / 20: USB-serial-JTAG, no driver chip) with BOOT and RESET, and a debug serial header.\n'
     'The card is powered from the slot while flashing: USB VBUS only feeds the ESD clamp.', 1.4)
r_('10k', '+3V3', 'EN', 30, 185)
c_('1u', 'EN', 'GND', 45, 185)
place(SW, 'SW1', 'RESET', 'Button_Switch_SMD:SW_SPST_PTS810', 70, 185, {'1': 'EN', '2': 'GND'})
r_('10k', '+3V3', 'BOOT', 30, 210)
place(SW, 'SW2', 'BOOT', 'Button_Switch_SMD:SW_SPST_PTS810', 70, 210, {'1': 'BOOT', '2': 'GND'})
place(HDR[3], 'J5', 'Debug serial', 'Connector_PinHeader_2.54mm:PinHeader_1x03_P2.54mm_Horizontal', 110, 200,
      {'1': 'GND', '2': 'TXD0', '3': 'RXD0'},
      descr='Right angle, left edge: GND, TX0 (to the adapter RX), RX0 (from the adapter TX). 3.3 V logic. Not a supply')

G('usb')
place(USBC, 'J4', 'USB-C', 'Connector_USB:USB_C_Receptacle_Amphenol_12401948E412A', 40, 260,
      {'A1': 'GND', 'A12': 'GND', 'B1': 'GND', 'B12': 'GND', 'A4': 'USB_VBUS', 'A9': 'USB_VBUS', 'B4': 'USB_VBUS',
       'B9': 'USB_VBUS', 'A5': 'USB_CC1', 'B5': 'USB_CC2', 'A6': 'USB_DP', 'B6': 'USB_DP', 'A7': 'USB_DN',
       'B7': 'USB_DN', 'A8': None, 'B8': None, 'SH': 'GND'},
      descr='USB 2.0 Type-C receptacle, mid-mount (sits in a notch in the left edge), Amphenol 12401948E412A')
r_('5.1k', 'USB_CC1', 'GND', 80, 250, 'CC1 pull-down: the card is a USB device (sink)')
r_('5.1k', 'USB_CC2', 'GND', 95, 250, 'CC2 pull-down')
place(ESD, 'U4', 'USBLC6-2SC6', 'Package_TO_SOT_SMD:SOT-23-6', 120, 275,
      {'1': 'USB_DP', '6': 'USB_DP', '3': 'USB_DN', '4': 'USB_DN', '2': 'GND', '5': 'USB_VBUS'},
      descr='USB ESD clamp on D+ / D-, at the connector')

# --- CAN
G('can')
text(15, 300, 'CAN: MCP2562 (VDD 5 V, VIO 3.3 V, STBY low). No 120 R: a card never terminates the bus.', 1.4)
place(CAN, 'U2', 'MCP2562-E/SN', 'Package_SO:SOIC-8_3.9x4.9mm_P1.27mm', 55, 335,
      {'1': 'CAN_TXD', '2': 'GND', '3': '+5V', '4': 'CAN_RXD', '5': '+3V3', '6': 'CANL', '7': 'CANH', '8': 'GND'})
r_('1k', 'CAN_RXD', 'CAN_RX', 95, 325, 'Series R on the receive line, as on the DigiDash board')
c_('100n', '+5V', 'GND', 115, 325, d='U2 VDD')
c_('100n', '+3V3', 'GND', 130, 325, d='U2 VIO')

# --- LEDs
G('led')
text(15, 360, 'LEDs: D1 LTE (off / searching / data up), D2 Wi-Fi (access point on, blinks with clients).', 1.4)
r_('1k', 'LED_LTE', 'LED_LTE_A', 30, 380)
place(LED, 'D1', 'LTE green', FP_LED, 50, 380, {'2': 'LED_LTE_A', '1': 'GND'}, descr='LTE status LED')
r_('1k', 'LED_WIFI', 'LED_WIFI_A', 70, 380)
place(LED, 'D2', 'Wi-Fi blue', FP_LED, 90, 380, {'2': 'LED_WIFI_A', '1': 'GND'}, descr='Wi-Fi access point LED')

# --- LTE buck (AUX domain: every ground here is AUX_GND)
G('buck')
text(300, 220, 'LTE_V: TPS54560B from AUX 12 V (slot pins 25-27), the main board\'s 5 V circuit (TI datasheet typical application,\n'
     '400 kHz) with a smaller inductor (6.8 uH, 7 x 7 mm). Load: the LTE board, about 2 A in LTE transmit bursts.\n'
     'JP1 SETS THE VOLTAGE: open 3.34 V (R13 alone, the safe default); A 3.80 V (R25 in parallel: a bare module\'s VBAT, 3.4-4.2 V);\n'
     'B 5.02 V (R26 in parallel: a breakout with its own regulator, as the A7670G mini board and most SIM7600 boards). NEVER BOTH (5.5 V).\n'
     'All of its grounds are AUX_GND (slot pins 28-30), the AUX return: the LTE current never flows in the logic ground.\n'
     'AUX 12 V IS CONSTANT (on with the key off), so the ESP32 switches the buck: the EN divider (442k / 90.9k, starts above about 6.5 V,\n'
     '5.1 V zener, EN abs. max 8.4 V) is fed from AUX 12 V through a P-FET (Q1) that GPIO14 (BUCK_ON) turns on through Q2. Fail-safe: with the\n'
     'ESP32 off (key off: the slot 5 V is off), in reset or unpowered, the buck is disabled and the LTE board has no power. As on the AI card.', 1.4)
for k in range(3):
    c_('2.2u 100V', 'AUX12', 'AUX_GND', 300 + 15 * k, 255, d='Buck input, at VIN (C1-C3 in the TI example)')
c_('100n', 'AUX12', 'AUX_GND', 345, 255, fp=FP_C0805, d='Buck input, HF (100 V)')
place(BUCK, 'U5', 'TPS54560BDDA', 'Package_SO:TI_SO-PowerPAD-8_ThermalVias', 390, 270,
      {'1': 'BUCK_BOOT', '2': 'AUX12', '3': 'BUCK_EN', '4': 'BUCK_RT', '5': 'BUCK_FB', '6': 'BUCK_COMP',
       '7': 'AUX_GND', '8': 'BUCK_SW', '9': 'AUX_GND'}, descr='5 V step-down, 4.5-60 V in, 5 A switch')
c_('100n', 'BUCK_BOOT', 'BUCK_SW', 430, 250, d='Bootstrap (C4)')
r_('243k', 'BUCK_RT', 'AUX_GND', 360, 290, 'RT: 400 kHz (R3)')
r_('442k', 'EN_SRC', 'BUCK_EN', 300, 280, 'EN divider top (R1): starts above about 6.5 V; fed through Q1')
r_('90.9k', 'BUCK_EN', 'AUX_GND', 315, 280, 'EN divider bottom (R2)')
place(DZ, 'D4', 'BZT52C5V1', 'Diode_SMD:D_SOD-123', 330, 290, {'1': 'BUCK_EN', '2': 'AUX_GND'}, descr='EN clamp, 5.1 V')
place(L, 'L1', '6.8u', 'Inductor_SMD:L_Bourns_SRP7028A_7.3x6.6mm', 450, 265, {'1': 'BUCK_SW', '2': 'LTE_V'},
      descr='6.8 uH shielded, 7 x 7 mm, Isat >= 5 A, Irms >= 3 A (Bourns SRP7028A-6R8M or equal: check the ratings)')
place(DS, 'D3', 'B360B', 'Diode_SMD:D_SMB', 430, 290, {'1': 'BUCK_SW', '2': 'AUX_GND'},
      descr='Catch diode, 3 A 60 V Schottky, SMB')
for k in range(3):
    c_('47u 10V', 'LTE_V', 'AUX_GND', 475 + 15 * k, 275, d='Buck output (C6, C7, C9)')
r_('53.6k', 'LTE_V', 'BUCK_FB', 420, 310, 'Feedback top (R5)')
r_('16.9k', 'BUCK_FB', 'AUX_GND', 435, 310, 'Feedback bottom: 3.34 V alone (JP1 open); JP1 adds R25 (3.80 V) or R26 (5.02 V) in parallel')
r_('16.9k', 'BUCK_COMP', 'BUCK_CZ', 360, 310, 'Compensation (R4)')
c_('4.7n', 'BUCK_CZ', 'AUX_GND', 375, 310, d='Compensation (C5)')
c_('47p', 'BUCK_COMP', 'AUX_GND', 390, 310, d='Compensation (C8)')
place('power:PWR_FLAG', '#FLG05', 'PWR_FLAG', '', 500, 300, {'1': 'LTE_V'}, show_value=False)

# --- LTE mini board header
G('lte')
text(300, 40, 'LTE BOARD: an A7670G-LABE mini core board (Cat-1) or a SIM7600 breakout (Cat-4), or another board with a UART, off the card or\n'
     'taped down in the area beside J2, on a cable: each wire on the J2 pin of the same name (the board need not have them all). VIN <- LTE_V\n'
     '(set by JP1) + 470 uF bulk at J2. GND = AUX_GND. VREF = LTE_VIO, the board\'s I/O reference (an input), or the card\'s 3.3 V with JP2.\n'
     'Every signal but PWRKEY / RST goes through U6 / U7 at LTE_VIO, so 1.8 V and 3.3 V boards both work.', 1.4)
place(HDR[12], 'J2', 'LTE board', 'Connector_PinHeader_2.54mm:PinHeader_1x12_P2.54mm_Vertical', 320, 110,
      {str(k + 1): J2_NETS[n] for k, n in enumerate(J2_PINS)},
      descr='Male pin header 1 x 12, 2.54 mm, vertical: the LTE mini board\'s cable, one Dupont socket per wire. ' + ' '.join(J2_PINS))
text(310, 75, 'J2: ' + ', '.join('%d %s' % (k + 1, n) for k, n in enumerate(J2_PINS)), 1.27)
place(CP, nid('C'), '470u 10V', 'Capacitor_SMD:CP_Elec_8x10', 430, 120, {'1': 'LTE_V', '2': 'AUX_GND'},
      descr='Bulk at J2\'s VIN (LTE transmit bursts about 2 A): aluminium, 10 V or more, low ESR, 8 x 10 mm')
c_('100n', '+3V3', 'GND', 445, 120, d='VREF, at J2')
r_('1k', 'PWRKEY_IO', 'PWRKEY_G', 420, 150, 'GPIO11 to Q3 gate (PWRKEY open-drain)')
r_('100k', 'PWRKEY_G', 'AUX_GND', 420, 170, 'Q3 gate low while the ESP32 is off or resetting')
r_('1k', 'RST_IO', 'RST_G', 440, 150, 'GPIO12 to Q4 gate (RST open-drain)')
r_('100k', 'LTE_STA', 'GND', 460, 150, 'STA pull-down (the board may not have it on its cable)')
text(410, 185, 'AUX PRESENT: AUX 12 V -> 220k / 47k -> GPIO5 (2.5 V at 14.4 V), the buck\'s input, so the ESP32 sees AUX before it turns the buck on.\n'
     'About 55 uA from AUX with the key off.', 1.4)
r_('220k', 'AUX12', 'AUX_SENSE', 420, 200, 'AUX present divider top (reads AUX 12 V, the buck input)')
r_('47k', 'AUX_SENSE', 'GND', 440, 200, 'AUX present divider bottom')
c_('100n', 'AUX_SENSE', 'GND', 460, 200, d='AUX present filter')

# --- LTE power switch (the AI card's circuit): placed with the buck. Added last so the other references keep their numbers.
G('buck')
place(QP, 'Q1', 'DMP6350S', FP_SOT23, 300, 330, {'1': 'Q1_G', '2': 'AUX12', '3': 'EN_SRC'},
      descr='P-FET (60 V, SOT-23): connects AUX 12 V to the buck EN divider when its gate is pulled down by Q2. Vgs is limited by the 47k / 47k divider')
r_('47k', 'AUX12', 'Q1_G', 320, 330, 'Q1 gate pull-up (off by default)')
r_('47k', 'Q1_G', 'Q2_D', 340, 330, 'Q1 gate pull-down through Q2: Vgs = half of AUX 12 V (7 V at 14.4 V)')
place(QN, 'Q2', '2N7002', FP_SOT23, 360, 330, {'1': 'BUCK_ON_G', '2': 'AUX_GND', '3': 'Q2_D'},
      descr='N-FET: GPIO14 high turns the LTE buck on')
r_('1k', 'BUCK_ON', 'BUCK_ON_G', 380, 330, 'GPIO14 to Q2 gate')
r_('100k', 'BUCK_ON_G', 'AUX_GND', 400, 330, 'Q2 gate low while the ESP32 is off or resetting')

# --- the LTE board interface (rev C, 2026-12-11): supply select, level translators, open-drain PWRKEY / RST, senses.
# Added last so the other references keep their numbers. Group 'iface' is placed near J2.
G('buck')
place(JP3, 'JP1', 'LTE_V 3.8 / 5.0', FP_JP3_OPEN, 450, 330, {'1': 'FB_38', '2': 'BUCK_FB', '3': 'FB_50'},
      descr='LTE_V: open 3.34 V, A-C 3.80 V, B-C 5.02 V. Bridge ONE side only')
r_('93.1k', 'FB_38', 'AUX_GND', 470, 330, 'Feedback bottom in parallel through JP1 A: 3.80 V')
r_('25.5k', 'FB_50', 'AUX_GND', 490, 330, 'Feedback bottom in parallel through JP1 B: 5.02 V')
G('iface')
text(300, 360, 'LTE BOARD INTERFACE: U6 (card to board: RXD, RTS, DTR, PWRKEY push-pull) and U7 (board to card: TXD, CTS, RI, STA),\n'
     'SN74AVC4T245, A side 3.3 V, B side LTE_VIO (1.2-3.6 V). Both off (high-Z) until GPIO8 goes low, and whenever either supply is 0,\n'
     'so nothing drives an unpowered board. LTE_VIO is J2 VREF (the board\'s own reference) or 3.3 V with JP2 bridged.\n'
     'PWRKEY: Q3 pulls it to AUX GND (JP3 as made, A-C); cut A-C and bridge B-C for a board whose PWRKEY is active high (driven by U6).\n'
     'RST: Q4 pulls it to AUX GND. Unused inputs are pulled: TXD and RI up to LTE_VIO, CTS and STA down.', 1.4)
place(LVT, 'U6', 'SN74AVC4T245PW', FP_TSSOP16, 320, 400,
      {'1': '+3V3', '2': '+3V3', '3': '+3V3', '4': 'LTE_RXD_A', '5': 'LTE_RTS_A', '6': 'LTE_DTR_A', '7': 'PWRKEY_IO',
       '8': 'GND', '9': 'GND', '10': 'PWRKEY_PP', '11': 'LTE_DTR', '12': 'LTE_RTS', '13': 'LTE_RXD',
       '14': 'LTE_OE', '15': 'LTE_OE', '16': 'LTE_VIO'},
      descr='Level translator, card to LTE board (DIR high: A to B)')
place(LVT, 'U7', 'SN74AVC4T245PW', FP_TSSOP16, 380, 400,
      {'1': '+3V3', '2': 'GND', '3': 'GND', '4': 'LTE_TXD_A', '5': 'LTE_CTS_A', '6': 'LTE_RI_A', '7': 'STA_IO',
       '8': 'GND', '9': 'GND', '10': 'LTE_STA', '11': 'LTE_RI', '12': 'LTE_CTS', '13': 'LTE_TXD',
       '14': 'LTE_OE', '15': 'LTE_OE', '16': 'LTE_VIO'},
      descr='Level translator, LTE board to card (DIR low: B to A)')
for u in ('U6', 'U7'):
    c_('100n', '+3V3', 'GND', 340 if u == 'U6' else 400, 430, d=u + ' VCCA')
    c_('100n', 'LTE_VIO', 'GND', 350 if u == 'U6' else 410, 430, d=u + ' VCCB')
r_('100k', '+3V3', 'LTE_OE', 420, 400, 'Translators off until the ESP32 drives GPIO8 low')
place('power:PWR_FLAG', '#FLG06', 'PWR_FLAG', '', 500, 400, {'1': 'LTE_VIO'}, show_value=False)   # from J2 VREF (or JP2)
place(JP2, 'JP2', 'VIO = 3V3', FP_JP2_OPEN, 440, 400, {'1': '+3V3', '2': 'LTE_VIO'},
      descr='Bridge for a board without an I/O reference on its cable (its UART at 3.3 V)')
r_('100k', 'LTE_VIO', 'VIO_SENSE', 460, 400, 'LTE_VIO sense top (also keeps an unconnected VREF at 0)')
r_('100k', 'VIO_SENSE', 'GND', 480, 400, 'LTE_VIO sense bottom')
r_('100k', 'LTE_V', 'LTE_VSENSE', 460, 420, 'LTE_V sense top')
r_('47k', 'LTE_VSENSE', 'GND', 480, 420, 'LTE_V sense bottom')
c_('100n', 'LTE_VSENSE', 'GND', 500, 420, d='LTE_V sense filter')
r_('100k', 'LTE_TXD', 'LTE_VIO', 320, 440, 'TXD idle high')
r_('100k', 'LTE_RI', 'LTE_VIO', 335, 440, 'RI idle high')
r_('100k', 'LTE_CTS', 'GND', 350, 440, 'CTS low (clear) when the board has none')
place(QN, 'Q3', '2N7002', FP_SOT23, 380, 460, {'1': 'PWRKEY_G', '2': 'AUX_GND', '3': 'PWRKEY_OD'},
      descr='PWRKEY open-drain: GPIO11 high pulls PWRKEY low')
place(QN, 'Q4', '2N7002', FP_SOT23, 400, 460, {'1': 'RST_G', '2': 'AUX_GND', '3': 'LTE_RST'},
      descr='RST open-drain: GPIO12 high pulls RST low')
r_('100k', 'RST_G', 'AUX_GND', 420, 460, 'Q4 gate low while the ESP32 is off or resetting')
place(JP3B, 'JP3', 'PWRKEY drive', FP_JP3_B12, 440, 460, {'1': 'PWRKEY_OD', '2': 'LTE_PWRKEY', '3': 'PWRKEY_PP'},
      descr='PWRKEY: A-C (as made) open-drain through Q3; B-C push-pull from U6 for an active-high board')

# ----------------------------------------------------------------------------- write
out = ['(kicad_sch (version 20230121) (generator eeschema)',
       '  (uuid "%s")' % SHEET,
       '  (paper "A2")',
       '  (title_block (title "DigiDash LTE gateway card, multi-board (LTECard2)") (date "2026-12-11") (rev "C")',
       '    (comment 1 "ESP32-S3-WROOM-1-N16R8 + an A7670G / SIM7600 LTE breakout on a cable (J2) + MCP2562; LTE buck (3.3 / 3.8 / 5.0 V by JP1) from constant AUX 12 V, switched by the ESP32")',
       '    (comment 2 "Card for a DigiDash slot (2x15, on edge), any slot. Level translators (U6, U7) to the LTE board at its own I/O voltage (J2 VREF, or 3.3 V with JP2)"))',
       '  (lib_symbols']
for t in lib_text.values():
    out.append('\n'.join('    ' + ln for ln in t.split('\n')))
out.append('  )')
out += body
out += ['  (sheet_instances (path "/" (page "1")))', ')']
open(OUT, 'w').write('\n'.join(out) + '\n')
import json  # noqa: E402
json.dump(refs_info, open(os.path.join(os.path.dirname(OUT), 'generate', 'refs.json'), 'w'), indent=1, sort_keys=True)
print('wrote', os.path.normpath(OUT), len(body), 'items', len(refs_info), 'parts')
