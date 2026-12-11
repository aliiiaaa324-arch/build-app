import UIKit

/// Round minimap (heading-up) with roads, GPS route and blips.
final class MinimapView: UIView {
    weak var world: World?
    var route: [V2] = []
    private let rangeM: Float = 260

    override init(frame: CGRect) {
        super.init(frame: frame)
        isOpaque = false
        isUserInteractionEnabled = false
    }
    required init?(coder: NSCoder) { fatalError() }

    override func draw(_ rect: CGRect) {
        guard let w = world, let ctx = UIGraphicsGetCurrentContext() else { return }
        let R = min(bounds.width, bounds.height) / 2
        let c = CGPoint(x: bounds.midX, y: bounds.midY)
        ctx.saveGState()
        ctx.addEllipse(in: CGRect(x: c.x - R, y: c.y - R, width: R * 2, height: R * 2))
        ctx.clip()
        ctx.setFillColor(UIColor(red: 0.04, green: 0.05, blue: 0.09, alpha: 0.78).cgColor)
        ctx.fill(bounds)
        let me = w.playerPos
        let f = dirOf(w.camYaw), r = rightOf(f)
        let s = Float(R) / rangeM
        func map(_ p: V2) -> CGPoint {
            let d = p - me
            return CGPoint(x: c.x + CGFloat(dot2(d, r) * s), y: c.y - CGFloat(dot2(d, f) * s))
        }
        let city = w.city!
        // water / parks
        for a in city.data.areas {
            guard a.pts.count > 2 else { continue }
            let col: UIColor
            switch a.type {
            case "water", "ocean": col = UIColor(red: 0.1, green: 0.35, blue: 0.55, alpha: 0.9)
            case "park", "grass": col = UIColor(red: 0.15, green: 0.4, blue: 0.2, alpha: 0.8)
            case "sand": col = UIColor(red: 0.6, green: 0.55, blue: 0.35, alpha: 0.7)
            default: col = UIColor(white: 0.3, alpha: 0.5)
            }
            ctx.setFillColor(col.cgColor)
            ctx.beginPath()
            ctx.move(to: map(a.pts[0]))
            for p in a.pts.dropFirst() { ctx.addLine(to: map(p)) }
            ctx.closePath()
            ctx.fillPath()
        }
        // roads
        let g = city.graph
        ctx.setLineCap(.round)
        for e in g.edges {
            let pa = g.nodes[e.a].p, pb = g.nodes[e.b].p
            if dist2(pa, me) > rangeM * 1.6 && dist2(pb, me) > rangeM * 1.6 { continue }
            ctx.setStrokeColor(UIColor(white: e.kind == "avenue" ? 0.78 : 0.6, alpha: 0.95).cgColor)
            ctx.setLineWidth(max(2, CGFloat(e.width * s)))
            ctx.move(to: map(pa)); ctx.addLine(to: map(pb))
            ctx.strokePath()
        }
        // GPS route
        if route.count > 1 {
            ctx.setStrokeColor(UIColor(red: 1, green: 0.82, blue: 0.1, alpha: 1).cgColor)
            ctx.setLineWidth(4)
            ctx.move(to: map(route[0]))
            for p in route.dropFirst() { ctx.addLine(to: map(p)) }
            ctx.strokePath()
        }
        ctx.restoreGState()
        func clampToRim(_ p: CGPoint) -> CGPoint {
            let dx = p.x - c.x, dy = p.y - c.y
            let d = sqrt(dx * dx + dy * dy)
            if d < R - 8 { return p }
            return CGPoint(x: c.x + dx / d * (R - 8), y: c.y + dy / d * (R - 8))
        }
        func blip(_ p: V2, _ col: UIColor, _ size: CGFloat, clamp: Bool = true, square: Bool = false) {
            var q = map(p)
            if clamp { q = clampToRim(q) } else {
                let dx = q.x - c.x, dy = q.y - c.y
                if dx * dx + dy * dy > R * R { return }
            }
            ctx.setFillColor(col.cgColor)
            ctx.setStrokeColor(UIColor.black.cgColor)
            ctx.setLineWidth(1.5)
            let rr = CGRect(x: q.x - size / 2, y: q.y - size / 2, width: size, height: size)
            if square { ctx.fill(rr); ctx.stroke(rr) } else { ctx.fillEllipse(in: rr); ctx.strokeEllipse(in: rr) }
        }
        for poi in city.data.pois {
            let col: UIColor
            switch poi.type {
            case "travel": col = UIColor(red: 1, green: 0.2, blue: 0.7, alpha: 1)
            case "hospital": col = UIColor(red: 1, green: 0.2, blue: 0.2, alpha: 1)
            case "police": col = UIColor(red: 0.2, green: 0.4, blue: 1, alpha: 1)
            case "safehouse": col = UIColor(red: 0.2, green: 1, blue: 0.5, alpha: 1)
            default: col = UIColor(white: 0.85, alpha: 1)
            }
            blip(poi.p, col, 9, clamp: poi.type == "travel", square: true)
        }
        for site in w.currentSites {
            let owned = w.eco.owned.contains(site.id)
            blip(site.pos, site.kind.color, owned ? 12 : 10, clamp: false, square: !owned)
            let q = map(site.pos)
            let dx = q.x - c.x, dy = q.y - c.y
            if dx * dx + dy * dy < (R - 6) * (R - 6) {
                let la: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 8, weight: .black), .foregroundColor: UIColor.black]
                (site.kind.letter as NSString).draw(at: CGPoint(x: q.x - 3, y: q.y - 5), withAttributes: la)
            }
        }
        let blink = Int(CACurrentMediaTime() * 4) % 2 == 0
        for p in w.policeCars { blip(p.pos, blink ? .red : UIColor(red: 0.2, green: 0.4, blue: 1, alpha: 1), 9, clamp: false) }
        if let t = w.objectiveTarget { blip(t, UIColor(red: 1, green: 0.85, blue: 0.1, alpha: 1), 14) }
        // player arrow
        ctx.setFillColor(UIColor.white.cgColor)
        let heading = (w.playerCar?.heading ?? w.player.heading) - w.camYaw
        let a = CGFloat(heading)
        func rot(_ x: CGFloat, _ y: CGFloat) -> CGPoint {
            return CGPoint(x: c.x + x * cos(a) - y * sin(a), y: c.y + x * sin(a) + y * cos(a))
        }
        ctx.beginPath()
        ctx.move(to: rot(0, -10)); ctx.addLine(to: rot(7, 8)); ctx.addLine(to: rot(0, 4)); ctx.addLine(to: rot(-7, 8))
        ctx.closePath()
        ctx.fillPath()
        // rim + north
        ctx.setStrokeColor(UIColor(red: 1, green: 0.25, blue: 0.7, alpha: 1).cgColor)
        ctx.setLineWidth(3)
        ctx.strokeEllipse(in: CGRect(x: c.x - R + 1.5, y: c.y - R + 1.5, width: R * 2 - 3, height: R * 2 - 3))
        let n = clampToRim(map(me + V2(0, -10000)))
        let attrs: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 12, weight: .heavy), .foregroundColor: UIColor.white]
        ("N" as NSString).draw(at: CGPoint(x: n.x - 4, y: n.y - 8), withAttributes: attrs)
    }
}

/// Touch controls + all on-screen information.
final class HUDView: UIView {
    private weak var world: World?
    private let input: GameInput
    let minimap = MinimapView(frame: .zero)
    private let clock = HUDView.label(20, .heavy)
    private let cashL = HUDView.label(24, .heavy, UIColor(red: 0.35, green: 1, blue: 0.45, alpha: 1))
    private let stars = HUDView.label(26, .black, UIColor(red: 1, green: 0.85, blue: 0.2, alpha: 1))
    private let location = HUDView.label(15, .bold)
    private let cityL = HUDView.label(13, .semibold, UIColor(red: 0.3, green: 0.9, blue: 1, alpha: 1))
    private let missionTitle = HUDView.label(17, .heavy, UIColor(red: 1, green: 0.35, blue: 0.78, alpha: 1))
    private let objective = HUDView.label(16, .semibold)
    private let timerL = HUDView.label(18, .heavy, UIColor(red: 1, green: 0.85, blue: 0.2, alpha: 1))
    private let missionBox = UIView()
    private let bigTitle = HUDView.label(54, .black)
    private let bigSub = HUDView.label(20, .semibold)
    private let notif = HUDView.label(16, .semibold)
    private let notifBox = UIView()
    private let promptL = HUDView.label(18, .bold)
    private let speedL = HUDView.label(40, .black)
    private let speedUnit = HUDView.label(13, .bold, UIColor(red: 0.3, green: 0.9, blue: 1, alpha: 1))
    private let carName = HUDView.label(13, .semibold, UIColor(white: 0.85, alpha: 1))
    private let carHealth = UIView(), carHealthBG = UIView()
    private let healthBG = UIView(), healthBar = UIView(), armorBar = UIView()
    private let phoneButton = UIButton(type: .custom)
    private let charL = HUDView.label(12, .heavy, UIColor(red: 1, green: 0.45, blue: 0.8, alpha: 1))
    let menu = MenuPanel(frame: .zero)
    var menuOpen: Bool { return !menu.isHidden }
    private let fadeView = UIView()
    private let stickBase = UIView(), stickKnob = UIView()

    private struct Button { let view: UIView; let label: UILabel; let id: String }
    private var buttons: [Button] = []
    private var buttonsInCar: Bool? = nil
    private var buttonsArmed: Bool? = nil
    private var buttonKey = ""
    private var touchRoles: [UITouch: String] = [:]
    private var stickOrigin = CGPoint.zero
    private var routeTimer: Double = 0
    var showControls = true

    static func label(_ size: CGFloat, _ weight: UIFont.Weight, _ color: UIColor = .white) -> UILabel {
        let l = UILabel()
        l.font = UIFont.systemFont(ofSize: size, weight: weight)
        l.textColor = color
        l.shadowColor = UIColor(white: 0, alpha: 0.85)
        l.shadowOffset = CGSize(width: 1.5, height: 1.5)
        l.textAlignment = .center
        l.adjustsFontSizeToFitWidth = true
        l.minimumScaleFactor = 0.5
        return l
    }

    init(world: World) {
        self.world = world
        self.input = world.input
        super.init(frame: .zero)
        isMultipleTouchEnabled = true
        backgroundColor = .clear
        minimap.world = world
        missionBox.backgroundColor = UIColor(red: 0.02, green: 0.03, blue: 0.07, alpha: 0.6)
        missionBox.layer.cornerRadius = 10
        notifBox.backgroundColor = UIColor(red: 0.02, green: 0.03, blue: 0.07, alpha: 0.7)
        notifBox.layer.cornerRadius = 10
        for v in [minimap, missionBox, notifBox] { addSubview(v) }
        for l in [clock, cashL, stars, location, cityL, missionTitle, objective, timerL, bigTitle, bigSub, notif, promptL, speedL, speedUnit, carName] { addSubview(l) }
        notif.numberOfLines = 2
        objective.numberOfLines = 2
        bigSub.numberOfLines = 2
        healthBG.backgroundColor = UIColor(white: 0, alpha: 0.6)
        healthBar.backgroundColor = UIColor(red: 0.25, green: 0.85, blue: 0.4, alpha: 1)
        carHealthBG.backgroundColor = UIColor(white: 0, alpha: 0.6)
        addSubview(healthBG); addSubview(healthBar); addSubview(armorBar); addSubview(carHealthBG); addSubview(carHealth)
        armorBar.backgroundColor = UIColor(red: 0.3, green: 0.6, blue: 1, alpha: 1)
        addSubview(charL)
        phoneButton.setTitle("📱", for: .normal)
        phoneButton.titleLabel?.font = UIFont.systemFont(ofSize: 26)
        phoneButton.backgroundColor = UIColor(red: 0.03, green: 0.04, blue: 0.08, alpha: 0.55)
        phoneButton.layer.borderColor = UIColor(red: 0.3, green: 0.9, blue: 1, alpha: 0.9).cgColor
        phoneButton.layer.borderWidth = 2
        phoneButton.addTarget(self, action: #selector(openPhone), for: .touchUpInside)
        addSubview(phoneButton)
        menu.isHidden = true
        menu.onClose = { [weak self] in self?.closeMenu() }
        world.onMenu = { [weak self] spec in
            if let sp = spec { self?.openMenu(sp) } else { self?.closeMenu() }
        }
        stickBase.backgroundColor = UIColor(white: 1, alpha: 0.12)
        stickBase.layer.borderColor = UIColor(white: 1, alpha: 0.5).cgColor
        stickBase.layer.borderWidth = 2
        stickKnob.backgroundColor = UIColor(red: 1, green: 0.25, blue: 0.7, alpha: 0.75)
        addSubview(stickBase); addSubview(stickKnob)
        fadeView.backgroundColor = .black
        fadeView.alpha = 0
        fadeView.isUserInteractionEnabled = false
        addSubview(fadeView)
        speedUnit.text = "km/h"
    }
    required init?(coder: NSCoder) { fatalError() }

    private var safe: UIEdgeInsets {
        let s = safeAreaInsets
        return UIEdgeInsets(top: max(s.top, 10), left: max(s.left, 16), bottom: max(s.bottom, 10), right: max(s.right, 16))
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let s = safe
        let W = bounds.width, H = bounds.height
        let mm: CGFloat = min(150, H * 0.36)
        minimap.frame = CGRect(x: s.left, y: s.top, width: mm, height: mm)
        healthBG.frame = CGRect(x: s.left, y: s.top + mm + 6, width: mm, height: 6)
        cityL.frame = CGRect(x: s.left - 10, y: s.top + mm + 14, width: mm + 20, height: 16)
        location.frame = CGRect(x: s.left - 20, y: s.top + mm + 30, width: mm + 40, height: 20)
        clock.frame = CGRect(x: W - s.right - 170, y: s.top, width: 170, height: 24)
        clock.textAlignment = .right
        cashL.frame = CGRect(x: W - s.right - 220, y: s.top + 24, width: 220, height: 30)
        cashL.textAlignment = .right
        stars.frame = CGRect(x: W - s.right - 200, y: s.top + 54, width: 200, height: 30)
        stars.textAlignment = .right
        let mw: CGFloat = min(460, W * 0.42)
        missionBox.frame = CGRect(x: (W - mw) / 2, y: s.top, width: mw, height: 84)
        missionTitle.frame = CGRect(x: missionBox.frame.minX + 10, y: s.top + 6, width: mw - 20, height: 22)
        objective.frame = CGRect(x: missionBox.frame.minX + 10, y: s.top + 28, width: mw - 20, height: 36)
        timerL.frame = CGRect(x: missionBox.frame.minX + 10, y: s.top + 62, width: mw - 20, height: 20)
        notifBox.frame = CGRect(x: (W - mw) / 2, y: s.top + 92, width: mw, height: 50)
        notif.frame = notifBox.frame.insetBy(dx: 10, dy: 4)
        bigTitle.frame = CGRect(x: 0, y: H * 0.28, width: W, height: 66)
        bigSub.frame = CGRect(x: W * 0.15, y: H * 0.28 + 66, width: W * 0.7, height: 50)
        promptL.frame = CGRect(x: W * 0.25, y: H * 0.68, width: W * 0.5, height: 26)
        speedL.frame = CGRect(x: W / 2 - 80, y: H - s.bottom - 70, width: 160, height: 46)
        speedUnit.frame = CGRect(x: W / 2 - 80, y: H - s.bottom - 26, width: 160, height: 16)
        carName.frame = CGRect(x: W / 2 - 110, y: H - s.bottom - 88, width: 220, height: 18)
        carHealthBG.frame = CGRect(x: W / 2 - 70, y: H - s.bottom - 8, width: 140, height: 5)
        fadeView.frame = bounds
        charL.frame = CGRect(x: s.left - 10, y: s.top + mm + 50, width: mm + 20, height: 16)
        phoneButton.frame = CGRect(x: W - s.right - 52, y: s.top + 86, width: 48, height: 48)
        phoneButton.layer.cornerRadius = 14
        if menu.superview == nil { addSubview(menu) }
        bringSubviewToFront(menu)
        menu.frame = bounds
        layoutButtons(force: true)
    }

    private func makeButton(_ title: String, _ sub: String, _ id: String) -> Button {
        let v = UIView()
        v.backgroundColor = UIColor(red: 0.03, green: 0.04, blue: 0.08, alpha: 0.45)
        v.layer.borderColor = UIColor(red: 1, green: 0.25, blue: 0.7, alpha: 0.9).cgColor
        v.layer.borderWidth = 2.5
        let l = UILabel()
        l.numberOfLines = 2
        l.textAlignment = .center
        let t = NSMutableAttributedString(string: title, attributes: [.font: UIFont.systemFont(ofSize: Settings.arabic ? 17 : 13, weight: .heavy), .foregroundColor: UIColor.white])
        if !sub.isEmpty {
            t.append(NSAttributedString(string: "\n" + sub, attributes: [.font: UIFont.systemFont(ofSize: 10, weight: .bold), .foregroundColor: UIColor(white: 1, alpha: 0.7)]))
        }
        l.attributedText = t
        v.addSubview(l)
        insertSubview(v, belowSubview: fadeView)
        return Button(view: v, label: l, id: id)
    }

    private func layoutButtons(force: Bool = false) {
        guard let w = world else { return }
        let inCar = w.playerCar != nil
        let armed = w.combat.weapon != .fists
        let key = "\(w.combat.weapon.rawValue)\(Settings.arabic)"
        if !force && buttonsInCar == inCar && buttonsArmed == armed && buttonKey == key { return }
        buttonsInCar = inCar
        buttonsArmed = armed
        buttonKey = key
        buttons.forEach { $0.view.removeFromSuperview() }
        if inCar {
            buttons = [makeButton(L("EXIT", "نزول"), "", "enter"), makeButton(L("BRAKE", "فرامل"), "", "brake"),
                       makeButton(L("HORN", "بوري"), "", "horn"), makeButton(L("RADIO", "راديو"), "", "radio")]
        } else {
            let gun = w.combat.weapon.isGun
            buttons = [makeButton(L("ENTER", "ركوب"), "", "enter"), makeButton(L("JUMP", "قفز"), "", "jump"),
                       armed ? makeButton(gun ? L("FIRE", "إطلاق") : L("SWING", "ضرب"), "", gun ? "fire" : "punch") : makeButton(L("PUNCH", "ضرب"), "", "punch"),
                       makeButton(L("RUN", "ركض"), "", "run"), makeButton(L("WEAPON", "سلاح"), "", "weapon")]
            if gun { buttons.append(makeButton(L("RELOAD", "تلقيم"), "", "reload")) }
        }
        let s = safe
        let size: CGFloat = min(78, bounds.height * 0.17)
        let W = bounds.width, H = bounds.height
        let positions: [CGPoint] = [
            CGPoint(x: W - s.right - size * 0.6, y: H - s.bottom - size * 2.25),
            CGPoint(x: W - s.right - size * 1.75, y: H - s.bottom - size * 0.75),
            CGPoint(x: W - s.right - size * 0.6, y: H - s.bottom - size * 0.75),
            CGPoint(x: W - s.right - size * 1.75, y: H - s.bottom - size * 2.25),
            CGPoint(x: W - s.right - size * 2.9, y: H - s.bottom - size * 0.75),
            CGPoint(x: W - s.right - size * 2.9, y: H - s.bottom - size * 2.25),
        ]
        for (i, b) in buttons.enumerated() {
            let p = positions[i]
            b.view.frame = CGRect(x: p.x - size / 2, y: p.y - size / 2, width: size, height: size)
            b.view.layer.cornerRadius = size / 2
            b.label.frame = b.view.bounds
            b.view.isHidden = !showControls
        }
    }

    // MARK: touches
    private func buttonAt(_ p: CGPoint) -> Button? {
        for b in buttons where !b.view.isHidden && b.view.frame.insetBy(dx: -8, dy: -8).contains(p) { return b }
        return nil
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        for t in touches {
            let p = t.location(in: self)
            if let b = buttonAt(p) {
                touchRoles[t] = b.id
                b.view.backgroundColor = UIColor(red: 1, green: 0.25, blue: 0.7, alpha: 0.55)
                switch b.id {
                case "enter": input.enterPressed = true
                case "jump": input.jumpPressed = true
                case "punch": input.punchPressed = true
                case "horn": input.hornPressed = true
                case "radio":
                    if let name = GameAudio.shared?.nextStation() { world?.notify("📻 " + name, 2.5) }
                case "run": input.runHeld = true
                case "brake": input.brakeHeld = true
                case "fire": input.fireHeld = true
                case "weapon": input.weaponPressed = true
                case "reload": input.reloadPressed = true
                default: break
                }
            } else if p.x < bounds.width * 0.45 && !touchRoles.values.contains("stick") {
                touchRoles[t] = "stick"
                stickOrigin = p
                updateStick(p)
            } else {
                touchRoles[t] = "look"
            }
        }
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        for t in touches {
            guard let role = touchRoles[t] else { continue }
            let p = t.location(in: self), q = t.previousLocation(in: self)
            if role == "stick" { updateStick(p) }
            else if role == "look" { input.look += V2(Float(p.x - q.x), Float(p.y - q.y)) }
        }
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) { release(touches) }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) { release(touches) }

    private func release(_ touches: Set<UITouch>) {
        for t in touches {
            guard let role = touchRoles.removeValue(forKey: t) else { continue }
            switch role {
            case "stick": input.move = V2(0, 0)
            case "run": input.runHeld = false
            case "brake": input.brakeHeld = false
            case "fire": input.fireHeld = false
            default: break
            }
            if let b = buttons.first(where: { $0.id == role }) { b.view.backgroundColor = UIColor(red: 0.03, green: 0.04, blue: 0.08, alpha: 0.45) }
        }
    }

    private func updateStick(_ p: CGPoint) {
        let R: CGFloat = 55
        var dx = p.x - stickOrigin.x, dy = p.y - stickOrigin.y
        let d = sqrt(dx * dx + dy * dy)
        if d > R { dx *= R / d; dy *= R / d }
        input.move = V2(Float(dx / R), Float(-dy / R))
        stickBase.frame = CGRect(x: stickOrigin.x - R, y: stickOrigin.y - R, width: R * 2, height: R * 2)
        stickKnob.frame = CGRect(x: stickOrigin.x + dx - 26, y: stickOrigin.y + dy - 26, width: 52, height: 52)
    }

    // MARK: menus

    func openMenu(_ spec: MenuSpec) {
        input.move = V2(0, 0); input.fireHeld = false; input.runHeld = false; input.brakeHeld = false
        touchRoles.removeAll()
        menu.isHidden = false
        bringSubviewToFront(menu)
        menu.show(spec)
    }

    func closeMenu() {
        menu.isHidden = true
        layoutButtons(force: true)
    }

    @objc func openPhone() {
        guard let w = world, !w.loading else { return }
        let spec = MenuSpec(title: L("Phone", "الجوال"), subtitle: { [weak w] in
            guard let w = w else { return "" }
            return w.character.name + "  ·  $\(w.cash)"
        }) { [weak self, weak w] in
            guard let self = self, let w = w else { return [] }
            var items: [MenuItem] = []
            for (i, ch) in PlayableCharacter.all.enumerated() where i != w.eco.active {
                items.append(MenuItem(title: L("Switch to ", "بدّل إلى ") + ch.name, detail: L("Character switch", "تبديل الشخصية")) {
                    self.closeMenu()
                    w.requestSwitch(to: i)
                })
            }
            items.append(MenuItem(title: L("Side jobs", "مهام جانبية"), detail: L("Taxi, street race, courier, getaway", "تاكسي، سباق، توصيل، هروب")) {
                self.openMenu(MenuSpec(title: L("Side jobs", "مهام جانبية"), subtitle: { "$\(w.cash)" }) { w.sideJobItems() })
            })
            let props = w.eco.sites.values.flatMap { $0 }.filter { w.eco.owned.contains($0.id) }
            items.append(MenuItem(title: L("Properties", "العقارات") + " (\(props.count))",
                                  detail: props.isEmpty ? L("Buy apartments, garages and businesses on the map", "اشترِ شقق ومواقف ومشاريع من الخريطة") : props.map { $0.name }.joined(separator: " · "), enabled: false) {})
            let weather = w.forceRain == nil ? L("Live", "تلقائي") : (w.forceRain == 0 ? L("Clear", "صافي") : L("Storm", "عاصفة"))
            items.append(MenuItem(title: L("Weather: ", "الطقس: ") + weather, detail: L("Tap to change", "اضغط للتغيير")) {
                if w.forceRain == nil { w.forceRain = 0 } else if w.forceRain == 0 { w.forceRain = 1 } else { w.forceRain = nil }
            })
            items.append(MenuItem(title: L("Skip 3 hours", "قدّم ٣ ساعات"), detail: String(format: "%02d:00", Int(w.hours) % 24)) {
                w.hours = (w.hours + 3).truncatingRemainder(dividingBy: 24)
            })
            items.append(MenuItem(title: L("Language: English", "اللغة: العربية"), detail: L("Tap for Arabic", "اضغط للإنجليزية")) {
                Settings.arabic.toggle()
            })
            items.append(MenuItem(title: L("Frame rate: ", "معدل الإطارات: ") + "\(Settings.fps) FPS", detail: L("30 saves battery · 120 needs ProMotion", "٣٠ يوفّر البطارية · ١٢٠ للشاشات السريعة")) {
                Settings.fps = Settings.fps == 30 ? 60 : (Settings.fps == 60 ? 120 : 30)
            })
            items.append(MenuItem(title: L("Graphics: ", "الرسوم: ") + (Settings.quality == 1 ? L("Quality", "جودة") : L("Performance", "أداء")),
                                  detail: L("Shadows, anti-aliasing, resolution", "الظلال والتنعيم والدقة")) {
                Settings.quality = Settings.quality == 1 ? 0 : 1
            })
            items.append(MenuItem(title: L("Save game", "حفظ اللعبة"), detail: "", enabled: w.missionTitle.isEmpty && w.eco.inside == nil) {
                w.saveGame()
                w.notify(L("Game saved", "تم الحفظ"), 2)
            })
            return items
        }
        openMenu(spec)
    }

    // MARK: refresh (called every frame)
    func refresh(dt: Double) {
        guard let w = world else { return }
        layoutButtons()
        let stickActive = touchRoles.values.contains("stick")
        if !stickActive {
            let s = safe
            stickOrigin = CGPoint(x: s.left + 95, y: bounds.height - s.bottom - 95)
            stickBase.frame = CGRect(x: stickOrigin.x - 55, y: stickOrigin.y - 55, width: 110, height: 110)
            stickKnob.frame = CGRect(x: stickOrigin.x - 26, y: stickOrigin.y - 26, width: 52, height: 52)
        }
        stickBase.layer.cornerRadius = stickBase.bounds.width / 2
        stickKnob.layer.cornerRadius = 26
        stickBase.isHidden = !showControls
        stickKnob.isHidden = !showControls

        let h = Int(w.hours) % 24, m = Int((w.hours - Float(Int(w.hours))) * 60)
        clock.text = String(format: "%02d:%02d", h, m)
        cashL.text = "$\(w.cash)"
        let flash = w.wantedFlashing && Int(CACurrentMediaTime() * 3) % 2 == 0
        let stText = NSMutableAttributedString()
        for i in 0..<5 {
            let on = i < w.wanted
            let col: UIColor = on ? (flash ? UIColor(white: 1, alpha: 0.5) : UIColor(red: 1, green: 0.85, blue: 0.2, alpha: 1)) : UIColor(white: 0.5, alpha: 0.45)
            stText.append(NSAttributedString(string: "★", attributes: [.foregroundColor: col]))
        }
        stars.attributedText = stText
        let me = w.playerPos
        cityL.text = w.city.data.isMiami ? L("MIAMI", "ميامي") : L("NEW YORK", "نيويورك")
        location.text = w.city.data.district(at: me) + " · " + w.city.streetName(at: me)
        let hp = CGFloat(clampf(w.player.health / 100, 0, 1))
        healthBar.frame = CGRect(x: healthBG.frame.minX, y: healthBG.frame.minY, width: healthBG.frame.width * hp, height: healthBG.frame.height)
        let ap = CGFloat(clampf(w.player.armor / 100, 0, 1))
        armorBar.frame = CGRect(x: healthBG.frame.minX, y: healthBG.frame.maxY + 1, width: healthBG.frame.width * ap, height: 3)
        charL.text = w.character.name
        phoneButton.isHidden = !showControls

        let hasMission = !w.missionTitle.isEmpty
        missionBox.isHidden = !hasMission
        missionTitle.text = w.missionTitle
        objective.text = w.objectiveText
        if w.objTimer >= 0 && hasMission {
            let t = Int(ceil(w.objTimer))
            timerL.text = String(format: "%d:%02d", t / 60, t % 60)
            timerL.textColor = w.objTimer < 15 ? .red : UIColor(red: 1, green: 0.85, blue: 0.2, alpha: 1)
        } else { timerL.text = "" }
        notifBox.isHidden = w.notifTime <= 0
        notif.text = w.notifTime > 0 ? w.notification : ""
        if w.bigTime > 0 {
            bigTitle.text = w.bigTitle
            bigTitle.textColor = w.bigColor
            bigSub.text = w.bigSub
            let a = CGFloat(min(1, w.bigTime))
            bigTitle.alpha = a; bigSub.alpha = a
        } else { bigTitle.text = ""; bigSub.text = "" }
        promptL.text = w.prompt
        if let c = w.playerCar {
            speedL.text = "\(Int(c.kmh))"
            speedUnit.isHidden = false
            carName.text = c.spec.name + "  ·  " + (c.gear < 0 ? "R" : (c.gear == 0 ? "N" : "\(c.gear)"))
            carHealthBG.isHidden = false
            let k = CGFloat(clampf(c.health / 100, 0, 1))
            carHealth.frame = CGRect(x: carHealthBG.frame.minX, y: carHealthBG.frame.minY, width: carHealthBG.frame.width * k, height: 5)
            carHealth.backgroundColor = UIColor(red: 1 - k, green: k, blue: 0.2, alpha: 1)
            carHealth.isHidden = false
        } else {
            // on foot: weapon and ammo where the speedometer sits
            speedL.text = w.ammoLabel; speedUnit.isHidden = true; carName.text = w.weaponLabel
            carHealthBG.isHidden = true; carHealth.isHidden = true
        }
        fadeView.alpha = CGFloat(w.fade)

        routeTimer -= dt
        if routeTimer <= 0 {
            routeTimer = 1
            minimap.route = []
            if let t = w.objectiveTarget, w.city.data.contains(t, margin: 50) {
                let g = w.city.graph
                if let a = g.nearestNode(me), let b = g.nearestNode(t) {
                    let nodes = g.route(from: a, to: b, vehicle: w.playerCar != nil)
                    if !nodes.isEmpty { minimap.route = [me] + nodes.map { g.nodes[$0].p } + [t] }
                }
            }
        }
        minimap.setNeedsDisplay()
    }
}
