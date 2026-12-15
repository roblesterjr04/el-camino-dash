#!/usr/bin/env python3
"""Match the whites of the three screens by eye, over CAN.

    screen_color.py PORT            test picture on all three screens, then type:
        center 100 97 92            red, green, blue in % (60..100), shown at once
        left blue -1                or one color, up or down
        picture off|on              off shows the gauges with the correction
        save                        keep what is shown on every screen (else it is gone at the next restart)
        undo-all                    all screens back to 100 100 100 (then save)
        quit
    screen_color.py PORT --status   what each screen uses, and what it costs to draw

PORT is the USB port of a board on the bus (the console). Only turn colors down on the screen that has too much of them,
and keep one color at 100. The protocol is 0x21A-0x21D in docs/protocols/can_bus.md.
"""
import argparse
import queue
import sys
import threading
import time

import fw_update

ID_SET, ID_STATE = 0x21A, 0x21B
SET, SAVE, PICTURE = 1, 2, 4
SCREENS = ["left", "center", "right"]
COLORS = ["red", "green", "blue"]


def pct(v: int) -> int:
    return round(v * 100 / 255)


class Screens:
    def __init__(self, port: str) -> None:
        self.bus = fw_update.UsbLink(port)
        self.state = {}
        self.picture = False
        self.next = 0.0

    def pump(self) -> None:
        now = time.monotonic()
        if now >= self.next:
            self.next = now + 1.0
            self.send(0xFF, 0)
        for i, d in self.bus.recv():
            if ID_STATE <= i < ID_STATE + 3 and len(d) >= 7:
                self.state[i - ID_STATE] = (list(d[:3]), d[3], d[4], (d[5] | d[6] << 8) / 100)

    def send(self, screen: int, flags: int, rgb=(255, 255, 255)) -> None:
        self.bus.send(ID_SET, bytes([screen, flags | (PICTURE if self.picture else 0), *rgb]))

    def run(self, seconds: float) -> None:
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.pump()
            time.sleep(0.005)

    def show(self) -> None:
        for i, n in enumerate(SCREENS):
            if i not in self.state:
                print(f"{n:7} no answer (older firmware, or not on the bus)", flush=True)
                continue
            rgb, flags, fps, ms = self.state[i]
            print(f"{n:7} {' '.join(str(pct(v)) for v in rgb):12} {'saved' if flags & SAVE else 'NOT saved':9} "
                  f"{fps} frames/s, {ms:.2f} ms copying per frame", flush=True)

    def command(self, line: str) -> None:
        w = line.lower().split()
        if w == ["save"]:
            self.send(0xFF, SAVE)
        elif w == ["undo-all"]:
            self.send(0xFF, SET)
        elif len(w) == 2 and w[0] == "picture" and w[1] in ("on", "off"):
            self.picture = w[1] == "on"
            self.send(0xFF, 0)
        elif w and w[0] in SCREENS and len(w) in (3, 4):
            s = SCREENS.index(w[0])
            if len(w) == 4:
                rgb = [round(float(x) * 255 / 100) for x in w[1:]]
            else:
                if s not in self.state:
                    raise ValueError("that screen has not answered")
                rgb = list(self.state[s][0])
                c = COLORS.index(w[1])
                rgb[c] = min(255, round((pct(rgb[c]) + float(w[2])) * 255 / 100))
            if not all(153 <= v <= 255 for v in rgb):
                raise ValueError("60 to 100 % only")
            self.send(s, SET, rgb)
        else:
            raise ValueError("try: center 100 97 92 | left blue -1 | picture on|off | save | undo-all | quit")
        self.run(0.6)
        self.show()


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("port")
    ap.add_argument("--status", action="store_true")
    a = ap.parse_args()
    s = Screens(a.port)
    try:
        s.run(2.5)
        s.show()
        if a.status:
            return
        s.picture = True
        lines: queue.Queue = queue.Queue()

        def read() -> None:
            for ln in sys.stdin:
                lines.put(ln)
            lines.put("quit")

        threading.Thread(target=read, daemon=True).start()
        while True:
            s.pump()
            time.sleep(0.005)
            try:
                ln = lines.get_nowait().strip()
            except queue.Empty:
                continue
            if ln == "quit":
                break
            if ln:
                try:
                    s.command(ln)
                except ValueError as e:
                    print(e, flush=True)
    except KeyboardInterrupt:
        pass
    finally:
        s.picture = False
        s.send(0xFF, 0)
        s.run(0.2)
        s.bus.close()


if __name__ == "__main__":
    main()
