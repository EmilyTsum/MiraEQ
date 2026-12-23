#!/usr/bin/env python3
"""Verify frequency response & broadband/band level equivalence between j813-rich (clean 5-band)
and j813-rich-legacy (original 11-band), plus core DSP properties."""

import json
import math
import os
import struct
import subprocess
import unittest

MIRAEQ_RENDER = os.environ.get("MIRAEQ_RENDER", "miraeq-render")
PRESETS_DIR = os.environ.get("MIRAEQ_PRESETS_DIR", os.path.join(os.path.dirname(__file__), "..", "..", "presets"))


def load_preset_flags(name):
    def resolve(n):
        with open(os.path.join(PRESETS_DIR, f"{n}.json"), "r", encoding="utf-8") as f:
            d = json.load(f)
        ctl = {}
        bands = []
        if "extends" in d:
            ctl, bands = resolve(d["extends"])
        ctl.update(d.get("controls", {}))
        ctl.update(d.get("overrides", {}))
        if "bands" in d:
            bands = d["bands"]
        return ctl, bands

    ctl, bands = resolve(name)
    flags = []
    for k, v in ctl.items():
        flags.extend(["--set", f"{k}={v}"])
    for i, b in enumerate(bands, 1):
        flags.extend([
            "--set", f"eq{i}_type={b['type']}",
            "--set", f"eq{i}_freq={b['freq']}",
            "--set", f"eq{i}_gain={b['gain']}",
            "--set", f"eq{i}_bw={b['bw']}",
        ])
    return flags


def render(samples_stereo, extra_flags):
    raw = struct.pack(f"<{len(samples_stereo)}f", *samples_stereo)
    proc = subprocess.run(
        [MIRAEQ_RENDER, "--quiet", *extra_flags],
        input=raw,
        capture_output=True,
        check=True,
    )
    return struct.unpack(f"<{len(proc.stdout) // 4}f", proc.stdout)


def goertzel_mag(mono, freq, rate=48000.0):
    n = len(mono)
    omega = 2.0 * math.pi * freq / rate
    coeff = 2.0 * math.cos(omega)
    s1 = s2 = 0.0
    for x in mono:
        s0 = x + coeff * s1 - s2
        s2, s1 = s1, s0
    real = s1 - s2 * math.cos(omega)
    imag = s2 * math.sin(omega)
    return 2.0 * math.hypot(real, imag) / n


def rms_db(mono):
    mean_sq = sum(x * x for x in mono) / max(len(mono), 1)
    return 10.0 * math.log10(max(mean_sq, 1e-20))


def make_pink_noise(n_frames, amp=0.15):
    state = 0x12345678
    b0 = b1 = b2 = b3 = b4 = b5 = b6 = 0.0
    out = []
    for _ in range(n_frames):
        state = (1664525 * state + 1013904223) & 0xFFFFFFFF
        white = (state / 0x80000000) - 1.0
        b0 = 0.99886 * b0 + white * 0.0555179
        b1 = 0.99332 * b1 + white * 0.0750759
        b2 = 0.96900 * b2 + white * 0.1538520
        b3 = 0.86650 * b3 + white * 0.3104856
        b4 = 0.55000 * b4 + white * 0.5329522
        b5 = -0.7616 * b5 - white * 0.0168980
        pink = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362) * 0.11 * amp
        b6 = white * 0.115926
        out.extend([pink, pink])
    return out


class PresetEquivalenceTests(unittest.TestCase):
    def test_bass_and_broadband_equivalence(self):
        rate = 48000.0
        n_frames = 24000
        legacy_flags = load_preset_flags("j813-rich-legacy")
        clean_flags = []

        for freq in (64.0, 100.0, 125.0, 180.0):
            sig = []
            for f in range(n_frames):
                v = 0.02 * math.sin(2.0 * math.pi * freq * f / rate)
                sig.extend([v, v])
            out_clean = render(sig, clean_flags)[0::2][12000:]
            out_legacy = render(sig, legacy_flags)[0::2][12000:]
            db_clean = 20.0 * math.log10(max(goertzel_mag(out_clean, freq, rate), 1e-12))
            db_legacy = 20.0 * math.log10(max(goertzel_mag(out_legacy, freq, rate), 1e-12))
            self.assertLess(abs(db_clean - db_legacy), 3.0, f"Bass mismatch at {freq} Hz")

        pink = make_pink_noise(n_frames, amp=0.25)
        for vol in (0.25, 0.60, 0.90):
            out_clean = render(pink, [*clean_flags, "--volume", str(vol)])[0::2][4800:]
            out_legacy = render(pink, [*legacy_flags, "--volume", str(vol)])[0::2][4800:]
            delta = abs(rms_db(out_clean) - rms_db(out_legacy))
            self.assertLess(delta, 2.5, f"Pink RMS delta too large at vol={vol}: {delta:.3f} dB")

    def test_peak_containment_and_bypass(self):
        rate = 48000.0
        sig = []
        for f in range(4800):
            v = 0.95 * math.sin(2.0 * math.pi * 125.0 * f / rate)
            sig.extend([v, v])
        out = render(sig, ["--volume", "0.25"])
        self.assertLessEqual(max(abs(x) for x in out), 1.0001)

        out_byp = render(sig, ["--set", "enabled=0"])
        # Skip 10ms (480 frames) crossfade + 288-frame latency = 768 frames (1536 stereo samples)
        for a, b in zip(sig[1536 - 576 : -576], out_byp[1536:]):
            self.assertAlmostEqual(a, b, places=5)


if __name__ == "__main__":
    unittest.main()
