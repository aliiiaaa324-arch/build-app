import SceneKit
import UIKit

enum CarModel: Int, CaseIterable {
    case sedan, taxi, suv, sports, convertible, pickup, van, bus, police, muscle
}

struct CarSpec {
    var name: String
    var length: Float
    var width: Float
    var height: Float
    var beltline: Float      // top of the lower body
    var cabinFront: Float    // fraction of length from the rear where the windscreen base starts
    var cabinRear: Float
    var mass: Float
    var accel: Float         // m/s^2
    var top: Float           // m/s
    var grip: Float          // lateral g
    var wheelRadius: Float

    static func of(_ m: CarModel) -> CarSpec {
        switch m {
        case .sedan: return CarSpec(name: "Aurelia Sedan", length: 4.85, width: 1.86, height: 1.45, beltline: 0.92, cabinFront: 0.68, cabinRear: 0.24, mass: 1550, accel: 6.5, top: 52, grip: 0.95, wheelRadius: 0.34)
        case .taxi: return CarSpec(name: "Metro Cab", length: 4.9, width: 1.86, height: 1.5, beltline: 0.95, cabinFront: 0.68, cabinRear: 0.24, mass: 1650, accel: 5.8, top: 48, grip: 0.9, wheelRadius: 0.34)
        case .suv: return CarSpec(name: "Ranger XL", length: 5.0, width: 2.0, height: 1.85, beltline: 1.15, cabinFront: 0.72, cabinRear: 0.08, mass: 2300, accel: 5.8, top: 50, grip: 0.85, wheelRadius: 0.4)
        case .sports: return CarSpec(name: "Volta GT", length: 4.55, width: 1.98, height: 1.2, beltline: 0.78, cabinFront: 0.62, cabinRear: 0.3, mass: 1450, accel: 10.5, top: 85, grip: 1.25, wheelRadius: 0.35)
        case .convertible: return CarSpec(name: "Riviera Cabrio", length: 4.65, width: 1.88, height: 1.25, beltline: 0.86, cabinFront: 0.64, cabinRear: 0.3, mass: 1600, accel: 8, top: 68, grip: 1.05, wheelRadius: 0.34)
        case .pickup: return CarSpec(name: "Bison 2500", length: 5.7, width: 2.05, height: 1.95, beltline: 1.2, cabinFront: 0.74, cabinRear: 0.45, mass: 2600, accel: 5.2, top: 46, grip: 0.8, wheelRadius: 0.42)
        case .van: return CarSpec(name: "Courier Van", length: 5.4, width: 2.05, height: 2.4, beltline: 1.25, cabinFront: 0.82, cabinRear: 0.02, mass: 2500, accel: 4.2, top: 40, grip: 0.75, wheelRadius: 0.38)
        case .bus: return CarSpec(name: "City Transit Bus", length: 12.0, width: 2.55, height: 3.15, beltline: 1.5, cabinFront: 0.98, cabinRear: 0.02, mass: 12000, accel: 2.2, top: 26, grip: 0.6, wheelRadius: 0.5)
        case .police: return CarSpec(name: "Interceptor PD", length: 5.05, width: 1.95, height: 1.52, beltline: 0.95, cabinFront: 0.68, cabinRear: 0.24, mass: 1850, accel: 8.5, top: 68, grip: 1.05, wheelRadius: 0.36)
        case .muscle: return CarSpec(name: "Stallion 69", length: 4.85, width: 1.9, height: 1.32, beltline: 0.88, cabinFront: 0.6, cabinRear: 0.26, mass: 1650, accel: 9, top: 70, grip: 0.95, wheelRadius: 0.36)
        }
    }
}

enum DriveMode { case parked, player, traffic, pursuit, flee }

/// Shared meshes & materials for all cars.
enum CarFactory {
    static let glass: SCNMaterial = {
        let m = Mat.pbr(UIColor(red: 0.08, green: 0.10, blue: 0.12, alpha: 1), rough: 0.03, metal: 0.75)
        return m
    }()
    static let trim = Mat.pbr(UIColor(white: 0.06, alpha: 1), rough: 0.6)
    static let chrome = Mat.pbr(UIColor(white: 0.85, alpha: 1), rough: 0.15, metal: 1)
    static let headlight: SCNMaterial = {
        let m = Mat.emissive(UIColor(red: 1, green: 0.97, blue: 0.85, alpha: 1), intensity: 0.3)
        m.diffuse.contents = UIColor(white: 0.9, alpha: 1)
        return m
    }()
    static let taillight: SCNMaterial = {
        let m = Mat.emissive(UIColor(red: 1, green: 0.05, blue: 0.03, alpha: 1), intensity: 0.4)
        m.diffuse.contents = UIColor(red: 0.5, green: 0, blue: 0, alpha: 1)
        return m
    }()
    static let sirenRed = Mat.emissive(UIColor(red: 1, green: 0.05, blue: 0.05, alpha: 1), intensity: 0.2)
    static let sirenBlue = Mat.emissive(UIColor(red: 0.1, green: 0.3, blue: 1, alpha: 1), intensity: 0.2)
    static let taxiSign: SCNMaterial = {
        let m = Mat.emissive(UIColor(red: 1, green: 0.95, blue: 0.7, alpha: 1), intensity: 0.5)
        m.diffuse.contents = UIColor(white: 0.95, alpha: 1)
        return m
    }()
    static let tire = Mat.pbr(UIColor(white: 0.05, alpha: 1), rough: 0.9)
    static let rim = Mat.pbr(UIColor(white: 0.7, alpha: 1), rough: 0.2, metal: 1)
    static let interior = Mat.pbr(UIColor(red: 0.12, green: 0.1, blue: 0.09, alpha: 1), rough: 0.8)

    private static var paintCache: [UInt32: SCNMaterial] = [:]
    static func paint(_ hex: UInt32) -> SCNMaterial {
        if let m = paintCache[hex] { return m }
        let m = Mat.pbr(UIColor(hex: hex), rough: 0.32, metal: 0.35)
        if #available(iOS 13.0, *) {
            // automotive clear coat: a sharp glossy layer over the base paint
            m.clearCoat.contents = 1.0
            m.clearCoatRoughness.contents = 0.04
        }
        m.fresnelExponent = 1.5
        paintCache[hex] = m
        return m
    }

    private static var meshCache: [CarModel: SCNGeometry] = [:]

    /// Sections: 0 paint, 1 glass, 2 trim, 3 chrome, 4 headlight, 5 taillight, 6 interior, 7 sirenR, 8 sirenB, 9 taxi sign
    static func mesh(_ model: CarModel) -> SCNGeometry {
        if let g = meshCache[model] { return g }
        let s = CarSpec.of(model)
        let b = MeshBuilder(sections: 10)
        let L = s.length, W = s.width, H = s.height
        let x0 = -L / 2
        let floor: Float = s.wheelRadius * 0.55
        let belt = s.beltline
        b.setColor(V3(1, 1, 1))

        // Lower body: rear bumper, main body, hood slope via two boxes
        b.section = 0
        let hoodDrop: Float = model == .van || model == .bus ? 0 : 0.08
        b.box(V3(0, (floor + belt) / 2, 0), V3(L / 2 - 0.12, (belt - floor) / 2, W / 2))
        // rounded nose / tail
        b.box(V3(L / 2 - 0.1, (floor + belt - hoodDrop) / 2, 0), V3(0.1, (belt - hoodDrop - floor) / 2 - 0.04, W / 2 - 0.08))
        b.box(V3(-L / 2 + 0.1, (floor + belt) / 2, 0), V3(0.1, (belt - floor) / 2 - 0.04, W / 2 - 0.08))
        // wheel arches (dark)
        b.section = 2
        let axleF = L / 2 - max(0.85, L * 0.18), axleR = -L / 2 + max(0.9, L * 0.19)
        for ax in [axleF, axleR] {
            for side: Float in [-1, 1] {
                b.box(V3(ax, s.wheelRadius + 0.05, side * (W / 2 - 0.02)), V3(s.wheelRadius + 0.08, s.wheelRadius * 0.55, 0.04))
            }
        }
        // bumpers & side skirts
        b.box(V3(L / 2 - 0.02, floor + 0.18, 0), V3(0.06, 0.12, W / 2 - 0.05))
        b.box(V3(-L / 2 + 0.02, floor + 0.18, 0), V3(0.06, 0.12, W / 2 - 0.05))
        b.box(V3(0, floor + 0.05, 0), V3(L / 2 - 0.3, 0.06, W / 2 + 0.01))

        // Cabin (glasshouse): frustum from beltline to roof
        let cr = x0 + L * s.cabinRear, cf = x0 + L * s.cabinFront
        let rake: Float = model == .bus || model == .van ? 0.05 : (model == .sports ? 0.55 : 0.38)
        let tw = W / 2 - (model == .bus ? 0.05 : 0.18)
        let bw = W / 2 - 0.04
        let rr = cr + rake * 0.6, rf = cf - rake
        let roofY = H
        func P(_ x: Float, _ y: Float, _ z: Float) -> V3 { return V3(x, y, z) }
        if model != .convertible {
            b.section = 1
            // windscreen
            b.quad(P(cf, belt, -bw), P(cf, belt, bw), P(rf, roofY, tw), P(rf, roofY, -tw), facing: V3(1, 0.6, 0))
            // rear window
            b.quad(P(cr, belt, -bw), P(cr, belt, bw), P(rr, roofY, tw), P(rr, roofY, -tw), facing: V3(-1, 0.6, 0))
            // side windows
            for side: Float in [-1, 1] {
                b.quad(P(cr, belt, bw * side), P(cf, belt, bw * side), P(rf, roofY, tw * side), P(rr, roofY, tw * side), facing: V3(0, 0.2, side))
            }
            // roof (paint)
            b.section = 0
            b.quad(P(rr, roofY, -tw), P(rf, roofY, -tw), P(rf, roofY, tw), P(rr, roofY, tw), facing: V3(0, 1, 0))
            // pillars (trim) for a believable silhouette
            b.section = 2
            for side: Float in [-1, 1] {
                let mid = (cr + cf) * 0.5
                b.quad(P(mid - 0.05, belt, bw * side * 1.001), P(mid + 0.05, belt, bw * side * 1.001),
                       P(mid + 0.05 + (rf - cf + rr - cr) * 0.25, roofY, tw * side * 1.001), P(mid - 0.05 + (rf - cf + rr - cr) * 0.25, roofY, tw * side * 1.001), facing: V3(0, 0, side))
            }
        } else {
            // windscreen only + interior + seats
            b.section = 1
            b.quad(P(cf, belt, -bw), P(cf, belt, bw), P(cf - 0.35, belt + 0.4, tw), P(cf - 0.35, belt + 0.4, -tw), facing: V3(1, 0.6, 0))
            b.section = 6
            b.box(V3((cr + cf) / 2, belt - 0.02, 0), V3((cf - cr) / 2, 0.02, bw - 0.05))
            for z: Float in [-0.4, 0.4] {
                b.box(V3(cr + 0.5, belt + 0.25, z), V3(0.12, 0.35, 0.25))
                b.box(V3(cf - 0.9, belt + 0.25, z), V3(0.12, 0.35, 0.25))
            }
        }
        if model == .pickup {
            // open bed
            b.section = 6
            b.box(V3((x0 + cr) / 2 + 0.05, belt - 0.05, 0), V3((cr - x0) / 2 - 0.15, 0.03, bw - 0.12))
        }
        if model == .bus {
            // window band along the bus + destination sign
            b.section = 1
            for side: Float in [-1, 1] {
                b.quad(P(x0 + 0.4, belt + 0.1, (bw + 0.01) * side), P(L / 2 - 0.4, belt + 0.1, (bw + 0.01) * side),
                       P(L / 2 - 0.4, H - 0.35, (bw + 0.01) * side), P(x0 + 0.4, H - 0.35, (bw + 0.01) * side), facing: V3(0, 0, side))
            }
            b.quad(P(L / 2 + 0.01, belt, -bw), P(L / 2 + 0.01, belt, bw), P(L / 2 + 0.01, H - 0.2, bw), P(L / 2 + 0.01, H - 0.2, -bw), facing: V3(1, 0, 0))
            b.section = 9
            b.box(V3(L / 2 + 0.02, H - 0.12, 0), V3(0.02, 0.1, bw - 0.3))
        }
        // lights
        b.section = 4
        for side: Float in [-1, 1] {
            b.box(V3(L / 2 - 0.01, belt - 0.16, side * (W / 2 - 0.3)), V3(0.03, 0.07, 0.22))
        }
        b.section = 5
        for side: Float in [-1, 1] {
            b.box(V3(-L / 2 + 0.01, belt - 0.14, side * (W / 2 - 0.25)), V3(0.03, 0.08, 0.2))
        }
        // grille & mirrors
        b.section = 3
        b.box(V3(L / 2 + 0.005, belt - 0.3, 0), V3(0.02, 0.08, W / 2 - 0.55))
        b.section = 2
        for side: Float in [-1, 1] {
            b.box(V3(cf - 0.15, belt + 0.12, side * (W / 2 + 0.08)), V3(0.08, 0.06, 0.1))
        }
        if model == .taxi {
            b.section = 9
            b.box(V3((rr + rf) / 2, roofY + 0.14, 0), V3(0.35, 0.12, 0.12))
        }
        if model == .police {
            b.section = 2
            b.box(V3((rr + rf) / 2, roofY + 0.05, 0), V3(0.22, 0.05, tw - 0.05))
            b.section = 7
            b.box(V3((rr + rf) / 2, roofY + 0.14, -tw * 0.45), V3(0.18, 0.07, tw * 0.42))
            b.section = 8
            b.box(V3((rr + rf) / 2, roofY + 0.14, tw * 0.45), V3(0.18, 0.07, tw * 0.42))
            // push bar
            b.section = 2
            b.box(V3(L / 2 + 0.1, belt - 0.35, 0), V3(0.05, 0.2, W / 2 - 0.35))
        }
        let g = b.geometry([CarFactory.paint(0xFFFFFF), glass, trim, chrome, headlight, taillight, interior, sirenRed, sirenBlue, taxiSign], vertexColors: false)
        meshCache[model] = g
        return g
    }

    static let wheelGeo: SCNGeometry = {
        let c = SCNCylinder(radius: 1, height: 1)
        c.radialSegmentCount = 14
        c.materials = [CarFactory.tire, CarFactory.rim, CarFactory.rim]
        return c
    }()

    static let policeLivery: SCNMaterial = {
        // white doors on a black car, NYPD-style but fictional "CITY POLICE"
        let fmt = UIGraphicsImageRendererFormat(); fmt.scale = 1; fmt.preferredRange = .standard
        let img = UIGraphicsImageRenderer(size: CGSize(width: 256, height: 64), format: fmt).image { c in
            UIColor(white: 0.96, alpha: 1).setFill()
            c.fill(CGRect(x: 0, y: 0, width: 256, height: 64))
            UIColor(red: 0.05, green: 0.15, blue: 0.5, alpha: 1).setFill()
            c.fill(CGRect(x: 0, y: 40, width: 256, height: 10))
        }
        let m = Mat.pbr(UIColor.white, rough: 0.25, metal: 0.4)
        m.diffuse.contents = img.rgba
        return m
    }()
}

final class Car {
    let model: CarModel
    let spec: CarSpec
    let node = SCNNode()
    private let body = SCNNode()
    private var wheels: [(pivot: SCNNode, spin: SCNNode, front: Bool)] = []
    private var spotL: SCNNode?
    private var bodyGeo: SCNGeometry?
    private var tailMat: SCNMaterial?
    // damage effects
    var smokeNode: SCNNode?
    var fireNode: SCNNode?
    var burnTimer: Float = -1
    var exploded = false
    // C++ vehicle core: engine/gearbox and suspension (Core/VehicleCore.cpp)
    private var params = NLCarParams()
    private var drive = NLDrivetrain(rpm: 850, gear: 1, shiftTimer: 0, boost: 0)
    private var susp = NLSuspension()
    var rpm: Float { return drive.rpm }

    var pos = V2(0, 0)
    var heading: Float = 0
    var vel = V2(0, 0)
    var steer: Float = 0
    var yawRate: Float = 0
    var throttle: Float = 0
    var steerInput: Float = 0
    var handbrake = false
    var health: Float = 100
    var wrecked = false
    var mode: DriveMode = .parked
    var isPolice: Bool { return model == .police }
    var isMission = false
    weak var driver: Human?
    var paintHex: UInt32 = 0xFFFFFF

    // traffic state
    var edge = -1
    var forward = true
    var lane = 0
    var along: Float = 0
    var cruise: Float = 12
    var timeStuck: Float = 0
    var reverseTimer: Float = 0
    var pursuitTarget: V2 = V2(0, 0)
    var path: [V2] = []
    var pathIndex = 0
    var repathTimer: Float = 0
    private var wheelSpin: Float = 0
    private var syncVF: Float = 0
    private var lastVF: Float = 0
    var smokeTimer: Float = 0

    var speed: Float { return len2(vel) }
    var forwardSpeed: Float { return dot2(vel, dirOf(heading)) }
    var kmh: Float { return abs(forwardSpeed) * 3.6 }
    var gear: Int {
        let v = forwardSpeed
        if v < -0.5 { return -1 }
        if abs(v) < 0.3 { return 0 }
        return Int(drive.gear)
    }

    init(model: CarModel, paint: UInt32) {
        self.model = model
        self.spec = CarSpec.of(model)
        self.paintHex = paint
        params = NLCarParams(mass: spec.mass, accelRef: spec.accel, topSpeed: spec.top, wheelRadius: spec.wheelRadius,
                             length: spec.length, width: spec.width, cgHeight: spec.height * 0.38, grip: spec.grip)
        let g = CarFactory.smoothMesh(model).copy() as! SCNGeometry
        var mats = g.materials
        mats[0] = model == .police ? CarFactory.paint(0x101418) : CarFactory.paint(paint)
        if mats.count > 5, let t = CarFactory.taillight.copy() as? SCNMaterial {
            mats[5] = t
            tailMat = t
        }
        g.materials = mats
        bodyGeo = g
        let bodyNode = SCNNode(geometry: g)
        body.addChildNode(bodyNode)
        if model == .police {
            // white door panels
            for side: Float in [-1, 1] {
                let p = SCNNode(geometry: SCNPlane(width: CGFloat(spec.length * 0.42), height: 0.42))
                p.geometry?.firstMaterial = CarFactory.policeLivery
                p.position = SCNVector3(0.1, spec.beltline - 0.3, side * (spec.width / 2 + 0.03))
                p.eulerAngles.y = side > 0 ? 0 : Float.pi
                body.addChildNode(p)
            }
        }
        node.addChildNode(body)
        let r = spec.wheelRadius
        let axleF = spec.length / 2 - max(0.85, spec.length * 0.18), axleR = -spec.length / 2 + max(0.9, spec.length * 0.19)
        for ax in [axleF, axleR] {
            for side: Float in [-1, 1] {
                let pivot = SCNNode()
                pivot.position = SCNVector3(ax, r, side * (spec.width / 2 - 0.16))
                let spin = SCNNode()
                let w = SCNNode(geometry: CarFactory.detailedWheel)
                w.scale = SCNVector3(r, 0.24, r)
                w.eulerAngles.x = Float.pi / 2
                spin.addChildNode(w)
                pivot.addChildNode(spin)
                node.addChildNode(pivot)
                wheels.append((pivot, spin, ax == axleF))
            }
        }
        node.castsShadow = true
    }

    func enableHeadlightBeam(_ on: Bool) {
        if on && spotL == nil {
            let l = SCNLight()
            l.type = .spot
            l.intensity = 2200
            l.spotInnerAngle = 25
            l.spotOuterAngle = 60
            l.attenuationEndDistance = 60
            l.color = UIColor(red: 1, green: 0.95, blue: 0.85, alpha: 1)
            l.castsShadow = false
            let n = SCNNode()
            n.light = l
            n.position = SCNVector3(spec.length / 2, spec.beltline, 0)
            n.eulerAngles = SCNVector3(-0.12, -Float.pi / 2, 0)
            body.addChildNode(n)
            spotL = n
        }
        spotL?.isHidden = !on
    }

    func place(_ p: V2, heading h: Float) {
        pos = p
        heading = h
        vel = V2(0, 0)
        syncNode()
    }

    // MARK: physics
    func physics(_ dt: Float, colliders: Colliders) {
        let f = dirOf(heading), r = rightOf(f)
        var vf = dot2(vel, f)
        var vr = dot2(vel, r)
        let thr = wrecked ? 0 : throttle
        let brakeDecel: Float = 11
        if thr > 0.01 {
            if vf < -0.4 { vf += brakeDecel * thr * dt }
            else {
                let a = nl_drive_accel(&drive, &params, vf, thr, dt)
                if a.isFinite { vf += a * dt }
            }
        } else if thr < -0.01 {
            if vf > 0.4 { vf -= brakeDecel * (-thr) * dt }
            else { vf = max(vf - spec.accel * 0.6 * (-thr) * dt, -9) }
            if thr < -0.01 || vf < -0.4 { nl_drive_coast(&drive, &params, vf, dt) }
        } else {
            nl_drive_coast(&drive, &params, vf, dt)
            let roll = min(abs(vf), 0.9 * dt)
            vf -= vf > 0 ? roll : -roll
        }
        vf -= vf * abs(vf) * 0.0009 * dt * 60 / 60
        if handbrake {
            let hb = min(abs(vf), 6 * dt)
            vf -= vf > 0 ? hb : -hb
        }
        let speedAbs = abs(vf)
        let maxSteer = lerpf(0.62, 0.16, clampf(speedAbs / 38, 0, 1))
        let target = clampf(steerInput, -1, 1) * maxSteer
        steer += (target - steer) * damp(7, dt)
        let wheelbase = spec.length * 0.6
        var desiredYaw = vf / wheelbase * tan(steer)
        let limit = nl_yaw_limit(&params, &susp, speedAbs, handbrake ? 1 : 0)
        desiredYaw = clampf(desiredYaw, -limit, limit)
        if handbrake && speedAbs > 7 { desiredYaw *= 1.45 }
        yawRate += (desiredYaw - yawRate) * damp(handbrake ? 5 : 10, dt)
        heading = wrapAngle(heading + yawRate * dt)
        vr *= exp(-(handbrake ? 1.6 : 7.5) * dt)
        vel = f * vf + r * vr

        // sub-stepped integration with wall collisions at nose and tail
        let steps = max(1, Int(ceil(len2(vel) * dt / 0.6)))
        let sdt = dt / Float(steps)
        for _ in 0..<steps {
            pos += vel * sdt
            let fNow = dirOf(heading)
            for k: Float in [-0.3, 0, 0.3] {
                let c = pos + fNow * (spec.length * k)
                var cp = c
                let n = colliders.resolve(&cp, radius: spec.width * 0.55)
                if n.x != 0 || n.y != 0 {
                    pos += cp - c
                    let nn = norm2(n)
                    let impact = -dot2(vel, nn)
                    if impact > 0 {
                        vel += nn * impact * 1.3
                        vel *= 0.92
                        if impact > 5 { applyDamage(impact * impact * 0.18) }
                        yawRate *= 0.5
                    }
                }
            }
        }
        lastVF = vf
    }

    func repaint(_ hex: UInt32) {
        paintHex = hex
        guard let g = bodyGeo, !g.materials.isEmpty else { return }
        var m = g.materials
        m[0] = CarFactory.paint(hex)
        g.materials = m
    }

    func repair() {
        health = 100
        wrecked = false
        burnTimer = -1   // the world retires the smoke/fire nodes safely
    }

    /// Engine bay position in body space (smoke/fire source).
    var enginePoint: SCNVector3 { return SCNVector3(spec.length * 0.36, spec.beltline + 0.05, 0) }
    /// World position of the engine bay (FX nodes live in the scene root and follow it).
    var engineWorld: SCNVector3 {
        let f = dirOf(heading)
        let p = pos + f * (spec.length * 0.36)
        return SCNVector3(p.x, spec.beltline + 0.05, p.y)
    }

    /// Burnt-out shell after an explosion.
    func charBody() {
        exploded = true
        guard let g = bodyGeo else { return }
        var m = g.materials
        let burnt = Mat.pbr(UIColor(white: 0.06, alpha: 1), rough: 0.95)
        m[0] = burnt
        if m.count > 1 { m[1] = burnt }
        g.materials = m
        tailMat?.emission.intensity = 0
    }

    func applyDamage(_ d: Float) {
        GameAudio.shared?.impact(d, at: pos)
        if wrecked { return }
        health -= d * (model == .bus ? 0.4 : 1)
        if health <= 0 {
            health = 0
            wrecked = true
            throttle = 0
        }
    }

    // MARK: visuals
    func syncNode(dt: Float = 0.016, night: Float = 0, braking: Bool = false) {
        node.position = SCNVector3(pos.x, 0, pos.y)
        node.eulerAngles.y = -heading
        let vf = forwardSpeed
        wheelSpin += vf / spec.wheelRadius * dt
        let latAcc = yawRate * vf
        let longAcc = (vf - syncVF) / max(dt, 0.001)
        syncVF = vf
        if longAcc.isFinite && latAcc.isFinite && vf.isFinite {
            nl_suspension_step(&susp, &params, clampf(longAcc, -12, 12), clampf(latAcc, -40, 40), vf, dt)
        }
        if !(susp.roll.isFinite && susp.pitch.isFinite && susp.heave.isFinite) { susp = NLSuspension() }
        body.position.y = susp.heave
        body.eulerAngles = SCNVector3(susp.roll, 0, susp.pitch)
        // brake lights: brighter when slowing down, dim running lights at night
        if let t = tailMat, !exploded {
            let brakingNow = braking || handbrake || (throttle * vf < -0.3) || (mode != .player && mode != .parked && longAcc < -1.5)
            t.emission.intensity = brakingNow ? 3.2 : (night > 0.3 || mode != .parked ? 0.6 : 0.15)
        }
        for w in wheels {
            w.spin.eulerAngles.z = -wheelSpin
            w.pivot.eulerAngles.y = w.front ? -steer : 0
        }
        if wrecked {
            body.eulerAngles.x = 0.04
        }
    }

    var driverExit: V2 {
        let f = dirOf(heading)
        return pos - rightOf(f) * (spec.width / 2 + 0.9) + f * 0.3
    }

    func corners() -> [V2] {
        let f = dirOf(heading), r = rightOf(f)
        let hl = spec.length / 2, hw = spec.width / 2
        return [pos + f * hl + r * hw, pos + f * hl - r * hw, pos - f * hl - r * hw, pos - f * hl + r * hw]
    }
}
