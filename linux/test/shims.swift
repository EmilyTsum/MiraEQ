// Stand-ins for the Apple-only types the extracted MiraEQ sources mention. No DSP here.
import Foundation

public enum AVAudioUnitEQFilterType: Int, Equatable {
    case parametric, lowPass, highPass, resonantLowPass, resonantHighPass, bandPass, bandStop,
         lowShelf, highShelf, resonantLowShelf, resonantHighShelf
}

enum ShimOrdering { case relaxed, acquiring, releasing, acquiringAndReleasing }

final class ShimAtomicUInt32: @unchecked Sendable {
    private var value: UInt32
    init(_ v: UInt32) { value = v }
    func load(ordering: ShimOrdering) -> UInt32 { value }
    func store(_ v: UInt32, ordering: ShimOrdering) { value = v }
}

// RealtimeDSP.swift: let rtOutputVolumeScalarBits = ManagedAtomic<UInt32>(Float(0.60).bitPattern)
let rtOutputVolumeScalarBits = ShimAtomicUInt32(Float(0.60).bitPattern)

final class AudioRingBuffer {}
