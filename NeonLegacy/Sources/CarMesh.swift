import SceneKit
import UIKit

/// Smooth, lofted car bodies (replaces the old box cars).
/// Sections match CarFactory: 0 paint, 1 glass, 2 trim, 3 chrome, 4 headlight, 5 taillight, 6 interior,
/// 7 siren red, 8 siren blue, 9 taxi sign / bus destination.
extension CarFactory {
    private static var smoothCache: [CarModel: SCNGeometry] = [:]

    private struct Shape {
        var hoodDrop: Float     // how far the bonnet falls to the nose
        var noseRound: Float    // nose rounding
        var tailDrop: Float
        var rake: Float         // windscreen rake (m)
        var rearRake: Float
        var tumble: Float       // glasshouse narrowing toward the roof
        var sideBulge: Float    // shoulder line bulge
        var boxy: Bool
    }

    private static func shape(_ m: CarModel) -> Shape {
        switch m {
        case .sports: return Shape(hoodDrop: 0.26, noseRound: 0.9, tailDrop: 0.08, rake: 0.85, rearRake: 0.9, tumble: 0.22, sideBulge: 0.05, boxy: false)
        case .convertible: return Shape(hoodDrop: 0.18, noseRound: 0.8, tailDrop: 0.05, rake: 0.5, rearRake: 0.4, tumble: 0.2, sideBulge: 0.04, boxy: false)
        case .muscle: return Shape(hoodDrop: 0.08, noseRound: 0.35, tailDrop: 0.04, rake: 0.55, rearRake: 0.75, tumble: 0.18, sideBulge: 0.035, boxy: false)
        case .suv: return Shape(hoodDrop: 0.10, noseRound: 0.45, tailDrop: 0.02, rake: 0.55, rearRake: 0.12, tumble: 0.14, sideBulge: 0.03, boxy: false)
        case .pickup: return Shape(hoodDrop: 0.06, noseRound: 0.3, tailDrop: 0.0, rake: 0.45, rearRake: 0.08, tumble: 0.12, sideBulge: 0.03, boxy: true)
        case .van: return Shape(hoodDrop: 0.15, noseRound: 0.6, tailDrop: 0.0, rake: 0.55, rearRake: 0.03, tumble: 0.08, sideBulge: 0.02, boxy: true)
        case .bus: return Shape(hoodDrop: 0.0, noseRound: 0.15, tailDrop: 0.0, rake: 0.12, rearRake: 0.04, tumble: 0.05, sideBulge: 0.0, boxy: true)
        default: return Shape(hoodDrop: 0.14, noseRound: 0.6, tailDrop: 0.06, rake: 0.62, rearRake: 0.55, tumble: 0.18, sideBulge: 0.035, boxy: false)
        }
    }

    static func smoothMesh(_ model: CarModel) -> SCNGeometry {
        if let g = smoothCache[model] { return g }
        let s = CarSpec.of(model)
        let sh = shape(model)
        let b = MeshBuilder(sections: 10)
        let L = s.length, W = s.width, H = s.height, belt = s.beltline
        let wr = s.wheelRadius
        let floorY = wr * 0.42
        let axleF = L / 2 - max(0.85, L * 0.18), axleR = -L / 2 + max(0.9, L * 0.19)
        let archR = wr + 0.07
        let cf = -L / 2 + L * s.cabinFront, cr = -L / 2 + L * s.cabinRear

        func smooth(_ x: Float) -> Float { let c = clampf(x, 0, 1); return c * c * (3 - 2 * c) }

        // --- profile functions along the length (x: rear -L/2 → front +L/2)
        func halfWidth(_ x: Float) -> Float {
            let t = abs(x) / (L / 2)
            let taper: Float = sh.boxy ? 0.05 : 0.12
            return W / 2 * (1 - taper * powf(t, 6))
        }
        func bottom(_ x: Float) -> Float {
            var y = floorY
            // overhangs lift toward bumpers
            let front = clampf((x - axleF - archR) / max(0.01, L / 2 - axleF - archR), 0, 1)
            let rear = clampf((axleR - archR - x) / max(0.01, axleR - archR + L / 2), 0, 1)
            y += 0.10 * front * front + 0.08 * rear * rear
            // wheel arches
            for ax in [axleF, axleR] {
                let d = abs(x - ax)
                if d < archR { y = max(y, wr + (archR * archR - d * d).squareRoot()) }
            }
            return y
        }
        func top(_ x: Float) -> Float {
            // bonnet slopes down to the nose, boot slightly down to the tail, both rounded off
            var y = belt
            if x > cf {
                let k = (x - cf) / max(0.01, L / 2 - cf)
                y -= sh.hoodDrop * k * k
            } else if x < cr {
                let k = (cr - x) / max(0.01, cr + L / 2)
                y -= sh.tailDrop * k
            }
            let endF = clampf((x - (L / 2 - 0.25)) / 0.25, 0, 1)
            let endR = clampf(((-L / 2 + 0.2) - x) / 0.2, 0, 1)
            y -= (endF * endF * 0.12 * sh.noseRound) + endR * endR * 0.08
            return y
        }

        // --- lower body: lofted rounded cross-sections
        let stations = 34
        var xs: [Float] = []
        for i in 0...stations {
            let u = Float(i) / Float(stations)
            // cosine spacing for rounded ends
            xs.append(-L / 2 + L * (0.5 - 0.5 * cos(u * Float.pi)))
        }
        var lower: [[V3]] = []
        for x in xs {
            let hw = halfWidth(x), yb = bottom(x), yt = top(x)
            let h = max(0.12, yt - yb)
            let shoulder = yt - min(0.16, h * 0.3)
            let bulge = sh.sideBulge
            // left half from bottom to crown, then mirrored
            var half: [V3] = [
                V3(x, yb, -(hw - 0.10)),
                V3(x, yb + min(0.07, h * 0.2), -(hw - 0.015)),
                V3(x, yb + h * 0.45, -(hw)),
                V3(x, shoulder, -(hw + bulge * 0.4)),
                V3(x, yt - 0.03, -(hw - 0.05)),
                V3(x, yt, -(hw - 0.16)),
                V3(x, yt + 0.015, -(hw * 0.5)),
            ]
            if sh.boxy { half[4] = V3(x, yt - 0.02, -(hw - 0.02)) }
            var ring = half
            ring.append(V3(x, yt + 0.02, 0))
            for p in half.reversed() { ring.append(V3(p.x, p.y, -p.z)) }
            lower.append(ring)
        }
        b.section = 0
        b.grid(lower) { q in V3(0, q.y - belt * 0.55, q.z) + V3(q.x * 0.15, 0, 0) }
        // end caps (bumper faces)
        for (idx, sign) in [(0, Float(-1)), (lower.count - 1, Float(1))] {
            let ring = lower[idx]
            let c = ring.reduce(V3(0, 0, 0), +) / Float(ring.count)
            for j in 0..<(ring.count - 1) {
                b.tri(c, ring[j], ring[j + 1], facing: V3(sign, 0, 0))
            }
        }
        // dark wheel-arch liners and underside
        b.section = 2
        for ax in [axleF, axleR] {
            for side: Float in [-1, 1] {
                var prof: [V3] = []
                for k in 0...10 {
                    let a = Float.pi * Float(k) / 10
                    prof.append(V3(ax + cos(a) * archR, wr + sin(a) * archR, side * (halfWidth(ax) - 0.03)))
                }
                for k in 0..<10 {
                    let p0 = prof[k], p1 = prof[k + 1]
                    let i0 = V3(p0.x, p0.y, p0.z * 0.55), i1 = V3(p1.x, p1.y, p1.z * 0.55)
                    b.quad(p0, p1, i1, i0, facing: V3(ax - (p0.x + p1.x) / 2, wr - (p0.y + p1.y) / 2, 0))
                }
            }
        }
        b.box(V3(0, floorY + 0.01, 0), V3(L / 2 - 0.35, 0.02, W / 2 - 0.12))

        // --- glasshouse
        let rf = cf - sh.rake, rr = cr + sh.rearRake
        if model != .convertible {
            let gs = 22
            var cab: [[V3]] = []
            var cabX: [Float] = []
            for i in 0...gs {
                let x = cr + (cf - cr) * Float(i) / Float(gs)
                cabX.append(x)
                var yTop: Float
                if x > rf { yTop = belt + (H - belt) * powf(clampf((cf - x) / max(0.01, cf - rf), 0, 1), 0.75) }
                else if x < rr { yTop = belt + (H - belt) * powf(clampf((x - cr) / max(0.01, rr - cr), 0, 1), 0.75) }
                else { yTop = H }
                let yb = top(x)
                yTop = max(yTop, yb + 0.01)
                let hwb = halfWidth(x) - 0.07
                let hwr = hwb - sh.tumble
                let sideTop = yb + (yTop - yb) * 0.82
                let half: [V3] = [
                    V3(x, yb, -hwb),
                    V3(x, sideTop, -(hwb + (hwr - hwb) * 0.8)),
                    V3(x, yTop - 0.015, -(hwr - 0.02)),
                    V3(x, yTop, -(hwr - 0.18)),
                ]
                var ring = half
                ring.append(V3(x, yTop + 0.02, 0))
                for p in half.reversed() { ring.append(V3(p.x, p.y, -p.z)) }
                cab.append(ring)
            }
            let colsN = cab[0].count
            let midX = (rr + rf) / 2
            b.grid(cab, sectionFor: { i, j in
                let x = (cabX[i] + cabX[i + 1]) / 2
                let sideCell = j == 0 || j == colsN - 2
                let railCell = j == 1 || j == colsN - 3
                let roofZone = x >= rr && x <= rf
                if sideCell {
                    // B pillar and (for vans) the cargo area are body/trim
                    if abs(x - midX) < 0.07 && model != .bus { return 2 }
                    if model == .van && x < cf - 1.5 { return 0 }
                    if model == .bus && x < cr + 0.35 { return 0 }
                    return 1
                }
                if railCell { return roofZone ? 0 : 1 }
                return roofZone ? 0 : 1
            }) { q in V3(0, q.y - belt, q.z) }
            if model == .taxi {
                b.section = 9
                b.box(V3(midX, H + 0.13, 0), V3(0.33, 0.11, 0.12))
            }
            if model == .police {
                b.section = 2
                b.box(V3(midX, H + 0.05, 0), V3(0.2, 0.05, W / 2 - 0.42))
                b.section = 7
                b.box(V3(midX, H + 0.13, -(W / 2 - 0.42) * 0.48), V3(0.16, 0.06, (W / 2 - 0.42) * 0.45))
                b.section = 8
                b.box(V3(midX, H + 0.13, (W / 2 - 0.42) * 0.48), V3(0.16, 0.06, (W / 2 - 0.42) * 0.45))
            }
            if model == .bus {
                b.section = 9
                b.box(V3(L / 2 - 0.02, H - 0.15, 0), V3(0.03, 0.1, W / 2 - 0.35))
            }
        } else {
            // windscreen with chrome frame, roll hoops, open cabin
            b.section = 1
            let hw = halfWidth(cf) - 0.1
            b.quad(V3(cf, top(cf), -hw), V3(cf, top(cf), hw), V3(cf - 0.38, belt + 0.42, hw - 0.06), V3(cf - 0.38, belt + 0.42, -hw + 0.06), facing: V3(1, 0.7, 0))
            b.section = 3
            b.box(V3(cf - 0.38, belt + 0.43, 0), V3(0.025, 0.02, hw - 0.04))
        }

        // --- interior (visible through tinted glass / open top)
        b.section = 6
        let seatX1 = cf - 0.95, seatX2 = cr + 0.55
        b.box(V3((cr + cf) / 2, belt - 0.12, 0), V3((cf - cr) / 2 - 0.05, 0.03, W / 2 - 0.2))
        for z: Float in [-0.38, 0.38] {
            b.box(V3(seatX1, belt - 0.02, z), V3(0.25, 0.1, 0.24))
            b.box(V3(seatX1 - 0.22, belt + 0.25, z), V3(0.06, 0.32, 0.23))
            if (cf - cr) > 1.6 && model != .sports {
                b.box(V3(seatX2, belt - 0.02, z), V3(0.25, 0.1, 0.24))
                b.box(V3(seatX2 - 0.2, belt + 0.22, z), V3(0.06, 0.28, 0.23))
            }
        }
        b.box(V3(cf - 0.3, belt + 0.02, 0), V3(0.18, 0.08, W / 2 - 0.25))   // dashboard
        b.section = 2
        b.cylinder(V3(cf - 0.48, belt + 0.12, -0.38), radius: 0.18, height: 0.03, segments: 14, caps: false) // steering wheel rim

        // --- lights, grille, bumpers, plates, mirrors, handles, exhaust
        let noseX = L / 2, tailX = -L / 2
        let hwN = halfWidth(noseX - 0.05)
        let lightY = top(noseX - 0.25) - 0.12
        b.section = 4
        for side: Float in [-1, 1] {
            b.box(V3(noseX - 0.08, lightY, side * (hwN - 0.32)), V3(0.07, 0.055, 0.24), heading: 0)
        }
        b.section = 2
        b.box(V3(noseX - 0.04, lightY - 0.14, 0), V3(0.05, 0.09, hwN - 0.55))           // grille
        b.box(V3(noseX - 0.06, bottom(noseX - 0.1) + 0.08, 0), V3(0.08, 0.07, hwN - 0.12)) // lower bumper / splitter
        b.section = 3
        b.box(V3(noseX - 0.015, lightY - 0.14, 0), V3(0.012, 0.012, hwN - 0.55))
        b.section = 5
        let tailY = top(tailX + 0.2) - 0.13
        if model == .sports || model == .sedan || model == .police || model == .suv {
            b.box(V3(tailX + 0.04, tailY, 0), V3(0.035, 0.035, halfWidth(tailX + 0.05) - 0.2))   // light bar
        }
        for side: Float in [-1, 1] {
            b.box(V3(tailX + 0.05, tailY - 0.02, side * (halfWidth(tailX + 0.05) - 0.28)), V3(0.04, 0.07, 0.2))
        }
        b.section = 2
        b.box(V3(tailX + 0.06, bottom(tailX + 0.1) + 0.09, 0), V3(0.08, 0.07, halfWidth(tailX) - 0.1)) // rear bumper
        b.section = 6
        b.box(V3(noseX - 0.005, bottom(noseX - 0.1) + 0.2, 0), V3(0.01, 0.06, 0.26))     // plates (light grey)
        b.box(V3(tailX + 0.005, tailY - 0.2, 0), V3(0.01, 0.06, 0.26))
        b.section = 3
        if model != .bus && model != .van {
            for z: Float in model == .sports || model == .muscle ? [-0.45, 0.45] : [0.5] {
                b.cylinder(V3(tailX + 0.02, bottom(tailX + 0.1) + 0.05, z), radius: 0.045, height: 0.001, segments: 10, caps: true)
                b.box(V3(tailX + 0.1, bottom(tailX + 0.1) + 0.05, z), V3(0.1, 0.035, 0.035))
            }
        }
        b.section = 2
        for side: Float in [-1, 1] {
            let mx = cf - 0.2
            let hwM = halfWidth(mx)
            b.box(V3(mx, top(mx) + 0.1, side * (hwM + 0.07)), V3(0.07, 0.06, 0.09))
            // door shut lines
            for dx in [cf - 0.05, (cr + cf) / 2 + 0.02] where model != .bus {
                let hwD = halfWidth(dx) + sh.sideBulge * 0.4 + 0.004
                b.quad(V3(dx - 0.006, bottom(dx) + 0.12, side * hwD), V3(dx + 0.006, bottom(dx) + 0.12, side * hwD),
                       V3(dx + 0.006, top(dx) - 0.05, side * hwD), V3(dx - 0.006, top(dx) - 0.05, side * hwD), facing: V3(0, 0, side))
            }
        }
        b.section = 3
        for side: Float in [-1, 1] where model != .bus {
            for hx in [cf - 0.35, (cr + cf) / 2 - 0.25] {
                let hwH = halfWidth(hx) + sh.sideBulge * 0.4 + 0.012
                b.box(V3(hx, top(hx) - 0.12, side * hwH), V3(0.07, 0.012, 0.01))
            }
        }
        if model == .police {
            b.section = 2
            b.box(V3(noseX + 0.08, lightY - 0.12, 0), V3(0.04, 0.2, hwN - 0.35))   // push bar
        }
        if model == .pickup {
            b.section = 6
            b.box(V3((tailX + cr) / 2 + 0.05, belt - 0.04, 0), V3((cr - tailX) / 2 - 0.15, 0.03, W / 2 - 0.15))
        }

        let mats = [CarFactory.paint(0xFFFFFF), glassTinted, trim, chrome, headlight, taillight, interior, sirenRed, sirenBlue, taxiSign]
        let g = b.geometry(mats, vertexColors: false)
        smoothCache[model] = g
        return g
    }

    /// Tinted, see-through car glass with strong reflections.
    static let glassTinted: SCNMaterial = {
        let m = Mat.pbr(UIColor(red: 0.06, green: 0.08, blue: 0.1, alpha: 1), rough: 0.02, metal: 0.6)
        m.transparency = 0.82
        m.blendMode = .alpha
        m.transparencyMode = .singleLayer
        m.writesToDepthBuffer = true
        return m
    }()

    /// Wheel in unit space (radius 1, width 1, axis Y) like SCNCylinder: tyre, 5-spoke alloy, brake disc and caliper.
    static let detailedWheel: SCNGeometry = {
        let b = MeshBuilder(sections: 4)
        // tyre: rounded profile with sidewall bulge
        b.section = 0
        b.lathe([V2(0.70, -0.5), V2(0.86, -0.5), V2(0.95, -0.44), V2(0.995, -0.32), V2(1.0, -0.12), V2(1.0, 0.12),
                 V2(0.995, 0.32), V2(0.95, 0.44), V2(0.86, 0.5), V2(0.70, 0.5), V2(0.69, 0.0), V2(0.70, -0.5)], segments: 28)
        // rim barrel and lip
        b.section = 1
        b.lathe([V2(0.70, 0.46), V2(0.72, 0.42), V2(0.69, 0.30), V2(0.67, -0.40), V2(0.70, -0.46)], segments: 24)
        // spokes on both faces (so either side of the car shows them)
        for face: Float in [-1, 1] {
            let y = face * 0.36
            b.cylinder(V3(0, y - 0.04, 0), radius: 0.17, height: 0.08, segments: 12)
            for k in 0..<5 {
                let a = Float(k) / 5 * 2 * Float.pi
                let mid = V3(cos(a) * 0.43, y, sin(a) * 0.43)
                b.box(mid, V3(0.27, 0.035, 0.055), heading: a)
            }
        }
        // brake disc + red caliper
        b.section = 2
        b.cylinder(V3(0, -0.06, 0), radius: 0.55, height: 0.12, segments: 20)
        b.section = 3
        b.box(V3(0.42, 0, 0.30), V3(0.12, 0.2, 0.1), heading: 0.6)
        let disc = Mat.pbr(UIColor(white: 0.35, alpha: 1), rough: 0.45, metal: 0.9)
        let caliper = Mat.pbr(UIColor(red: 0.75, green: 0.08, blue: 0.06, alpha: 1), rough: 0.4)
        let rimM = Mat.pbr(UIColor(white: 0.78, alpha: 1), rough: 0.18, metal: 1)
        let tyre = Mat.pbr(UIColor(white: 0.045, alpha: 1), rough: 0.85)
        return b.geometry([tyre, rimM, disc, caliper], vertexColors: false)
    }()
}
