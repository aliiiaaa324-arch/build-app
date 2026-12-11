import UIKit
import SceneKit

/// CI screenshot handshake: writes Documents/shot_N.ready, waits for shot_N.ack from the runner.
enum ShotGate {
    static let enabled = ProcessInfo.processInfo.arguments.contains("-autoshot")
    private static var counter = 0
    static let docs = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]

    static func capture(_ name: String, view: SCNView?, then: @escaping () -> Void) {
        guard enabled else { then(); return }
        counter += 1
        let n = counter
        if let v = view, let png = v.snapshot().pngData() {
            try? png.write(to: docs.appendingPathComponent("render_\(name).png"))
        }
        try? name.write(to: docs.appendingPathComponent("shot_\(n).ready"), atomically: true, encoding: .utf8)
        wait(n, 0, then)
    }

    private static func wait(_ n: Int, _ tries: Int, _ then: @escaping () -> Void) {
        let ack = docs.appendingPathComponent("shot_\(n).ack")
        if FileManager.default.fileExists(atPath: ack.path) || tries > 120 { then(); return }
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) { wait(n, tries + 1, then) }
    }

    static func finish() {
        guard enabled else { return }
        try? "done".write(to: docs.appendingPathComponent("done"), atomically: true, encoding: .utf8)
    }
}

/// Cinematic opening: Miami sunset chase with name cards, then New York at night, then the logo.
final class IntroDirector {
    private let world: World
    private let view: SCNView
    private let hud: HUDView
    private let host: UIView
    private let synth = Synth()

    private let overlay = UIView()
    private let topBar = UIView()
    private let bottomBar = UIView()
    private let flash = UIView()
    private let skipButton = UIButton(type: .custom)
    private let logo = UIImageView()
    private let tagline = UILabel()
    private let pressStart = UILabel()

    private var t: Float = 0
    private var shot = -1
    private var shotT: Float = 0
    private var captured = Set<Int>()
    private var paused = false
    private var done = false
    private var waitingForTap = false

    private var hero: Car?
    private var cops: [Car] = []
    private var pathStart = V2(0, 0)
    private var pathDir = V2(1, 0)
    private var heroSpeed: Float = 23
    private var nyCenter = V2(0, 0)

    /// Shot lengths in seconds.
    private let lengths: [Float] = [6.5, 5.5, 5.5, 4.5, 6.0, 1000]

    var onFinish: (() -> Void)?

    init(world: World, view: SCNView, hud: HUDView, host: UIView) {
        self.world = world
        self.view = view
        self.hud = hud
        self.host = host
    }

    // MARK: lifecycle

    func start() {
        world.missionsEnabled = false
        world.freezeTime = true
        hud.isHidden = true
        buildOverlay()
        synth.start()
        UIView.animate(withDuration: 1.2, delay: 0.2, options: .curveEaseInOut) {
            self.layoutBars(open: true)
        }
        enterShot(0)
    }

    func update(_ dt: Float) {
        if done || paused { return }
        t += dt
        shotT += dt
        if shot < lengths.count - 1 && shotT >= lengths[shot] {
            enterShot(shot + 1)
        }
        driveChase(dt)
        updateCamera()
        if ShotGate.enabled && shotT > 3.2 && !captured.contains(shot) && shot < 5 {
            captured.insert(shot)
            paused = true
            ShotGate.capture("intro_\(shot + 1)", view: view) { [weak self] in self?.paused = false }
        }
        if ShotGate.enabled && shot == 5 && shotT > 3.0 && !captured.contains(5) {
            captured.insert(5)
            paused = true
            ShotGate.capture("intro_6_logo", view: view) { [weak self] in
                self?.paused = false
                self?.finish()
            }
        }
    }

    // MARK: overlay

    private func buildOverlay() {
        overlay.frame = host.bounds
        overlay.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        overlay.isUserInteractionEnabled = true
        host.addSubview(overlay)

        for b in [topBar, bottomBar] {
            b.backgroundColor = .black
            overlay.addSubview(b)
        }
        layoutBars(open: false)

        flash.frame = overlay.bounds
        flash.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        flash.backgroundColor = .black
        flash.alpha = 1
        flash.isUserInteractionEnabled = false
        overlay.addSubview(flash)
        UIView.animate(withDuration: 1.6) { self.flash.alpha = 0 }

        skipButton.setTitle(L("Skip  ›", "تخطي  ›"), for: .normal)
        skipButton.titleLabel?.font = UIFont.systemFont(ofSize: 15, weight: .bold)
        skipButton.setTitleColor(UIColor(white: 1, alpha: 0.85), for: .normal)
        skipButton.backgroundColor = UIColor(white: 0, alpha: 0.35)
        skipButton.layer.cornerRadius = 15
        skipButton.layer.borderWidth = 1
        skipButton.layer.borderColor = UIColor(white: 1, alpha: 0.3).cgColor
        skipButton.addTarget(self, action: #selector(skipTapped), for: .touchUpInside)
        overlay.addSubview(skipButton)

        let tap = UITapGestureRecognizer(target: self, action: #selector(screenTapped))
        overlay.addGestureRecognizer(tap)
        layoutFixed()
    }

    private func layoutFixed() {
        let b = overlay.bounds
        let inset = max(host.safeAreaInsets.right, 20)
        skipButton.frame = CGRect(x: b.width - inset - 96, y: 14, width: 96, height: 30)
    }

    private func layoutBars(open: Bool) {
        let b = overlay.bounds
        let h = open ? b.height * 0.11 : 0
        topBar.frame = CGRect(x: 0, y: 0, width: b.width, height: h)
        bottomBar.frame = CGRect(x: 0, y: b.height - h, width: b.width, height: h)
    }

    /// Big bold name card that slides in, holds, and fades.
    private func nameCard(_ name: String, _ role: String, color: UIColor, left: Bool = true, hold: Double = 2.6) {
        let b = overlay.bounds
        let box = UIView()
        let nameL = UILabel()
        nameL.text = name
        nameL.font = UIFont.systemFont(ofSize: min(58, b.height * 0.14), weight: .black)
        nameL.textColor = .white
        nameL.layer.shadowColor = color.cgColor
        nameL.layer.shadowRadius = 14
        nameL.layer.shadowOpacity = 1
        nameL.layer.shadowOffset = .zero
        nameL.sizeToFit()
        let line = UIView()
        line.backgroundColor = color
        let roleL = UILabel()
        roleL.text = role
        roleL.font = UIFont.systemFont(ofSize: min(22, b.height * 0.055), weight: .heavy)
        roleL.textColor = UIColor(red: 0.55, green: 0.96, blue: 0.93, alpha: 1)
        roleL.sizeToFit()
        let w = max(nameL.bounds.width, roleL.bounds.width) + 8
        nameL.frame.origin = CGPoint(x: 0, y: 0)
        line.frame = CGRect(x: 0, y: nameL.frame.maxY + 2, width: w * 0.55, height: 4)
        roleL.frame.origin = CGPoint(x: 0, y: line.frame.maxY + 6)
        box.frame = CGRect(x: 0, y: 0, width: w, height: roleL.frame.maxY)
        [nameL, line, roleL].forEach { box.addSubview($0) }
        let inset = max(host.safeAreaInsets.left, 30) + 16
        let x = left ? inset : b.width - inset - w
        box.frame.origin = CGPoint(x: x + (left ? -60 : 60), y: b.height * 0.60 - box.bounds.height / 2)
        box.alpha = 0
        overlay.insertSubview(box, belowSubview: flash)
        UIView.animate(withDuration: 0.45, delay: 0, options: .curveEaseOut) {
            box.alpha = 1
            box.frame.origin.x = x
        }
        UIView.animate(withDuration: 0.6, delay: 0.45 + hold, options: .curveEaseIn) {
            box.alpha = 0
            box.frame.origin.x = x + (left ? 40 : -40)
        } completion: { _ in box.removeFromSuperview() }
    }

    /// Centered line of text (Arabic narration).
    private func caption(_ text: String, size: CGFloat = 34, hold: Double = 1.6, y: CGFloat = 0.5) {
        let b = overlay.bounds
        let l = UILabel()
        l.text = text
        l.font = UIFont.systemFont(ofSize: size, weight: .heavy)
        l.textColor = .white
        l.textAlignment = .center
        l.layer.shadowColor = UIColor(red: 1, green: 0.3, blue: 0.75, alpha: 1).cgColor
        l.layer.shadowRadius = 12
        l.layer.shadowOpacity = 0.9
        l.layer.shadowOffset = .zero
        l.frame = CGRect(x: 0, y: b.height * y - 40, width: b.width, height: 80)
        l.alpha = 0
        l.transform = CGAffineTransform(scaleX: 1.15, y: 1.15)
        overlay.insertSubview(l, belowSubview: flash)
        UIView.animate(withDuration: 0.5, delay: 0, options: .curveEaseOut) {
            l.alpha = 1
            l.transform = .identity
        }
        UIView.animate(withDuration: 0.5, delay: 0.5 + hold, options: .curveEaseIn) {
            l.alpha = 0
            l.transform = CGAffineTransform(scaleX: 0.95, y: 0.95)
        } completion: { _ in l.removeFromSuperview() }
    }

    private func whiteFlash(_ color: UIColor = .white, _ dur: Double = 0.5) {
        flash.backgroundColor = color
        flash.alpha = 1
        UIView.animate(withDuration: dur) { self.flash.alpha = 0 }
    }

    private func after(_ s: Double, _ f: @escaping () -> Void) {
        DispatchQueue.main.asyncAfter(deadline: .now() + s) { [weak self] in
            guard let self = self, !self.done else { return }
            f()
        }
    }

    // MARK: shots

    private func enterShot(_ i: Int) {
        shot = i
        shotT = 0
        switch i {
        case 0:
            // Miami, golden sunset. Set up the chase on Ocean Drive.
            if world.cityKey != "Miami" { world.loadCity("Miami", at: nil) }
            world.hours = 17.35
            setupChase()
            synth.intensity = 0
            after(0.9) { self.caption(L("MIAMI", "ميامي"), size: 46, hold: 1.4, y: 0.42) }
            after(3.4) { self.caption(L("The city that never sleeps", "المدينة اللي ما تنام"), size: 30, hold: 1.6, y: 0.5) }
        case 1:
            synth.intensity = 1
            whiteFlash(UIColor(white: 1, alpha: 0.7), 0.35)
            after(0.4) { self.nameCard("ETHAN MORRISON", L("The driver — back after seven years", "السائق — رجع بعد سبع سنين"), color: UIColor(red: 1, green: 0.3, blue: 0.7, alpha: 1)) }
        case 2:
            world.forceSirens = true
            whiteFlash(UIColor(red: 1, green: 0.2, blue: 0.3, alpha: 0.6), 0.3)
            after(0.4) { self.nameCard("SOFIA REYES", L("The photographer — she has the proof", "المصوّرة — عندها الدليل"), color: UIColor(red: 0.3, green: 0.9, blue: 1, alpha: 1), left: false) }
        case 3:
            synth.intensity = 2
            whiteFlash(UIColor(white: 1, alpha: 0.6), 0.3)
            after(0.3) { self.nameCard("VICTOR KANE", L("Owns the city... except you", "يملك المدينة... إلا أنت"), color: UIColor(red: 1, green: 0.75, blue: 0.2, alpha: 1)) }
            after(3.2) { self.synth.riser() }
        case 4:
            // smash cut to New York at night
            flash.backgroundColor = .black
            flash.alpha = 1
            world.forceSirens = false
            let big = UILabel()
            big.text = "NEW YORK"
            big.font = UIFont.systemFont(ofSize: 64, weight: .black)
            big.textColor = .white
            big.textAlignment = .center
            big.frame = overlay.bounds
            big.layer.shadowColor = UIColor(red: 0.3, green: 0.9, blue: 1, alpha: 1).cgColor
            big.layer.shadowRadius = 18
            big.layer.shadowOpacity = 1
            big.layer.shadowOffset = .zero
            overlay.addSubview(big)
            synth.impact()
            paused = true
            // give UIKit a frame to show the card before the (synchronous) city build
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) { [weak self] in
                guard let self = self else { return }
                self.cops.removeAll()
                self.hero = nil
                self.world.placePlayerOnFoot(self.world.player.pos, heading: 0)
                self.world.loadCity("NewYork", at: nil)
                self.world.hours = 21.6
                let ts = self.world.city.data.areas.first { $0.name == "Times Square" }
                self.nyCenter = ts.map { centroid($0.pts) } ?? self.world.city.data.spawn
                self.world.placePlayerOnFoot(self.nyCenter + V2(0, 400), heading: 0)
                self.world.prefillPopulation()
                UIView.animate(withDuration: 0.5, delay: 0.6, options: []) {
                    big.alpha = 0
                    big.transform = CGAffineTransform(scaleX: 1.4, y: 1.4)
                } completion: { _ in big.removeFromSuperview() }
                UIView.animate(withDuration: 0.6, delay: 0.6, options: []) { self.flash.alpha = 0 }
                self.shotT = 0
                self.paused = false
                self.after(1.3) { self.nameCard("EMILY CARTER", L("Reporter — Metro News 24", "صحفية — Metro News 24"), color: UIColor(red: 0.6, green: 0.4, blue: 1, alpha: 1), left: false) }
            }
        case 5:
            showLogo()
        default:
            break
        }
    }

    private func setupChase() {
        guard let rp = world.roadPoint("Ocean Drive", near: V2(0, Story.mia(16))) else { return }
        pathStart = rp.0
        pathDir = dirOf(rp.1)
        world.clearTraffic(along: pathStart, dir: pathDir, length: 700, halfWidth: 9)
        world.putPlayerInNewCar(.convertible, paint: 0xE53935, at: pathStart, heading: rp.1)
        hero = world.playerCar
        hero?.vel = pathDir * heroSpeed
        cops.removeAll()
        let side = rightOf(pathDir)
        for (k, back) in [Float(24), Float(38)].enumerated() {
            let p = pathStart - pathDir * back + side * (k == 0 ? -0.8 : 1.6)
            let c = world.spawnScriptedCar(.police, paint: 0x101418, at: p, heading: rp.1)
            c.vel = pathDir * heroSpeed
            cops.append(c)
        }
        world.prefillPopulation()
        world.clearTraffic(along: pathStart, dir: pathDir, length: 700, halfWidth: 9)
    }

    /// Simple line-following autopilot for the hero (via player input) and the scripted cops.
    private func driveChase(_ dt: Float) {
        guard shot <= 3, let h = hero else { return }
        if shot >= 1 && Int(t * 2) % 3 == 0 {
            world.clearTraffic(along: h.pos + pathDir * 10, dir: pathDir, length: 160, halfWidth: 8)
        }
        func steer(_ c: Car, lateral: Float) -> Float {
            let along = dot2(c.pos - pathStart, pathDir)
            let target = pathStart + pathDir * (along + 22) + rightOf(pathDir) * lateral
            return clampf(wrapAngle(headingOf(target - c.pos) - c.heading) * 2.4, -1, 1)
        }
        let want = heroSpeed + (shot >= 2 ? 6 : 0)
        world.input.move = V2(steer(h, lateral: 0), clampf((want - h.forwardSpeed) * 0.35, -1, 1))
        world.input.brakeHeld = false
        for (k, c) in cops.enumerated() {
            let gap = dot2(h.pos - c.pos, pathDir)
            let desired: Float = k == 0 ? 14 : 26
            let v = h.forwardSpeed + clampf((gap - desired) * 0.6, -6, 10)
            c.throttle = clampf((v - c.forwardSpeed) * 0.4, -1, 1)
            c.steerInput = steer(c, lateral: k == 0 ? -1.2 : 1.4)
            c.handbrake = false
        }
    }

    private func smooth(_ x: Float) -> Float { let c = clampf(x, 0, 1); return c * c * (3 - 2 * c) }

    private func updateCamera() {
        let side = rightOf(pathDir)
        func v3(_ p: V2, _ y: Float) -> V3 { return V3(p.x, y, p.y) }
        switch shot {
        case 0:
            // sweeping aerial from over the ocean toward Ocean Drive
            let k = smooth(shotT / lengths[0])
            let base = hero?.pos ?? pathStart
            let seaSide: Float = side.x >= 0 ? 1 : -1   // the ocean is east (+x) of Ocean Drive
            let from = base + side * (seaSide * 320) - pathDir * 60
            let to = base + side * (seaSide * 70) + pathDir * 10
            let p = from + (to - from) * k
            let y = 150 - 110 * k
            world.debugCamera = (v3(p, y), v3(base + pathDir * 30, 4))
        case 1:
            // low tracking shot alongside the convertible, slowly overtaking it
            guard let h = hero else { break }
            let f = dirOf(h.heading), r = rightOf(f)
            let k = shotT / lengths[1]
            let pos = h.pos + f * (9 - 12 * k) + r * 4.2
            world.debugCamera = (v3(pos, 1.1 + 0.6 * k), v3(h.pos + f * 1.5, 0.9))
        case 2:
            // behind the lead police car, looking at the hero (sirens)
            guard let h = hero, let c = cops.first else { break }
            let f = dirOf(c.heading), r = rightOf(f)
            let pos = c.pos - f * 7.5 + r * 1.6
            world.debugCamera = (v3(pos, 2.4), v3(h.pos + f * 4, 0.8))
        case 3:
            // helicopter: high side view pulling up and away
            guard let h = hero else { break }
            let k = smooth(shotT / lengths[3])
            let pos = h.pos + side * (30 + 50 * k) + pathDir * (25 - 30 * k)
            world.debugCamera = (v3(pos, 18 + 45 * k), v3(h.pos - pathDir * 12, 1))
        case 4:
            // New York: crane up Times Square
            let k = smooth(shotT / lengths[4])
            let base = nyCenter
            let pos = base + V2(0, 70 - 30 * k)
            world.debugCamera = (V3(pos.x, 3 + 70 * k, pos.y), V3(base.x, 25 + 45 * k, base.y - 140))
        case 5:
            // slow orbit over the skyline under the logo
            let a = 0.6 + shotT * 0.03
            let base = nyCenter
            world.debugCamera = (V3(base.x + cos(a) * 420, 190, base.y + sin(a) * 420), V3(base.x, 90, base.y))
        default:
            break
        }
    }

    private func showLogo() {
        synth.impact()
        synth.intensity = 2
        whiteFlash(.white, 0.9)
        UIView.animate(withDuration: 0.8) { self.skipButton.alpha = 0 }
        let b = overlay.bounds
        logo.image = UIImage(named: "title.png") ?? UIImage(named: "title")
        let h = b.height * 0.50
        let ar: CGFloat = logo.image.map { $0.size.width / max($0.size.height, 1) } ?? 2.1
        logo.frame = CGRect(x: (b.width - h * ar) / 2, y: b.height * 0.13, width: h * ar, height: h)
        logo.contentMode = .scaleAspectFit
        logo.alpha = 0
        logo.transform = CGAffineTransform(scaleX: 2.2, y: 2.2)
        overlay.insertSubview(logo, belowSubview: flash)
        UIView.animate(withDuration: 0.55, delay: 0, usingSpringWithDamping: 0.55, initialSpringVelocity: 0.8, options: []) {
            self.logo.alpha = 1
            self.logo.transform = .identity
        }
        tagline.text = L("THE CITY NEVER FORGETS", "المدينة لا تنسى")
        tagline.font = UIFont.systemFont(ofSize: 26, weight: .heavy)
        tagline.textColor = UIColor(red: 1, green: 0.85, blue: 0.55, alpha: 1)
        tagline.textAlignment = .center
        tagline.frame = CGRect(x: 0, y: logo.frame.maxY + 4, width: b.width, height: 34)
        tagline.alpha = 0
        overlay.insertSubview(tagline, belowSubview: flash)
        UIView.animate(withDuration: 0.8, delay: 0.9, options: []) { self.tagline.alpha = 1 }

        pressStart.text = L("Tap to start", "اضغط للبدء")
        pressStart.font = UIFont.systemFont(ofSize: 20, weight: .bold)
        pressStart.textColor = .white
        pressStart.textAlignment = .center
        pressStart.frame = CGRect(x: 0, y: b.height * 0.80, width: b.width, height: 30)
        pressStart.alpha = 0
        overlay.insertSubview(pressStart, belowSubview: flash)
        after(1.8) {
            self.waitingForTap = true
            UIView.animate(withDuration: 0.9, delay: 0, options: [.autoreverse, .repeat, .allowUserInteraction]) {
                self.pressStart.alpha = 1
            }
        }
    }

    // MARK: input

    @objc private func skipTapped() {
        guard !done else { return }
        finish()
    }

    @objc private func screenTapped() {
        if waitingForTap { finish() }
    }

    private func finish() {
        guard !done else { return }
        done = true
        synth.fadeOut(1.4)
        world.input.move = V2(0, 0)
        flash.backgroundColor = .black
        flash.layer.removeAllAnimations()
        UIView.animate(withDuration: 0.6, animations: { self.flash.alpha = 1 }) { _ in
            self.world.forceSirens = false
            self.world.placePlayerOnFoot(self.world.player.pos, heading: 0)
            self.world.debugCamera = nil
            self.cops.removeAll()
            self.hero = nil
            self.world.loadCity("Miami", at: nil)
            self.world.freezeTime = false
            self.world.hours = 17.6
            self.hud.isHidden = false
            self.world.missionsEnabled = true
            UIView.animate(withDuration: 0.9, animations: { self.overlay.alpha = 0 }) { _ in
                self.overlay.removeFromSuperview()
                self.onFinish?()
            }
        }
    }
}
