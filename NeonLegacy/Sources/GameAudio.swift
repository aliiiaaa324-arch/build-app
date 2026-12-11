import AVFoundation

/// All in-game sound, synthesised in real time (no audio files):
/// player engine (RPM from speed and gear), tyre squeal, horn, police sirens with distance,
/// crash impacts, city traffic rumble, Miami surf, and car radio stations.
final class GameAudio {
    static var shared: GameAudio?

    private let engine = AVAudioEngine()
    private var sr: Double = 44100
    private var running = false

    // targets written on the main thread each frame, smoothed on the audio thread
    private var tEngineOn: Float = 0
    private var tRPM: Float = 900
    private var tThrottle: Float = 0
    private var tPitchMul: Float = 1
    private var tSkid: Float = 0
    private var tHorn: Float = 0
    private var tSiren: Float = 0
    private var tHeli: Float = 0, heli: Float = 0, pHeli = 0.0, lpHeli: Float = 0
    private var tCity: Float = 0.2
    private var tSurf: Float = 0
    private var tMaster: Float = 1
    private var tRain: Float = 0
    private var rainAmt: Float = 0
    private var lpRain: Float = 0
    private var thunders: [(start: Int, amp: Float)] = []
    private var shots: [(start: Int, amp: Float, tone: Float)] = []

    // smoothed state
    private var engineOn: Float = 0, rpm: Float = 900, thr: Float = 0, skid: Float = 0
    private var horn: Float = 0, siren: Float = 0, city: Float = 0, surf: Float = 0, master: Float = 0

    // oscillators / filters
    private var pE1 = 0.0, pE2 = 0.0, pE3 = 0.0
    private var lpE: Float = 0
    private var pH1 = 0.0, pH2 = 0.0
    private var pS = 0.0, sirenLFO = 0.0
    private var bp1: Float = 0, bp2: Float = 0
    private var brown: Float = 0, lpCity: Float = 0
    private var lpSurf: Float = 0, surfLFO = 0.0
    private var seed: UInt32 = 0x1234567
    private var n = 0

    private var impacts: [(start: Int, amp: Float)] = []
    private let impactLock = NSLock()

    // radio
    private let stations: [(name: String, make: () -> Synth)] = [
        ("NEON FM 104.0 — Synthwave", { Synth(bpm: 104, roots: [45, 41, 48, 43], minor: [true, false, false, false]) }),
        ("OCEAN DRIVE 97.3 — Night Drive", { Synth(bpm: 92, roots: [40, 36, 43, 38], minor: [true, false, false, false], leadOctave: 1) }),
        ("METRO BEAT 88.1 — Dark Pulse", { Synth(bpm: 118, roots: [38, 41, 36, 43], minor: [true, false, false, true]) }),
    ]
    private var stationIndex = -1          // -1 = off
    private var radio: Synth?
    private var radioWanted = true

    init() {}

    func start() {
        guard !running else { return }
        do {
            let s = AVAudioSession.sharedInstance()
            try s.setCategory(.playback, mode: .default, options: [.mixWithOthers])
            try s.setActive(true)
        } catch {}
        let out = engine.outputNode.inputFormat(forBus: 0)
        guard out.channelCount > 0, out.sampleRate > 0 else { return }
        sr = out.sampleRate
        guard let fmt = AVAudioFormat(standardFormatWithSampleRate: sr, channels: 1) else { return }
        let src = AVAudioSourceNode(format: fmt) { [weak self] _, _, frames, abl -> OSStatus in
            let bufs = UnsafeMutableAudioBufferListPointer(abl)
            guard let self = self else {
                for b in bufs { if let d = b.mData { memset(d, 0, Int(b.mDataByteSize)) } }
                return noErr
            }
            for f in 0..<Int(frames) {
                let v = self.sample()
                for b in bufs { if let d = b.mData { d.assumingMemoryBound(to: Float.self)[f] = v } }
            }
            return noErr
        }
        engine.attach(src)
        engine.connect(src, to: engine.mainMixerNode, format: fmt)
        do { try engine.start(); running = true } catch { running = false }
    }

    // MARK: control (main thread)

    /// Called once per frame by the game loop.
    func update(world w: World, dt: Float) {
        let me = w.playerCar?.pos ?? w.player.pos
        if let c = w.playerCar, !c.wrecked {
            tEngineOn = 1
            tRPM = c.rpm + (c.gear < 0 ? 900 * abs(c.throttle) : 0)
            tThrottle = abs(c.throttle)
            switch c.model {
            case .bus, .van: tPitchMul = 0.55
            case .pickup, .suv, .police: tPitchMul = 0.75
            case .sports: tPitchMul = 1.25
            case .muscle: tPitchMul = 0.7
            default: tPitchMul = 1
            }
            let side = abs(dot2(c.vel, rightOf(dirOf(c.heading))))
            tSkid = clampf((side - 3.5) / 6, 0, 1) * (c.speed > 4 ? 1 : 0)
            if c.handbrake && c.speed > 6 { tSkid = max(tSkid, 0.7) }
            if radioWanted && radio == nil && stationIndex >= 0 { startRadio() }
        } else {
            tEngineOn = 0
            tSkid = 0
            tThrottle = 0
            if radio != nil { stopRadio() }
        }
        tHorn = w.hornTimer > 0 ? 1 : 0
        // nearest police car with lights on
        var best: Float = 1e9
        if w.wanted > 0 || w.forceSirens {
            for c in w.cars where c.isPolice && !c.wrecked && (c.mode == .pursuit || w.forceSirens) { best = min(best, dist2(c.pos, me)) }
        }
        tSiren = best < 400 ? clampf(1 - best / 400, 0, 1) * 0.9 : 0
        tRain = w.rain
        tCity = 0.10 + 0.25 * clampf(Float(w.cars.count) / 40, 0, 1)
        tSurf = w.city.isMiami ? clampf(1 - (w.city.distanceToOcean(me) - 20) / 220, 0, 1) : 0
    }

    func thunder(delay: Double, strength: Float) {
        guard running else { return }
        DispatchQueue.main.asyncAfter(deadline: .now() + delay) { [weak self] in
            guard let self = self else { return }
            self.impactLock.lock()
            if self.thunders.count < 3 { self.thunders.append((self.n, strength)) }
            self.impactLock.unlock()
        }
    }

    /// Gunshot: sharp crack + body thump + short room tail; quieter and duller with distance.
    func gunshot(_ w: Weapon, distance: Float) {
        guard running else { return }
        guard w.isGun else { return }
        let amp = clampf(1 - distance / 160, 0.08, 1) * (w == .rifle || w == .shotgun ? 1 : (w == .smg ? 0.75 : 0.85))
        let tone: Float = w == .shotgun ? 0.5 : (w == .rifle ? 0.7 : (w == .smg ? 1.2 : 1.0))
        impactLock.lock()
        if shots.count < 8 { shots.append((n, amp, tone)) }
        impactLock.unlock()
    }

    /// Magazine out / in: two short dry clicks.
    func reloadClick() {
        guard running else { return }
        impactLock.lock()
        if impacts.count < 6 { impacts.append((n, 0.12)) }
        impactLock.unlock()
    }

    func cashRegister() { reloadClick() }

    /// Police helicopter loudness by distance.
    func setHelicopter(distance: Float, on: Bool) {
        tHeli = on ? clampf(1 - distance / 260, 0, 1) * 0.8 : 0
    }

    func impact(_ damage: Float, at p: V2) {
        guard running, damage > 0.4 else { return }
        let amp = clampf(damage / 25, 0.15, 1)
        impactLock.lock()
        if impacts.count < 6 { impacts.append((n, amp)) }
        impactLock.unlock()
    }

    /// Cycles radio: off → station 1 → … → off. Returns the label to show.
    func nextStation() -> String {
        stationIndex += 1
        if stationIndex >= stations.count { stationIndex = -1 }
        stopRadio()
        radioWanted = stationIndex >= 0
        if stationIndex < 0 { return L("Radio off", "الراديو مطفأ") }
        startRadio()
        return stations[stationIndex].name
    }

    func setMuted(_ m: Bool) { tMaster = m ? 0 : 1 }

    /// Radio on (first station) the next time the player is in a car.
    func enableDefaultRadio() {
        if stationIndex < 0 { stationIndex = 0; radioWanted = true }
    }

    private func startRadio() {
        guard stationIndex >= 0 else { return }
        let s = stations[stationIndex].make()
        s.intensity = 2
        s.targetVolume = 0.35
        s.start()
        radio = s
    }

    private func stopRadio() {
        radio?.fadeOut(0.4)
        radio = nil
    }

    // MARK: DSP (audio thread)

    private func noise() -> Float {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5
        return Float(seed) / Float(UInt32.max) * 2 - 1
    }

    private func sample() -> Float {
        n += 1
        let inv = 1 / sr
        let k: Float = 0.0012
        engineOn += (tEngineOn - engineOn) * k
        rpm += (tRPM * tPitchMul - rpm) * 0.0009
        thr += (tThrottle - thr) * 0.002
        skid += (tSkid - skid) * 0.003
        horn += (tHorn - horn) * 0.01
        siren += (tSiren - siren) * 0.0006
        city += (tCity - city) * 0.0002
        surf += (tSurf - surf) * 0.0002
        master += (tMaster - master) * 0.0005
        let nz = noise()
        var out: Float = 0

        // engine: firing frequency (4-stroke 4-cyl: rpm/30) + sub-harmonic + rasp
        if engineOn > 0.001 {
            let f = Double(rpm) / 30
            pE1 += f * inv; if pE1 >= 1 { pE1 -= 1 }
            pE2 += f * 0.5 * inv; if pE2 >= 1 { pE2 -= 1 }
            pE3 += f * 2.01 * inv; if pE3 >= 1 { pE3 -= 1 }
            let saw = Float(2 * pE1 - 1)
            let sub = Float(sin(2 * .pi * pE2))
            let pulse: Float = pE3 < 0.3 ? 1 : -0.4
            let raw = saw * 0.55 + sub * 0.7 + pulse * 0.18 * thr + nz * 0.08 * thr
            let cut = 250 + 2600 * thr + rpm * 0.12
            lpE += (1 - expf(-2 * .pi * cut / Float(sr))) * (raw - lpE)
            out += lpE * (0.16 + 0.22 * thr) * engineOn
        }
        // tyre squeal: band-limited noise around 1.1 kHz with wobble
        if skid > 0.01 {
            let fc: Float = 1100 + 180 * Float(sin(Double(n) * inv * 2 * .pi * 7))
            let q: Float = 0.08
            let a = 2 * .pi * fc / Float(sr)
            bp1 += a * (nz - bp1 - q * bp2)
            bp2 += a * bp1
            out += bp1 * 0.35 * skid
        }
        // horn: two detuned squares (a major third apart)
        if horn > 0.01 {
            pH1 += 392 * inv; if pH1 >= 1 { pH1 -= 1 }
            pH2 += 494 * inv; if pH2 >= 1 { pH2 -= 1 }
            out += ((pH1 < 0.5 ? 1 : -1) + (pH2 < 0.5 ? 1 : -1)) * 0.06 * horn
        }
        // police siren: wail sweep 650–1500 Hz
        if siren > 0.005 {
            sirenLFO += 0.22 * inv; if sirenLFO >= 1 { sirenLFO -= 1 }
            let sweep = 0.5 - 0.5 * cos(2 * .pi * sirenLFO)
            let f = 650 + 850 * sweep
            pS += f * inv; if pS >= 1 { pS -= 1 }
            let tri = Float(abs(4 * pS - 2) - 1)
            out += tri * 0.16 * siren * siren
        }
        // police helicopter: blade-pass thumps (~17 Hz) of low-passed noise over a rotor hum
        heli += (tHeli - heli) * 0.0004
        if heli > 0.003 {
            pHeli += 17.5 * inv; if pHeli >= 1 { pHeli -= 1 }
            let thump = Float(exp(-pHeli * 9))
            lpHeli += 0.08 * (nz - lpHeli)
            out += (lpHeli * 3.2 * thump + Float(sin(2 * .pi * pHeli * 4)) * 0.05 * thump) * heli
        }
        // city rumble: brown noise, low-passed
        brown = (brown + nz * 0.02) * 0.995
        lpCity += 0.02 * (brown - lpCity)
        out += lpCity * 2.2 * city
        // surf: slow swells of filtered noise
        if surf > 0.01 {
            surfLFO += 0.09 * inv; if surfLFO >= 1 { surfLFO -= 1 }
            let swell = Float(pow(0.5 - 0.5 * cos(2 * .pi * surfLFO), 2.0))
            lpSurf += (0.04 + 0.12 * swell) * (nz - lpSurf)
            out += lpSurf * 0.5 * swell * surf
        }
        // rain: bright hiss + low patter
        rainAmt += (tRain - rainAmt) * 0.0003
        if rainAmt > 0.01 {
            lpRain += 0.3 * (nz - lpRain)
            out += ((nz - lpRain) * 0.22 + lpRain * 0.10) * rainAmt
        }
        // gunshots
        if !shots.isEmpty && impactLock.try() {
            var keep: [(start: Int, amp: Float, tone: Float)] = []
            for sh in shots {
                let t = Double(n - sh.start) * inv
                if t < 0.6 {
                    let crack = nz * Float(exp(-t * 60)) * 1.4
                    let body = Float(sin(2 * .pi * Double(90 * sh.tone) * t) * exp(-t * 28)) * 0.9
                    let tail = nz * Float(exp(-t * 7)) * 0.18
                    out += (crack + body + tail) * sh.amp
                    keep.append(sh)
                }
            }
            shots = keep
            impactLock.unlock()
        }
        // thunder: long rolling low rumble
        if !thunders.isEmpty && impactLock.try() {
            var keep: [(start: Int, amp: Float)] = []
            for th in thunders {
                let t = Double(n - th.start) * inv
                if t < 6 {
                    let env = Float(min(1, t * 6) * exp(-t * 0.7)) * (0.7 + 0.3 * Float(sin(t * 9) * sin(t * 2.3)))
                    out += lpCity * 26 * env * th.amp + nz * Float(exp(-t * 14)) * 0.3 * th.amp
                    keep.append(th)
                }
            }
            thunders = keep
            impactLock.unlock()
        }
        // crash impacts
        if !impacts.isEmpty && impactLock.try() {
            var keep: [(start: Int, amp: Float)] = []
            for im in impacts {
                let t = Double(n - im.start) * inv
                if t < 0.9 {
                    let env = Float(exp(-t * 9))
                    let thump = Float(sin(2 * .pi * (55 + 60 * exp(-t * 20)) * t))
                    out += (nz * 0.7 + thump * 0.8) * env * im.amp * 0.8
                    // metal rattle tail
                    out += nz * Float(exp(-t * 4)) * 0.12 * im.amp * Float(sin(2 * .pi * 23 * t) > 0 ? 1 : 0.3)
                    keep.append(im)
                }
            }
            impacts = keep
            impactLock.unlock()
        }
        return tanhf(out) * master
    }
}
