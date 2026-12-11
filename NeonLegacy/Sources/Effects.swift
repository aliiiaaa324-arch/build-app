import SceneKit
import UIKit

/// Particle effects (smoke, fire, explosions, sparks, dust): SceneKit's particle engine.
enum FX {
    /// Soft round sprite with a falloff, generated once.
    static let softDot: UIImage = {
        let size = CGSize(width: 64, height: 64)
        let img = UIGraphicsImageRenderer(size: size).image { ctx in
            let colors = [UIColor(white: 1, alpha: 1).cgColor, UIColor(white: 1, alpha: 0.35).cgColor, UIColor(white: 1, alpha: 0).cgColor] as CFArray
            let g = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: [0, 0.45, 1])!
            ctx.cgContext.drawRadialGradient(g, startCenter: CGPoint(x: 32, y: 32), startRadius: 0, endCenter: CGPoint(x: 32, y: 32), endRadius: 32, options: [])
        }
        return img.rgba
    }()

    static func smoke(dark: Bool) -> SCNParticleSystem {
        let ps = SCNParticleSystem()
        ps.particleImage = softDot
        ps.birthRate = dark ? 26 : 14
        ps.particleLifeSpan = dark ? 2.6 : 1.8
        ps.particleLifeSpanVariation = 0.6
        ps.particleVelocity = 1.6
        ps.particleVelocityVariation = 0.6
        ps.emittingDirection = SCNVector3(0, 1, 0)
        ps.spreadingAngle = 18
        ps.particleSize = 0.35
        ps.particleSizeVariation = 0.15
        ps.particleColor = dark ? UIColor(white: 0.12, alpha: 0.55) : UIColor(white: 0.75, alpha: 0.35)
        ps.acceleration = SCNVector3(0.4, 0.8, 0)
        ps.blendMode = .alpha
        ps.isLightingEnabled = false
        ps.isLocal = false
        return ps
    }

    static func fire() -> SCNParticleSystem {
        let ps = SCNParticleSystem()
        ps.particleImage = softDot
        ps.birthRate = 90
        ps.particleLifeSpan = 0.55
        ps.particleLifeSpanVariation = 0.2
        ps.particleVelocity = 2.2
        ps.particleVelocityVariation = 0.8
        ps.emittingDirection = SCNVector3(0, 1, 0)
        ps.spreadingAngle = 22
        ps.emitterShape = SCNBox(width: 0.9, height: 0.1, length: 0.9, chamferRadius: 0)
        ps.birthLocation = .volume
        ps.particleSize = 0.32
        ps.particleColor = UIColor(red: 1, green: 0.55, blue: 0.15, alpha: 1)
        ps.blendMode = .additive
        ps.isLightingEnabled = false
        ps.isLocal = false
        ps.particleColorVariation = SCNVector4(0.03, 0.15, 0.2, 0)
        return ps
    }

    static func explosionBurst() -> [SCNParticleSystem] {
        let fireball = SCNParticleSystem()
        fireball.particleImage = softDot
        fireball.birthRate = 1400
        fireball.emissionDuration = 0.08
        fireball.loops = false
        fireball.particleLifeSpan = 0.9
        fireball.particleLifeSpanVariation = 0.3
        fireball.particleVelocity = 9
        fireball.particleVelocityVariation = 5
        fireball.spreadingAngle = 180
        fireball.particleSize = 0.9
        fireball.particleColor = UIColor(red: 1, green: 0.6, blue: 0.2, alpha: 1)
        fireball.blendMode = .additive
        fireball.isLightingEnabled = false
        fireball.dampingFactor = 3
        fireball.particleColorVariation = SCNVector4(0.04, 0.2, 0.25, 0)

        let debris = SCNParticleSystem()
        debris.birthRate = 400
        debris.emissionDuration = 0.05
        debris.loops = false
        debris.particleLifeSpan = 1.6
        debris.particleVelocity = 12
        debris.particleVelocityVariation = 6
        debris.emittingDirection = SCNVector3(0, 1, 0)
        debris.spreadingAngle = 70
        debris.particleSize = 0.07
        debris.particleColor = UIColor(white: 0.1, alpha: 1)
        debris.isAffectedByGravity = true
        debris.isLightingEnabled = false

        let cloud = smoke(dark: true)
        cloud.birthRate = 160
        cloud.emissionDuration = 0.4
        cloud.loops = false
        cloud.particleLifeSpan = 4
        cloud.particleVelocity = 3.5
        cloud.spreadingAngle = 60
        cloud.particleSize = 0.9
        return [fireball, debris, cloud]
    }

    static func sparks() -> SCNParticleSystem {
        let ps = SCNParticleSystem()
        ps.birthRate = 600
        ps.emissionDuration = 0.05
        ps.loops = false
        ps.particleLifeSpan = 0.4
        ps.particleVelocity = 6
        ps.particleVelocityVariation = 3
        ps.spreadingAngle = 80
        ps.particleSize = 0.025
        ps.stretchFactor = 0.03
        ps.particleColor = UIColor(red: 1, green: 0.8, blue: 0.35, alpha: 1)
        ps.blendMode = .additive
        ps.isAffectedByGravity = true
        ps.isLightingEnabled = false
        return ps
    }

    /// Tyre smoke while drifting / burnouts.
    static func tyreSmoke() -> SCNParticleSystem {
        let ps = smoke(dark: false)
        ps.birthRate = 0
        ps.particleLifeSpan = 1.4
        ps.particleVelocity = 0.6
        ps.particleColor = UIColor(white: 0.85, alpha: 0.28)
        ps.acceleration = SCNVector3(0, 0.5, 0)
        return ps
    }
}

extension World {
    /// Damage smoke → fire → explosion for every car, plus drift smoke on the player's car. Called every frame.
    func updateVehicleFX(_ dt: Float) {
        var explode: [Car] = []
        // effects of cars that were despawned
        combat.fxCars.removeAll { c in
            if cars.contains(where: { $0 === c }) { return false }
            retireFX(c.smokeNode); c.smokeNode = nil
            retireFX(c.fireNode); c.fireNode = nil
            return true
        }
        for c in combat.fxCars {
            c.smokeNode?.position = c.engineWorld
            c.fireNode?.position = c.engineWorld
        }
        for c in cars where !c.exploded {
            // smoke from a damaged engine
            if c.health < 45 && c.smokeNode == nil {
                let n = SCNNode()
                n.addParticleSystem(FX.smoke(dark: c.health < 25))
                n.position = c.engineWorld
                scene.rootNode.addChildNode(n)
                c.smokeNode = n
                if !combat.fxCars.contains(where: { $0 === c }) { combat.fxCars.append(c) }
            } else if c.health >= 45, c.smokeNode != nil {
                retireFX(c.smokeNode); c.smokeNode = nil
            }
            if c.burnTimer < 0 && c.fireNode != nil && c.health >= 12 { retireFX(c.fireNode); c.fireNode = nil }
            // engine fire, then an explosion a few seconds later
            if c.health < 12 && c.burnTimer < 0 && c.model != .bus {
                c.burnTimer = 6
                let n = SCNNode()
                n.addParticleSystem(FX.fire())
                let l = SCNLight()
                l.type = .omni
                l.color = UIColor(red: 1, green: 0.5, blue: 0.15, alpha: 1)
                l.intensity = 1400
                l.attenuationEndDistance = 10
                n.light = l
                n.position = c.engineWorld
                scene.rootNode.addChildNode(n)
                c.fireNode = n
                if !combat.fxCars.contains(where: { $0 === c }) { combat.fxCars.append(c) }
                if c === playerCar { notify(L("Your car is on fire — get out!", "سيارتك تحترق — انزل!"), 3) }
            }
            if c.burnTimer > 0 {
                c.burnTimer -= dt
                c.fireNode?.light?.intensity = CGFloat(1100 + 500 * sin(simTime * 23))
                if c.burnTimer <= 0 { explode.append(c) }
            }
        }
        for c in explode { explodeCar(c) }
    }

    func explodeCar(_ c: Car) {
        c.health = 0
        c.wrecked = true
        c.charBody()
        c.fireNode?.light?.intensity = 600
        let p = V3(c.pos.x, 0.8, c.pos.y)
        let n = SCNNode()
        n.position = SCNVector3(p)
        for ps in FX.explosionBurst() { n.addParticleSystem(ps) }
        let flash = SCNLight()
        flash.type = .omni
        flash.color = UIColor(red: 1, green: 0.7, blue: 0.35, alpha: 1)
        flash.intensity = 9000
        flash.attenuationEndDistance = 40
        n.light = flash
        scene.rootNode.addChildNode(n)
        combat.effects.append((n, 8, 8))
        n.runAction(.sequence([.wait(duration: 0.12), .customAction(duration: 0.5) { node, t in node.light?.intensity = CGFloat(9000 * (1 - t / 0.5)) }]))
        GameAudio.shared?.impact(60, at: c.pos)
        GameAudio.shared?.thunder(delay: 0, strength: 0.8)
        combat.kick = min(2.5, combat.kick + max(0, 2 - dist2(playerPos, c.pos) / 20))
        // blast damage
        for h in peds + footCops where !h.isDead {
            let d = dist2(h.pos, c.pos)
            if d < 9 { h.knockDown(impulse: norm2(h.pos - c.pos) * (14 - d), lethal: d < 4.5) }
        }
        if playerCar === c {
            exitCar()
            player.health -= 70
        }
        let pd = dist2(player.pos, c.pos)
        if playerCar == nil && pd < 9 && !player.isDead {
            player.health -= (9 - pd) * 14
            if player.health <= 0 { player.knockDown(impulse: norm2(player.pos - c.pos) * 8, lethal: true) }
            else { player.knockDown(impulse: norm2(player.pos - c.pos) * 6, lethal: false) }
        }
        for o in cars where o !== c && !o.exploded {
            let d = dist2(o.pos, c.pos)
            if d < 8 { o.applyDamage((8 - d) * 6); o.vel += norm2(o.pos - c.pos) * (8 - d) }
        }
        if wanted < 2 && policeSees(c.pos) { setWanted(2) }
        panicNear(c.pos, radius: 80)
    }

    /// Stops emitting and removes the node only after its particles have died
    /// (removing a node with live particles crashes the SceneKit renderer).
    func retireFX(_ node: SCNNode?) {
        guard let n = node else { return }
        for ps in n.particleSystems ?? [] { ps.birthRate = 0 }
        n.light = nil
        combat.effects.append((n, 6, 6))
    }

    /// Metal sparks at an impact point (crashes, bullets on cars).
    func spawnSparks(at p: V3) {
        let n = SCNNode()
        n.position = SCNVector3(p)
        n.addParticleSystem(FX.sparks())
        scene.rootNode.addChildNode(n)
        combat.effects.append((n, 0.8, 0.8))
    }
}
