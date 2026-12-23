// Swift reference: MiraEQ's own effect code driven like the app drives it (128-frame render blocks).
//   reference PRESET TUNING [--volume V] [--rate HZ] [--dump-config]
// Reads interleaved stereo float32 on stdin, writes the result of applyRealtimeEffects() to stdout.
import Foundation

var args = Array(CommandLine.arguments.dropFirst())
var volume: Float = 0.6
var rate: Float = 48_000
var dump = false
var files: [String] = []
while !args.isEmpty {
    let a = args.removeFirst()
    switch a {
    case "--volume": volume = Float(args.removeFirst())!
    case "--rate": rate = Float(args.removeFirst())!
    case "--dump-config": dump = true
    default: files.append(a)
    }
}
let preset = ConfigParser.parse(content: try! String(contentsOfFile: files[0], encoding: .utf8)).config
let tuning = ConfigParser.parseTuning(content: try! String(contentsOfFile: files[1], encoding: .utf8)).tuning
// as SpeakerEngineTests.loadProfile() / the app: tuning over the preset, then the profile
let profile = SpeakerEngineProfile.prepare(tuning.applying(to: preset))
let config = DSPConfig(effects: profile.effects, sampleRate: rate)

if dump {
    let e = profile.effects
    print("loudness \(e.loudness.amount)")
    print("harmonics \(e.bassHarmonics.amount) cutoff \(e.bassHarmonics.cutoffHz) speaker \(e.bassHarmonics.speakerCutoffHz)")
    print("focus \(e.bassFocus.amountPercent) threshold \(e.bassFocus.thresholdDb) highcut \(e.bassFocus.maxHighCutDb)")
    print("guard \(e.lowEndGuard.amountPercent) threshold \(e.lowEndGuard.thresholdDb) cutoff \(e.lowEndGuard.cutoffHz) ratio \(e.lowEndGuard.ratio) maxreduction \(e.lowEndGuard.maxReductionDb)")
    print("preamp \(profile.preamp)")
    for b in profile.bands {
        print("band \(b.filterType) \(b.frequency) \(b.gain) \(b.bandwidth) \(b.bypass ? "off" : "on")")
    }
    exit(0)
}

func buffer(_ n: Int) -> UnsafeMutablePointer<Float> {
    let p = UnsafeMutablePointer<Float>.allocate(capacity: n)
    p.initialize(repeating: 0, count: n)
    return p
}
let ch = 2
let res = UnsafeMutablePointer<DSPResources>.allocate(capacity: 1)
res.initialize(to: DSPResources(
    sampleRate: rate, channelCount: ch, ringBuffer: Unmanaged.passRetained(AudioRingBuffer()),
    scratchBuffer: buffer(8192 * ch), scratchCapacity: 8192 * ch, dryBuffer: buffer(8192 * ch), dryBufferCapacity: 8192 * ch,
    ioInterleaveBuffer: nil, ioInterleaveCapacity: 0,
    lowpassState: buffer(16), lowpassStateCapacity: 16, bassHarmonicsLowpassState2: buffer(16),
    bassHarmonicsLowpassStage2State1: buffer(16), bassHarmonicsLowpassStage2State2: buffer(16),
    bassHarmonicsBandpassState1: buffer(16), bassHarmonicsBandpassState2: buffer(16),
    bassHarmonicsDCInputState: buffer(16), bassHarmonicsDCOutputState: buffer(16), bassHarmonicsEnvelopeState: buffer(16),
    bassFocusLowpassState: buffer(16), bassFocusLowpassStateCapacity: 16,
    lowEndGuardLowpassState: buffer(16), lowEndGuardLowpassStateCapacity: 16,
    loudnessLowpassState: buffer(16), loudnessLowpassStateCapacity: 16,
    bassFocusEnvelope: 0, bassFocusCurrentHighGain: 1,
    lowEndGuardCurrentLowGain: 1, lowEndGuardPeakLinear: 0, lowEndGuardAverageReductionGain: 1,
    lowEndGuardObservedMinGain: 1, lowEndGuardMeasurementCount: 0))
storeRealtimeOutputVolumeScalar(volume)

let block = 128
let input = FileHandle.standardInput.readDataToEndOfFile()
var samples = input.withUnsafeBytes { Array($0.bindMemory(to: Float.self)) }
samples.withUnsafeMutableBufferPointer { buf in
    var start = 0
    while start < buf.count {
        let n = min(block * ch, buf.count - start)
        applyRealtimeEffects(buf.baseAddress! + start, frames: n / ch, channels: ch, config: config, resources: res)
        start += n
    }
}
samples.withUnsafeBytes { FileHandle.standardOutput.write(Data($0)) }
