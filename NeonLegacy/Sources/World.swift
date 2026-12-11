import SceneKit
import UIKit

/// Touch/controller input collected by the HUD (main thread).
final class GameInput {
    var move = V2(0, 0)          // x right, y forward (-1...1)
    var look = V2(0, 0)          // accumulated drag in points since last frame
    var runHeld = false
    var brakeHeld = false
    var enterPressed = false
    var jumpPressed = false
    var punchPressed = false
    var hornPressed = false
    var fireHeld = false
    var weaponPressed = false
    var reloadPressed = false

    func consumeLook() -> V2 { let l = look; look = V2(0, 0); return l }
    func consume(_ flag: inout Bool) -> Bool { let v = flag; flag = false; return v }
}

enum Crime { case hitPed, killPed, reckless, assaultCop, killCop, carjack, destroyCar, hitPolice }

final class World {
    let scene = SCNScene()
    let input = GameInput()
    private(set) var city: City!
    private(set) var cityKey = "Miami"
    private var cityCache: [String: City] = [:]

    let cameraNode = SCNNode()
    private let sunNode = SCNNode()
    private let moonNode = SCNNode()
    private let ambientNode = SCNNode()
    private var lampLights: [SCNNode] = []

    private(set) var player: Human!
    private(set) var playerCar: Car?
    private(set) var cars: [Car] = []
    private(set) var peds: [Human] = []
    var footCops: [Human] = []
    var rng = RNG(20261204)

    // time
    var hours: Float = 18.2
    var timeScale: Float = 60        // 1 real second = 1 game minute
    private(set) var simTime: Float = 0
    private(set) var night: Float = 0
    private var skyTimer: Float = 0
    var freezeTime = false

    // player stats
    var cash = 2500
    private(set) var wanted = 0
    private var unseen: Float = 0
    private var policeSpawnTimer: Float = 0
    private var arrestTimer: Float = 0
    private(set) var respawnTimer: Float = -1
    private var busted = false

    // camera
    var camYaw: Float = -Float.pi / 2
    var camPitch: Float = 0.22
    var camPos = V3(0, 10, 0)
    private var camLookOffset: Float = 0
    var debugCamera: (pos: V3, target: V3)? = nil

    // HUD-facing state
    var bigTitle = "", bigSub = "", bigTime: Float = 0
    var bigColor = UIColor.white
    var notification = "", notifTime: Float = 0
    var fade: Float = 0
    var prompt = ""
    var loading = false

    // missions
    var missions: [Mission] = []
    private(set) var missionIndex = 0
    private(set) var objectiveIndex = -1
    private var missionDelay: Float = 6
    private var objElapsed: Float = 0
    private(set) var objTimer: Float = -1
    private(set) var objectiveTarget: V2? = nil
    private var followTarget: Car?
    private var followLost: Float = 0
    var missionsEnabled = true
    let combat = CombatState()
    let eco = EconomyState()
    let policeAir = PoliceAir()
    /// Shows (spec) or closes (nil) a menu panel; set by the HUD.
    var onMenu: ((MenuSpec?) -> Void)?
    /// Seconds the horn keeps sounding (read by the audio system).
    var hornTimer: Float = 0
    /// Intro/cutscenes: flash police lights even with no wanted level.
    var forceSirens = false
    private let marker = SCNNode()

    /// Index of the next story mission (for saving).
    var storyProgress: Int { return missionIndex }
    func restoreStory(_ m: Int) {
        missionIndex = max(0, min(m, missions.count))
        objectiveIndex = -1
        missionDelay = 5
    }

    func removeCar(_ c: Car) {
        if playerCar === c { exitCar() }
        c.node.removeFromParentNode()
        cars.removeAll { $0 === c }
    }

    /// Hides the street world while the player is inside a building.
    func setOutdoorHidden(_ h: Bool) {
        city.root.isHidden = h
        for c in cars { c.node.isHidden = h }
        for p in peds { p.node.isHidden = h }
        for p in footCops { p.node.isHidden = h }
        rainNode.isHidden = h
        marker.isHidden = h || objectiveTarget == nil
    }

    /// Side job in progress (taxi, race, delivery, getaway); takes priority over the story.
    var sideJob: Mission?
    var activeMission: Mission? { return sideJob ?? (missionIndex < missions.count ? missions[missionIndex] : nil) }
    var missionTitle: String { return objectiveIndex >= 0 ? (activeMission?.title ?? "") : "" }
    var objectiveText: String {
        guard objectiveIndex >= 0, let m = activeMission, objectiveIndex < m.objectives.count else { return "" }
        return m.objectives[objectiveIndex].text
    }

    func cancelSideJob() {
        guard sideJob != nil else { return }
        failMission(L("Cancelled", "أُلغيت"))
    }

    /// Starts a generated side job right away.
    func startSideJob(_ m: Mission) {
        guard objectiveIndex < 0, !m.objectives.isEmpty else { return }
        sideJob = m
        objectiveIndex = 0
        showBig(m.title, m.intro, UIColor(red: 0.3, green: 0.9, blue: 1, alpha: 1), 4)
        startObjective()
    }

    var playerPos: V2 { return playerCar?.pos ?? player.pos }
    var policeCars: [Car] { return cars.filter { $0.isPolice && $0.mode == .pursuit } }

    // tuning (iPhone budget)
    let trafficTarget = 24
    let parkedTarget = 16
    let pedTarget = 42

    init() {
        setupLights()
        let cam = SCNCamera()
        cam.zNear = 0.15
        cam.zFar = 2200
        cam.fieldOfView = 68
        cam.wantsHDR = true
        cam.wantsExposureAdaptation = false
        cam.exposureOffset = 0
        cam.bloomIntensity = 0.4
        cam.bloomThreshold = 0.9
        cam.bloomBlurRadius = 10
        cam.vignettingIntensity = 0.35
        cam.vignettingPower = 0.6
        cam.screenSpaceAmbientOcclusionIntensity = 0.7
        cam.screenSpaceAmbientOcclusionRadius = 1.2
        #if targetEnvironment(simulator)
        cam.screenSpaceAmbientOcclusionIntensity = 0   // R8_sRGB targets are not available on the Simulator GPU
        #endif
        cam.saturation = 1.08
        cam.contrast = 0.06
        cameraNode.camera = cam
        scene.rootNode.addChildNode(cameraNode)

        let ring = SCNNode(geometry: SCNTorus(ringRadius: 3, pipeRadius: 0.15))
        let beam = SCNNode(geometry: SCNCylinder(radius: 0.35, height: 140))
        let mm = Mat.emissive(UIColor(red: 1, green: 0.85, blue: 0.1, alpha: 1), intensity: 2.5)
        mm.lightingModel = .constant
        mm.diffuse.contents = UIColor(red: 1, green: 0.85, blue: 0.1, alpha: 0.55)
        mm.transparency = 0.55
        mm.blendMode = .add
        ring.geometry?.firstMaterial = mm
        beam.geometry?.firstMaterial = mm
        beam.position = SCNVector3(0, 70, 0)
        marker.addChildNode(ring)
        marker.addChildNode(beam)
        marker.isHidden = true
        marker.castsShadow = false
        ring.castsShadow = false
        beam.castsShadow = false
        scene.rootNode.addChildNode(marker)

        player = Human(role: .player, seed: 42, miami: true)
        player.state = .idle
        scene.rootNode.addChildNode(player.node)
        loadCity("Miami", at: nil)
        applyCharacterLook()
        missions = Story.missions()
        NotificationCenter.default.addObserver(forName: Settings.changed, object: nil, queue: .main) { [weak self] _ in
            self?.missions = Story.missions()
        }
    }

    /// Graphics preset from the phone settings.
    func applyQuality(high: Bool) {
        guard let sun = sunNode.light else { return }
        #if targetEnvironment(simulator)
        _ = high
        #else
        sun.shadowMapSize = high ? CGSize(width: 4096, height: 4096) : CGSize(width: 2048, height: 2048)
        sun.shadowSampleCount = high ? 8 : 2
        sun.maximumShadowDistance = high ? 220 : 120
        cameraNode.camera?.screenSpaceAmbientOcclusionIntensity = high ? 0.7 : 0
        cameraNode.camera?.bloomIntensity = high ? 0.4 : 0.25
        #endif
    }

    private func setupLights() {
        setupRain()
        let sun = SCNLight()
        sun.type = .directional
        sun.castsShadow = true
        sun.shadowMode = .deferred
        #if targetEnvironment(simulator)
        sun.shadowSampleCount = 4
        sun.shadowMapSize = CGSize(width: 2048, height: 2048)
        sun.maximumShadowDistance = 160
        #else
        sun.shadowSampleCount = 8
        sun.shadowMapSize = CGSize(width: 4096, height: 4096)
        sun.maximumShadowDistance = 220
        #endif
        sun.shadowRadius = 1.5
        sun.shadowCascadeCount = 3
        sun.shadowCascadeSplittingFactor = 0.5
        sun.automaticallyAdjustsShadowProjection = true
        sun.shadowColor = UIColor(white: 0, alpha: 0.55)
        sunNode.light = sun
        scene.rootNode.addChildNode(sunNode)
        let moon = SCNLight()
        moon.type = .directional
        moon.color = UIColor(red: 0.55, green: 0.65, blue: 1, alpha: 1)
        moon.intensity = 0
        moonNode.light = moon
        moonNode.eulerAngles = SCNVector3(-0.9, 0.7, 0)
        scene.rootNode.addChildNode(moonNode)
        let amb = SCNLight()
        amb.type = .ambient
        amb.intensity = 200
        ambientNode.light = amb
        scene.rootNode.addChildNode(ambientNode)
        for _ in 0..<4 {
            let l = SCNLight()
            l.type = .omni
            l.color = UIColor(red: 1, green: 0.8, blue: 0.55, alpha: 1)
            l.intensity = 0
            l.attenuationStartDistance = 1
            l.attenuationEndDistance = 24
            let n = SCNNode()
            n.light = l
            scene.rootNode.addChildNode(n)
            lampLights.append(n)
        }
        scene.fogStartDistance = 150
        scene.fogEndDistance = 1100
        scene.fogDensityExponent = 1.4
    }

    // MARK: city
    func loadCity(_ key: String, at: V2?) {
        clearPopulation()
        city?.root.removeFromParentNode()
        cityKey = key
        setupCinematic(miami: key.lowercased().contains("miami"))
        if let c = cityCache[key] {
            city = c
        } else if let d = CityData.load(key) {
            let c = City(data: d)
            c.build()
            cityCache[key] = c
            city = c
        }
        scene.rootNode.addChildNode(city.root)
        let start = at ?? city.data.spawn
        player.place(start, heading: -Float.pi / 2)
        player.node.isHidden = false
        player.state = .idle
        camYaw = -Float.pi / 2
        updateSky(force: true)
        prefillPopulation()
        ensureSites()
    }

    // MARK: messages
    func showBig(_ title: String, _ sub: String, _ color: UIColor, _ seconds: Float) {
        bigTitle = title; bigSub = sub; bigColor = color; bigTime = seconds
    }
    func notify(_ text: String, _ seconds: Float = 4) { notification = text; notifTime = seconds }

    // MARK: main loop
    func update(_ dtIn: Float) {
        let dt = min(dtIn, 1.0 / 20)
        simTime += dt
        hornTimer = max(0, hornTimer - dt)
        if !freezeTime { hours += dt * timeScale / 3600 }
        if hours >= 24 { hours -= 24 }
        bigTime = max(0, bigTime - dt)
        notifTime = max(0, notifTime - dt)
        city.updateSignals(time: simTime)

        updateEconomy(dt)
        if eco.inside != nil {
            // inside a building: only the player, time of day and the camera run
            updatePlayer(dt)
            updateSky(force: false, dt: dt)
            // indoors: no sun, soft ambient, the room's own lamps do the work
            sunNode.light?.intensity = 0
            moonNode.light?.intensity = 0
            ambientNode.light?.intensity = 330
            ambientNode.light?.color = UIColor(red: 1, green: 0.95, blue: 0.88, alpha: 1)
            scene.lightingEnvironment.intensity = 0.6
            cameraNode.camera?.exposureOffset = -0.2
            cameraNode.camera?.bloomIntensity = 0.15
            cameraNode.camera?.bloomThreshold = 1.4
            updateCamera(dt)
            return
        }
        if respawnTimer >= 0 { updateRespawn(dt) }
        else { updatePlayer(dt) }
        updateCars(dt)
        updateVehicleFX(dt)
        updatePeds(dt)
        resolveCarCollisions()
        resolveCarPedCollisions()
        updatePopulation(dt)
        updateWanted(dt)
        updateCombatWorld(dt)
        updatePoliceAir(dt)
        if missionsEnabled { updateMissions(dt) }
        updateMarker(dt)
        updateWeather(dt)
        updateSky(force: false, dt: dt)
        updateLampLights()
        updateCamera(dt)
        rainNode.position = SCNVector3(cameraNode.position.x, cameraNode.position.y + 14, cameraNode.position.z)
        // thinner haze when looking down from high up (aerial views stay crisp)
        let camY = Float(cameraNode.position.y)
        scene.fogEndDistance = CGFloat(baseFogEnd * (1 + max(0, camY - 15) / 45))
        scene.fogStartDistance = CGFloat((city.isMiami ? 250 : 140) + max(0, camY - 15) * 4)
    }

    // MARK: weather
    /// 0 = clear, 1 = tropical downpour.
    private(set) var rain: Float = 0
    /// Cloud cover 0..1 (follows rain, plus fair-weather cumulus).
    private(set) var cloudCover: Float = 0.3
    /// Scripted override (screenshots, missions).
    var forceRain: Float? = nil
    private var rainTarget: Float = 0
    private var weatherTimer: Float = 140
    private var lightning: Float = 0
    private let rainNode = SCNNode()
    private var rainSystem: SCNParticleSystem?

    private func setupRain() {
        let ps = SCNParticleSystem()
        ps.particleImage = Tex.raindrop()
        ps.birthRate = 0
        ps.particleLifeSpan = 0.9
        ps.emitterShape = SCNBox(width: 46, height: 2, length: 46, chamferRadius: 0)
        ps.birthLocation = .volume
        ps.emittingDirection = SCNVector3(0.08, -1, 0.04)
        ps.spreadingAngle = 3
        ps.particleVelocity = 24
        ps.particleVelocityVariation = 4
        ps.particleSize = 0.035
        ps.stretchFactor = 0.045
        ps.particleColor = UIColor(red: 0.8, green: 0.85, blue: 0.95, alpha: 0.32)
        ps.blendMode = .alpha
        ps.isAffectedByGravity = false
        ps.isLightingEnabled = false
        ps.sortingMode = .none
        ps.isLocal = false
        rainNode.addParticleSystem(ps)
        rainNode.castsShadow = false
        scene.rootNode.addChildNode(rainNode)
        rainSystem = ps
    }

    private func updateWeather(_ dt: Float) {
        weatherTimer -= dt
        if weatherTimer <= 0 {
            weatherTimer = rng.range(150, 320)
            // Miami: short tropical showers; New York: longer, greyer rain
            rainTarget = rng.chance(city.isMiami ? 0.28 : 0.33) ? rng.range(0.55, 1) : 0
        }
        let target = forceRain ?? rainTarget
        rain += (target - rain) * (forceRain != nil ? 1 : damp(0.06, dt))
        cloudCover = clampf(0.28 + rain * 0.9, 0, 1)
        rainSystem?.birthRate = CGFloat(rain * rain * 5200)
        city.setWet(rain)
        // lightning in heavy rain (thunder follows with a distance delay)
        lightning = max(0, lightning - dt * 5)
        if rain > 0.75 && rng.chance(dt * 0.05) {
            lightning = 1
            GameAudio.shared?.thunder(delay: Double(rng.range(0.6, 3.5)), strength: rng.range(0.5, 1))
        }
    }

    // MARK: player
    private func nearestEnterableCar() -> Car? {
        var best: Car? = nil
        var bd: Float = 1e9
        for c in cars where !c.wrecked {
            let d = dist2(c.pos, player.pos) - c.spec.length * 0.5
            if d < 2.6 && d < bd { bd = d; best = c }
        }
        return best
    }

    private func updatePlayer(_ dt: Float) {
        prompt = ""
        if player.state == .dead || player.state == .knocked {
            player.updateFallen(dt, colliders: city.colliders)
            if player.state == .dead && respawnTimer < 0 { startRespawn(busted: false) }
            return
        }
        let look = input.consumeLook()
        camYaw += look.x * 0.006
        camPitch = clampf(camPitch + look.y * 0.004, -0.15, 1.1)

        if let car = playerCar {
            car.throttle = input.move.y
            car.steerInput = input.move.x
            car.handbrake = input.brakeHeld
            if input.consume(&input.hornPressed) { panicNear(car.pos, radius: 25); hornTimer = 0.7 }
            prompt = ""
            let tookEnter = ecoCarInteraction(car)
            if !tookEnter && input.consume(&input.enterPressed) { exitCar() }
            _ = input.consume(&input.jumpPressed)
            _ = input.consume(&input.punchPressed)
            if car.speed > 12 && !car.isPolice { recklessTimer += dt } else { recklessTimer = 0 }
            if recklessTimer > 25 { recklessTimer = 0; reportCrime(.reckless, at: car.pos) }
            if car.wrecked { prompt = L("Vehicle wrecked — press EXIT", "السيارة تعطلت — اضغط نزول") }
            return
        }
        // on foot
        let f = dirOf(camYaw), r = rightOf(f)
        var mv = f * input.move.y + r * input.move.x
        let mag = min(1, len2(mv))
        if mag > 0.01 { mv = norm2(mv) * mag }
        let speed: Float = input.runHeld ? 6.8 : (mag > 0.75 ? 4.2 : 1.7 + 2.5 * mag)
        let target = mv * speed
        player.vel += (target - player.vel) * damp(10, dt)
        if mag > 0.05 {
            let want = headingOf(mv)
            player.heading += wrapAngle(want - player.heading) * damp(12, dt)
        }
        player.pos += player.vel * dt
        if eco.inside != nil { clampToInterior() } else { city.colliders.resolve(&player.pos, radius: 0.35) }
        // cars block the player
        for c in cars {
            let rel = player.pos - c.pos
            if len2(rel) > c.spec.length { continue }
            let cf = dirOf(c.heading), cr = rightOf(cf)
            let lf = dot2(rel, cf), lr = dot2(rel, cr)
            let hx = c.spec.length / 2 + 0.3, hz = c.spec.width / 2 + 0.3
            if abs(lf) < hx && abs(lr) < hz {
                if hx - abs(lf) < hz - abs(lr) { player.pos += cf * ((hx - abs(lf)) * (lf > 0 ? 1 : -1)) }
                else { player.pos += cr * ((hz - abs(lr)) * (lr > 0 ? 1 : -1)) }
            }
        }
        // jump
        if input.consume(&input.jumpPressed) && player.y <= 0.001 { player.vy = 4.6 }
        player.vy -= 9.81 * dt
        player.y = max(0, player.y + player.vy * dt)
        if player.y <= 0 { player.vy = 0 }
        player.state = len2(player.vel) > 0.2 ? .walking : .idle
        // weapons (guns consume the attack button themselves)
        updatePlayerCombat(dt)
        // punch
        player.punchTimer = max(0, player.punchTimer - dt)
        if combat.weapon == .fists && input.consume(&input.punchPressed) && player.punchTimer <= 0 {
            player.punchTimer = 0.35
            let fwd = dirOf(player.heading)
            for h in peds + footCops where !h.isDead && h.state != .knocked {
                let rel = h.pos - player.pos
                if len2(rel) < 1.6 && dot2(norm2(rel), fwd) > 0.3 {
                    h.health -= 34
                    let lethal = h.health <= 0
                    h.knockDown(impulse: fwd * 3, lethal: lethal)
                    reportCrime(h.role == .cop ? (lethal ? .killCop : .assaultCop) : (lethal ? .killPed : .hitPed), at: h.pos)
                    panicNear(h.pos, radius: 30)
                    break
                }
            }
        }
        if ecoFootInteraction() {
            // shop / property / interior prompt handled
        } else if let c = nearestEnterableCar() {
            prompt = (c.driver != nil ? L("Steal ", "سرقة ") : L("Enter ", "ركوب ")) + c.spec.name
            if input.consume(&input.enterPressed) { enterCar(c) }
        } else {
            _ = input.consume(&input.enterPressed)
        }
        _ = input.consume(&input.hornPressed)
        player.sync(dt)
    }
    private var recklessTimer: Float = 0

    func enterCar(_ c: Car) {
        if let d = c.driver {
            // carjack: the driver is thrown out and runs
            d.place(c.driverExit, heading: c.heading + Float.pi / 2)
            d.state = .fleeing
            d.stateTimer = 10
            d.panicFrom = player.pos
            d.node.isHidden = false
            if d.node.parent == nil { scene.rootNode.addChildNode(d.node) }
            if !peds.contains(where: { $0 === d }) { peds.append(d) }
            c.driver = nil
            reportCrime(.carjack, at: c.pos)
        }
        playerCar = c
        player.aiming = false
        c.mode = .player
        c.handbrake = false
        player.state = .inCar
        player.node.isHidden = true
        camYaw = c.heading
    }

    func exitCar() {
        guard let c = playerCar else { return }
        c.mode = .parked
        c.throttle = 0
        c.steerInput = 0
        c.handbrake = true
        c.enableHeadlightBeam(false)
        var p = c.driverExit
        city.colliders.resolve(&p, radius: 0.4)
        player.place(p, heading: c.heading)
        player.vel = V2(0, 0)
        player.state = .idle
        player.node.isHidden = false
        playerCar = nil
        camYaw = c.heading
    }

    /// For screenshots / scripted scenes.
    func putPlayerInNewCar(_ model: CarModel, paint: UInt32, at p: V2, heading: Float) {
        if playerCar != nil { exitCar() }
        let c = Car(model: model, paint: paint)
        c.place(p, heading: heading)
        scene.rootNode.addChildNode(c.node)
        cars.append(c)
        enterCar(c)
    }

    /// Cutscene car: physics only, driven by whoever sets throttle/steerInput (mode .player, never the player's car).
    @discardableResult
    func spawnScriptedCar(_ model: CarModel, paint: UInt32, at p: V2, heading: Float) -> Car {
        let c = Car(model: model, paint: paint)
        c.place(p, heading: heading)
        c.mode = .player
        c.handbrake = false
        scene.rootNode.addChildNode(c.node)
        cars.append(c)
        return c
    }

    /// Removes AI cars from a corridor so a cutscene car has a clear run.
    func clearTraffic(along p: V2, dir: V2, length: Float, halfWidth: Float) {
        let side = rightOf(dir)
        cars.removeAll { c in
            if c === playerCar || c.mode == .player { return false }
            let rel = c.pos - p
            let a = dot2(rel, dir), s = abs(dot2(rel, side))
            if a > -80 && a < length && s < halfWidth {
                c.node.removeFromParentNode()
                return true
            }
            return false
        }
    }

    /// Lane point + heading on the named road closest to `near` (outer lane, legal direction).
    func roadPoint(_ name: String, near: V2) -> (V2, Float)? {
        let g = city.graph
        var best: (V2, Float, Float)? = nil
        for (i, e) in g.edges.enumerated() where e.name == name {
            let c = closestOnSegment(near, g.nodes[e.a].p, g.nodes[e.b].p).point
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

    func removeScriptedCars(_ list: [Car]) {
        for c in list where c !== playerCar { c.node.removeFromParentNode() }
        cars.removeAll { c in c !== playerCar && list.contains { $0 === c } }
    }

    func placePlayerOnFoot(_ p: V2, heading: Float) {
        if playerCar != nil { exitCar() }
        player.place(p, heading: heading)
        camYaw = heading
    }

    // MARK: cars
    private func spawnCar(_ model: CarModel, paint: UInt32, at p: V2, heading: Float, driver: Bool) -> Car? {
        for c in cars where distSq2(c.pos, p) < 49 { return nil }
        if distSq2(player.pos, p) < 25 { return nil }
        let c = Car(model: model, paint: paint)
        c.place(p, heading: heading)
        scene.rootNode.addChildNode(c.node)
        if driver {
            let h = Human(role: model == .police ? .cop : .civilian, seed: rng.next(), miami: city.isMiami)
            h.state = .inCar
            h.car = c
            c.driver = h
        }
        cars.append(c)
        return c
    }

    private func pickModel() -> CarModel {
        let r = rng.float()
        if !city.isMiami {
            if r < 0.30 { return .taxi }
            if r < 0.52 { return .sedan }
            if r < 0.68 { return .suv }
            if r < 0.76 { return .van }
            if r < 0.80 { return .bus }
            if r < 0.85 { return .pickup }
            if r < 0.91 { return .sports }
            if r < 0.95 { return .muscle }
            return .police
        }
        if r < 0.17 { return .convertible }
        if r < 0.32 { return .sports }
        if r < 0.52 { return .suv }
        if r < 0.70 { return .sedan }
        if r < 0.80 { return .pickup }
        if r < 0.88 { return .muscle }
        if r < 0.92 { return .taxi }
        if r < 0.96 { return .van }
        return .police
    }

    private func pickPaint(_ m: CarModel) -> UInt32 {
        switch m {
        case .taxi: return city.isMiami ? 0xF4F4F4 : 0xF7B500
        case .bus: return 0x2F5DA8
        case .police: return 0x101418
        default:
            let miami: [UInt32] = [0xF4F4F2, 0xF4F4F2, 0x0D0D0F, 0xC0C3C7, 0xE53935, 0x00ACC1, 0xFF7043, 0xFDD835, 0x1E88E5, 0x7E57C2, 0xF06292]
            let ny: [UInt32] = [0xF4F4F2, 0xF4F4F2, 0x0D0D0F, 0x0D0D0F, 0x5E6266, 0x5E6266, 0xA9ACB0, 0xA9ACB0, 0x1F3F7A, 0x9E1B1B, 0x2E4A3A, 0x6A0F1C]
            let pal = city.isMiami ? miami : ny
            return pal[rng.int(pal.count)]
        }
    }

    private func spawnTraffic(inner: Float, outer: Float) {
        guard let s = city.randomLaneSpot(near: playerPos, inner: inner, outer: outer, rng: &rng) else { return }
        let g = city.graph
        let p = g.lanePoint(s.edge, forward: s.forward, lane: s.lane, along: s.along)
        let m = pickModel()
        guard let c = spawnCar(m, paint: pickPaint(m), at: p, heading: headingOf(g.dir(s.edge, forward: s.forward)), driver: true) else { return }
        c.mode = .traffic
        c.edge = s.edge; c.forward = s.forward; c.lane = s.lane; c.along = s.along
        let e = g.edges[s.edge]
        c.cruise = (e.kind == "avenue" ? 13 : 10) * rng.range(0.85, 1.1) * (m == .bus ? 0.8 : 1)
        c.vel = g.dir(s.edge, forward: s.forward) * c.cruise * 0.7
    }

    private func spawnParked(inner: Float, outer: Float) {
        let g = city.graph
        for _ in 0..<10 {
            let a = rng.range(0, 6.283), d = rng.range(inner, outer)
            let q = playerPos + dirOf(a) * d
            guard let ne = g.nearestEdge(q, maxDist: 60) else { continue }
            let e = g.edges[ne.edge]
            if e.kind == "avenue" && rng.chance(0.6) { continue }
            let ca = g.nodes[e.a].clear + 8, cb = g.nodes[e.b].clear + 8
            if ne.along < ca || ne.along > e.length - cb { continue }
            let side: Float = rng.chance(0.5) ? 1 : -1
            let p = g.nodes[e.a].p + e.dir * ne.along + rightOf(e.dir) * (e.width * 0.5 - 1.25) * side
            let h = headingOf(side > 0 ? e.dir : -e.dir)
            let models: [CarModel] = [.sedan, .suv, .sedan, .sports, .muscle, .van, .pickup, city.isMiami ? .convertible : .taxi]
            let m = models[rng.int(models.count)]
            if let c = spawnCar(m, paint: pickPaint(m), at: p, heading: h, driver: false) {
                c.mode = .parked
                c.handbrake = true
                return
            }
        }
    }

    private func updateCars(_ dt: Float) {
        let g = city.graph
        for c in cars {
            switch c.mode {
            case .traffic, .flee: driveTraffic(c, dt, g: g)
            case .pursuit: drivePursuit(c, dt, g: g)
            case .parked:
                c.throttle = 0
                c.handbrake = true
            case .player: break
            }
            if c.mode == .parked && c.speed < 0.05 { c.syncNode(dt: dt, night: night); continue }
            c.physics(dt, colliders: city.colliders)
            c.syncNode(dt: dt, night: night)
        }
        // headlight beam only on the player's car at night
        playerCar?.enableHeadlightBeam(night > 0.4)
        let blink = Int(simTime * 6) % 2 == 0
        CarFactory.sirenRed.emission.intensity = (wanted > 0 || forceSirens) ? (blink ? 6 : 0.2) : 0.2
        CarFactory.sirenBlue.emission.intensity = (wanted > 0 || forceSirens) ? (blink ? 0.2 : 6) : 0.2
        CarFactory.headlight.emission.intensity = CGFloat(0.3 + night * 5)
        CarFactory.taillight.emission.intensity = CGFloat(0.4 + night * 3)
        CarFactory.taxiSign.emission.intensity = CGFloat(0.5 + night * 2.5)
    }

    private func steerTo(_ c: Car, _ target: V2) -> Float {
        let local = target - c.pos
        let ang = wrapAngle(headingOf(local) - c.heading)
        return clampf(ang * 2.4, -1, 1)
    }

    private var nextChoice: [ObjectIdentifier: (Int, Bool)] = [:]

    private func driveTraffic(_ c: Car, _ dt: Float, g: RoadGraph) {
        if c.wrecked || c.edge < 0 { c.throttle = 0; return }
        let aggressive = c.mode == .flee
        let d = g.dir(c.edge, forward: c.forward)
        let len = g.edges[c.edge].length
        let start = g.nodes[g.startNode(c.edge, forward: c.forward)].p
        c.along = dot2(c.pos - start, d)
        let id = ObjectIdentifier(c)
        if c.along > len - 30 && nextChoice[id] == nil {
            if let n = g.pickNext(from: c.edge, forward: c.forward, rng: &rng, vehicle: true) { nextChoice[id] = (n.edge, n.forward) }
        }
        if c.along >= len - 0.5 {
            if let n = nextChoice[id] {
                c.edge = n.0; c.forward = n.1
                c.lane = min(c.lane, max(0, g.lanes(c.edge, forward: c.forward) - 1))
                nextChoice[id] = nil
                let s2 = g.nodes[g.startNode(c.edge, forward: c.forward)].p
                c.along = max(0, dot2(c.pos - s2, g.dir(c.edge, forward: c.forward)))
            } else { c.throttle = -1; return }
        }
        let look = max(6, c.speed * 0.8 + 5)
        let curLen = g.edges[c.edge].length
        var target: V2
        if c.along + look <= curLen {
            target = g.lanePoint(c.edge, forward: c.forward, lane: c.lane, along: c.along + look)
        } else if let n = nextChoice[id] {
            let lane = min(c.lane, max(0, g.lanes(n.0, forward: n.1) - 1))
            target = g.lanePoint(n.0, forward: n.1, lane: lane, along: c.along + look - curLen)
        } else {
            target = g.lanePoint(c.edge, forward: c.forward, lane: c.lane, along: curLen)
        }
        c.steerInput = steerTo(c, target)
        var desired = aggressive ? c.cruise * 1.5 : c.cruise
        let toEnd = curLen - c.along
        if let n = nextChoice[id], dot2(g.dir(n.0, forward: n.1), g.dir(c.edge, forward: c.forward)) < 0.7, toEnd < 28 {
            desired = min(desired, aggressive ? 11 : 6.5)
        }
        // traffic light
        let endN = g.endNode(c.edge, forward: c.forward)
        if !aggressive && g.nodes[endN].signal {
            let st = g.signalState(travelDir: g.dir(c.edge, forward: c.forward), time: simTime)
            let stopAt = curLen - g.nodes[endN].clear - 1.2 - c.spec.length * 0.5
            let dist = stopAt - c.along
            if st != 0 && dist > -0.5 && (st == 2 || dist > c.speed * 1.1) {
                desired = min(desired, max(0, dist * 0.55))
            }
        }
        // keep distance to whatever is ahead
        let f = dirOf(c.heading), r = rightOf(f)
        for o in cars where o !== c {
            let rel = o.pos - c.pos
            let fd = dot2(rel, f)
            if fd <= 0 || fd > 40 { continue }
            if abs(dot2(rel, r)) > 2.3 { continue }
            let gap = fd - (c.spec.length + o.spec.length) * 0.5 - 2.2
            desired = min(desired, max(0, gap * 0.6))
        }
        if playerCar == nil {
            let rel = player.pos - c.pos
            let fd = dot2(rel, f)
            if fd > 0 && fd < 16 && abs(dot2(rel, r)) < 1.8 { desired = min(desired, max(0, (fd - c.spec.length * 0.5 - 2) * 0.5)) }
        }
        for h in peds where h.state == .walking || h.state == .fleeing {
            let rel = h.pos - c.pos
            let fd = dot2(rel, f)
            if fd > 0 && fd < 12 && abs(dot2(rel, r)) < 1.6 { desired = min(desired, max(0, (fd - c.spec.length * 0.5 - 1.5) * 0.5)) }
        }
        let vf = c.forwardSpeed
        let err = desired - vf
        c.throttle = clampf(err * 0.45, -1, 1)
        c.handbrake = false
        if desired < 0.2 && vf < 0.4 { c.throttle = 0 }
        if desired > 3 && c.speed < 0.6 { c.timeStuck += dt } else { c.timeStuck = max(0, c.timeStuck - dt) }
    }

    private func drivePursuit(_ c: Car, _ dt: Float, g: RoadGraph) {
        if c.wrecked { c.throttle = 0; return }
        let target = playerPos
        let dist = dist2(c.pos, target)
        if c.reverseTimer > 0 {
            c.reverseTimer -= dt
            c.throttle = -1
            c.steerInput = -c.steerInput
            return
        }
        var aim = target
        var desired: Float = c.spec.top * 0.72
        if dist > 45 || city.colliders.blocked(c.pos, target) {
            c.repathTimer -= dt
            if c.repathTimer <= 0 || c.path.isEmpty {
                c.repathTimer = 1.5
                if let a = g.nearestNode(c.pos), let b = g.nearestNode(target) {
                    c.path = g.route(from: a, to: b, vehicle: false).map { g.nodes[$0].p }
                    c.pathIndex = 0
                    if c.path.count > 1 && dist2(c.path[0], c.pos) < 25 { c.pathIndex = 1 }
                }
            }
            if c.pathIndex < c.path.count {
                aim = c.path[c.pathIndex]
                if dist2(aim, c.pos) < 12 { c.pathIndex += 1 }
                let ang = abs(wrapAngle(headingOf(aim - c.pos) - c.heading))
                if ang > 0.6 { desired = 9 }
            }
        } else {
            desired = playerCar == nil ? max(0, (dist - 7) * 0.9) : min(c.spec.top * 0.85, dist * 1.3 + 10)
        }
        c.steerInput = steerTo(c, aim)
        let err = desired - c.forwardSpeed
        c.throttle = clampf(err * 0.5, -1, 1)
        c.handbrake = abs(wrapAngle(headingOf(aim - c.pos) - c.heading)) > 1.2 && c.speed > 10
        if c.throttle > 0.5 && c.speed < 0.8 { c.timeStuck += dt } else { c.timeStuck = 0 }
        if c.timeStuck > 1.4 { c.timeStuck = 0; c.reverseTimer = 1.3 }
    }

    // MARK: collisions
    private func resolveCarCollisions() {
        let n = cars.count
        if n < 2 { return }
        for i in 0..<(n - 1) {
            let a = cars[i]
            for j in (i + 1)..<n {
                let b = cars[j]
                let reach = (a.spec.length + b.spec.length) * 0.5 + 0.5
                if distSq2(a.pos, b.pos) > reach * reach { continue }
                let fa = dirOf(a.heading), fb = dirOf(b.heading)
                let ra = a.spec.width * 0.55, rb = b.spec.width * 0.55
                let ka = max(1, Int(a.spec.length / (a.spec.width * 0.9))), kb = max(1, Int(b.spec.length / (b.spec.width * 0.9)))
                var hit = false
                for ia in 0...ka {
                    let pa = a.pos + fa * ((Float(ia) / Float(ka) - 0.5) * (a.spec.length - a.spec.width))
                    for ib in 0...kb {
                        let pb = b.pos + fb * ((Float(ib) / Float(kb) - 0.5) * (b.spec.length - b.spec.width))
                        let d = pb - pa
                        let dd = len2(d)
                        if dd >= ra + rb || dd < 1e-4 { continue }
                        let nrm = d / dd
                        let pen = ra + rb - dd
                        let wa = b.spec.mass / (a.spec.mass + b.spec.mass)
                        a.pos -= nrm * pen * wa
                        b.pos += nrm * pen * (1 - wa)
                        let rv = dot2(b.vel - a.vel, nrm)
                        if rv < 0 {
                            let jImp = -(1.3) * rv / (1 / a.spec.mass + 1 / b.spec.mass)
                            a.vel -= nrm * (jImp / a.spec.mass)
                            b.vel += nrm * (jImp / b.spec.mass)
                            if -rv > 4 {
                                a.applyDamage(rv * rv * 0.12)
                                b.applyDamage(rv * rv * 0.12)
                                hit = true
                            }
                        }
                    }
                }
                if hit {
                    if let pc = playerCar, pc === a || pc === b {
                        let other = pc === a ? b : a
                        if other.isPolice { reportCrime(.hitPolice, at: other.pos) }
                        if other.wrecked && other.mode != .parked { reportCrime(.destroyCar, at: other.pos) }
                        if let d = other.driver, other.mode == .traffic, other.speed < 3 {
                            // angry or scared drivers floor it
                            other.mode = .flee
                            _ = d
                        }
                    }
                }
            }
        }
    }

    private func resolveCarPedCollisions() {
        var victims: [Human] = peds + footCops
        if playerCar == nil { victims.append(player) }
        for c in cars where c.speed > 0.5 {
            let f = dirOf(c.heading), r = rightOf(f)
            for h in victims where h.state != .dead && h.state != .inCar {
                let rel = h.pos - c.pos
                if len2(rel) > c.spec.length { continue }
                let lf = dot2(rel, f), lr = dot2(rel, r)
                let hx = c.spec.length * 0.5 + 0.3, hz = c.spec.width * 0.5 + 0.3
                if abs(lf) > hx || abs(lr) > hz { continue }
                let s = c.speed
                if s > 3.5 && h.state != .knocked {
                    h.health -= s * s * 0.9
                    let lethal = h.health <= 0
                    let side = norm2(rel)
                    h.knockDown(impulse: c.vel * 0.85 + side * 2, lethal: lethal)
                    c.vel *= 0.93
                    if c === playerCar {
                        reportCrime(h.role == .cop ? (lethal ? .killCop : .assaultCop) : (lethal ? .killPed : .hitPed), at: h.pos)
                        panicNear(h.pos, radius: 35)
                    }
                } else {
                    // shove aside
                    if hx - abs(lf) < hz - abs(lr) { h.pos += f * ((hx - abs(lf)) * (lf > 0 ? 1 : -1)) }
                    else { h.pos += r * ((hz - abs(lr)) * (lr > 0 ? 1 : -1)) }
                }
            }
        }
    }

    // MARK: pedestrians
    private func spawnPed(at p: V2, role: HumanRole) -> Human {
        let h = Human(role: role, seed: rng.next(), miami: city.isMiami)
        h.place(p, heading: rng.range(0, 6.28))
        scene.rootNode.addChildNode(h.node)
        peds.append(h)
        return h
    }

    private func spawnWalker(inner: Float, outer: Float) {
        let g = city.graph
        for _ in 0..<8 {
            let q = playerPos + dirOf(rng.range(0, 6.283)) * rng.range(inner, outer)
            guard let ne = g.nearestEdge(q, maxDist: 70) else { continue }
            let e = g.edges[ne.edge]
            let side: Float = rng.chance(0.5) ? 1 : -1
            let p = g.nodes[e.a].p + e.dir * ne.along + rightOf(e.dir) * g.sidewalkOffset(ne.edge) * side
            if dist2(p, playerPos) < inner * 0.7 { continue }
            let role: HumanRole = rng.chance(0.08) ? .jogger : (rng.chance(0.3) ? .tourist : .civilian)
            let h = spawnPed(at: p, role: role)
            h.edge = ne.edge
            h.forward = rng.chance(0.5)
            h.along = h.forward ? ne.along : e.length - ne.along
            h.side = h.forward ? side : -side
            h.state = .walking
            return
        }
    }

    private func spawnIdler(inner: Float, outer: Float) {
        guard let p = city.randomLeisureSpot(near: playerPos, within: outer, rng: &rng), dist2(p, playerPos) > inner * 0.5 else { return }
        let h = spawnPed(at: p, role: rng.chance(0.2) ? .jogger : .tourist)
        h.state = .idle
        h.idleSpot = p
        h.stateTimer = rng.range(30, 200)
        let onSand = city.data.areas.contains { $0.type == "sand" && pointInPolygon(p, $0.pts) }
        h.pose = onSand ? [0, 1, 2, 2][rng.int(4)] : (rng.chance(0.3) ? 1 : 0)
        if h.role == .jogger { h.state = .walking; h.edge = -1 }
    }

    private func updatePeds(_ dt: Float) {
        let g = city.graph
        for h in peds + footCops {
            switch h.state {
            case .dead, .knocked:
                h.updateFallen(dt, colliders: city.colliders)
                continue
            case .inCar:
                continue
            case .walking:
                if h.edge < 0 {
                    // joggers in parks wander between leisure spots
                    if dist2(h.pos, h.idleSpot) < 2 || h.idleSpot == V2(0, 0) {
                        h.idleSpot = city.randomLeisureSpot(near: h.pos, within: 120, rng: &rng) ?? h.pos + dirOf(rng.range(0, 6.28)) * 20
                    }
                    let d = norm2(h.idleSpot - h.pos)
                    h.vel = d * h.walkSpeed
                } else {
                    h.along += h.walkSpeed * dt
                    let len = g.edges[h.edge].length
                    if h.along > len {
                        if let n = g.pickNext(from: h.edge, forward: h.forward, rng: &rng, vehicle: false) {
                            h.edge = n.edge; h.forward = n.forward; h.along = 0
                        } else { h.forward.toggle(); h.along = 0; h.side = -h.side }
                    }
                    let d = g.dir(h.edge, forward: h.forward)
                    let s = g.nodes[g.startNode(h.edge, forward: h.forward)].p
                    let tgt = s + d * min(h.along + 1.5, g.edges[h.edge].length) + rightOf(d) * g.sidewalkOffset(h.edge) * h.side
                    let to = tgt - h.pos
                    h.vel = len2(to) > 0.05 ? norm2(to) * h.walkSpeed : V2(0, 0)
                }
            case .fleeing:
                h.stateTimer -= dt
                let away = norm2(h.pos - h.panicFrom)
                h.vel = away * 4.6
                if h.stateTimer <= 0 {
                    h.state = .walking
                    if let ne = g.nearestEdge(h.pos) { h.edge = ne.edge; h.forward = true; h.along = ne.along; h.side = 1 }
                }
            case .idle:
                h.vel = V2(0, 0)
                h.stateTimer -= dt
            case .arresting:
                let to = player.pos - h.pos
                let d = len2(to)
                h.vel = d > 1.1 ? norm2(to) * (d > 6 ? 5.2 : 2.5) : V2(0, 0)
            }
            if len2(h.vel) > 0.05 { h.heading += wrapAngle(headingOf(h.vel) - h.heading) * damp(8, dt) }
            h.pos += h.vel * dt
            city.colliders.resolve(&h.pos, radius: 0.3)
            h.sync(dt)
        }
    }

    func panicNear(_ p: V2, radius: Float) {
        for h in peds where h.state == .walking || h.state == .idle {
            if distSq2(h.pos, p) < radius * radius {
                h.state = .fleeing
                h.panicFrom = p
                h.stateTimer = rng.range(5, 10)
                h.pose = 0
            }
        }
        // drivers floor it away from danger
        for c in cars where c.mode == .traffic && c.driver != nil && distSq2(c.pos, p) < radius * radius * 0.6 {
            c.mode = .flee
            c.cruise = min(c.spec.top * 0.7, 22)
        }
    }

    // MARK: population
    private func clearPopulation() {
        for c in cars where c !== playerCar { c.node.removeFromParentNode() }
        cars.removeAll { $0 !== playerCar }
        for h in peds + footCops { h.node.removeFromParentNode() }
        peds.removeAll()
        footCops.removeAll()
        nextChoice.removeAll()
    }

    private var popTimer: Float = 0
    private func updatePopulation(_ dt: Float) {
        let me = playerPos
        let despawn: Float = 260
        cars.removeAll { c in
            if c === playerCar || c === followTarget { return false }
            let far = dist2(c.pos, me) > despawn
            let stuck = c.timeStuck > 14 && dist2(c.pos, me) > 40
            if far || stuck {
                c.node.removeFromParentNode()
                nextChoice[ObjectIdentifier(c)] = nil
                return true
            }
            return false
        }
        peds.removeAll { h in
            let limit: Float = h.isDead ? 120 : 190
            if dist2(h.pos, me) > limit || (h.isDead && h.deadTimer > 40) || (h.state == .idle && h.stateTimer < 0 && dist2(h.pos, me) > 50) {
                h.node.removeFromParentNode()
                return true
            }
            return false
        }
        popTimer -= dt
        if popTimer > 0 { return }
        popTimer = 0.2
        let density: Float = (hours > 7 && hours < 10) || (hours > 16 && hours < 20) ? 1.15 : (hours < 5 ? 0.55 : 1)
        let moving = cars.filter { $0.mode == .traffic || $0.mode == .flee }.count
        if moving < Int(Float(trafficTarget) * density) { spawnTraffic(inner: 120, outer: 220) }
        if cars.filter({ $0.mode == .parked }).count < parkedTarget { spawnParked(inner: 70, outer: 190) }
        let alive = peds.filter { !$0.isDead }.count
        if alive < Int(Float(pedTarget) * (hours < 5 ? 0.4 : 1)) {
            if rng.chance(city.isMiami ? 0.35 : 0.15) { spawnIdler(inner: 60, outer: 160) } else { spawnWalker(inner: 60, outer: 170) }
        }
    }

    /// Fill the streets instantly (city load / screenshots).
    func prefillPopulation() {
        for _ in 0..<trafficTarget { spawnTraffic(inner: 12, outer: 200) }
        for _ in 0..<parkedTarget { spawnParked(inner: 10, outer: 150) }
        for _ in 0..<(pedTarget * 2 / 3) { spawnWalker(inner: 6, outer: 140) }
        for _ in 0..<(pedTarget / 3) { spawnIdler(inner: 6, outer: 140) }
    }

    // MARK: wanted
    func policeSees(_ p: V2) -> Bool {
        for c in cars where c.isPolice && !c.wrecked {
            let d = dist2(c.pos, p)
            if d < 18 { return true }
            if d < 110 && !city.colliders.blocked(c.pos, p) { return true }
        }
        for h in footCops where !h.isDead && dist2(h.pos, p) < 40 { return true }
        return false
    }

    func reportCrime(_ crime: Crime, at p: V2) {
        if respawnTimer >= 0 { return }
        let seen = policeSees(p)
        var add = 0, minL = 0
        switch crime {
        case .hitPed: add = seen || rng.chance(0.35) ? 1 : 0
        case .killPed: add = 1; minL = 1
        case .reckless: add = seen ? 1 : 0
        case .assaultCop: add = 1; minL = 2
        case .killCop: add = 2; minL = 3
        case .carjack: add = seen || rng.chance(0.5) ? 1 : 0
        case .destroyCar: add = 1
        case .hitPolice: add = 1; minL = 2
        }
        if add == 0 && minL == 0 { return }
        let before = wanted
        if wanted == 0 || seen || crime == .killCop || crime == .killPed { wanted = min(5, max(wanted + add, minL)) }
        else { wanted = min(5, max(wanted, minL)) }
        if wanted > before { unseen = 0; policeSpawnTimer = 0 }
    }

    func setWanted(_ w: Int) { wanted = max(wanted, w); unseen = 0 }

    func clearWanted() {
        wanted = 0
        unseen = 0
        arrestTimer = 0
        for c in cars where c.isPolice && c.mode == .pursuit { c.mode = .flee; if c.edge < 0, let ne = city.graph.nearestEdge(c.pos) { c.edge = ne.edge; c.forward = city.graph.allowed(ne.edge, forward: true) } }
        for h in footCops { h.node.removeFromParentNode() }
        footCops.removeAll()
    }

    var wantedFlashing: Bool { return wanted > 0 && unseen > 1.5 }

    private func updateWanted(_ dt: Float) {
        guard wanted > 0, respawnTimer < 0 else { return }
        let me = playerPos
        if policeSees(me) { unseen = 0 } else { unseen += dt }
        if unseen > 8 + Float(wanted) * 4 {
            clearWanted()
            notify(L("You lost the police", "أفلتّ من الشرطة"))
            return
        }
        let desired = min(8, wanted * 2)
        policeSpawnTimer -= dt
        if policeCars.count < desired && policeSpawnTimer <= 0 {
            policeSpawnTimer = max(1.5, 4 - Float(wanted) * 0.6)
            if let s = city.randomLaneSpot(near: me, inner: 110, outer: 190, rng: &rng) {
                let g = city.graph
                let p = g.lanePoint(s.edge, forward: s.forward, lane: s.lane, along: s.along)
                if let c = spawnCar(.police, paint: 0x101418, at: p, heading: headingOf(g.dir(s.edge, forward: s.forward)), driver: true) {
                    c.mode = .pursuit
                }
            }
        }
        for c in cars where c.isPolice && c.mode == .traffic && dist2(c.pos, me) < 150 { c.mode = .pursuit }
        // arrest
        let onFoot = playerCar == nil
        if onFoot {
            for c in cars where c.isPolice && c.mode == .pursuit && c.speed < 2 && dist2(c.pos, me) < 14 {
                if let d = c.driver {
                    d.place(c.driverExit, heading: c.heading)
                    d.state = .arresting
                    scene.rootNode.addChildNode(d.node)
                    footCops.append(d)
                    c.driver = nil
                    c.mode = .parked
                }
            }
            let close = footCops.contains { !$0.isDead && $0.state == .arresting && dist2($0.pos, me) < 1.4 }
            if close && len2(player.vel) < 2.5 { arrestTimer += dt } else { arrestTimer = max(0, arrestTimer - dt) }
        } else if let pc = playerCar {
            let boxed = cars.contains { $0.isPolice && $0.mode == .pursuit && dist2($0.pos, pc.pos) < 7.5 }
            if boxed && pc.speed < 1.2 { arrestTimer += dt } else { arrestTimer = max(0, arrestTimer - dt) }
        }
        if arrestTimer > 2.6 { startRespawn(busted: true) }
    }

    // MARK: death / arrest
    private func startRespawn(busted b: Bool) {
        busted = b
        respawnTimer = 5
        if b { showBig(L("BUSTED", "تم القبض عليك"), "", UIColor(red: 0.35, green: 0.6, blue: 1, alpha: 1), 5) }
        else { showBig(L("WASTED", "مت"), "", UIColor(red: 0.9, green: 0.15, blue: 0.15, alpha: 1), 5) }
        if objectiveIndex >= 0 { failMission(b ? L("You were arrested", "تم القبض عليك") : L("You died", "مت")) }
    }

    private func updateRespawn(_ dt: Float) {
        respawnTimer -= dt
        if player.state == .dead || player.state == .knocked { player.updateFallen(dt, colliders: city.colliders) }
        fade = respawnTimer < 1.2 ? clampf((1.2 - respawnTimer) / 0.8, 0, 1) : 0
        if respawnTimer > 0 { return }
        respawnTimer = -1
        if playerCar != nil { exitCar() }
        let p = city.data.poi(busted ? "police" : "hospital") + V2(4, 4)
        var q = p
        city.colliders.resolve(&q, radius: 0.5)
        player.place(q, heading: 0)
        player.state = .idle
        player.health = 100
        player.tumble = 0
        player.y = 0
        let fee = busted ? max(250, cash / 10) : max(100, cash * 5 / 100)
        let paid = min(fee, cash)
        cash -= paid
        notify((busted ? L("Bail: -$", "كفالة: -$") : L("Hospital bill: -$", "فاتورة المستشفى: -$")) + "\(paid)", 5)
        clearWanted()
        fade = 0
    }

    // MARK: missions
    private func startObjective() {
        guard objectiveIndex >= 0, let am = activeMission, objectiveIndex < am.objectives.count else { return }
        let o = am.objectives[objectiveIndex]
        objElapsed = 0
        objTimer = o.timeLimit > 0 ? o.timeLimit : (o.duration > 0 ? o.duration : -1)
        followLost = 0
        objectiveTarget = nil
        if o.setWanted > 0 { setWanted(o.setWanted) }
        switch o.type {
        case .goTo, .driveTo, .photo:
            if o.city == cityKey { objectiveTarget = o.target }
        case .travel:
            objectiveTarget = city.data.poi("travel")
        case .follow:
            if let s = city.randomLaneSpot(near: playerPos, inner: 40, outer: 90, rng: &rng) {
                let g = city.graph
                let p = g.lanePoint(s.edge, forward: s.forward, lane: s.lane, along: s.along)
                if let c = spawnCar(.suv, paint: 0x0D0D0F, at: p, heading: headingOf(g.dir(s.edge, forward: s.forward)), driver: true) {
                    c.mode = .traffic
                    c.edge = s.edge; c.forward = s.forward; c.lane = s.lane; c.along = s.along
                    c.cruise = 12
                    c.isMission = true
                    followTarget = c
                }
            }
        default: break
        }
    }

    private func completeObjective() {
        guard let m = activeMission else { return }
        if m.objectives[objectiveIndex].type == .photo { notify(L("📸 Photo taken", "📸 تم التصوير"), 2.5) }
        if m.objectives[objectiveIndex].type == .follow { followTarget?.isMission = false; followTarget = nil }
        objectiveIndex += 1
        if objectiveIndex < m.objectives.count { startObjective(); return }
        cash += m.reward
        showBig(L("MISSION PASSED", "المهمة نجحت"), "\(m.title)   +$\(m.reward)", UIColor(red: 1, green: 0.8, blue: 0.15, alpha: 1), 5)
        if !m.outro.isEmpty { notify(m.outro, 7) }
        objectiveIndex = -1
        objectiveTarget = nil
        objTimer = -1
        if sideJob != nil {
            sideJob = nil
            missionDelay = max(missionDelay, 25)
        } else {
            missionIndex += 1
            missionDelay = 9
        }
        GameAudio.shared?.cashRegister()
        if eco.loaded { saveGame() }
    }

    private func failMission(_ reason: String) {
        guard objectiveIndex >= 0 else { return }
        if bigTime <= 0 { showBig(L("MISSION FAILED", "فشلت المهمة"), reason, UIColor(red: 0.9, green: 0.2, blue: 0.2, alpha: 1), 4) }
        else { notify(L("Mission failed: ", "فشلت المهمة: ") + reason, 5) }
        followTarget?.isMission = false
        followTarget = nil
        objectiveIndex = -1
        objectiveTarget = nil
        objTimer = -1
        missionDelay = sideJob != nil ? max(missionDelay, 25) : 9
        sideJob = nil
    }

    private func updateMissions(_ dt: Float) {
        guard respawnTimer < 0 else { return }
        if objectiveIndex < 0 {
            guard missionIndex < missions.count, eco.inside == nil else { return }
            missionDelay -= dt
            if missionDelay > 0 { return }
            objectiveIndex = 0
            let m = missions[missionIndex]
            showBig(m.title, m.intro, UIColor(red: 1, green: 0.3, blue: 0.75, alpha: 1), 5)
            startObjective()
            return
        }
        guard let am = activeMission, objectiveIndex < am.objectives.count else { objectiveIndex = -1; sideJob = nil; return }
        let o = am.objectives[objectiveIndex]
        objElapsed += dt
        if objTimer > 0 { objTimer = max(0, objTimer - dt) }
        let me = playerPos
        let inCar = playerCar != nil
        let dist = objectiveTarget.map { dist2($0, me) } ?? 1e9
        if o.city != cityKey && o.type != .travel {
            // objective is in the other city: guide the player to the travel point
            objectiveTarget = city.data.poi("travel")
            return
        } else if (o.type == .goTo || o.type == .driveTo || o.type == .photo) && objectiveTarget == nil {
            objectiveTarget = o.target
        }
        switch o.type {
        case .goTo, .photo:
            if dist < o.radius + (inCar ? 4 : 0) { completeObjective() }
        case .enterVehicle:
            if inCar { completeObjective() }
        case .driveTo:
            if dist < o.radius && inCar { completeObjective() }
            else if o.timeLimit > 0 && objTimer <= 0 { failMission(L("Out of time", "انتهى الوقت")) }
        case .loseWanted:
            if objElapsed > 1 && wanted == 0 { completeObjective() }
        case .survive:
            if objTimer <= 0 { completeObjective() } else if wanted < o.setWanted { setWanted(o.setWanted) }
        case .follow:
            guard let t = followTarget, !t.wrecked else { failMission(L("The target got away", "ضاع الهدف")); return }
            objectiveTarget = t.pos
            let d = dist2(me, t.pos)
            if d > 160 { followLost += dt } else { followLost = 0 }
            if followLost > 6 { failMission(L("You lost him", "ضيّعته")) }
            else if d < 6 && objElapsed > 5 { failMission(L("He spotted you!", "انتبه لك!")) }
            else if objTimer <= 0 { completeObjective() }
        case .travel:
            objectiveTarget = city.data.poi("travel")
            if cityKey == o.city { completeObjective() }
        }
        // travel gate (also outside missions)
        _ = 0
    }

    private func updateMarker(_ dt: Float) {
        // travel between cities: walk into the pink gate
        let gate = city.data.poi("travel")
        if playerCar == nil && respawnTimer < 0 && dist2(gate, player.pos) < 5 {
            let other = cityKey == "Miami" ? "NewYork" : "Miami"
            travel(to: other)
            return
        }
        if let t = objectiveTarget {
            marker.isHidden = false
            marker.position = SCNVector3(t.x, 0.2, t.y)
            marker.eulerAngles.y += dt
        } else {
            marker.isHidden = true
        }
    }

    var onTravel: ((String) -> Void)?

    func travel(to key: String) {
        if wanted > 0 { clearWanted() }
        if playerCar != nil { exitCar() }
        loadCity(key, at: nil)
        if let c = cityCache[key] {
            let p = c.data.poi("travel") + V2(10, 0)
            var q = p
            c.colliders.resolve(&q, radius: 0.5)
            player.place(q, heading: 0)
        }
        showBig(key == "Miami" ? L("MIAMI", "ميامي") : L("NEW YORK", "نيويورك"), key == "Miami" ? "South Beach, Miami" : "Midtown Manhattan", UIColor(red: 1, green: 0.3, blue: 0.75, alpha: 1), 4)
        if objectiveIndex >= 0, let am = activeMission, objectiveIndex < am.objectives.count {
            let o = am.objectives[objectiveIndex]
            if o.type == .travel && o.city == key { completeObjective() }
            else { startObjective() }
        }
        onTravel?(key)
    }

    // MARK: sky & lighting
    private func lerpColor(_ a: UInt32, _ b: UInt32, _ t: Float) -> UIColor {
        let ca = hexV(a), cb = hexV(b)
        let tt = clampf(t, 0, 1)
        return UIColor(v: ca + (cb - ca) * tt)
    }

    private var iblName = ""
    var aimBlend: Float = 0
    private var baseFogEnd: Float = 1200

    private func mix(_ a: UIColor, _ b: UIColor, _ t: Float) -> UIColor {
        var r1: CGFloat = 0, g1: CGFloat = 0, b1: CGFloat = 0, a1: CGFloat = 0
        var r2: CGFloat = 0, g2: CGFloat = 0, b2: CGFloat = 0, a2: CGFloat = 0
        a.getRed(&r1, green: &g1, blue: &b1, alpha: &a1)
        b.getRed(&r2, green: &g2, blue: &b2, alpha: &a2)
        let k = CGFloat(clampf(t, 0, 1))
        return UIColor(red: r1 + (r2 - r1) * k, green: g1 + (g2 - g1) * k, blue: b1 + (b2 - b1) * k, alpha: 1)
    }

    private func updateSky(force: Bool, dt: Float = 0) {
        let h = hours
        let az = Float.pi * (h - 6) / 12
        let elevDeg = 72 * sin(Float.pi * (h - 6) / 12)
        let e = elevDeg * Float.pi / 180
        let sunDir = norm3(V3(cos(az) * cos(e), sin(e), sin(az) * cos(e) + 0.25))
        night = clampf((4 - elevDeg) / 12, 0, 1)
        // sun light
        let day = clampf(elevDeg / 10, 0, 1)
        let warm = 1 - clampf(elevDeg / 30, 0, 1)
        let sunCol = UIColor(v: V3(1, 0.97, 0.92) + (V3(1, 0.58, 0.3) - V3(1, 0.97, 0.92)) * warm)
        sunNode.light?.color = sunCol
        sunNode.light?.intensity = CGFloat(2400 * day * (1 - 0.8 * rain))
        let me = playerPos
        sunNode.position = SCNVector3(me.x + sunDir.x * 300, max(20, sunDir.y * 300), me.y + sunDir.z * 300)
        sunNode.look(at: SCNVector3(me.x, 0, me.y))
        moonNode.light?.intensity = CGFloat(220 * night)
        ambientNode.light?.intensity = CGFloat(lerpf(260, 90, night) + rain * 120 * (1 - night) + lightning * 3000)
        ambientNode.light?.color = UIColor(v: V3(0.85, 0.9, 1) + (V3(0.45, 0.5, 0.75) - V3(0.85, 0.9, 1)) * night)
        city.setNight(night)
        if let cam = cameraNode.camera {
            cam.bloomIntensity = CGFloat(0.35 + night * 0.9)
            cam.bloomThreshold = CGFloat(0.95 - night * 0.25)
            cam.exposureOffset = CGFloat(night * 0.6)
        }
        skyTimer -= dt
        if !force && skyTimer > 0 { return }
        skyTimer = 1.0
        let miami = city.isMiami
        // key colours by elevation
        let zen: UIColor, hor: UIColor
        if elevDeg < -8 {
            zen = UIColor(hex: 0x05070F); hor = miami ? UIColor(hex: 0x1A1630) : UIColor(hex: 0x2A2131)
        } else if elevDeg < 2 {
            let t = (elevDeg + 8) / 10
            zen = lerpColor(0x05070F, 0x22335E, t); hor = lerpColor(miami ? 0x1A1630 : 0x2A2131, 0xFF7E4A, t)
        } else if elevDeg < 14 {
            let t = (elevDeg - 2) / 12
            zen = lerpColor(0x22335E, miami ? 0x2C78D8 : 0x3D6AA8, t); hor = lerpColor(0xFF7E4A, 0xFFC890, t)
        } else {
            let t = (elevDeg - 14) / 20
            zen = lerpColor(miami ? 0x2C78D8 : 0x3D6AA8, miami ? 0x1E72E0 : 0x4A7EC2, t); hor = lerpColor(0xFFC890, miami ? 0xBFE0F5 : 0xC9D6E2, t)
        }
        let ground = UIColor(white: 0.25, alpha: 1)
        // storm: grey everything down
        let grey = UIColor(white: CGFloat(lerpf(0.55, 0.08, night)), alpha: 1)
        let zenW = mix(zen, grey, rain * 0.85), horW = mix(hor, UIColor(white: CGFloat(lerpf(0.68, 0.12, night)), alpha: 1), rain * 0.8)
        let lit = mix(mix(UIColor.white, hor, 0.45), sunCol, warm * 0.6)
        let shade = mix(UIColor(white: 0.55, alpha: 1), zen, 0.35)
        let img = Tex.sky(zenith: zenW, horizon: horW, ground: ground, sunDir: rain > 0.6 ? nil : sunDir, sunColor: sunCol,
                          stars: night * (1 - rain), clouds: cloudCover,
                          cloudLit: mix(lit, UIColor(white: 0.5, alpha: 1), rain), cloudShade: mix(shade, UIColor(white: 0.25, alpha: 1), rain),
                          drift: Float(simTime) * 2.5)
        // photographed CC0 skies (Poly Haven "puresky") for real clouds; procedural sky as fallback
        let skyKey: String
        if rain > 0.55 { skyKey = "sky_storm" }
        else if elevDeg > 16 { skyKey = "sky_day" }
        else if elevDeg > 3 { skyKey = "sky_golden" }
        else if elevDeg > -8 { skyKey = "sky_sunset" }
        else { skyKey = "sky_night" }
        if skyKey != photoSkyName, let path = Bundle.main.path(forResource: skyKey, ofType: "jpg"), let ph = UIImage(contentsOfFile: path) {
            photoSky = ph.rgba
            photoSkyName = skyKey
        }
        if let ph = photoSky, photoSkyName == skyKey {
            scene.background.contents = ph
            scene.background.intensity = CGFloat(skyKey == "sky_night" ? 0.7 : (rain > 0.55 ? lerpf(0.9, 0.25, night) : 1.0))
        } else {
            scene.background.contents = img
            scene.background.intensity = 1
        }
        // reflections/ambient from real CC0 photographed environments (Poly Haven), by time of day
        let ibl: String, iblI: Float
        if elevDeg > 16 { ibl = "ph_ibl_day"; iblI = 1.25 }
        else if elevDeg > 1 { ibl = "ph_ibl_golden"; iblI = 1.15 }
        else if elevDeg > -9 { ibl = "ph_ibl_sunset"; iblI = 0.9 }
        else { ibl = "ph_ibl_night"; iblI = 0.55 }
        if let env = Tex.bundled(ibl) {
            if iblName != ibl { scene.lightingEnvironment.contents = env; iblName = ibl }
            scene.lightingEnvironment.intensity = CGFloat(iblI)
        } else {
            scene.lightingEnvironment.contents = img
            scene.lightingEnvironment.intensity = CGFloat(lerpf(1.3, 0.45, night))
        }
        scene.fogColor = horW
        baseFogEnd = Float(miami ? 1500 : 1000) * lerpf(1, 0.75, night) * (1 - 0.6 * rain)
    }

    private var photoSky: UIImage?
    private var photoSkyName = ""

    private func updateLampLights() {
        let on = night > 0.35
        let me = playerPos
        if !on {
            for l in lampLights { l.light?.intensity = 0 }
            return
        }
        let near = city.lampPositions.filter { abs($0.x - me.x) < 60 && abs($0.z - me.y) < 60 }
            .sorted { distSq2(flat($0), me) < distSq2(flat($1), me) }
        for (i, l) in lampLights.enumerated() {
            if i < near.count {
                l.position = SCNVector3(near[i])
                l.light?.intensity = CGFloat(900 * night)
            } else { l.light?.intensity = 0 }
        }
    }

    // MARK: camera
    private func updateCamera(_ dt: Float) {
        if let dc = debugCamera {
            cameraNode.position = SCNVector3(dc.pos)
            cameraNode.look(at: SCNVector3(dc.target))
            return
        }
        var target: V3
        var desired: V3
        if let c = playerCar {
            if c.speed > 3 && abs(input.move.x) + abs(input.look.x) < 2 {
                let want = c.forwardSpeed < -1 ? c.heading + Float.pi : c.heading
                camYaw += wrapAngle(want - camYaw) * damp(3.2, dt)
            }
            let dist: Float = c.model == .bus ? 15 : 6.2 + c.spec.length * 0.35
            let hgt: Float = c.model == .bus ? 5 : 2.3 + c.spec.height * 0.3
            target = V3(c.pos.x, c.spec.height * 0.8, c.pos.y)
            let back = dirOf(camYaw) * -dist
            desired = V3(c.pos.x + back.x, hgt + camPitch * 3, c.pos.y + back.y)
            cameraNode.camera?.fieldOfView = CGFloat(66 + min(18, c.speed * 0.4))
        } else {
            // over-the-shoulder when aiming
            aimBlend += ((player.aiming ? 1 : 0) - aimBlend) * damp(8, dt)
            let shoulder = rightOf(dirOf(camYaw)) * (0.55 * aimBlend)
            target = V3(player.pos.x + shoulder.x, 1.55 + player.y + 0.1 * aimBlend + combat.kick * 0.12, player.pos.y + shoulder.y)
            let dist: Float = (eco.inside != nil ? 2.9 : 4.3) - 1.9 * aimBlend
            let off = dirOf(camYaw) * (-dist * cos(camPitch))
            desired = V3(target.x + off.x, 1.55 + dist * sin(camPitch) + player.y, target.z + off.y)
            cameraNode.camera?.fieldOfView = CGFloat(66 - 12 * aimBlend)
            if let inter = eco.inside {
                let lo = inter.origin - inter.half + V2(0.25, 0.25), hi = inter.origin + inter.half - V2(0.25, 0.25)
                desired = V3(clampf(desired.x, lo.x, hi.x), min(desired.y, 3.3), clampf(desired.z, lo.y, hi.y))
            }
            // keep the camera out of walls
            let t2 = flat(target), d2 = flat(desired)
            if city.colliders.blocked(t2, d2) {
                var lo: Float = 0, hi: Float = 1
                for _ in 0..<6 {
                    let mid = (lo + hi) / 2
                    if city.colliders.blocked(t2, t2 + (d2 - t2) * mid) { hi = mid } else { lo = mid }
                }
                let k = max(0.15, lo - 0.05)
                desired = target + (desired - target) * k
            }
        }
        camPos += (desired - camPos) * (playerCar == nil ? damp(14, dt) : damp(9, dt))
        if distSq2(flat(camPos), flat(desired)) > 400 { camPos = desired }
        cameraNode.position = SCNVector3(camPos)
        cameraNode.look(at: SCNVector3(target.x, target.y, target.z))
        updateCinematic(dt)
    }
}
