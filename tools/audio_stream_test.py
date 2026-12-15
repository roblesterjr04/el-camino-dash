#!/usr/bin/env python3
"""Plays a tone or a WAV through the audio card over CAN (AUDIO_STREAM, docs/protocols/can_channels.md).

For the bench: checks the card's side of the stream without a board that makes sound. This program is the service tool
(node 0x1F); it opens the stream, sends IMA-ADPCM at real time, closes it and prints the card's own count of what
arrived. The card plays it at its master volume.

    python3 tools/audio_stream_test.py --usb /dev/cu.usbmodem1101              # 440 Hz, 3 s, at 40 %
    python3 tools/audio_stream_test.py --usb /dev/cu.usbmodem1101 --wav x.wav  # 16-bit PCM, any rate
    python3 tools/audio_stream_test.py --test                                  # the codec, no hardware
"""
from __future__ import annotations

import argparse
import math
import os
import struct
import sys
import time
import wave

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from chan_sim import Reassembler, transfer_frames  # noqa: E402

CH_STREAM, CH_AUDIO, CH_NET, CH_LOG = 0x300, 0x240, 0x3C0, 0x3E0
NODE = 0x1F
STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
         118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876,
         963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
         5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086,
         29794, 32767]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]


class Adpcm:
    def __init__(self) -> None:
        self.pred = self.index = 0

    def decode(self, n: int) -> int:
        step = STEPS[self.index]
        d = (step >> 3) + (step if n & 4 else 0) + (step >> 1 if n & 2 else 0) + (step >> 2 if n & 1 else 0)
        self.pred = max(-32768, min(32767, self.pred - d if n & 8 else self.pred + d))
        self.index = max(0, min(88, self.index + INDEX[n & 7]))
        return self.pred

    def encode(self, s: int) -> int:
        d = s - self.pred
        n = 8 if d < 0 else 0
        d, step = abs(d), STEPS[self.index]
        for bit in (4, 2, 1):
            if d >= step:
                n |= bit
                d -= step
            step >>= 1
        self.decode(n)
        return n


def frames(pcm: list[int]):
    """(payload, samples) for each whole frame."""
    a, at, seq = Adpcm(), 0, 0
    while True:
        n = 8 if seq % 32 == 0 else 14
        if at + n > len(pcm):
            return
        head = struct.pack("<BhB", seq, a.pred, a.index) if n == 8 else bytes([seq])
        nib = [a.encode(s) for s in pcm[at:at + n]]
        yield head + bytes(nib[i] | nib[i + 1] << 4 for i in range(0, n, 2)), n
        at += n
        seq = (seq + 1) & 0xFF


def load_wav(path: str, rate: int) -> list[int]:
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2:
            sys.exit("%s: only 16-bit PCM" % path)
        ch, sr = w.getnchannels(), w.getframerate()
        raw = struct.unpack("<%dh" % (w.getnframes() * ch), w.readframes(w.getnframes()))
    mono = [sum(raw[i:i + ch]) / ch for i in range(0, len(raw), ch)]
    out = []
    for i in range(int((len(mono) - 1) * rate / sr)):
        x = i * sr / rate
        k = int(x)
        out.append(int(mono[k] + (mono[k + 1] - mono[k]) * (x - k)))
    return out


def play(bus, pcm: list[int], rate: int, level: int, dest: int) -> bool:
    rs = Reassembler()
    tid = 0

    def cmd(payload: bytes) -> None:
        nonlocal tid
        for f in transfer_frames(payload, tid):
            bus.send(CH_AUDIO + NODE, f)
        tid = (tid + 1) & 31

    def listen():
        for can_id, d in bus.recv():
            if can_id & ~0x1F in (CH_AUDIO, CH_LOG) and can_id & 0x1F != NODE:
                p = rs.feed(can_id, d, time.monotonic())
                if p:
                    yield can_id, p

    opening = bytes([0x85, dest, 1, 1 if rate == 16000 else 0, 1, level])
    holder = None
    t_end = time.monotonic() + 3
    asked = 0.0
    while holder != NODE and time.monotonic() < t_end:
        if time.monotonic() - asked > 0.7:
            asked = time.monotonic()
            cmd(opening)
        for can_id, p in listen():
            if can_id & ~0x1F == CH_AUDIO and p[0] == 0x03:
                holder = p[1]
        time.sleep(0.001)
    if holder != NODE:
        print("not granted: %s" % ("no answer (is the audio card up, with a firmware that has AUDIO_STREAM?)" if holder is None
                                   else "refused" if not holder else "node 0x%02X has the stream" % holder))
        return False
    print("granted; %.1f s at %d Hz" % (len(pcm) / rate, rate))
    t0, sent, n, renew = time.monotonic(), 0, 0, time.monotonic()
    for payload, count in frames(pcm):
        while sent / rate > time.monotonic() - t0:
            for can_id, p in listen():
                if can_id & ~0x1F == CH_AUDIO and p[0] == 0x03 and p[1] != NODE:
                    print("lost the stream after %.2f s (now 0x%02X)" % (sent / rate, p[1]))
                    return False
            time.sleep(0.0005)
        bus.send(CH_STREAM + NODE, payload)
        sent += count
        n += 1
        if time.monotonic() - renew > 10:
            renew = time.monotonic()
            cmd(opening)
    time.sleep(0.05)
    cmd(bytes([0x86, dest]))
    print("sent %d frames in %.2f s" % (n, time.monotonic() - t0))
    t_end = time.monotonic() + 2
    while time.monotonic() < t_end:
        for can_id, p in listen():
            if can_id & ~0x1F == CH_LOG and p[0] == 0x01 and b"stream" in p:
                print("0x%02X says: %s" % (can_id & 0x1F, p[2:].decode("utf-8", "replace")))
                return True
        time.sleep(0.002)
    print("the card did not say how it went")
    return True


def tone(hz: float, secs: float, rate: int) -> list[int]:
    n, ramp = int(secs * rate), rate // 50
    return [int(16000 * min(1.0, i / ramp, (n - i) / ramp) * math.sin(2 * math.pi * hz * i / rate)) for i in range(n)]


def _test() -> None:
    pcm = tone(440, 1, 16000)
    d, out, count = Adpcm(), [], 0
    for p, n in frames(pcm):
        count += 1
        assert len(p) == 8
        if n == 8:
            assert struct.unpack_from("<hB", p, 1) == (d.pred, d.index)
        for b in p[4 if n == 8 else 1:]:
            out += [d.decode(b & 15), d.decode(b >> 4)]
    err = sum((a - b) ** 2 for a, b in zip(pcm, out)) / len(out)
    snr = 10 * math.log10(sum(a * a for a in pcm) / len(pcm) / err)
    assert 1150 < count < 1165 and snr > 25, (count, snr)
    print("ok: %d frames, %.1f dB" % (count, snr))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--can", metavar="IFACE[:CHANNEL]", help="python-can interface and channel")
    ap.add_argument("--usb", metavar="PORT", help="a board's USB port, as a gateway onto its bus")
    ap.add_argument("--dest", type=lambda s: int(s, 0), default=0x14, help="the audio card's node (default 0x14)")
    ap.add_argument("--hz", type=float, default=440)
    ap.add_argument("--secs", type=float, default=3)
    ap.add_argument("--wav", help="play this instead of a tone")
    ap.add_argument("--rate", type=int, choices=(8000, 16000), default=16000)
    ap.add_argument("--level", type=int, default=40, help="%% of the master volume (default 40)")
    ap.add_argument("--test", action="store_true")
    a = ap.parse_args()
    if a.test:
        _test()
        return
    if not a.can and not a.usb:
        ap.error("--can or --usb is needed")
    from fw_update import PythonCan, UsbLink
    pcm = load_wav(a.wav, a.rate) if a.wav else tone(a.hz, a.secs, a.rate)
    bus = PythonCan(a.can) if a.can else UsbLink(a.usb)
    try:
        for _ in range(100):  # the link comes up
            bus.recv()
            time.sleep(0.005)
        sys.exit(0 if play(bus, pcm, a.rate, a.level, a.dest) else 1)
    finally:
        bus.close()


if __name__ == "__main__":
    main()
