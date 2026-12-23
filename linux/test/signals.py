#!/usr/bin/env python3
"""Test signal for compare.sh: interleaved stereo float32, 48 kHz, ~14 s, on stdout.
Full-scale bass tones (MiraEQ's own test uses 64/125 Hz full scale), a multitone, noise,
impulses, a sweep, and tone bursts that make the envelopes and per-block gains move."""
import math, struct, sys

R = 48000
out = []
def seg(seconds, fn):
    n = int(seconds * R)
    for i in range(n):
        t = i / R
        l, r = fn(t, i)
        out.append((l, r))

seg(1.5, lambda t, i: (math.sin(2*math.pi*64*t), math.sin(2*math.pi*64*t)))
seg(1.5, lambda t, i: (math.sin(2*math.pi*125*t), 0.5*math.sin(2*math.pi*125*t + 1)))
tones = [40, 64, 125, 250, 1000, 4000, 12000]
seg(1.5, lambda t, i: (sum(math.sin(2*math.pi*f*t + k) for k, f in enumerate(tones)) / len(tones) * 0.9,
                       sum(math.sin(2*math.pi*f*t + 2*k) for k, f in enumerate(tones)) / len(tones) * 0.6))
state = [12345]
def rnd():
    state[0] = (state[0] * 1103515245 + 12345) & 0x7fffffff
    return state[0] / 0x3fffffff - 1.0
seg(1.5, lambda t, i: (0.3 * rnd(), 0.3 * rnd()))
seg(1.0, lambda t, i: (1.0 if i % 4800 == 0 else 0.0, -1.0 if i % 7200 == 0 else 0.0))
seg(3.0, lambda t, i: ((0.8 * math.sin(2*math.pi*20*3.0/math.log(1000) * (math.exp(t/3.0*math.log(1000)) - 1)),) * 2))
seg(3.0, lambda t, i: ((math.sin(2*math.pi*80*t) * (1.0 if (int(t*4) % 2) == 0 else 0.05)
                        + 0.3*math.sin(2*math.pi*2500*t)),
                       (math.sin(2*math.pi*55*t) * (0.9 if (int(t*3) % 2) == 0 else 0.0))))
seg(0.5, lambda t, i: (0.0, 0.0))
sys.stdout.buffer.write(b"".join(struct.pack("<ff", l, r) for l, r in out))
