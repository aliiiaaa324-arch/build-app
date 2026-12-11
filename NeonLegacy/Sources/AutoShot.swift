import UIKit
import SceneKit

/// Scripted camera tour used by CI to capture real in-game screenshots on the iOS Simulator.
/// For each scene it writes Documents/shot_N.ready, then waits for the runner to create
/// Documents/shot_N.ack (after `xcrun simctl io screenshot`). Also saves its own render.
final class AutoShot {
    private let world: World
    private let view: SCNView
    private let hud: HUDView
    private var index = 0

    init(world: World, view: SCNView, hud: HUDView) {
        self.world = world
        self.view = view
        self.hud = hud
    }

    private struct Shot { let name: String; let setup: (World, HUDView) -> Void }

    private func roadPoint(_ w: World, _ name: String, near: V2) -> (V2, Float)? {
        let g = w.city.graph
        var best: (V2, Float, Float)? = nil
        for (i, e) in g.edges.enumerated() where e.name == name {
            let a = g.nodes[e.a].p, b = g.nodes[e.b].p
            let c = closestOnSegment(near, a, b).point
            let d = dist2(c, near)
            if best == nil || d < best!.2 {
                let fwd = g.allowed(i, forward: true)
                let dir = g.dir(i, forward: fwd)
                let along = dot2(c - g.nodes[g.startNode(i, forward: fwd)].p, dir)
                let lane = max(0, g.lanes(i, forward: fwd) - 1)
                best = (g.lanePoint(i, forward: fwd, lane: lane, along: along), headingOf(dir), d)
            }
        }
        return best.map { ($0.0, $0.1) }
    }

    private lazy var shots: [Shot] = [
        Shot(name: "01_miami_ocean_drive_sunset") { w, hud in
            if w.cityKey != "Miami" { w.loadCity("Miami", at: nil) }
            w.forceRain = 0
            w.hours = 17.4
            if let rp = self.roadPoint(w, "Ocean Drive", near: V2(0, Story.mia(9))) {
                let p = rp.0, h = rp.1
                w.putPlayerInNewCar(.convertible, paint: 0xE53935, at: p, heading: h)
            }
            w.prefillPopulation()
        },
        Shot(name: "02_miami_beach_day") { w, hud in
            w.hours = 11.5
            let beach = w.city.data.areas.first { $0.type == "sand" }
            let c = beach.map { centroid($0.pts) } ?? w.city.data.spawn
            w.placePlayerOnFoot(c + V2(-30, 0), heading: -Float.pi / 2 + 0.6)
            w.camYaw = -Float.pi / 2 + 0.9
            w.camPitch = 0.12
            w.prefillPopulation()
        },
        Shot(name: "03_miami_aerial") { w, hud in
            w.hours = 16.5
            hud.isHidden = true
            let s = w.city.data.poi("safehouse")
            w.debugCamera = (V3(s.x + 650, 140, s.y + 250), V3(s.x - 100, 0, s.y - 200))
        },
        Shot(name: "04_ny_times_square_night") { w, hud in
            hud.isHidden = false
            w.debugCamera = nil
            w.loadCity("NewYork", at: nil)
            w.hours = 21.5
            let ts = w.city.data.areas.first { $0.name == "Times Square" }
            let c = ts.map { centroid($0.pts) } ?? w.city.data.spawn
            w.placePlayerOnFoot(c + V2(0, 60), heading: -Float.pi / 2)
            w.camYaw = -Float.pi / 2
            w.camPitch = -0.05
            w.prefillPopulation()
        },
        Shot(name: "05_ny_5th_avenue_taxi") { w, hud in
            w.hours = 14.0
            if let rp = self.roadPoint(w, "5th Avenue", near: V2(150, Story.ny(46))) {
                let p = rp.0, h = rp.1
                w.putPlayerInNewCar(.taxi, paint: 0xF7B500, at: p, heading: h)
            }
            w.prefillPopulation()
        },
        Shot(name: "06_ny_aerial_golden_hour") { w, hud in
            w.hours = 17.2
            hud.isHidden = true
            w.debugCamera = (V3(-450, 220, Story.ny(30)), V3(240, 120, Story.ny(37)))
        },
        Shot(name: "07_ny_police_chase_night") { w, hud in
            hud.isHidden = false
            w.debugCamera = nil
            w.hours = 22.5
            if let rp = self.roadPoint(w, "7th Avenue", near: V2(-130, Story.ny(48))) {
                let p = rp.0, h = rp.1
                w.putPlayerInNewCar(.sports, paint: 0x1E88E5, at: p, heading: h)
            }
            w.setWanted(3)
            w.prefillPopulation()
        },
        Shot(name: "08_ny_street_level_day") { w, hud in
            w.hours = 10.5
            if let rp = self.roadPoint(w, "W 42nd St", near: V2(150, Story.ny(42))) {
                let p = rp.0
                w.placePlayerOnFoot(p + V2(0, 14), heading: 0)
            }
            w.camYaw = 0.15
            w.camPitch = 0.05
            w.prefillPopulation()
        },
        Shot(name: "09_ny_rain_night") { w, hud in
            w.forceRain = 1
            w.hours = 20.8
            if let rp = w.roadPoint("7th Avenue", near: V2(-130, Story.ny(45))) {
                w.putPlayerInNewCar(.taxi, paint: 0xF7B500, at: rp.0, heading: rp.1)
            }
            w.prefillPopulation()
        },
        Shot(name: "10_miami_storm_day") { w, hud in
            w.loadCity("Miami", at: nil)
            w.forceRain = 0.9
            w.hours = 15.0
            if let rp = w.roadPoint("Ocean Drive", near: V2(0, Story.mia(12))) {
                w.putPlayerInNewCar(.sports, paint: 0xFFFFFF, at: rp.0, heading: rp.1)
            }
            w.prefillPopulation()
        },
        Shot(name: "11_miami_shootout") { w, hud in
            w.forceRain = 0
            w.hours = 16.6
            if let rp = w.roadPoint("Ocean Drive", near: V2(0, Story.mia(10))) {
                w.placePlayerOnFoot(rp.0 + rightOf(dirOf(rp.1)) * 7, heading: rp.1)
                w.camYaw = rp.1
            }
            w.refillAmmo(); w.selectWeapon(.rifle)
            w.setWanted(3)
            w.input.fireHeld = true
            w.prefillPopulation()
        },
        Shot(name: "12_car_closeup") { w, hud in
            w.input.fireHeld = false
            hud.isHidden = true
            w.hours = 17.45
            if let rp = w.roadPoint("Ocean Drive", near: V2(0, Story.mia(20))) {
                let f = dirOf(rp.1), r = rightOf(f)
                w.clearWanted()
                w.placePlayerOnFoot(rp.0 - f * 25 + r * 8, heading: rp.1)
                let c1 = w.spawnScriptedCar(.sports, paint: 0xC62828, at: rp.0, heading: rp.1)
                c1.handbrake = true
                _ = w.spawnScriptedCar(.police, paint: 0x101418, at: rp.0 - f * 7, heading: rp.1)
                let cam = rp.0 + f * 5.5 + r * 3.2
                w.debugCamera = (V3(cam.x, 1.3, cam.y), V3(rp.0.x - f.x * 2, 0.6, rp.0.y - f.y * 2))
            }
        },
        Shot(name: "13_sofia_new_york") { w, hud in
            w.debugCamera = nil
            w.removeScriptedCars(w.cars.filter { $0.mode == .player })
            hud.isHidden = false
            w.clearWanted()
            w.forceRain = 0
            w.hours = 13.2
            w.requestSwitch(to: 1)
            DispatchQueue.main.asyncAfter(deadline: .now() + 2.2) {
                w.refillAmmo(); w.selectWeapon(.shotgun)
                w.camYaw = w.player.heading + 2.6
            }
        },
        Shot(name: "14_gun_store_interior") { w, hud in
            if let s = w.currentSites.first(where: { $0.kind == .gunStore }) {
                w.placePlayerOnFoot(s.pos, heading: s.facing)
                w.input.enterPressed = true
                DispatchQueue.main.asyncAfter(deadline: .now() + 1.0) {
                    w.placePlayerOnFoot(w.player.pos + V2(3.2, 1.2), heading: 0.3)
                    w.camYaw = 0.25
                }
            }
        },
        Shot(name: "15_phone_menu") { w, hud in
            w.exitInterior()
            hud.openPhone()
        },
        Shot(name: "16_car_explosion") { w, hud in
            hud.closeMenu()
            w.hours = 20.5
            if let rp = w.roadPoint("5th Avenue", near: w.player.pos) ?? w.roadPoint("Broadway", near: w.player.pos) {
                let f = dirOf(rp.1), r = rightOf(f)
                w.placePlayerOnFoot(rp.0 + r * 9 - f * 16, heading: rp.1)
                w.camYaw = rp.1 + 0.25
                let a = w.spawnScriptedCar(.sedan, paint: 0x1253A8, at: rp.0, heading: rp.1)
                a.handbrake = true
                a.health = 30
                let b = w.spawnScriptedCar(.taxi, paint: 0xFFC107, at: rp.0 + f * 7, heading: rp.1)
                b.handbrake = true
                let cam = rp.0 - f * 9 + r * 6
                let tgt = rp.0 + f * 4
                w.debugCamera = (V3(cam.x, 2.2, cam.y), V3(tgt.x, 1.2, tgt.y))
                DispatchQueue.main.asyncAfter(deadline: .now() + 5.6) { w.explodeCar(b) }
            }
        },
        Shot(name: "17_shops_street") { w, hud in
            w.debugCamera = nil
            w.removeScriptedCars(w.cars.filter { $0.mode == .player })
            w.hours = 18.4
            if let s = w.currentSites.first(where: { $0.kind == .clothes }) {
                w.placePlayerOnFoot(s.pos - dirOf(s.facing) * 4.5 + rightOf(dirOf(s.facing)) * 1.5, heading: s.facing)
                w.camYaw = s.facing
            }
        },
        Shot(name: "18_street_race") { w, hud in
            w.hours = 19.2
            w.requestSwitch(to: 0)
            DispatchQueue.main.asyncAfter(deadline: .now() + 2.0) {
                if let rp = w.roadPoint("Collins Avenue", near: w.player.pos) ?? w.roadPoint("Ocean Drive", near: w.player.pos) {
                    w.putPlayerInNewCar(.sports, paint: 0xF03C96, at: rp.0, heading: rp.1)
                    w.sideJobItems()[1].action()
                    w.camYaw = rp.1
                }
            }
        },
    ]

    func start() {
        world.missionsEnabled = false
        world.freezeTime = true
        hud.isHidden = false
        hud.showControls = true
        next()
    }

    private func next() {
        guard index < shots.count else {
            ShotGate.finish()
            return
        }
        let shot = shots[index]
        shot.setup(world, hud)
        // let traffic move, physics settle, shaders compile
        DispatchQueue.main.asyncAfter(deadline: .now() + 6.0) { [self] in
            ShotGate.capture(shot.name, view: view) { [self] in
                index += 1
                next()
            }
        }
    }
}
