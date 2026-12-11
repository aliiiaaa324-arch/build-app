import SceneKit
import UIKit

/// Police escalation: helicopter with searchlight from 3 stars, roadblocks from 4 stars.
final class PoliceAir {
    var heli: SCNNode?
    var rotor: SCNNode?
    var tailRotor: SCNNode?
    var spot: SCNNode?
    var pos = V3(0, 60, 0)
    var heading: Float = 0
    var orbit: Float = 0
    var active = false
    var roadblockTimer: Float = 8
    var roadblocks: [Car] = []
}

extension World {
    private func buildHelicopter() -> SCNNode {
        let root = SCNNode()
        let paint = Mat.pbr(UIColor(hex: 0x111418), rough: 0.35, metal: 0.4)
        let white = Mat.pbr(UIColor(white: 0.92, alpha: 1), rough: 0.4)
        let glass = Mat.pbr(UIColor(red: 0.1, green: 0.14, blue: 0.18, alpha: 1), rough: 0.05, metal: 0.6)
        let dark = Mat.pbr(UIColor(white: 0.05, alpha: 1), rough: 0.6)
        // cabin: stretched sphere, glass nose, white band
        let cabin = SCNNode(geometry: SCNSphere(radius: 1.3))
        cabin.geometry?.materials = [paint]
        cabin.scale = SCNVector3(1.8, 1.0, 1.0)
        root.addChildNode(cabin)
        let nose = SCNNode(geometry: SCNSphere(radius: 1.0))
        nose.geometry?.materials = [glass]
        nose.scale = SCNVector3(1.1, 0.8, 0.95)
        nose.position = SCNVector3(1.4, 0.15, 0)
        root.addChildNode(nose)
        let band = SCNNode(geometry: SCNBox(width: 3.6, height: 0.35, length: 2.02, chamferRadius: 0.15))
        band.geometry?.materials = [white]
        band.position = SCNVector3(-0.2, -0.2, 0)
        root.addChildNode(band)
        // tail boom + fin
        let boom = SCNNode(geometry: SCNCylinder(radius: 0.22, height: 5))
        boom.geometry?.materials = [paint]
        boom.eulerAngles.z = Float.pi / 2
        boom.position = SCNVector3(-4.2, 0.35, 0)
        root.addChildNode(boom)
        let fin = SCNNode(geometry: SCNBox(width: 0.9, height: 1.3, length: 0.08, chamferRadius: 0.05))
        fin.geometry?.materials = [paint]
        fin.position = SCNVector3(-6.5, 0.9, 0)
        root.addChildNode(fin)
        // skids
        for side: Float in [-1, 1] {
            let skid = SCNNode(geometry: SCNCylinder(radius: 0.06, height: 3.4))
            skid.geometry?.materials = [dark]
            skid.eulerAngles.z = Float.pi / 2
            skid.position = SCNVector3(0, -1.35, side * 0.9)
            root.addChildNode(skid)
        }
        // main rotor (two long blades) + tail rotor
        let rotor = SCNNode()
        rotor.position = SCNVector3(0, 1.45, 0)
        for k in 0..<2 {
            let blade = SCNNode(geometry: SCNBox(width: 11, height: 0.05, length: 0.35, chamferRadius: 0.02))
            blade.geometry?.materials = [dark]
            blade.eulerAngles.y = Float(k) * Float.pi / 2
            rotor.addChildNode(blade)
        }
        root.addChildNode(rotor)
        let tail = SCNNode()
        tail.position = SCNVector3(-6.6, 0.9, 0.12)
        let tb = SCNNode(geometry: SCNBox(width: 0.12, height: 1.6, length: 0.04, chamferRadius: 0.01))
        tb.geometry?.materials = [dark]
        tail.addChildNode(tb)
        root.addChildNode(tail)
        // nav lights
        for (z, col) in [(Float(1.05), UIColor.green), (Float(-1.05), UIColor.red)] {
            let l = SCNNode(geometry: SCNSphere(radius: 0.08))
            let m = Mat.emissive(col, intensity: 3)
            m.lightingModel = .constant
            l.geometry?.firstMaterial = m
            l.position = SCNVector3(0, 0, z)
            root.addChildNode(l)
        }
        // searchlight
        let spot = SCNLight()
        spot.type = .spot
        spot.intensity = 0
        spot.spotInnerAngle = 8
        spot.spotOuterAngle = 20
        spot.attenuationEndDistance = 140
        spot.color = UIColor(red: 0.95, green: 0.97, blue: 1, alpha: 1)
        spot.castsShadow = false
        let sn = SCNNode()
        sn.light = spot
        sn.position = SCNVector3(1.6, -1.0, 0)
        scene.rootNode.addChildNode(sn)
        policeAir.spot = sn
        policeAir.rotor = rotor
        policeAir.tailRotor = tail
        root.castsShadow = true
        return root
    }

    /// Called every frame (after the wanted update).
    func updatePoliceAir(_ dt: Float) {
        let pa = policeAir
        let want = wanted >= 3 && respawnTimer < 0 && eco.inside == nil
        if want && !pa.active {
            pa.active = true
            if pa.heli == nil {
                let h = buildHelicopter()
                scene.rootNode.addChildNode(h)
                pa.heli = h
            }
            let me = playerPos
            pa.pos = V3(me.x + 180, 70, me.y + 120)
            pa.heli?.isHidden = false
            notify(L("Police helicopter incoming", "طائرة الشرطة في الطريق"), 2.5)
        }
        if !want && pa.active {
            // fly away, then park out of sight
            pa.pos += V3(0, 20, 0) * dt + V3(cos(pa.heading), 0, sin(pa.heading)) * (35 * dt)
            if pa.pos.y > 140 { pa.active = false; pa.heli?.isHidden = true; pa.spot?.light?.intensity = 0 }
        }
        if let h = pa.heli, !h.isHidden {
            let me = playerPos
            if want {
                // orbit the player at ~45 m altitude, 35 m radius, banking into the turn
                pa.orbit += dt * 0.32
                let goal = V3(me.x + cos(pa.orbit) * 35, 45, me.y + sin(pa.orbit) * 35)
                let d = goal - pa.pos
                pa.pos += d * min(1, dt * 0.9)
                let vel2 = V2(d.x, d.z)
                if len2(vel2) > 0.5 { pa.heading += wrapAngle(headingOf(vel2) - pa.heading) * min(1, dt * 2) }
            }
            h.position = SCNVector3(pa.pos)
            h.eulerAngles = SCNVector3(0.18, -pa.heading, -0.12)
            pa.rotor?.eulerAngles.y += dt * 38
            pa.tailRotor?.eulerAngles.z += dt * 55
            // searchlight tracks the player (bright at night)
            if let sn = pa.spot {
                sn.position = SCNVector3(pa.pos.x, pa.pos.y - 1.2, pa.pos.z)
                sn.look(at: SCNVector3(me.x, 0, me.y))
                sn.light?.intensity = CGFloat(want ? 400 + 5200 * night : 0)
            }
            GameAudio.shared?.setHelicopter(distance: len3(pa.pos - V3(me.x, 1, me.y)), on: true)
        } else {
            GameAudio.shared?.setHelicopter(distance: 1000, on: false)
        }
        updateRoadblocks(dt)
    }

    /// Two police cars parked across the road ahead of the player at 4+ stars.
    private func updateRoadblocks(_ dt: Float) {
        let pa = policeAir
        if wanted < 4 {
            if !pa.roadblocks.isEmpty {
                removeScriptedCars(pa.roadblocks.filter { $0 !== playerCar })
                pa.roadblocks.removeAll()
            }
            return
        }
        pa.roadblocks.removeAll { c in !cars.contains(where: { $0 === c }) }
        pa.roadblockTimer -= dt
        guard pa.roadblockTimer <= 0, let car = playerCar, car.speed > 8 else { return }
        pa.roadblockTimer = 25
        if !pa.roadblocks.isEmpty {
            removeScriptedCars(pa.roadblocks)
            pa.roadblocks.removeAll()
        }
        let g = city.graph
        let ahead = car.pos + norm2(car.vel) * 140
        guard let n = g.nearestNode(ahead) else { return }
        let node = g.nodes[n]
        guard let e = node.edges.first else { return }
        let dir = g.edges[e].dir
        let side = rightOf(dir)
        let w = g.edges[e].width
        for k in [-1, 1] as [Float] {
            let p = node.p + side * (k * w * 0.22) + dir * (node.clear + 4)
            let c = spawnScriptedCar(.police, paint: 0x101418, at: p, heading: headingOf(side) + k * 0.35)
            c.handbrake = true
            c.mode = .parked
            pa.roadblocks.append(c)
        }
        notify(L("Roadblock ahead!", "نقطة تفتيش أمامك!"), 2)
    }
}
