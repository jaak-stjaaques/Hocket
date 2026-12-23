#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""HOCKET's sound check: the firmware on the computer (the host build), driven through the FM-1's panel. Needs numpy.

  python3 tests/sound_check.py

  PITCH     every engine in tune, F1 .. G6
  LOUDNESS  the four engines within a few dB of each other, all along the keyboard
  SILENCE   nothing played: silent; and silent again after the last note
  HOLD      every engine goes on for 15 s after the key; SEL again: it ends
  EFFECTS   RESONATOR, ECHO and HALL go on after a short note, longer when turned up
  ARP, SEQ  the steps come when they should
  PRESETS   every factory sound sounds, and ends
  WORST     eight voices, everything up: under the ceiling
The WAVs: build/host/check/."""
import math
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/host/check"
FS = 44100
OCT_DN, OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, SAVE = range(10)
E_SEL, E_ALG, K1, K2, K3, K4, E_PRE = range(7)
ARP_B, SEQ_B, PLAY, REC = 10, 11, 12, 13
A1 = 1 << 4
fails = []


def build(name, *defs):
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-O2", "-Wall", "-Wno-unused-function", "-DDINGHY_HOST", '-DAPP_VER="check"', *defs, "-Ifirmware/hal",
                    "-Ifirmware/src", "-Ifirmware/gen", "-o", str(OUT / name), "firmware/src/dinghy.c"], cwd=ROOT, check=True)


def run(name, lines, end, exe="dinghy"):
    script = OUT / f"{name}.txt"
    script.write_text("\n".join([*lines, f"{end} end"]) + "\n")
    subprocess.run([str(OUT / exe), str(OUT / name), str(script)], cwd=ROOT, check=True, capture_output=True)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        return np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, 2).astype(float)


def seg(a, t0, t1):
    return a[int(t0 * FS):int(t1 * FS)].mean(1)


def db(x):
    return 20 * math.log10(float(np.sqrt(np.mean(x * x))) / 16384 + 1e-9) if len(x) else -180.0


def loud(x):
    """A-weighted, the loudest 200 ms, in dB."""
    f = np.fft.rfftfreq(len(x), 1 / FS)
    a = 12194**2 * f**4 / ((f**2 + 20.6**2) * np.sqrt((f**2 + 107.7**2) * (f**2 + 737.9**2)) * (f**2 + 12194**2) + 1e-9)
    y = np.fft.irfft(np.fft.rfft(x) * a * 1.259, len(x))
    y = y[:len(y) // 2205 * 2205].reshape(-1, 2205)
    return 10 * math.log10(float(np.sort((y * y).mean(1))[-4:].mean()) / 16384**2 + 1e-12)


def check(ok, what):
    print(("  ok    " if ok else "  FAIL  ") + what)
    if not ok:
        fails.append(what)


NAMES = ["STRING", "BRASS", "VOICE", "CHIP"]
DRY = [f"100 btn {FX}", f"110 enc {K2} -50", f"120 enc {K3} -50", f"130 enc {K4} -50"]
CHROMATIC = [f"50 btn {GLO}", f"60 enc {K2} -2"]


def only(e):                                    # the EDIT page of one engine: the keys play it alone
    return [f"200 btn {EDIT}", f"210 enc {E_SEL} {e}"]


def pitch_and_loudness():
    print("PITCH, LOUDNESS")
    level = {}
    for e, name in enumerate(NAMES):
        lines, t, plan = [*CHROMATIC, *DRY, *only(e)], 1000, []
        if e == 2:
            lines.append(f"220 enc {K4} -50")   # (no VIBRATO)
        if e == 3:
            lines += [f"230 btn {ENV}", f"240 enc {K3} 50"]   # (CHIP sustained: long enough to measure)
        for octave in (-1, 0, 1, 2):
            lines.append(f"{t - 400} btn {OCT_DN if octave < 0 else OCT_UP}")
            for k in range(0, 27, 5):
                lines += [f"{t} keys {1 << k}", f"{t + 900} keys 0"]
                plan.append((t / 1000, 41 + 12 * octave + k))
                t += 2000
            t += 500
        a, worst = run(f"pitch{e}", lines, t), 0.0
        for t0, note in plan:
            f0 = 440 * 2 ** ((note - 69) / 12)
            x, n = seg(a, t0 + 0.2, t0 + 0.85), 1 << 19
            s = np.abs(np.fft.rfft(x * np.hanning(len(x)), n))
            best = max(range(1, 5), key=lambda h: s[int(f0 * h * 0.97 * n / FS):int(f0 * h * 1.03 * n / FS) + 1].max())
            lo, hi = int(f0 * best * 0.97 * n / FS), int(f0 * best * 1.03 * n / FS) + 1
            f = (lo + int(np.argmax(s[lo:hi]))) * FS / n / best
            worst = max(worst, abs(1200 * math.log2(f / f0)))
        check(worst < 14, f"{name} in tune, F1 .. F#6: the worst {worst:.1f} cents off")
        if e != 3:
            level[e] = {note: loud(seg(a, t0, t0 + 0.9)) for t0, note in plan}
    lines, t, plan = [*CHROMATIC, *DRY, *only(3)], 1000, []
    for octave in (-1, 0, 1, 2):
        lines.append(f"{t - 400} btn {OCT_DN if octave < 0 else OCT_UP}")
        for k in range(0, 27, 5):
            lines += [f"{t} keys {1 << k}", f"{t + 900} keys 0"]
            plan.append((t / 1000, 41 + 12 * octave + k))
            t += 2000
        t += 500
    a = run("chip", lines, t)
    level[3] = {note: loud(seg(a, t0, t0 + 0.9)) for t0, note in plan}
    spread = {n: max(level[e][n] for e in range(4)) - min(level[e][n] for e in range(4)) for n in level[0]}
    n = max(spread, key=spread.get)
    check(spread[n] < 7, f"the four engines within {spread[n]:.1f} dB of each other on any note (the widest: MIDI {n})")


def hold():
    print("SILENCE, HOLD")
    a = run("silence", [], 3000)
    check(np.abs(a).max() == 0, "nothing played: silent")
    for e, name in enumerate(NAMES):
        for key in (2, 24):
            a = run(f"hold{e}", [*DRY, *only(e), f"300 btn {SEL}", f"1000 keys {1 << key}", "1500 keys 0", f"16500 btn {SEL}"], 25000)
            late = [db(seg(a, t, t + 1)) for t in (3, 6, 10, 15)]
            check(min(late) > -40 and max(late) - min(late) < 9, f"{name} goes on after the key: " + ", ".join(f"{v:.0f}" for v in late) + " dB")
            check(db(seg(a, 24, 25)) < -80, "  and ends when HOLD is let go")
    a = run("nohold", ["1000 keys 0x4880", "1500 keys 0"], 14000)
    check(db(seg(a, 13, 14)) < -80, "a chord without HOLD: silent at the end")


def effects():
    print("EFFECTS")
    for k, name, at in ((K2, "RESONATOR", 1.6), (K3, "ECHO", 2.4), (K4, "HALL", 1.8)):
        lv = []
        for n in (0, 20, 45):
            a = run("fx", [*DRY, f"150 enc {k} {n}", *only(3), "1000 keys 0x80", "1100 keys 0"], 4000)
            lv.append(db(seg(a, at, at + 0.4)))
        check(lv[0] < -80 < lv[1] < lv[2], f"{name}: after the note " + ", ".join(f"{v:.0f}" for v in lv) + " dB at 0, 40, 90 %")


def onsets(a):
    x = np.abs(a).max(1)
    x = x[:len(x) // 220 * 220].reshape(-1, 220).max(1)
    out, last = [], -99
    for i in range(3, len(x)):
        if x[i] > 900 and x[i] > 2.2 * x[i - 3:i - 1].max() and i - last > 20:
            out.append(i * 220 / FS)
            last = i
    return out


def arp_seq():
    print("ARP, SEQ")
    chip = [f"300 btn {HOME}", f"310 enc {K4} 1", f"320 enc {K1} -4", f"330 enc {K2} -4", f"340 enc {K3} -4"]   # CHIP alone
    a = run("arp", [*DRY, *chip, f"400 btn {ARP_B}", f"450 btn {ARP_B}", "2000 keys 0x89"], 6000)   # 1/8 at 100 BPM: 300 ms
    d = np.diff(onsets(a))
    check(len(d) >= 11 and abs(d - 0.3).max() < 0.02, f"ARP: {len(d) + 1} notes, 1/8 at 100 BPM ({d.mean() * 1000 if len(d) else 0:.0f} ms apart, 300 wanted)")
    seq = [*DRY, *chip, f"500 btn {REC}", "600 keys 1", "700 keys 0", "800 keys 0x80", "900 keys 0", f"1000 btn {SEL}", "1100 keys 0x1000", "1200 keys 0",
           f"1300 btn {REC}", f"3000 btn {PLAY}", f"7700 btn {PLAY}"]
    a = run("seq", seq, 10000)
    t = np.array([x for x in onsets(a) if x > 2.9])
    steps = np.round((t - t[0]) / 0.3).astype(int) if len(t) else np.array([])
    want = [s for s in range(16) if s % 4 != 2]
    off = t - steps * 0.3 if len(t) else np.zeros(1)
    check(len(steps) >= 11 and all(s % 4 != 2 for s in steps) and np.ptp(off) < 0.04 and set(want[:11]) <= set(steps),
          f"SEQ: note, note, rest, note: heard on steps {steps[:12].tolist()}")
    check(db(seg(a, 9, 10)) < -80, "PLAY again: it stops")


def presets():
    print("PRESETS")
    for p in range(8):
        lines, t = ([f"100 enc {E_PRE} {p}"] if p else []), 1000
        for keys in (0x4880, 0x1100, 0x12200, 1 << 20 | 1, 0x204080):
            lines += [f"{t} keys {keys}", f"{t + 700} keys 0"]
            t += 900
        a = run(f"preset{p}", lines, t + 12000)
        check(db(seg(a, 1, t / 1000)) > -36 and db(a[-FS:].mean(1)) < -70, f"factory {p + 1}: {db(seg(a, 1, t / 1000)):.0f} dB, and it ends")


def worst():
    print("WORST")
    top = 0
    for e in range(4):
        lines = [f"100 btn {FX}", f"110 enc {K1} 25", f"120 enc {K2} 50", f"130 enc {K3} 50", f"140 enc {K4} 50", *only(e), f"300 btn {SEL}"]
        for i in range(8):
            lines += [f"{1000 + 100 * i} keys {1 << (3 * i)}", f"{1050 + 100 * i} keys 0"]
        top = max(top, np.abs(run(f"worst{e}", lines, 12000)).max())
    check(top <= 16001, f"eight held voices, every effect up: {top:.0f} of 16000")


build("dinghy")
pitch_and_loudness()
hold()
effects()
arp_seq()
presets()
worst()
print("SOUND CHECK: " + (f"{len(fails)} FAILED" if fails else "all ok"))
sys.exit(bool(fails))
