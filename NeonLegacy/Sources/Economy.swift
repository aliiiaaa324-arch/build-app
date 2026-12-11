import SceneKit
import UIKit

// MARK: - menus (shops, phone)

struct MenuItem {
    var title: String
    var detail: String = ""
    var enabled: Bool = true
    var action: () -> Void
}

struct MenuSpec {
    var title: String
    var subtitle: () -> String
    var items: () -> [MenuItem]
}

// MARK: - playable characters

struct Outfit {
    let en: String, ar: String
    let shirt: UInt32, pants: UInt32
    let price: Int
    var name: String { return L(en, ar) }
}

struct PlayableCharacter {
    let name: String
    let female: Bool
    let skin: UInt32
    let hair: UInt32
    let homeCity: String
    let outfits: [Outfit]

    static let all: [PlayableCharacter] = [
        PlayableCharacter(name: "ETHAN MORRISON", female: false, skin: 0xE0AC69, hair: 0x2B1D14, homeCity: "Miami", outfits: [
            Outfit(en: "Street Black", ar: "أسود الشارع", shirt: 0x2B2B2B, pants: 0x37474F, price: 0),
            Outfit(en: "Grey Hoodie", ar: "هودي رمادي", shirt: 0x757575, pants: 0x263238, price: 250),
            Outfit(en: "Miami Linen", ar: "كتان ميامي", shirt: 0xF2EBDD, pants: 0x9C7B62, price: 380),
            Outfit(en: "Neon Nights", ar: "ليالي النيون", shirt: 0xFF4FA3, pants: 0x1B1B1B, price: 420),
            Outfit(en: "Leather Jacket", ar: "جاكيت جلد", shirt: 0x3E2723, pants: 0x1A1A1A, price: 650),
            Outfit(en: "Navy Suit", ar: "بدلة كحلي", shirt: 0x1A237E, pants: 0x151B54, price: 950),
        ]),
        PlayableCharacter(name: "SOFIA REYES", female: true, skin: 0xC99366, hair: 0x1A120D, homeCity: "NewYork", outfits: [
            Outfit(en: "Denim & White", ar: "جينز وأبيض", shirt: 0xF1F1EE, pants: 0x2F5C9A, price: 0),
            Outfit(en: "Summer", ar: "صيفي", shirt: 0xFFD180, pants: 0xF5F0DC, price: 300),
            Outfit(en: "Teal Sport", ar: "رياضي فيروزي", shirt: 0x1DBFA0, pants: 0x202020, price: 350),
            Outfit(en: "Red Evening", ar: "سهرة أحمر", shirt: 0xB0121B, pants: 0x8E0E16, price: 600),
            Outfit(en: "Black Leather", ar: "جلد أسود", shirt: 0x141414, pants: 0x101010, price: 700),
            Outfit(en: "White Suit", ar: "بدلة بيضاء", shirt: 0xFAFAFA, pants: 0xF0F0F0, price: 950),
        ]),
    ]
}

struct CharSlot: Codable {
    var city: String
    var x: Float = 0
    var z: Float = 0
    var heading: Float = 0
    var placed = false
    var outfit = 0
    var ownedOutfits: [Int] = [0]
    var health: Float = 100
}

// MARK: - shops & properties

enum SiteKind: String, Codable, CaseIterable {
    case gunStore, clothes, pharmacy, autoBody, apartment, parking, business

    var color: UIColor {
        switch self {
        case .gunStore: return UIColor(red: 1, green: 0.35, blue: 0.2, alpha: 1)
        case .clothes: return UIColor(red: 0.9, green: 0.4, blue: 1, alpha: 1)
        case .pharmacy: return UIColor(red: 0.3, green: 1, blue: 0.5, alpha: 1)
        case .autoBody: return UIColor(red: 1, green: 0.8, blue: 0.2, alpha: 1)
        case .apartment: return UIColor(red: 0.3, green: 0.8, blue: 1, alpha: 1)
        case .parking: return UIColor(red: 0.4, green: 0.55, blue: 1, alpha: 1)
        case .business: return UIColor(red: 1, green: 0.55, blue: 0.75, alpha: 1)
        }
    }
    var letter: String {
        switch self {
        case .gunStore: return "G"
        case .clothes: return "C"
        case .pharmacy: return "+"
        case .autoBody: return "R"
        case .apartment: return "H"
        case .parking: return "P"
        case .business: return "$"
        }
    }
    var isProperty: Bool { return self == .apartment || self == .parking || self == .business }
    var enterable: Bool { return self != .autoBody && self != .parking }
}

struct Site {
    let id: String
    let kind: SiteKind
    let name: String
    let price: Int
    let income: Int          // per game hour (business)
    var pos = V2(0, 0)       // door on the sidewalk
    var road = V2(0, 0)      // lane point in front (cars)
    var roadHeading: Float = 0
    var facing: Float = 0    // heading from the road towards the building
}

struct SaveData: Codable {
    var cash: Int
    var hours: Float
    var active: Int
    var slots: [CharSlot]
    var weapons: [Int]
    var mag: [String: Int]
    var reserve: [String: Int]
    var armor: Float
    var props: [String]
    var stored: [String: [UInt32]]   // parking id -> [model, paint]
    var mission: Int
}

/// Economy, characters and interiors state (owned by World, like CombatState).
final class EconomyState {
    var active = 0
    var slots: [CharSlot] = [CharSlot(city: "Miami"), CharSlot(city: "NewYork")]
    var owned: Set<String> = []
    var stored: [String: (CarModel, UInt32)] = [:]
    var sites: [String: [Site]] = [:]
    var markers: [String: SCNNode] = [:]
    var inside: Interior?
    var switching: Float = 0
    var switchTo = 0
    var incomeClock: Float = 0
    var saveTimer: Float = 60
    var loaded = false
}

final class Interior {
    let site: Site
    let node: SCNNode
    let origin: V2
    let half: V2
    var spots: [(p: V2, id: String, label: String)] = []
    var returnPos = V2(0, 0)
    var clerk: Human?
    init(site: Site, node: SCNNode, origin: V2, half: V2) {
        self.site = site; self.node = node; self.origin = origin; self.half = half
    }
}

extension World {
    var character: PlayableCharacter { return PlayableCharacter.all[eco.active] }

    // MARK: sites

    private static let siteNames: [String: [(SiteKind, String, Int, Int)]] = [
        "Miami": [(.gunStore, "Coastline Arms", 0, 0), (.clothes, "Palm Threads", 0, 0), (.pharmacy, "Bayside Pharmacy", 0, 0),
                  (.autoBody, "Neon Auto Body", 0, 0), (.apartment, "Collins Loft", 22000, 0), (.parking, "Biscayne Garage", 9000, 0),
                  (.business, "Sunset Club", 32000, 140)],
        "NewYork": [(.gunStore, "Liberty Arms", 0, 0), (.clothes, "Fifth Avenue Tailors", 0, 0), (.pharmacy, "Midtown Pharmacy", 0, 0),
                    (.autoBody, "Hudson Auto Body", 0, 0), (.apartment, "Chelsea Apartment", 38000, 0), (.parking, "West Side Parking", 14000, 0),
                    (.business, "Times Diner", 46000, 190)],
    ]

    /// Places shops/properties on sidewalks near the spawn, spaced apart (deterministic per city).
    func ensureSites() {
        if eco.sites[cityKey] != nil { return }
        let defs = World.siteNames[cityKey] ?? []
        let g = city.graph
        let spawn = city.data.spawn
        var cands: [(d: Float, p: V2, road: V2, rh: Float, face: Float)] = []
        for e in g.edges where e.length > 45 && e.kind != "motorway" && e.kind != "highway" {
            let a = g.nodes[e.a].p, b = g.nodes[e.b].p
            let m = (a + b) / 2
            for side: Float in [1, -1] {
                let r = rightOf(e.dir) * side
                var p = m + r * (e.width / 2 + 2.2)
                let before = p
                city.colliders.resolve(&p, radius: 0.8)
                if dist2(p, before) > 0.5 { continue }
                if !city.data.contains(p, margin: -30) { continue }
                if city.data.areas.contains(where: { ($0.type == "water" || $0.type == "ocean" || $0.type == "sand" || $0.type == "park") && pointInPolygon(p, $0.pts) }) { continue }
                let road = m + r * (RoadGraph.laneWidth * 0.5)
                let rh = side > 0 ? headingOf(e.dir) : headingOf(e.dir * -1)
                cands.append((dist2(p, spawn), p, road, rh, headingOf(r)))
            }
        }
        cands.sort { $0.d < $1.d }
        var chosen: [Site] = []
        var i = 0
        for c in cands where i < defs.count {
            if c.d < 30 { continue }
            if chosen.contains(where: { dist2($0.pos, c.p) < 110 }) { continue }
            let d = defs[i]
            var s = Site(id: cityKey + "." + d.0.rawValue, kind: d.0, name: d.1, price: d.2, income: d.3)
            s.pos = c.p; s.road = c.road; s.roadHeading = c.rh; s.facing = c.face
            chosen.append(s)
            i += 1
        }
        eco.sites[cityKey] = chosen
        for s in chosen { buildMarker(s) }
    }

    var currentSites: [Site] { return eco.sites[cityKey] ?? [] }

    private func buildMarker(_ s: Site) {
        let n = SCNNode()
        let col = s.kind.color
        let ringM = Mat.emissive(col, intensity: 2)
        ringM.lightingModel = .constant
        ringM.blendMode = .add
        ringM.transparency = 0.8
        let ring = SCNNode(geometry: SCNTorus(ringRadius: s.kind == .autoBody || s.kind == .parking ? 2.6 : 1.1, pipeRadius: 0.06))
        ring.geometry?.firstMaterial = ringM
        ring.position = SCNVector3(0, 0.08, 0)
        n.addChildNode(ring)
        // floating sign
        let img = World.signImage(s.kind.letter, s.name, col)
        let plane = SCNPlane(width: 2.6, height: 0.9)
        let pm = SCNMaterial()
        pm.diffuse.contents = img
        pm.emission.contents = img
        pm.emission.intensity = 1.2
        pm.lightingModel = .constant
        pm.isDoubleSided = true
        plane.firstMaterial = pm
        let sign = SCNNode(geometry: plane)
        sign.position = SCNVector3(0, 3.1, 0)
        let bb = SCNBillboardConstraint()
        bb.freeAxes = .Y
        sign.constraints = [bb]
        n.addChildNode(sign)
        // doorway glow on the facade behind
        let f = dirOf(s.facing)
        let door = SCNNode(geometry: SCNPlane(width: 2.2, height: 2.6))
        let dm = Mat.emissive(UIColor(red: 1, green: 0.9, blue: 0.7, alpha: 1), intensity: 0.9)
        door.geometry?.firstMaterial = dm
        door.position = SCNVector3(f.x * 1.9, 1.3, f.y * 1.9)
        door.eulerAngles.y = -s.facing - Float.pi / 2
        if s.kind.enterable { n.addChildNode(door) }
        n.position = SCNVector3(s.pos.x, 0, s.pos.y)
        n.castsShadow = false
        n.enumerateChildNodes { c, _ in c.castsShadow = false }
        city.root.addChildNode(n)
        eco.markers[s.id] = n
    }

    static func signImage(_ letter: String, _ name: String, _ col: UIColor) -> UIImage {
        let size = CGSize(width: 520, height: 180)
        let r = UIGraphicsImageRenderer(size: size)
        let img = r.image { ctx in
            let c = ctx.cgContext
            c.setFillColor(UIColor(red: 0.03, green: 0.04, blue: 0.08, alpha: 0.85).cgColor)
            let path = UIBezierPath(roundedRect: CGRect(origin: .zero, size: size).insetBy(dx: 6, dy: 6), cornerRadius: 30)
            c.addPath(path.cgPath); c.fillPath()
            c.setStrokeColor(col.cgColor); c.setLineWidth(8)
            c.addPath(path.cgPath); c.strokePath()
            c.setFillColor(col.cgColor)
            c.fillEllipse(in: CGRect(x: 26, y: 30, width: 120, height: 120))
            let la: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 80, weight: .black), .foregroundColor: UIColor.black]
            let ls = (letter as NSString).size(withAttributes: la)
            (letter as NSString).draw(at: CGPoint(x: 86 - ls.width / 2, y: 90 - ls.height / 2), withAttributes: la)
            let na: [NSAttributedString.Key: Any] = [.font: UIFont.systemFont(ofSize: 44, weight: .heavy), .foregroundColor: UIColor.white]
            (name as NSString).draw(in: CGRect(x: 166, y: 36, width: 340, height: 120), withAttributes: na)
        }
        return img.rgba
    }

    // MARK: interaction (called from updatePlayer)

    /// On foot: prompts and ENTER handling near shops/properties. Returns true if it took the prompt.
    func ecoFootInteraction() -> Bool {
        if let inside = eco.inside { return interiorInteraction(inside) }
        guard let s = currentSites.first(where: { dist2($0.pos, player.pos) < ($0.kind == .parking ? 3.2 : 1.8) }) else { return false }
        let own = eco.owned.contains(s.id)
        switch s.kind {
        case .autoBody:
            prompt = L("Drive in to repair or respray", "ادخل بالسيارة للتصليح أو الصبغ")
            return false
        case .parking:
            if !own { prompt = L("ENTER · Buy ", "ركوب · شراء ") + s.name + " $\(s.price)" }
            else if eco.stored[s.id] != nil { prompt = L("ENTER · Take your car", "ركوب · خذ سيارتك") }
            else { prompt = L("Drive a car in to store it", "ادخل بسيارة لتخزينها") ; return false }
        default:
            if s.kind.isProperty && !own { prompt = L("ENTER · Buy ", "ركوب · شراء ") + s.name + " $\(s.price)" }
            else { prompt = L("ENTER · ", "ركوب · ") + s.name }
        }
        if input.consume(&input.enterPressed) {
            if s.kind.isProperty && !own { openPurchase(s) }
            else if s.kind == .parking, let car = eco.stored[s.id] {
                putPlayerInNewCar(car.0, paint: car.1, at: s.road, heading: s.roadHeading)
                eco.stored[s.id] = nil
                saveGame()
            } else if wanted > 0 {
                notify(L("Lose the police first", "تخلّص من الشرطة أولاً"), 2)
            } else {
                enterInterior(s)
            }
        }
        return true
    }

    /// In a car: auto body + parking. Returns true if it consumed ENTER.
    func ecoCarInteraction(_ car: Car) -> Bool {
        guard let s = currentSites.first(where: { ($0.kind == .autoBody || $0.kind == .parking) && dist2($0.pos, car.pos) < 7 }) else { return false }
        guard car.speed < 3 else { prompt = L("Slow down to stop here", "خفّف السرعة للتوقف"); return false }
        if s.kind == .parking {
            guard eco.owned.contains(s.id) else { return false }
            prompt = L("ENTER · Store this car", "ركوب · خزّن السيارة")
            if input.consume(&input.enterPressed) {
                eco.stored[s.id] = (car.model, car.paintHex)
                removeCar(car)
                notify(L("Car stored in ", "تم تخزين السيارة في ") + s.name, 2.5)
                saveGame()
            }
            return true
        }
        prompt = L("ENTER · ", "ركوب · ") + s.name
        if input.consume(&input.enterPressed) { openAutoBody(s, car) }
        return true
    }

    // MARK: menus

    func openPurchase(_ s: Site) {
        let spec = MenuSpec(title: s.name, subtitle: { [unowned self] in "$\(self.cash)" }) { [unowned self] in
            var info: String
            switch s.kind {
            case .apartment: info = L("Safehouse: sleep, save, change clothes", "منزل آمن: نوم، حفظ، تبديل ملابس")
            case .parking: info = L("Store a car and take it out any time", "خزّن سيارة وخذها متى ما تبي")
            default: info = L("Earns $\(s.income) every game hour", "يربح $\(s.income) كل ساعة باللعبة")
            }
            return [MenuItem(title: L("Buy for $", "اشترِ بـ $") + "\(s.price)", detail: info, enabled: self.cash >= s.price) {
                self.cash -= s.price
                self.eco.owned.insert(s.id)
                self.showBig(L("PROPERTY PURCHASED", "تم شراء العقار"), s.name, UIColor(red: 0.35, green: 1, blue: 0.5, alpha: 1), 4)
                GameAudio.shared?.cashRegister()
                self.saveGame()
                self.onMenu?(nil)
            }]
        }
        onMenu?(spec)
    }

    private func openAutoBody(_ s: Site, _ car: Car) {
        let paints: [(String, String, UInt32)] = [("Midnight Black", "أسود", 0x0B0B0E), ("Pearl White", "أبيض لؤلؤي", 0xF4F4F0), ("Racing Red", "أحمر سباق", 0xB3121B),
                                                  ("Ocean Blue", "أزرق محيط", 0x1253A8), ("Neon Pink", "وردي نيون", 0xF03C96), ("Lime", "ليموني", 0x7CC83A),
                                                  ("Sunset Orange", "برتقالي", 0xF06A1C), ("Gunmetal", "رمادي معدني", 0x4A5058), ("Gold", "ذهبي", 0xC9A23A)]
        let spec = MenuSpec(title: s.name, subtitle: { [unowned self] in "$\(self.cash)  ·  " + L("Condition ", "الحالة ") + "\(Int(car.health))%" }) { [unowned self] in
            let fee = 150 + Int((100 - car.health) * 4)
            var items = [MenuItem(title: L("Repair", "تصليح") + "  $\(fee)", detail: L("Engine, body and tyres", "المحرك والهيكل والكفرات"),
                                  enabled: car.health < 99.5 && self.cash >= fee) {
                self.cash -= fee
                car.repair()
                if self.wanted > 0 { self.clearWanted(); self.notify(L("New paint, the police lost you", "الشرطة ضيّعتك"), 2) }
                GameAudio.shared?.cashRegister()
            }]
            for p in paints {
                items.append(MenuItem(title: L(p.0, p.1) + "  $250", detail: L("Respray", "صبغ"), enabled: self.cash >= 250 && car.paintHex != p.2) {
                    self.cash -= 250
                    car.repaint(p.2)
                    if self.wanted > 0 { self.clearWanted() }
                    GameAudio.shared?.cashRegister()
                })
            }
            return items
        }
        onMenu?(spec)
    }

    private func openShop(_ s: Site) {
        switch s.kind {
        case .gunStore:
            onMenu?(MenuSpec(title: s.name, subtitle: { [unowned self] in "$\(self.cash)" }) { [unowned self] in
                var items: [MenuItem] = []
                for w in Weapon.allCases where w != .fists {
                    if !self.combat.owned.contains(w) {
                        items.append(MenuItem(title: w.name + "  $\(w.price)", detail: w.isGun ? L("Includes \(w.boxAmmo) rounds", "مع \(w.boxAmmo) طلقة") : L("Melee", "قتال قريب"),
                                              enabled: self.cash >= w.price) {
                            self.cash -= w.price
                            self.combat.give(w)
                            self.selectWeapon(w)
                            GameAudio.shared?.cashRegister()
                        })
                    } else if w.isGun {
                        items.append(MenuItem(title: L("Ammo · ", "ذخيرة · ") + w.name + "  $\(w.ammoPrice)", detail: "+\(w.boxAmmo)  (\(self.combat.reserve[w] ?? 0))",
                                              enabled: self.cash >= w.ammoPrice) {
                            self.cash -= w.ammoPrice
                            self.combat.reserve[w, default: 0] += w.boxAmmo
                            GameAudio.shared?.reloadClick()
                        })
                    }
                }
                items.append(MenuItem(title: L("Body Armor  $600", "درع واقٍ  $600"), detail: L("Absorbs bullets", "يمتص الرصاص"),
                                      enabled: self.cash >= 600 && self.player.armor < 99) {
                    self.cash -= 600; self.player.armor = 100
                    GameAudio.shared?.cashRegister()
                })
                return items
            })
        case .clothes:
            onMenu?(MenuSpec(title: s.name, subtitle: { [unowned self] in self.character.name + "  ·  $\(self.cash)" }) { [unowned self] in
                self.outfitItems(shop: true)
            })
        case .pharmacy:
            onMenu?(MenuSpec(title: s.name, subtitle: { [unowned self] in "$\(self.cash)  ·  " + L("Health ", "الصحة ") + "\(Int(self.player.health))" }) { [unowned self] in
                [MenuItem(title: L("First Aid Kit  $120", "إسعافات أولية  $120"), detail: L("Full health", "صحة كاملة"),
                          enabled: self.cash >= 120 && self.player.health < 100) {
                    self.cash -= 120; self.player.health = 100
                 },
                 MenuItem(title: L("Energy Drink  $15", "مشروب طاقة  $15"), detail: "+25", enabled: self.cash >= 15 && self.player.health < 100) {
                    self.cash -= 15; self.player.health = min(100, self.player.health + 25)
                 }]
            })
        case .business:
            onMenu?(MenuSpec(title: s.name, subtitle: { [unowned self] in "$\(self.cash)" }) { [unowned self] in
                [MenuItem(title: L("Business is running", "المشروع شغّال"), detail: L("+$\(s.income) every game hour, paid automatically", "+$\(s.income) كل ساعة باللعبة تلقائياً"), enabled: false) {}]
            })
        default: break
        }
    }

    func outfitItems(shop: Bool) -> [MenuItem] {
        let ch = character
        var items: [MenuItem] = []
        for (i, o) in ch.outfits.enumerated() {
            let owned = eco.slots[eco.active].ownedOutfits.contains(i)
            let wearing = eco.slots[eco.active].outfit == i
            if !shop && !owned { continue }
            let title = o.name + (owned ? "" : "  $\(o.price)")
            items.append(MenuItem(title: title, detail: wearing ? L("Wearing", "تلبسه الآن") : (owned ? L("Owned", "تملكه") : ""),
                                  enabled: !wearing && (owned || cash >= o.price)) { [unowned self] in
                if !owned { self.cash -= o.price; self.eco.slots[self.eco.active].ownedOutfits.append(i); GameAudio.shared?.cashRegister() }
                self.eco.slots[self.eco.active].outfit = i
                self.applyCharacterLook()
            })
        }
        return items
    }

    func applyCharacterLook() {
        let ch = character
        let o = ch.outfits[min(eco.slots[eco.active].outfit, ch.outfits.count - 1)]
        player.applyLook(skin: ch.skin, hair: ch.hair, shirt: o.shirt, pants: o.pants, female: ch.female)
    }

    // MARK: interiors

    private func enterInterior(_ s: Site) {
        let idx = SiteKind.allCases.firstIndex(of: s.kind) ?? 0
        let origin = V2(8000 + Float(idx) * 60, 8000 + (cityKey == "Miami" ? 0 : 60))
        let inter = InteriorBuilder.build(s, origin: origin)
        inter.returnPos = s.pos - dirOf(s.facing) * 1.2
        scene.rootNode.addChildNode(inter.node)
        eco.inside = inter
        setOutdoorHidden(true)
        player.place(origin + V2(-inter.half.x + 1.4, 0), heading: 0)
        player.vel = V2(0, 0)
        camYaw = 0
        if s.kind == .gunStore || s.kind == .clothes || s.kind == .pharmacy || s.kind == .business {
            let clerk = Human(role: .civilian, seed: UInt64(s.id.count * 977 + idx), miami: cityKey == "Miami")
            clerk.place(origin + V2(inter.half.x - 1.3, 0), heading: Float.pi)
            clerk.state = .idle
            scene.rootNode.addChildNode(clerk.node)
            inter.clerk = clerk
        }
    }

    func exitInterior() {
        guard let inter = eco.inside else { return }
        inter.node.removeFromParentNode()
        inter.clerk?.node.removeFromParentNode()
        eco.inside = nil
        setOutdoorHidden(false)
        player.place(inter.returnPos, heading: inter.site.facing + Float.pi)
        camYaw = inter.site.facing + Float.pi
    }

    private func interiorInteraction(_ inter: Interior) -> Bool {
        guard let spot = inter.spots.first(where: { dist2($0.p, player.pos) < 1.4 }) else { return true }
        prompt = L("ENTER · ", "ركوب · ") + spot.label
        if input.consume(&input.enterPressed) {
            switch spot.id {
            case "exit": exitInterior()
            case "shop": openShop(inter.site)
            case "sleep": sleep()
            case "wardrobe":
                onMenu?(MenuSpec(title: L("Wardrobe", "الدولاب"), subtitle: { [unowned self] in self.character.name }) { [unowned self] in self.outfitItems(shop: false) })
            default: break
            }
        }
        return true
    }

    private func sleep() {
        fade = 1
        hours = (hours + 8).truncatingRemainder(dividingBy: 24)
        player.health = 100
        saveGame()
        showBig(L("GAME SAVED", "تم الحفظ"), L("You slept 8 hours", "نمت ٨ ساعات"), UIColor(red: 0.3, green: 0.8, blue: 1, alpha: 1), 3)
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.8) { [weak self] in self?.fade = 0 }
    }

    /// Keeps the player inside the room walls.
    func clampToInterior() {
        guard let inter = eco.inside else { return }
        let lo = inter.origin - inter.half + V2(0.35, 0.35), hi = inter.origin + inter.half - V2(0.35, 0.35)
        player.pos = V2(clampf(player.pos.x, lo.x, hi.x), clampf(player.pos.y, lo.y, hi.y))
    }

    // MARK: character switching

    func requestSwitch(to idx: Int) {
        guard idx != eco.active, eco.switching <= 0 else { return }
        if !missionTitle.isEmpty { notify(L("Can't switch during a mission", "ما تقدر تبدّل أثناء المهمة"), 2.5); return }
        if wanted > 0 { notify(L("Lose the police first", "تخلّص من الشرطة أولاً"), 2.5); return }
        if respawnTimer >= 0 { return }
        eco.switchTo = idx
        eco.switching = 1.6
    }

    /// Fade-out, swap, fade-in. Called every frame.
    func updateEconomy(_ dt: Float) {
        if eco.switching > 0 {
            let before = eco.switching
            eco.switching -= dt
            fade = eco.switching > 0.8 ? clampf((1.6 - eco.switching) / 0.8, 0, 1) : clampf(eco.switching / 0.8, 0, 1)
            if before > 0.8 && eco.switching <= 0.8 { performSwitch() }
            if eco.switching <= 0 { fade = 0 }
        }
        // business income every game hour
        eco.incomeClock += dt * timeScale / 3600
        if eco.incomeClock >= 1 {
            eco.incomeClock -= 1
            var total = 0
            for (_, list) in eco.sites { for s in list where s.kind == .business && eco.owned.contains(s.id) { total += s.income } }
            if total > 0 { cash += total; notify(L("Business income +$", "دخل المشاريع +$") + "\(total)", 2) }
        }
        eco.saveTimer -= dt
        if eco.saveTimer <= 0 { eco.saveTimer = 60; if eco.loaded && missionTitle.isEmpty && respawnTimer < 0 { saveGame() } }
        if let c = eco.inside?.clerk { c.sync(dt) }
    }

    private func performSwitch() {
        if eco.inside != nil { exitInterior() }
        if playerCar != nil { exitCar() }
        storeSlot()
        eco.active = eco.switchTo
        let slot = eco.slots[eco.active]
        let ch = character
        if slot.city != cityKey { loadCity(slot.city, at: nil) }
        if slot.placed {
            var p = V2(slot.x, slot.z)
            city.colliders.resolve(&p, radius: 0.5)
            placePlayerOnFoot(p, heading: slot.heading)
        } else {
            placePlayerOnFoot(city.data.spawn, heading: 0)
        }
        player.health = slot.health
        applyCharacterLook()
        showBig(ch.name, city.isMiami ? "Miami" : "New York", UIColor(red: 1, green: 0.3, blue: 0.75, alpha: 1), 3)
    }

    func storeSlot() {
        eco.slots[eco.active].city = cityKey
        eco.slots[eco.active].x = player.pos.x
        eco.slots[eco.active].z = player.pos.y
        eco.slots[eco.active].heading = player.heading
        eco.slots[eco.active].placed = true
        eco.slots[eco.active].health = player.health
    }

    // MARK: save / load

    func saveGame() {
        if eco.inside == nil && playerCar == nil { storeSlot() }
        var mags: [String: Int] = [:], res: [String: Int] = [:]
        for (w, v) in combat.mag { mags["\(w.rawValue)"] = v }
        for (w, v) in combat.reserve { res["\(w.rawValue)"] = v }
        var st: [String: [UInt32]] = [:]
        for (k, v) in eco.stored { st[k] = [UInt32(v.0.rawValue), v.1] }
        let d = SaveData(cash: cash, hours: hours, active: eco.active, slots: eco.slots, weapons: combat.owned.map { $0.rawValue },
                         mag: mags, reserve: res, armor: player.armor, props: Array(eco.owned), stored: st, mission: storyProgress)
        if let data = try? JSONEncoder().encode(d) { UserDefaults.standard.set(data, forKey: "save_v1") }
    }

    /// Restores the saved game (after the intro). Without a save: Ethan in Miami.
    func loadGame() {
        eco.loaded = true
        guard let data = UserDefaults.standard.data(forKey: "save_v1"), let d = try? JSONDecoder().decode(SaveData.self, from: data) else {
            eco.active = 0
            applyCharacterLook()
            return
        }
        cash = d.cash
        hours = d.hours
        eco.active = min(d.active, PlayableCharacter.all.count - 1)
        if d.slots.count == PlayableCharacter.all.count { eco.slots = d.slots }
        combat.owned = Set(d.weapons.compactMap { Weapon(rawValue: $0) })
        combat.owned.insert(.fists)
        combat.mag = [:]; combat.reserve = [:]
        for (k, v) in d.mag { if let i = Int(k), let w = Weapon(rawValue: i) { combat.mag[w] = v } }
        for (k, v) in d.reserve { if let i = Int(k), let w = Weapon(rawValue: i) { combat.reserve[w] = v } }
        player.armor = d.armor
        eco.owned = Set(d.props)
        eco.stored = [:]
        for (k, v) in d.stored where v.count == 2 { if let m = CarModel(rawValue: Int(v[0])) { eco.stored[k] = (m, v[1]) } }
        restoreStory(d.mission)
        let slot = eco.slots[eco.active]
        if slot.city != cityKey { loadCity(slot.city, at: nil) }
        if slot.placed {
            var p = V2(slot.x, slot.z)
            city.colliders.resolve(&p, radius: 0.5)
            placePlayerOnFoot(p, heading: slot.heading)
        }
        player.health = max(30, slot.health)
        applyCharacterLook()
        notify(L("Welcome back, ", "أهلاً بعودتك يا ") + character.name, 3)
    }
}

// MARK: - interior geometry

enum InteriorBuilder {
    static func build(_ s: Site, origin: V2) -> Interior {
        let root = SCNNode()
        root.position = SCNVector3(origin.x, 0, origin.y)
        let apartment = s.kind == .apartment
        let half = apartment ? V2(7, 5) : V2(6, 4.5)
        let H: Float = 3.6
        let inter = Interior(site: s, node: root, origin: origin, half: half)

        let floorCol: UIColor, wallCol: UIColor
        switch s.kind {
        case .gunStore: floorCol = UIColor(hex: 0x3B3F44); wallCol = UIColor(hex: 0x6B6258)
        case .clothes: floorCol = UIColor(hex: 0xD9D2C5); wallCol = UIColor(hex: 0xF2EEE8)
        case .pharmacy: floorCol = UIColor(hex: 0xE6E9EB); wallCol = UIColor(hex: 0xF7F9FA)
        case .business: floorCol = UIColor(hex: 0x2A1F2E); wallCol = UIColor(hex: 0x3A2440)
        default: floorCol = UIColor(hex: 0x8A6440); wallCol = UIColor(hex: 0xE9E4DA)
        }
        let floorM = Mat.pbr(floorCol, rough: s.kind == .pharmacy ? 0.25 : 0.45)
        let wallM = Mat.pbr(wallCol, rough: 0.85)
        func box(_ c: V3, _ size: V3, _ m: SCNMaterial, parent: SCNNode? = nil) {
            let n = SCNNode(geometry: SCNBox(width: CGFloat(size.x), height: CGFloat(size.y), length: CGFloat(size.z), chamferRadius: 0.01))
            n.geometry?.materials = [m]
            n.position = SCNVector3(c.x, c.y, c.z)
            (parent ?? root).addChildNode(n)
        }
        box(V3(0, -0.05, 0), V3(half.x * 2, 0.1, half.y * 2), floorM)
        box(V3(0, H + 0.05, 0), V3(half.x * 2, 0.1, half.y * 2), Mat.pbr(UIColor(white: 0.92, alpha: 1), rough: 0.9))
        box(V3(-half.x, H / 2, 0), V3(0.1, H, half.y * 2), wallM)
        box(V3(half.x, H / 2, 0), V3(0.1, H, half.y * 2), wallM)
        box(V3(0, H / 2, -half.y), V3(half.x * 2, H, 0.1), wallM)
        box(V3(0, H / 2, half.y), V3(half.x * 2, H, 0.1), wallM)
        let trim = Mat.pbr(UIColor(white: 0.15, alpha: 1), rough: 0.5)
        box(V3(0, 0.06, -half.y + 0.06), V3(half.x * 2, 0.12, 0.03), trim)
        box(V3(0, 0.06, half.y - 0.06), V3(half.x * 2, 0.12, 0.03), trim)
        // ceiling light panels + lights
        let panelM = Mat.emissive(UIColor(red: 1, green: 0.96, blue: 0.88, alpha: 1), intensity: 0.8)
        for x in stride(from: -half.x + 2, through: half.x - 2, by: 3.5) {
            box(V3(x, H - 0.02, 0), V3(1.2, 0.03, 0.6), panelM)
        }
        for x in [-half.x * 0.5, half.x * 0.5] {
            let l = SCNLight()
            // downlights: no hot spot on the ceiling, soft pool on the floor
            l.type = .spot
            l.spotInnerAngle = 70
            l.spotOuterAngle = 150
            l.intensity = 1500
            l.color = s.kind == .business ? UIColor(red: 1, green: 0.55, blue: 0.85, alpha: 1) : UIColor(red: 1, green: 0.93, blue: 0.82, alpha: 1)
            l.attenuationStartDistance = 2
            l.attenuationEndDistance = 16
            l.castsShadow = false
            let n = SCNNode(); n.light = l
            n.position = SCNVector3(x, H - 0.1, 0)
            n.eulerAngles.x = -Float.pi / 2
            root.addChildNode(n)
        }
        // door (exit)
        let doorM = Mat.emissive(UIColor(red: 1, green: 0.95, blue: 0.85, alpha: 1), intensity: 1.4)
        box(V3(-half.x + 0.07, 1.25, 0), V3(0.04, 2.5, 1.6), doorM)
        inter.spots.append((origin + V2(-half.x + 0.8, 0), "exit", L("Exit", "خروج")))

        let wood = Mat.pbr(UIColor(hex: 0x5A3B24), rough: 0.5)
        let dark = Mat.pbr(UIColor(white: 0.07, alpha: 1), rough: 0.4, metal: 0.6)
        let glass = Mat.pbr(UIColor(red: 0.7, green: 0.85, blue: 0.9, alpha: 1), rough: 0.05, metal: 0.2)
        glass.transparency = 0.35
        var rng = RNG(UInt64(s.id.count * 131 + 7))
        let content = SCNNode()
        root.addChildNode(content)
        switch s.kind {
        case .gunStore:
            box(V3(half.x - 2.2, 0.5, 0), V3(0.7, 1.0, half.y * 1.4), wood, parent: content)
            box(V3(half.x - 2.2, 1.02, 0), V3(0.72, 0.04, half.y * 1.4), glass, parent: content)
            box(V3(half.x - 0.12, 1.9, 0), V3(0.06, 2.2, half.y * 1.6), Mat.pbr(UIColor(hex: 0x4A3B2A), rough: 0.9), parent: content)
            for row in 0..<4 {
                for k in 0..<5 {
                    let len = Float([0.5, 0.9, 1.1, 0.7][row])
                    box(V3(half.x - 0.2, 1.1 + Float(row) * 0.45, -half.y * 0.6 + Float(k) * half.y * 0.3), V3(0.05, 0.1, len), dark, parent: content)
                }
            }
            inter.spots.append((origin + V2(half.x - 3, 0), "shop", L("Buy weapons", "شراء أسلحة")))
        case .clothes:
            let chrome = Mat.pbr(UIColor(white: 0.85, alpha: 1), rough: 0.15, metal: 1)
            for rz in [-half.y * 0.55, half.y * 0.55] {
                box(V3(0, 1.6, rz), V3(half.x * 1.2, 0.03, 0.03), chrome, parent: content)
                for k in 0..<12 {
                    let col = UIColor(hue: CGFloat(rng.float()), saturation: CGFloat(rng.range(0.2, 0.8)), brightness: CGFloat(rng.range(0.3, 0.95)), alpha: 1)
                    box(V3(-half.x * 0.55 + Float(k) * half.x * 0.1, 1.15, rz), V3(0.05, 0.8, 0.5), Mat.pbr(col, rough: 0.9), parent: content)
                }
            }
            let mirror = Mat.pbr(UIColor(white: 0.9, alpha: 1), rough: 0.02, metal: 1)
            box(V3(half.x - 0.08, 1.4, -half.y * 0.6), V3(0.03, 2, 1), mirror, parent: content)
            box(V3(half.x - 1.6, 0.5, 0.8), V3(0.6, 1.0, 1.6), wood, parent: content)
            inter.spots.append((origin + V2(half.x - 2.4, 0.8), "shop", L("Try on clothes", "جرّب الملابس")))
        case .pharmacy:
            for sz in [-half.y + 0.4, half.y - 0.4, -1.2, 1.2] {
                box(V3(-0.5, 0.9, sz), V3(half.x * 1.1, 1.8, 0.4), Mat.pbr(UIColor(white: 0.95, alpha: 1), rough: 0.6), parent: content)
                for k in 0..<14 {
                    for lv in 0..<3 {
                        let col = UIColor(hue: CGFloat(rng.float()), saturation: 0.6, brightness: 0.9, alpha: 1)
                        box(V3(-half.x * 0.55 + Float(k) * half.x * 0.08, 0.45 + Float(lv) * 0.55, sz + (sz < 0 ? 0.22 : -0.22)), V3(0.12, 0.22, 0.08), Mat.pbr(col, rough: 0.5), parent: content)
                    }
                }
            }
            box(V3(half.x - 1.4, 0.5, 0), V3(0.6, 1.0, 2.4), Mat.pbr(UIColor(hex: 0x2E7D32), rough: 0.5), parent: content)
            inter.spots.append((origin + V2(half.x - 2.2, 0), "shop", L("Pharmacy counter", "كاونتر الصيدلية")))
        case .business:
            let neon = Mat.emissive(UIColor(red: 1, green: 0.25, blue: 0.7, alpha: 1), intensity: 3)
            box(V3(half.x - 1.6, 0.55, 0), V3(0.7, 1.1, half.y * 1.5), Mat.pbr(UIColor(hex: 0x1C1C22), rough: 0.2, metal: 0.4), parent: content)
            box(V3(half.x - 1.6, 1.12, 0), V3(0.74, 0.05, half.y * 1.5), neon, parent: content)
            box(V3(0, H - 0.3, -half.y + 0.06), V3(half.x * 1.8, 0.06, 0.03), neon, parent: content)
            for k in 0..<5 {
                box(V3(half.x - 2.5, 0.38, -half.y * 0.6 + Float(k) * half.y * 0.3), V3(0.35, 0.76, 0.35), Mat.pbr(UIColor(hex: 0xA01A5C), rough: 0.6), parent: content)
            }
            inter.spots.append((origin + V2(half.x - 2.8, 0), "shop", L("Office", "المكتب")))
        case .apartment:
            // bed
            box(V3(half.x - 1.3, 0.25, -half.y + 1.3), V3(2.1, 0.5, 1.7), wood, parent: content)
            box(V3(half.x - 1.3, 0.56, -half.y + 1.3), V3(2.0, 0.14, 1.6), Mat.pbr(UIColor(white: 0.95, alpha: 1), rough: 0.95), parent: content)
            box(V3(half.x - 0.45, 0.72, -half.y + 1.3), V3(0.3, 0.18, 1.4), Mat.pbr(UIColor(hex: 0x90A4AE), rough: 0.95), parent: content)
            inter.spots.append((origin + V2(half.x - 2.7, -half.y + 1.3), "sleep", L("Sleep & save", "نوم وحفظ")))
            // sofa + rug + TV
            box(V3(-1, 0.3, half.y - 0.9), V3(2.4, 0.6, 0.9), Mat.pbr(UIColor(hex: 0x37474F), rough: 0.95), parent: content)
            box(V3(-1, 0.7, half.y - 0.5), V3(2.4, 0.6, 0.2), Mat.pbr(UIColor(hex: 0x37474F), rough: 0.95), parent: content)
            box(V3(-1, 0.01, half.y - 2.4), V3(3, 0.02, 2), Mat.pbr(UIColor(hex: 0x8D6E63), rough: 1), parent: content)
            box(V3(-1, 1.4, -half.y + 0.08), V3(1.8, 1.0, 0.05), Mat.emissive(UIColor(red: 0.3, green: 0.6, blue: 1, alpha: 1), intensity: 1.5), parent: content)
            // kitchen counter
            box(V3(-half.x + 2.5, 0.45, -half.y + 0.4), V3(2.6, 0.9, 0.6), Mat.pbr(UIColor(white: 0.9, alpha: 1), rough: 0.2), parent: content)
            // wardrobe
            box(V3(half.x - 0.35, 1.1, half.y - 1.4), V3(0.6, 2.2, 1.8), wood, parent: content)
            inter.spots.append((origin + V2(half.x - 1.3, half.y - 1.4), "wardrobe", L("Wardrobe", "الدولاب")))
            // city window
            box(V3(0, 1.8, half.y - 0.06), V3(4, 1.6, 0.03), Mat.emissive(UIColor(red: 0.95, green: 0.6, blue: 0.4, alpha: 1), intensity: 1.2))
        default: break
        }
        // merge the static props into one draw-friendly node
        let flat = content.flattenedClone()
        content.removeFromParentNode()
        root.addChildNode(flat)
        // glowing spot rings
        for sp in inter.spots {
            let ring = SCNNode(geometry: SCNTorus(ringRadius: 0.5, pipeRadius: 0.03))
            let m = Mat.emissive(UIColor(red: 1, green: 0.85, blue: 0.2, alpha: 1), intensity: 2)
            m.lightingModel = .constant
            ring.geometry?.firstMaterial = m
            ring.position = SCNVector3(sp.p.x - origin.x, 0.04, sp.p.y - origin.y)
            root.addChildNode(ring)
        }
        return inter
    }
}

// MARK: - side jobs

extension World {
    /// A road junction at a distance band from `p` (for job destinations).
    private func jobPoint(from p: V2, _ lo: Float, _ hi: Float) -> V2? {
        let nodes = city.graph.nodes
        var picks: [V2] = []
        for n in nodes {
            let d = dist2(n.p, p)
            if d > lo && d < hi && city.data.contains(n.p, margin: -40) { picks.append(n.p) }
        }
        guard !picks.isEmpty else { return nil }
        return picks[rng.int(picks.count)]
    }

    private func obj(_ t: ObjectiveType, _ en: String, _ ar: String, _ p: V2 = V2(0, 0), r: Float = 8, time: Float = 0, wanted: Int = 0) -> Objective {
        return Objective(type: t, text: L(en, ar), city: cityKey, target: p, radius: r, timeLimit: time, setWanted: wanted, duration: 0)
    }

    func sideJobItems() -> [MenuItem] {
        let busy = objectiveIndex >= 0
        let me = playerPos
        var items: [MenuItem] = []
        // taxi fare
        items.append(MenuItem(title: L("Taxi fare", "توصيلة تاكسي"), detail: L("Pick up a passenger and beat the clock · $300+", "وصّل راكب قبل انتهاء الوقت · $300+"), enabled: !busy) { [unowned self] in
            guard let a = self.jobPoint(from: me, 80, 260), let b = self.jobPoint(from: a, 400, 900) else { return }
            let d = dist2(a, b)
            var o: [Objective] = []
            if self.playerCar == nil { o.append(self.obj(.enterVehicle, "Get a car", "اركب سيارة")) }
            o.append(self.obj(.driveTo, "Pick up the passenger", "خذ الراكب", a, r: 9))
            o.append(self.obj(.driveTo, "Drive the passenger to the destination", "وصّل الراكب إلى وجهته", b, r: 10, time: d / 9 + 30))
            self.onMenu?(nil)
            self.startSideJob(Mission(title: L("Taxi Fare", "توصيلة تاكسي"), intro: L("A customer is waiting.", "زبون ينتظرك."), outro: L("Good tip!", "بقشيش ممتاز!"), reward: 300 + Int(d * 0.6), objectives: o))
        })
        // street race: four checkpoints
        items.append(MenuItem(title: L("Street race", "سباق شوارع"), detail: L("Four checkpoints against the clock · $1,500", "أربع نقاط ضد الوقت · $1,500"), enabled: !busy) { [unowned self] in
            var o: [Objective] = []
            if self.playerCar == nil { o.append(self.obj(.enterVehicle, "Get a fast car", "اركب سيارة سريعة")) }
            var p = me
            for k in 1...4 {
                guard let q = self.jobPoint(from: p, 180, 320) else { break }
                o.append(self.obj(.driveTo, "Checkpoint \(k) of 4", "النقطة \(k) من ٤", q, r: 11, time: dist2(p, q) / 13 + 12))
                p = q
            }
            self.onMenu?(nil)
            self.startSideJob(Mission(title: L("Street Race", "سباق شوارع"), intro: L("Hit every checkpoint before time runs out.", "مرّ بكل النقاط قبل انتهاء الوقت."), outro: L("You won the race!", "فزت بالسباق!"), reward: 1500, objectives: o))
        })
        // courier delivery on foot or by car
        items.append(MenuItem(title: L("Courier delivery", "توصيل طرد"), detail: L("Collect a package and deliver it · $600", "استلم طرد ووصّله · $600"), enabled: !busy) { [unowned self] in
            guard let a = self.jobPoint(from: me, 60, 200), let b = self.jobPoint(from: a, 300, 600) else { return }
            let o = [self.obj(.goTo, "Collect the package", "استلم الطرد", a, r: 7),
                     self.obj(.goTo, "Deliver the package", "سلّم الطرد", b, r: 7, time: dist2(a, b) / 7 + 40)]
            self.onMenu?(nil)
            self.startSideJob(Mission(title: L("Courier", "مندوب توصيل"), intro: L("Fragile. Fast. No questions.", "قابل للكسر. بسرعة. بدون أسئلة."), outro: L("Package delivered.", "تم التسليم."), reward: 600, objectives: o))
        })
        // getaway: lose a 3-star chase
        items.append(MenuItem(title: L("Getaway driver", "سائق الهروب"), detail: L("Pick up a crew and lose the police · $2,500", "خذ العصابة واهرب من الشرطة · $2,500"), enabled: !busy) { [unowned self] in
            guard let a = self.jobPoint(from: me, 120, 300) else { return }
            var o: [Objective] = []
            if self.playerCar == nil { o.append(self.obj(.enterVehicle, "Get a car", "اركب سيارة")) }
            o.append(self.obj(.driveTo, "Pick up the crew outside the bank", "خذ العصابة من عند البنك", a, r: 9))
            o.append(self.obj(.loseWanted, "The alarm went off! Lose the police", "انطلق الإنذار! اهرب من الشرطة", wanted: 3))
            self.onMenu?(nil)
            self.startSideJob(Mission(title: L("Getaway", "الهروب"), intro: L("In and out. Don't get caught.", "ادخل واطلع. لا ينمسك عليك شي."), outro: L("Clean getaway.", "هروب نظيف."), reward: 2500, objectives: o))
        })
        if busy {
            items.append(MenuItem(title: L("Cancel current job", "إلغاء المهمة الحالية"), detail: missionTitle, enabled: sideJob != nil) { [unowned self] in
                self.cancelSideJob()
                self.onMenu?(nil)
            })
        }
        return items
    }
}
