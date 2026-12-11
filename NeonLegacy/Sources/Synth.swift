import AVFoundation

/// Procedural synthwave track for the intro (no audio files needed).
/// Layers: pad + pumping bass, drums (intensity >= 1), arpeggio (intensity >= 2), impact hits.
final class Synth {
    private let engine = AVAudioEngine()
    private var source: AVAudioSourceNode?
    private var sr: Double = 44100
    private var n: Int = 0
    private var running = false

    // controls (written from main thread, read on the audio thread)
    var intensity = 0
    var targetVolume: Float = 0.85
    private var volume: Float = 0
    private var impactAt: Int = -1
    private var riserAt: Int = -1

    // oscillator state
    private var pBass = 0.0
    private var pPad = [Double](repeating: 0, count: 6)
    private var pArp = 0.0
    private var pKick = 0.0
    private var pBoom = 0.0
    private var lpBass: Float = 0
    private var lpPad: Float = 0
    private var lpNoise: Float = 0
    private var seed: UInt32 = 0x9E3779B9
    private var lastBeat = -1
    private var lastBar = -1
    private var chordHz = [Double](repeating: 110, count: 8)

    private let bpm: Double
    private let roots: [Int]
    private let minor: [Bool]
    private let leadOctave: Int

    /// Default: Am F C G at 104 bpm (intro theme). Radio stations pass their own.
    init(bpm: Double = 104, roots: [Int] = [45, 41, 48, 43], minor: [Bool] = [true, false, false, false], leadOctave: Int = 0) {
        self.bpm = bpm
        self.roots = roots
        self.minor = minor
        self.leadOctave = leadOctave
    }

    func start() {
        guard !running else { return }
        do {
            let s = AVAudioSession.sharedInstance()
            try s.setCategory(.playback, mode: .default, options: [.mixWithOthers])
            try s.setActive(true)
        } catch {}
        let outFmt = engine.outputNode.inputFormat(forBus: 0)
        guard outFmt.channelCount > 0, outFmt.sampleRate > 0 else { return }
        sr = outFmt.sampleRate
        guard let fmt = AVAudioFormat(standardFormatWithSampleRate: sr, channels: 1) else { return }
        let src = AVAudioSourceNode(format: fmt) { [weak self] _, _, frameCount, abl -> OSStatus in
            let bufs = UnsafeMutableAudioBufferListPointer(abl)
            guard let self = self else {
                for b in bufs { if let d = b.mData { memset(d, 0, Int(b.mDataByteSize)) } }
                return noErr
            }
            for f in 0..<Int(frameCount) {
                let v = self.sample()
                for b in bufs {
                    if let d = b.mData { d.assumingMemoryBound(to: Float.self)[f] = v }
                }
            }
            return noErr
        }
        source = src
        engine.attach(src)
        engine.connect(src, to: engine.mainMixerNode, format: fmt)
        engine.mainMixerNode.outputVolume = 1
        do {
            try engine.start()
            running = true
        } catch {
            running = false
        }
    }

    deinit { engine.stop() }

    func impact() { impactAt = n }
    func riser() { riserAt = n }

    func fadeOut(_ seconds: Double = 1.5) {
        targetVolume = 0
        // keep ourselves alive until the engine is stopped (the audio thread reads our state)
        DispatchQueue.main.asyncAfter(deadline: .now() + seconds + 0.3) {
            guard self.targetVolume == 0 else { return }
            self.engine.stop()
            self.running = false
        }
    }

    // MARK: DSP

    private func hz(_ m: Int) -> Double { return 440 * pow(2, Double(m - 69) / 12) }

    private func noise() -> Float {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5
        return Float(seed) / Float(UInt32.max) * 2 - 1
    }

    private func sample() -> Float {
        let t = Double(n) / sr
        n += 1
        let beatLen = 60 / bpm
        let bp = t / beatLen
        let beat = Int(bp)
        let bf = bp - Double(beat)                 // 0..1 inside the beat
        let kt = bf * beatLen                       // seconds since beat
        let bar = beat / 4
        if bar != lastBar {
            lastBar = bar
            let r = roots[bar % 4]
            let third = minor[bar % 4] ? 3 : 4
            let o = leadOctave * 12
            let notes = [r, r + 12, r + 12 + third, r + 19, r + 24 + o, r + 24 + third + o, r + 31 + o, r + 36 + o]
            for i in 0..<8 { chordHz[i] = hz(notes[i]) }
        }
        if beat != lastBeat { lastBeat = beat; pKick = 0 }
        let inv = 1 / sr
        var out: Float = 0

        // bass: pumping 8ths, octave jump on offbeats
        let e8 = bp * 2
        let ei = Int(e8)
        let ef = Float(e8 - Double(ei))
        let bassHz = chordHz[0] * (ei % 2 == 1 ? 2 : 1)
        pBass += bassHz * inv; if pBass >= 1 { pBass -= 1 }
        let bEnv = expf(-ef * 3.2) * 0.85 + 0.15
        let bSaw = Float(2 * pBass - 1)
        let bCut = Float(300 + 1500 * Double(bEnv))
        lpBass += (1 - expf(-2 * .pi * bCut / Float(sr))) * (bSaw - lpBass)
        out += lpBass * 0.34 * bEnv

        // pad: detuned saws on the triad, side-chained to the kick
        var pad: Float = 0
        let det: [Double] = [0.996, 1.004]
        for v in 0..<3 {
            for k in 0..<2 {
                let idx = v * 2 + k
                pPad[idx] += chordHz[v + 1] * det[k] * inv
                if pPad[idx] >= 1 { pPad[idx] -= 1 }
                pad += Float(2 * pPad[idx] - 1)
            }
        }
        lpPad += (1 - expf(-2 * .pi * 1400 / Float(sr))) * (pad / 6 - lpPad)
        let duck: Float = intensity >= 1 ? 1 - 0.65 * expf(-Float(bf) * 7) : 1
        out += lpPad * 0.30 * duck

        let nz = noise()
        if intensity >= 1 {
            // kick
            let kf = 46 + 120 * exp(-kt * 28)
            pKick += kf * inv
            out += Float(sin(2 * .pi * pKick) * exp(-kt * 6.5)) * 0.85
            // snare on 2 and 4
            if beat % 2 == 1 {
                out += nz * Float(exp(-kt * 13)) * 0.38 + Float(sin(2 * .pi * 185 * kt) * exp(-kt * 22)) * 0.25
            }
            // hats on offbeat 8ths
            lpNoise += 0.55 * (nz - lpNoise)
            if ei % 2 == 1 {
                out += (nz - lpNoise) * expf(-ef * 9) * 0.16
            }
        }
        if intensity >= 2 {
            // 16th arpeggio up the chord
            let s16 = bp * 4
            let si = Int(s16)
            let sf = Float(s16 - Double(si))
            let pattern = [3, 4, 5, 6, 5, 4, 3, 7]
            pArp += chordHz[pattern[si % 8]] * inv
            if pArp >= 1 { pArp -= 1 }
            let sq: Float = pArp < 0.5 ? 1 : -1
            out += sq * expf(-sf * 3) * 0.075
        }
        // white-noise riser (2 s) before the drop
        if riserAt >= 0 {
            let rt = Double(n - riserAt) / sr
            if rt < 2.2 { out += nz * Float(rt / 2.2) * Float(rt / 2.2) * 0.28 } else { riserAt = -1 }
        }
        // cinematic boom
        if impactAt >= 0 {
            let it = Double(n - impactAt) / sr
            if it < 3 {
                pBoom += (28 + 80 * exp(-it * 2.5)) * inv
                out += Float(sin(2 * .pi * pBoom) * exp(-it * 1.4)) * 0.95 + nz * Float(exp(-it * 5)) * 0.35
            } else { impactAt = -1; pBoom = 0 }
        }

        volume += (targetVolume - volume) * 0.00005
        return tanhf(out * 0.9) * volume
    }
}
