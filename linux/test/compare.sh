#!/bin/bash
# Compare the C port with MiraEQ's Swift code, built from the original sources on this machine.
#   test/compare.sh [MIRAEQ_COMMIT]      (Linux with Swift, CMake, Ninja and Python 3)
# 1. uses the checkout or downloads the specified commit, then extracts its config parser and effect code (test/extract.py)
# 2. builds that with Swift and the C port with cmake
# 3. checks the effective Rich settings agree, then renders a test signal through both
#    (MiraEQ's own stages, 128-frame blocks) at several volumes and reports the difference.
#    Both sides use MiraEQ's Rich profile (miraeq-render --rich); the j813-rich tuning is listed.
# 4. checks the j813 additions: the multiband crossover sums back flat, and the whole chain never
#    exceeds 0 dBFS with this Mac's tuning and with each addition switched the other way.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
commit=${1:-}
work=${MIRAEQ_TEST_DIR:-$here/../../build/miraeq-test}
swiftc=${SWIFTC:-/opt/swift/usr/bin/swiftc}
mkdir -p "$work"
src="$here/../.."
if [ -n "$commit" ]; then
    src="$work/src-$commit"
    if [ ! -d "$src" ]; then
        mkdir -p "$src"
        curl -fsSL "https://codeload.github.com/EmilyTsum/MiraEQ/tar.gz/$commit" | tar -xz -C "$src" --strip-components=1
    fi
fi
python3 -I "$here/extract.py" "$src" "$work/ref" >/dev/null
cp "$here/shims.swift" "$here/main.swift" "$work/ref/"
"$swiftc" -O -module-name MiraEQRef -o "$work/reference" "$work/ref"/*.swift
cmake -S "$here/.." -B "$work/c" -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$work/c" >/dev/null
preset="$src/presets/device/M5_MacBook_Air_Rich.txt"
tuning="$src/presets/addons/.MiraEQ_BuiltInSpeakerDevice_Processing.txt"

echo "== effective settings (Swift parser vs C defaults)"
"$work/reference" "$preset" "$tuning" --dump-config 2>/dev/null > "$work/swift-config.txt"
"$work/c/miraeq-render" --rich --dump-config | grep -v '^j813 ' > "$work/c-config.txt"
python3 -I - "$work/swift-config.txt" "$work/c-config.txt" <<'PY'
import sys
names = {"parametric": "PK", "highPass": "HP", "lowPass": "LP", "lowShelf": "LSC", "highShelf": "HSC"}
def norm(path):
    rows = []
    for line in open(path):
        rows.append([names.get(w, w) if not w.lstrip("-").replace(".", "").isdigit() else float(w) for w in line.split()])
    return rows
a, b = norm(sys.argv[1]), norm(sys.argv[2])
bad = [(x, y) for x, y in zip(a, b) if len(x) != len(y) or any(
    (abs(p - q) > 1e-4 if isinstance(p, float) and isinstance(q, float) else p != q) for p, q in zip(x, y))]
for x, y in bad:
    print("  DIFFERS: swift", x, "/ c", y)
print("  %d lines, %s" % (len(a), "identical" if not bad and len(a) == len(b) else "MISMATCH"))
sys.exit(1 if bad or len(a) != len(b) else 0)
PY

python3 -I "$here/signals.py" > "$work/signal.f32"
echo "== MiraEQ stages (Loudness, Harmonics, Focus, Guard): Swift vs C"
for v in 0 0.25 0.5 0.6 0.7 0.8 0.9 0.95 1.0; do
    "$work/reference" "$preset" "$tuning" --volume "$v" < "$work/signal.f32" 2>/dev/null > "$work/swift-$v.f32"
    "$work/c/miraeq-render" --rich --custom-only --volume "$v" < "$work/signal.f32" 2>/dev/null > "$work/c-$v.f32"
    python3 -I - "$work/signal.f32" "$work/swift-$v.f32" "$work/c-$v.f32" "$v" <<'PY'
import array, math, sys
x, a, b = (array.array("f", open(p, "rb").read()) for p in sys.argv[1:4])
assert len(a) == len(b) == len(x), (len(x), len(a), len(b))
diff = max(abs(p - q) for p, q in zip(a, b))
same = sum(1 for p, q in zip(a, b) if p == q)
ref = math.sqrt(sum(p * p for p in a) / len(a))
err = math.sqrt(sum((p - q) ** 2 for p, q in zip(a, b)) / len(a))
changed = max(abs(p - q) for p, q in zip(a, x))
print("  volume %-4s max |diff| %.2e  bit-identical %5.1f%%  error %s  (effect size: max change %.3f)" % (
    sys.argv[4], diff, 100 * same / len(a), ("%.0f dB" % (20 * math.log10(err / ref))) if err else "none", changed))
PY
done
echo "== this Mac's tuning over Rich (plugin defaults)"
"$work/c/miraeq-render" --dump-config | grep -v '^j813 ' > "$work/c-config-j813.txt"
{ diff "$work/c-config.txt" "$work/c-config-j813.txt" || true; } | sed -n "s/^> /  /p"
"$work/c/miraeq-render" --dump-config | sed -n "s/^j813 /  /p"
echo "== multiband crossover: bands sum back flat (quiet tones, limiter thresholds out of reach)"
python3 -I - "$work/c/miraeq-render" <<'PY'
import array, math, subprocess, sys
render, R = sys.argv[1], 48000
worst = 0
for f in (40, 100, 200, 500, 1000, 3000, 6000, 12000):
    n = R // 2
    x = array.array("f", [v for i in range(n) for v in (0.03 * math.sin(2 * math.pi * f * i / R),) * 2])
    def level(*extra):
        y = array.array("f", subprocess.run([render, "--rich", *extra], input=x.tobytes(), capture_output=True).stdout)
        tail = y[len(y) // 2:]          # after the filters settle
        return 10 * math.log10(sum(v * v for v in tail) / len(tail))
    d = level("--set", "mb_enabled=1", "--set", "mb_low_threshold=0", "--set", "mb_high_threshold=0") - level()
    worst = max(worst, abs(d))
    print("  %5d Hz  multiband on vs off %+.3f dB" % (f, d))
print("  %s" % ("flat" if worst < 0.01 else "NOT FLAT"))
sys.exit(0 if worst < 0.01 else 1)
PY
echo "== whole chain (C): peak containment"
# this Mac's tuning, and each j813 addition flipped against it
for config in "tuning:" "harmonics before EQ:--set harmonics_after_eq=0 --set harmonics=16" \
              "harmonics after EQ:--set harmonics_after_eq=1 --set harmonics=4" \
              "multiband off:--set mb_enabled=0" "multiband on:--set mb_enabled=1"; do
    name=${config%%:*}; extra=${config#*:}
    for v in 0.25 0.75 1.0; do
        # shellcheck disable=SC2086
        "$work/c/miraeq-render" $extra --volume "$v" < "$work/signal.f32" 2> "$work/c-full.log" > "$work/c-full.f32"
        python3 -I - "$work/c-full.f32" "$v" "$work/c-full.log" "$name" <<'PYTHON'
import array, math, sys
path, volume, log, name = sys.argv[1:]
samples = array.array("f", open(path, "rb").read())
peak = max(abs(s) for s in samples)
print(f"  {name:19} volume {volume:4} output peak {peak:.4f}  ({open(log).read().strip()})")
if not all(map(math.isfinite, samples)) or peak > 1.0001:
    sys.exit("Non-finite output or peak above 0 dBFS")
PYTHON
    done
done
