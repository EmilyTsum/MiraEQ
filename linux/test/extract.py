#!/usr/bin/env python3
"""Assemble the Swift reference from MiraEQ's own sources (unchanged DSP code).

usage: extract.py MIRAEQ_SRC_DIR OUT_DIR
Takes ConfigParser/DeviceTuning/SpeakerDSPConfig/AppInfo as they are (minus `import AVFoundation`)
and from RealtimeDSP.swift the biquad helpers, DSPResources and every effect function verbatim.
Only the Apple-only pieces are replaced by shims (shims.swift): the AVAudioUnitEQFilterType enum,
the ManagedAtomic used for the volume, and the ring-buffer type DSPResources mentions.
"""
import os, re, sys

src, out = sys.argv[1], sys.argv[2]
S = os.path.join(src, "Sources", "MiraEQ")
os.makedirs(out, exist_ok=True)

def read(name):
    with open(os.path.join(S, name)) as f:
        return f.read()

def write(name, text):
    with open(os.path.join(out, name), "w") as f:
        f.write(text)

write("ConfigParser.swift", read("ConfigParser.swift").replace("import AVFoundation\n", ""))
write("DeviceTuning.swift", read("DeviceTuning.swift"))
write("SpeakerDSPConfig.swift", read("SpeakerDSPConfig.swift"))
write("AppInfo.swift", read("AppInfo.swift"))

rt = read("RealtimeDSP.swift")
def between(start, end):
    a = rt.index(start)
    b = rt.index(end, a)
    return rt[a:b]

parts = [
    "import Foundation\n\n",
    between("struct BiquadCoefficients", "let rtActiveConfig"),
    between("struct DSPResources {", "let rtActiveResources"),
    rt[rt.index("/// Loudness compensation"):],
]
write("RealtimeDSP.swift", "".join(parts))

ae = read("AudioEngine.swift")
helpers = []
for fn in ("finiteOrDefault", "finiteClamped", "linearGain"):
    m = re.search(r"func %s\(.*?\n}\n" % fn, ae, re.S)
    helpers.append(m.group(0))
consts = re.findall(r"^let (?:default|maximum)\w+: \w+ = .*$", ae, re.M)
write("AudioEngineHelpers.swift", "import Foundation\n\n" + "\n".join(consts) + "\n\n" + "\n".join(helpers))
print("reference sources in", out)
