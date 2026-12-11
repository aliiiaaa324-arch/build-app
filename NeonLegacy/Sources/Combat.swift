import SceneKit
import UIKit

enum Weapon: Int, CaseIterable {
    case fists, bat, pistol, smg, shotgun, rifle

    var name: String {
        switch self {
        case .fists: return L("Fists", "قبضة")
        case .bat: return L("Baseball Bat", "مضرب")
        case .pistol: return L("Pistol", "مسدس")
        case .smg: return L("SMG", "رشاش صغير")
        case .shotgun: return L("Pump Shotgun", "شوزن")
        case .rifle: return L("Carbine Rifle", "بندقية")
        }
    }
    var isGun: Bool { return self != .fists && self != .bat }
    var damage: Float { switch self { case .fists: return 34; case .bat: return 62; case .pistol: return 38; case .smg: return 22; case .shotgun: return 16; case .rifle: return 55 } }
    /// seconds between shots / swings
    var interval: Float { switch self { case .fists: return 0.35; case .bat: return 0.6; case .pistol: return 0.32; case .smg: return 0.085; case .shotgun: return 0.85; case .rifle: return 0.16 } }
    var range: Float { switch self { case .fists: return 1.6; case .bat: return 2.1; case .pistol: return 45; case .smg: return 40; case .shotgun: return 26; case .rifle: return 90 } }
    var spread: Float { switch self { case .shotgun: return 0.1; case .pistol: return 0.02; case .smg: return 0.05; case .rifle: return 0.015; default: return 0 } }
    var pellets: Int { return self == .shotgun ? 8 : 1 }
    var magSize: Int { switch self { case .pistol: return 12; case .smg: return 30; case .shotgun: return 8; case .rifle: return 30; default: return 0 } }
    var reloadTime: Float { switch self { case .pistol: return 1.25; case .smg: return 1.9; case .shotgun: return 2.6; case .rifle: return 2.2; default: return 0 } }
    /// spare ammo given with the weapon / bought per box
    var boxAmmo: Int { switch self { case .pistol: return 48; case .smg: return 120; case .shotgun: return 24; case .rifle: return 90; default: return 0 } }
    var price: Int { switch self { case .bat: return 150; case .pistol: return 450; case .smg: return 1800; case .shotgun: return 2400; case .rifle: return 3900; default: return 0 } }
    var ammoPrice: Int { switch self { case .pistol: return 90; case .smg: return 160; case .shotgun: return 140; case .rifle: return 220; default: return 0 } }
    /// camera kick per shot
    var kick: Float { switch self { case .pistol: return 0.5; case .smg: return 0.22; case .shotgun: return 1.2; case .rifle: return 0.38; default: return 0 } }
    var pose: Int { switch self { case .fists: return 0; case .bat: return 5; case .pistol: return 1; case .smg: return 2; case .shotgun: return 4; case .rifle: return 3 } }
}

/// Combat state kept on the world (extensions cannot add stored properties).
final class CombatState {
    var weapon: Weapon = .pistol
    var owned: Set<Weapon> = [.fists, .pistol]
    var mag: [Weapon: Int] = [.pistol: 12]
    var reserve: [Weapon: Int] = [.pistol: 48]
    var reloading: Float = 0
    var cooldown: Float = 0
    var aimTimer: Float = 0
    var kick: Float = 0
    var target: Human?
    var flashLight = SCNNode()
    var flashTime: Float = 0
    var effects: [(node: SCNNode, life: Float, total: Float)] = []
    var copShotTimer: Float = 2
    var setup = false
    var fxCars: [Car] = []

    func give(_ w: Weapon, mags: Int = 1) {
        owned.insert(w)
        guard w.isGun else { return }
        if mag[w] == nil { mag[w] = w.magSize }
        reserve[w, default: 0] += w.boxAmmo * mags
    }
}

extension World {
    // MARK: player weapons

    func cycleWeapon() {
        let all = Weapon.allCases
        var i = combat.weapon.rawValue
        for _ in 0..<all.count {
            i = (i + 1) % all.count
            let w = all[i]
            if combat.owned.contains(w) && (!w.isGun || (combat.mag[w] ?? 0) + (combat.reserve[w] ?? 0) > 0) { combat.weapon = w; break }
        }
        combat.reloading = 0
        player.reload = 0
        player.weaponPose = combat.weapon.pose
        notify(combat.weapon.name, 1.5)
    }

    func selectWeapon(_ w: Weapon) {
        guard combat.owned.contains(w) else { return }
        combat.weapon = w
        combat.reloading = 0
        player.reload = 0
        player.weaponPose = w.pose
    }

    var weaponLabel: String {
        let w = combat.weapon
        if combat.reloading > 0 { return w.name + " · " + L("RELOADING", "تلقيم") }
        return w.name
    }
    var ammoLabel: String {
        let w = combat.weapon
        return w.isGun ? "\(combat.mag[w] ?? 0) / \(combat.reserve[w] ?? 0)" : ""
    }

    func startReload() {
        let w = combat.weapon
        guard w.isGun, combat.reloading <= 0 else { return }
        let inMag = combat.mag[w] ?? 0
        guard inMag < w.magSize, (combat.reserve[w] ?? 0) > 0 else { return }
        combat.reloading = w.reloadTime
        GameAudio.shared?.reloadClick()
    }

    private func finishReload() {
        let w = combat.weapon
        let need = w.magSize - (combat.mag[w] ?? 0)
        let take = min(need, combat.reserve[w] ?? 0)
        combat.mag[w, default: 0] += take
        combat.reserve[w, default: 0] -= take
    }

    private func setupCombatFX() {
        guard !combat.setup else { return }
        combat.setup = true
        let l = SCNLight()
        l.type = .omni
        l.color = UIColor(red: 1, green: 0.8, blue: 0.45, alpha: 1)
        l.intensity = 0
        l.attenuationStartDistance = 0.5
        l.attenuationEndDistance = 12
        combat.flashLight.light = l
        scene.rootNode.addChildNode(combat.flashLight)
    }

    /// Called from updatePlayer on foot: aiming, firing, reloading, melee with the bat.
    func updatePlayerCombat(_ dt: Float) {
        setupCombatFX()
        combat.cooldown = max(0, combat.cooldown - dt)
        combat.aimTimer = max(0, combat.aimTimer - dt)
        combat.kick = max(0, combat.kick - dt * 5)
        player.weaponPose = combat.weapon.pose
        if input.consume(&input.weaponPressed) { cycleWeapon() }
        if eco.inside != nil { player.aiming = false; _ = input.consume(&input.punchPressed); return }
        let w = combat.weapon
        if input.consume(&input.reloadPressed) { startReload() }
        if combat.reloading > 0 {
            combat.reloading -= dt
            player.reload = 1 - max(0, combat.reloading) / w.reloadTime
            if combat.reloading <= 0 { combat.reloading = 0; player.reload = 0; finishReload() }
        }
        if !w.isGun {
            player.aiming = false
            if w == .bat && input.consume(&input.punchPressed) && player.punchTimer <= 0 { swingBat() }
            return
        }
        let wantsFire = input.fireHeld || input.consume(&input.punchPressed)
        if wantsFire { combat.aimTimer = 0.6 }
        player.aiming = combat.aimTimer > 0 && combat.reloading <= 0
        if !player.aiming { combat.target = nil; return }

        // auto-aim: best living target in front of the camera
        let fwd = dirOf(camYaw)
        var best: Human? = nil
        var bestScore: Float = 1e9
        for h in peds + footCops where !h.isDead && h.state != .inCar {
            let rel = h.pos - player.pos
            let d = len2(rel)
            if d > w.range || d < 0.5 { continue }
            let ang = acos(clampf(dot2(rel / d, fwd), -1, 1))
            if ang > 0.6 { continue }
            if city.colliders.blocked(player.pos, h.pos) { continue }
            let score = d * 0.05 + ang * 3 - (h.role == .cop && wanted > 0 ? 1 : 0)
            if score < bestScore { bestScore = score; best = h }
        }
        combat.target = best
        // civilians at gunpoint raise their hands
        if let t = best, t.role != .cop, !wantsFire, t.state != .fleeing { t.handsUp = 1.2; t.vel = V2(0, 0) }
        let aimDir = best.map { norm2($0.pos - player.pos) } ?? fwd
        player.heading += wrapAngle(headingOf(aimDir) - player.heading) * damp(18, dt)

        guard wantsFire, combat.cooldown <= 0 else { return }
        let inMag = combat.mag[w] ?? 0
        if inMag <= 0 {
            if (combat.reserve[w] ?? 0) > 0 { startReload() }
            else { notify(L("Out of ammo", "نفدت الذخيرة"), 1.2); cycleWeapon() }
            return
        }
        combat.mag[w] = inMag - 1
        combat.cooldown = w.interval
        player.recoil = 1
        combat.kick = min(1.5, combat.kick + w.kick)
        for i in 0..<w.pellets {
            fireShot(from: player.muzzleWorld, dir: aimDir, weapon: w, shooterIsPlayer: true, target: best, sound: i == 0)
        }
        if combat.mag[w] == 0 && (combat.reserve[w] ?? 0) > 0 { startReload() }
    }

    private func swingBat() {
        player.punchTimer = 0.6
        let fwd = dirOf(player.heading)
        for h in peds + footCops where !h.isDead && h.state != .knocked {
            let rel = h.pos - player.pos
            if len2(rel) < Weapon.bat.range && dot2(norm2(rel), fwd) > 0.2 {
                h.health -= Weapon.bat.damage
                let lethal = h.health <= 0
                h.knockDown(impulse: fwd * 4.5, lethal: lethal)
                GameAudio.shared?.impact(12, at: h.pos)
                reportCrime(h.role == .cop ? (lethal ? .killCop : .assaultCop) : (lethal ? .killPed : .hitPed), at: h.pos)
                panicNear(h.pos, radius: 30)
                break
            }
        }
        for c in cars where !c.wrecked {
            if dist2(c.pos, player.pos + fwd * 1.4) < c.spec.length * 0.5 { c.applyDamage(6); break }
        }
    }

    /// Hitscan shot with tracer, muzzle flash, impact and damage.
    func fireShot(from muzzle: V3, dir: V2, weapon w: Weapon, shooterIsPlayer: Bool, target: Human?, hitChance: Float = 1, sound: Bool = true) {
        let spreadA = rng.range(-w.spread, w.spread)
        let d = dirOf(headingOf(dir) + spreadA)
        let origin = V2(muzzle.x, muzzle.z)
        var end = origin + d * w.range
        var hitY: Float = muzzle.y + rng.range(-0.15, 0.1)
        var victim: Human? = nil
        var hitCar: Car? = nil
        // people along the ray
        let pool: [Human] = shooterIsPlayer ? (peds + footCops) : [player]
        var bestT: Float = w.range
        for h in pool where !h.isDead && h.state != .inCar {
            let rel = h.pos - origin
            let t = dot2(rel, d)
            if t < 0 || t > bestT { continue }
            let off = len2(rel - d * t)
            let radius: Float = h === target ? 0.6 : 0.35
            if off < radius { bestT = t; victim = h }
        }
        for c in cars where !c.wrecked && c !== playerCar {
            let rel = c.pos - origin
            let t = dot2(rel, d)
            if t < 0 || t > bestT { continue }
            if len2(rel - d * t) < c.spec.width * 0.55 { bestT = t; hitCar = c; victim = nil }
        }
        if !shooterIsPlayer && rng.float() > hitChance { victim = nil }
        end = origin + d * bestT
        if city.colliders.blocked(origin, end) {
            // walk back to the wall
            var t = bestT
            while t > 0.5 && city.colliders.blocked(origin, origin + d * t) { t -= 1.5 }
            end = origin + d * (t + 1.2)
            victim = nil; hitCar = nil
        }
        if let v = victim {
            hitY = 1.1
            var dmg = w.damage * (v === player ? 0.35 : 1)
            if v.armor > 0 { let a = min(v.armor, dmg * 0.75); v.armor -= a; dmg -= a }
            v.health -= dmg
            let lethal = v.health <= 0
            if v === player {
                if lethal { player.knockDown(impulse: d * 2, lethal: true) }
            } else {
                if lethal { v.knockDown(impulse: d * 2.5, lethal: true) }
                else { v.state = .fleeing; v.panicFrom = origin; v.stateTimer = 10 }
                if shooterIsPlayer {
                    reportCrime(v.role == .cop ? (lethal ? .killCop : .assaultCop) : (lethal ? .killPed : .hitPed), at: v.pos)
                }
            }
            spawnBurst(V3(end.x, hitY, end.y), color: UIColor(red: 0.6, green: 0.02, blue: 0.02, alpha: 1), count: 14, size: 0.05)
        } else if let c = hitCar {
            c.applyDamage(w.damage * 0.35)
            hitY = 0.8
            spawnBurst(V3(end.x, hitY, end.y), color: UIColor(red: 1, green: 0.85, blue: 0.4, alpha: 1), count: 10, size: 0.03)
            if shooterIsPlayer && c.isPolice { reportCrime(.hitPolice, at: c.pos) }
        } else {
            spawnBurst(V3(end.x, hitY, end.y), color: UIColor(white: 0.8, alpha: 1), count: 8, size: 0.04)
        }
        if shooterIsPlayer && sound {
            panicNear(origin, radius: 45)
            if wanted == 0 && policeSees(origin) { reportCrime(.hitPed, at: origin) }
        }
        // tracer + flash
        let a = muzzle, b = V3(end.x, hitY, end.y)
        spawnTracer(a, b)
        if !sound { return }
        combat.flashLight.position = SCNVector3(a.x, a.y, a.z)
        combat.flashLight.light?.intensity = 2600
        combat.flashTime = 0.05
        if sound { GameAudio.shared?.gunshot(w, distance: shooterIsPlayer ? 0 : dist2(origin, playerPos)) }
    }

    private func spawnTracer(_ a: V3, _ b: V3) {
        let len = len3(b - a)
        guard len > 0.3 else { return }
        let g = SCNCylinder(radius: 0.012, height: CGFloat(len))
        let m = Mat.emissive(UIColor(red: 1, green: 0.85, blue: 0.5, alpha: 1), intensity: 4)
        m.lightingModel = .constant
        m.blendMode = .add
        g.firstMaterial = m
        let n = SCNNode(geometry: g)
        n.position = SCNVector3((a + b) / 2)
        n.look(at: SCNVector3(b), up: SCNVector3(0, 1, 0), localFront: SCNVector3(0, 1, 0))
        n.castsShadow = false
        scene.rootNode.addChildNode(n)
        combat.effects.append((n, 0.06, 0.06))
        // muzzle flash sprite
        let f = SCNNode(geometry: SCNSphere(radius: 0.09))
        let fm = Mat.emissive(UIColor(red: 1, green: 0.75, blue: 0.3, alpha: 1), intensity: 6)
        fm.lightingModel = .constant
        fm.blendMode = .add
        f.geometry?.firstMaterial = fm
        f.position = SCNVector3(a)
        f.castsShadow = false
        scene.rootNode.addChildNode(f)
        combat.effects.append((f, 0.05, 0.05))
    }

    private func spawnBurst(_ p: V3, color: UIColor, count: Int, size: CGFloat) {
        let ps = SCNParticleSystem()
        ps.birthRate = CGFloat(count) * 20
        ps.emissionDuration = 0.05
        ps.loops = false
        ps.particleLifeSpan = 0.35
        ps.particleLifeSpanVariation = 0.15
        ps.particleVelocity = 3
        ps.particleVelocityVariation = 2
        ps.spreadingAngle = 70
        ps.particleSize = size
        ps.particleColor = color
        ps.isAffectedByGravity = true
        ps.isLightingEnabled = false
        ps.blendMode = .alpha
        let n = SCNNode()
        n.position = SCNVector3(p)
        n.addParticleSystem(ps)
        scene.rootNode.addChildNode(n)
        combat.effects.append((n, 1.6, 1.6))
    }

    /// Effects lifetime + police returning fire. Called every frame.
    func updateCombatWorld(_ dt: Float) {
        setupCombatFX()
        combat.flashTime -= dt
        if combat.flashTime <= 0 { combat.flashLight.light?.intensity = 0 }
        var keep: [(node: SCNNode, life: Float, total: Float)] = []
        for var e in combat.effects {
            e.life -= dt
            if e.life <= 0 { e.node.removeFromParentNode() } else {
                e.node.opacity = CGFloat(e.life / e.total)
                keep.append(e)
            }
        }
        combat.effects = keep

        // police fire back from 2 stars; harder with more stars
        guard wanted >= 2, respawnTimer < 0, !player.isDead else { return }
        combat.copShotTimer -= dt
        if combat.copShotTimer > 0 { return }
        combat.copShotTimer = max(0.35, 1.6 - Float(wanted) * 0.22) * rng.range(0.7, 1.3)
        let me = playerPos
        for cop in footCops where !cop.isDead && cop.state != .knocked {
            let d = dist2(cop.pos, me)
            if d > 35 || city.colliders.blocked(cop.pos, me) { continue }
            cop.weaponPose = 1
            cop.aiming = true
            cop.state = .arresting
            cop.heading = headingOf(me - cop.pos)
            cop.recoil = 1
            let inCar = playerCar != nil
            let chance: Float = (inCar ? 0.25 : 0.35) - d * 0.004
            if inCar, let pc = playerCar {
                // shots hit the car instead
                if rng.float() < chance { pc.applyDamage(4) }
                fireShot(from: cop.muzzleWorld, dir: norm2(me - cop.pos), weapon: .pistol, shooterIsPlayer: false, target: nil, hitChance: 0)
            } else {
                fireShot(from: cop.muzzleWorld, dir: norm2(me - cop.pos), weapon: .pistol, shooterIsPlayer: false, target: player, hitChance: chance)
            }
            break   // one shot per volley
        }
    }

    func refillAmmo() {
        for w in Weapon.allCases where w.isGun {
            combat.owned.insert(w)
            combat.mag[w] = w.magSize
            combat.reserve[w] = w.boxAmmo * 3
        }
        combat.owned.insert(.bat)
    }
}
