#!/usr/bin/env python3
"""Send made-up CAN messages through one board's USB port, mainly sensor readings.

Test readings replace the real sensor card on every screen, which shows a TEST DATA badge, and the real readings are back
about a second after this stops. The screens need firmware from 2026-12-13 or later (docs/protocols/can_bus.md, Test
sensor data). The same thing without a computer: the Test tab of the console's web page.

    python3 tools/can_test.py speed=45 rpm=2400 temp=250       # hold these until Ctrl-C
    python3 tools/can_test.py low-oil                          # an example: see `list`
    python3 tools/can_test.py sweep                            # every gauge up and down
    python3 tools/can_test.py                                  # type commands, as below
    python3 tools/can_test.py send 212 08 01 1F                # one raw frame: ID, then bytes, all hex

Typed while it runs:
    speed=60 oil=4        change readings (the rest keep their value)
    overheat              an example
    off / on              stop / start the test readings
    send ID BYTES...      one raw frame; `send ... every 100` repeats it every 100 ms, `send stop` ends that
    list                  the readings and the examples
    quit

The port defaults to the console, found by its USB name. Don't run it together with can_relay.py on the same port.
"""
from __future__ import annotations

import argparse
import glob
import math
import os
import queue
import struct
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

TEST_BASE = 0x108  # the real sensor frames are 0x100..0x104; two nodes must not send the same ID
WHEEL_M = 2.1
FAULTS = {"none": 0, "fuel-open": 1 << 0, "fuel-short": 1 << 1, "temp-open": 1 << 2, "temp-short": 1 << 3,
          "oil-open": 1 << 4, "oil-short": 1 << 5, "odo-store": 1 << 15}
# name: (lowest, highest, what it is)
READINGS = {"speed": (0, 120, "mph"), "rpm": (0, 6000, "rpm"), "fuel": (0, 100, "%"), "temp": (100, 280, "coolant, F"),
            "oil": (0, 100, "psi"), "amps": (-100, 100, "charge meter"), "ign": (0, 1, "ignition"),
            "alt": (0, 1, "alternator charging")}
CRUISE = {"speed": 55, "rpm": 2200, "fuel": 60, "temp": 195, "oil": 45, "amps": 40, "ign": 1, "alt": 1, "fault": "none"}
EXAMPLES = {
    "cruise": {}, "idle": {"speed": 0, "rpm": 700, "oil": 20, "amps": 20}, "overheat": {"temp": 255},
    "low-oil": {"oil": 4}, "low-fuel": {"fuel": 6}, "not-charging": {"amps": -40, "alt": 0},
    "key-off": {"speed": 0, "rpm": 0, "oil": 0, "amps": 0, "temp": 150, "ign": 0, "alt": 0},
}
SWEEP_S = 20.0


def adc(v: float, lo: float, hi: float) -> int:
    return max(0, min(1023, int((v - lo) / (hi - lo) * 1023 + 0.5)))


def adc_for_f(f: float) -> int:
    """elc_units_adc_for_f (elc_sensor_units.h): the 100k NTC against 100k."""
    k = (f - 32) * 5 / 9 + 273.15
    return max(1, min(1022, int(1023 / (1 + math.exp(3950 * (1 / k - 1 / 298.15))) + 0.5)))


def sensor_frames(v: dict, seq: int) -> list[tuple[int, bytes]]:
    """elc_can_encode_sensor (elc_can_codec.cpp) on the test IDs. The odometer is sent as unknown: the real one stays."""
    flags = (2 if v["ign"] else 0) | (1 if v["alt"] else 0)
    return [
        (TEST_BASE, struct.pack("<II", int(v["speed"] / 2.236936 / WHEEL_M * 60 + 0.5), int(v["rpm"]))),
        (TEST_BASE + 1, struct.pack("<HHHH", adc(v["fuel"], 0, 100), adc_for_f(v["temp"]), adc(v["oil"], 0, 100),
                                    adc(v["amps"], -100, 100))),
        (TEST_BASE + 2, struct.pack("<HBHB", adc_for_f(72), flags, FAULTS[v["fault"]], seq & 0xFF)),
        (TEST_BASE + 3, struct.pack("<II", 0xFFFFFFFF, int(v["fuel"] * 34.4))),
        (TEST_BASE + 4, struct.pack("<HHB", 185 if v["speed"] else 0, 172, 1)),
    ]


def parse_raw(words: list[str]) -> tuple[int, bytes, float]:
    """ID BYTES... [every MS] -> id, data, seconds between repeats (0: once)."""
    every = 0.0
    if len(words) >= 2 and words[-2] == "every":
        every = int(words[-1]) / 1000.0
        if every < 0.005:
            raise ValueError("5 ms is the fastest repeat")
        words = words[:-2]
    if not words:
        raise ValueError("send ID BYTES... (hex)")
    can_id = int(words[0], 16)
    data = bytes.fromhex("".join(w.removeprefix("0x").zfill(2) for w in words[1:]))
    if can_id > 0x7FF or len(data) > 8:
        raise ValueError("an ID is at most 7FF and a frame 8 bytes")
    return can_id, data, every


class Tester:
    def __init__(self, send) -> None:
        self.send = send
        self.v = dict(CRUISE)
        self.on = False
        self.sweep_t0: float | None = None
        self.seq = 0
        self.next = 0.0
        self.raw: tuple[int, bytes, float] | None = None
        self.raw_next = 0.0

    def command(self, line: str) -> str | None:
        """What to print, or None to quit."""
        w = line.split()
        if not w:
            return ""
        if w[0] in ("quit", "exit"):
            return None
        if w[0] == "list":
            return ("readings: " + ", ".join(f"{k} {lo}..{hi} ({what})" for k, (lo, hi, what) in READINGS.items()) +
                    f"\n          fault {'|'.join(FAULTS)}\nexamples: " + ", ".join([*EXAMPLES, "sweep"]))
        if w[0] == "off":
            self.on = False
            return "test readings off: the real sensors are back in a second"
        if w[0] == "send":
            if w[1:] == ["stop"]:
                self.raw = None
                return "repeat stopped"
            try:
                can_id, data, every = parse_raw(w[1:])
            except ValueError as e:
                return f"not sent: {e}"
            self.send(can_id, data)
            if every:
                self.raw, self.raw_next = (can_id, data, every), time.monotonic() + every
            return f"sent {can_id:03X} {data.hex(' ')}" + (f", every {every * 1000:.0f} ms" if every else "")
        new, sweep = dict(self.v), self.sweep_t0
        for x in w:
            k, eq, val = x.partition("=")
            if x == "on":
                pass
            elif x == "sweep":
                new, sweep = {**CRUISE}, time.monotonic()
            elif x in EXAMPLES:
                new, sweep = {**CRUISE, **EXAMPLES[x]}, None
            elif eq and k == "fault" and val in FAULTS:
                new["fault"] = val
            elif eq and k in READINGS:
                try:
                    n = float(val)
                except ValueError:
                    return f"{val} is not a number"
                lo, hi, _ = READINGS[k]
                if not lo <= n <= hi:
                    return f"{k} goes from {lo} to {hi}"
                new[k], sweep = n, None
            else:
                return f"don't know '{x}' (try list)"
        self.v, self.sweep_t0, self.on = new, sweep, True
        return "sending: " + ("every gauge up and down" if sweep is not None else
                              " ".join(f"{k}={val:g}" if k != "fault" else f"fault={val}" for k, val in new.items()))

    def tick(self, now: float) -> None:
        if self.raw and now >= self.raw_next:
            self.raw_next = now + self.raw[2]
            self.send(self.raw[0], self.raw[1])
        if not self.on or now < self.next:
            return
        self.next = now + 0.1
        if self.sweep_t0 is not None:
            t = (now - self.sweep_t0) % SWEEP_S / (SWEEP_S / 2)
            up = t if t < 1 else 2 - t
            for k in ("speed", "rpm", "fuel", "temp", "oil", "amps"):
                lo, hi, _ = READINGS[k]
                self.v[k] = lo + (hi - lo) * up
        for can_id, data in sensor_frames(self.v, self.seq):
            self.send(can_id, data)
        self.seq += 1


def find_port() -> str:
    ports = sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*"))
    if len(ports) != 1:
        sys.exit("found %s: name the port with --usb" % (", ".join(ports) if ports else "no USB board"))
    return ports[0]


def _test() -> None:
    sent: list[tuple[int, bytes]] = []
    t = Tester(lambda i, d: sent.append((i, d)))
    t.tick(1.0)
    assert not sent and "oil" in t.command("list")
    assert "goes from" in t.command("rpm=9000") and "don't know" in t.command("sped=4") and not t.on
    t.command("overheat speed=0")
    t.tick(1.0)
    t.tick(1.05)
    assert [i for i, _ in sent] == [0x108, 0x109, 0x10A, 0x10B, 0x10C]
    therm = struct.unpack("<H", sent[1][1][2:4])[0]
    f = (1 / (math.log(1023 / therm - 1) / 3950 + 1 / 298.15) - 273.15) * 9 / 5 + 32  # as the screens read it
    assert abs(f - 255) < 1.5 and sent[0][1][:4] == bytes(4) and sent[3][1][:4] == b"\xff" * 4
    t.command("off")
    t.tick(2.0)
    assert len(sent) == 5
    assert t.command("send 212 08 1 1F").startswith("sent") and sent[-1] == (0x212, bytes([8, 1, 0x1F]))
    for bad in ("send", "send 800 00", "send 100 " + "00 " * 9, "send xyz", "send 100 00 every 1"):
        assert t.command(bad).startswith("not sent"), bad
    assert len(sent) == 6
    t.command("send 123 AA every 100")
    t.tick(time.monotonic() + 1)
    assert sent[-1] == (0x123, b"\xaa") and len(sent) == 8
    t.command("send stop")
    t.command("sweep")
    for k in range(250):
        t.tick(t.sweep_t0 + 100 + k * 0.1)
        assert all(READINGS[n][0] <= t.v[n] <= READINGS[n][1] for n in READINGS)
    assert t.command("quit") is None
    print("can_test: all tests passed")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("command", nargs="*", help="what to send (see above); none: type commands")
    ap.add_argument("--usb", metavar="PORT", help="the board's USB port (default: the only one found)")
    ap.add_argument("--test", action="store_true", help="self-test (no hardware)")
    a = ap.parse_args()
    if a.test:
        return _test()
    from fw_update import UsbLink
    bus = UsbLink(a.usb or find_port())
    end = time.monotonic() + 0.5  # the first keepalive opens the board's link
    while time.monotonic() < end:
        bus.recv()
        time.sleep(0.01)
    t = Tester(bus.send)
    lines: queue.Queue[str] = queue.Queue()
    if a.command:
        text = t.command(" ".join(a.command))
        print(text)
        if not t.on and not t.raw:
            time.sleep(0.2)
            return bus.close()
        print("Ctrl-C stops it; readings and examples can be typed here")
    else:
        print(__doc__.split("Typed while it runs:")[1].split("The port")[0].rstrip())

    def read() -> None:
        for line in sys.stdin:
            lines.put(line)

    threading.Thread(target=read, daemon=True).start()
    try:
        while True:
            while not lines.empty():
                text = t.command(lines.get())
                if text is None:
                    return
                if text:
                    print(text)
            bus.recv()  # keeps the link open
            t.tick(time.monotonic())
            time.sleep(0.005)
    except KeyboardInterrupt:
        print("\nstopped: the real sensors are back in a second")
    finally:
        bus.close()


if __name__ == "__main__":
    main()
