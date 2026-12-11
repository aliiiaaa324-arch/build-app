import SceneKit
import UIKit

/// Smooth, anatomically shaped body parts (shared meshes; each person copies them with its own materials).
/// Limbs are modelled with real radii in metres and a normalised length (0 at the joint, -1 at the next joint),
/// so a node scale of (bulk, segmentLength, bulk) fits any body.
enum BodyMesh {
    typealias Ring = (r: Float, y: Float)

    /// Surface of revolution with an elliptical cross-section (sx = front/back, sz = side/side).
    /// Rows with y above `split` use material section 0, the rest section 1.
    static func revolve(_ profile: [Ring], sx: Float = 1, sz: Float = 1, segs: Int = 14, split: Float = -1e9) -> SCNGeometry {
        let b = MeshBuilder(sections: 2)
        var P: [[V3]] = []
        for p in profile {
            var ring: [V3] = []
            for s in 0..<segs {
                let a = Float(s) / Float(segs) * 2 * Float.pi
                ring.append(V3(cos(a) * p.r * sx, p.y, sin(a) * p.r * sz))
            }
            P.append(ring)
        }
        let ys = profile.map { $0.y }
        let mid = ((ys.max() ?? 0) + (ys.min() ?? 0)) / 2
        b.grid(P, closedCols: true, sectionFor: { i, _ in
            let yAvg = (profile[i].y + profile[min(i + 1, profile.count - 1)].y) / 2
            return yAvg > split ? 0 : 1
        }) { q in
            let rad = V3(q.x / max(sx * sx, 1e-3), 0, q.z / max(sz * sz, 1e-3))
            if len3(rad) < 1e-4 { return V3(0, q.y - mid, 0) }
            return rad
        }
        return b.geometry([Mat.pbr(.white), Mat.pbr(.white)], vertexColors: false)
    }

    private static var cache: [String: SCNGeometry] = [:]
    private static func cached(_ key: String, _ make: () -> SCNGeometry) -> SCNGeometry {
        if let g = cache[key] { return g }
        let g = make()
        cache[key] = g
        return g
    }

    /// Copy with its own materials (vertex data stays shared).
    static func instance(_ g: SCNGeometry, _ mats: [SCNMaterial]) -> SCNGeometry {
        let c = g.copy() as! SCNGeometry
        c.materials = Array(mats.prefix(max(1, g.elements.count)))
        if c.materials.count < g.elements.count, let last = mats.last {
            c.materials += Array(repeating: last, count: g.elements.count - c.materials.count)
        }
        return c
    }

    // MARK: torso (y = 0 at the hip joint, 1 = base of the neck; below 0 = pelvis). Section 0 shirt, 1 pants.

    static func torso(female: Bool) -> SCNGeometry {
        return cached(female ? "torsoF" : "torsoM") {
            let p: [Ring] = female ? [
                (0.0, -0.34), (0.1, -0.31), (0.155, -0.2), (0.172, -0.06), (0.165, 0.08), (0.138, 0.26), (0.132, 0.38),
                (0.146, 0.52), (0.158, 0.64), (0.162, 0.76), (0.16, 0.86), (0.138, 0.94), (0.09, 0.99), (0.05, 1.02), (0.0, 1.03),
            ] : [
                (0.0, -0.32), (0.1, -0.3), (0.15, -0.2), (0.162, -0.06), (0.158, 0.08), (0.152, 0.26), (0.158, 0.4),
                (0.175, 0.54), (0.19, 0.68), (0.2, 0.8), (0.196, 0.88), (0.16, 0.95), (0.1, 0.995), (0.055, 1.02), (0.0, 1.03),
            ]
            return revolve(p, sx: female ? 0.62 : 0.6, sz: 1, segs: 18, split: 0.12)
        }
    }

    /// Bust volume added in front of the female chest (part of the shirt).
    static let bust: SCNGeometry = revolve([(0, 0.07), (0.045, 0.06), (0.065, 0.0), (0.05, -0.05), (0, -0.07)], sx: 0.8, sz: 1, segs: 12)

    // MARK: limbs (y = 0 at the upper joint, -1 at the lower joint)

    /// Thigh; rows above `split` use section 0 (pants) and below section 1 (skin when wearing shorts).
    static let thigh = revolve([(0.0, 0.06), (0.07, 0.05), (0.096, 0.0), (0.098, -0.12), (0.092, -0.35), (0.08, -0.62),
                                (0.066, -0.86), (0.06, -1.0), (0.04, -1.05), (0.0, -1.07)], sx: 1.05, sz: 0.95, segs: 14, split: -0.62)
    static let shin = revolve([(0.0, 0.05), (0.05, 0.03), (0.06, -0.04), (0.068, -0.2), (0.064, -0.36), (0.052, -0.62),
                               (0.042, -0.86), (0.04, -0.98), (0.0, -1.02)], sx: 1.08, sz: 0.92, segs: 14)
    static let upperArm = revolve([(0.0, 0.05), (0.045, 0.04), (0.06, 0.0), (0.058, -0.16), (0.05, -0.42), (0.045, -0.75),
                                   (0.043, -0.95), (0.03, -1.03), (0.0, -1.05)], sx: 1, sz: 0.95, segs: 12, split: -0.42)
    static let forearm = revolve([(0.0, 0.04), (0.035, 0.03), (0.045, -0.04), (0.047, -0.22), (0.041, -0.5), (0.033, -0.85),
                                  (0.03, -0.98), (0.0, -1.02)], sx: 0.9, sz: 1.05, segs: 12)

    // MARK: head (units of the head radius; +x is the face)

    static let head = revolve([(0.0, -1.12), (0.32, -1.09), (0.62, -0.92), (0.78, -0.62), (0.86, -0.3), (0.93, 0.02),
                               (0.95, 0.3), (0.9, 0.58), (0.75, 0.84), (0.48, 1.0), (0.0, 1.06)], sx: 1.1, sz: 0.88, segs: 18)

    /// Face details as children of a head node scaled by the head radius.
    static func addFace(to face: SCNNode, skin: SCNMaterial, hair: SCNMaterial, female: Bool) -> [SCNNode] {
        var made: [SCNNode] = []
        let white = Mat.pbr(UIColor(white: 0.95, alpha: 1), rough: 0.3)
        let iris = Mat.pbr(UIColor(red: 0.18, green: 0.11, blue: 0.06, alpha: 1), rough: 0.15)
        let lip = Mat.pbr(UIColor(red: 0.55, green: 0.25, blue: 0.24, alpha: 1), rough: 0.45)
        func add(_ g: SCNGeometry, _ m: SCNMaterial, _ p: V3, scale: V3 = V3(1, 1, 1), rot: V3 = V3(0, 0, 0)) {
            g.materials = [m]
            let n = SCNNode(geometry: g)
            n.position = SCNVector3(p)
            n.scale = SCNVector3(scale)
            n.eulerAngles = SCNVector3(rot)
            n.castsShadow = false
            face.addChildNode(n)
            made.append(n)
        }
        for z: Float in [-0.33, 0.33] {
            add(SCNSphere(radius: 0.15), white, V3(0.86, 0.1, z), scale: V3(0.7, 0.75, 1))
            add(SCNSphere(radius: 0.075), iris, V3(0.97, 0.1, z))
            add(SCNBox(width: 0.07, height: 0.06, length: 0.34, chamferRadius: 0.03), hair, V3(0.96, 0.33, z * 1.02),
                rot: V3(z > 0 ? -0.12 : 0.12, 0, 0))
            add(SCNSphere(radius: 0.32), skin, V3(-0.02, -0.02, z * 2.62), scale: V3(0.55, 0.85, 0.3))
        }
        add(SCNCone(topRadius: 0.03, bottomRadius: 0.14, height: 0.34), skin, V3(1.02, -0.2, 0), rot: V3(0, 0, -1.25))
        add(SCNBox(width: 0.06, height: female ? 0.075 : 0.055, length: 0.36, chamferRadius: 0.025), female ? lip : skin, V3(0.88, -0.56, 0))
        add(SCNBox(width: 0.04, height: 0.02, length: 0.3, chamferRadius: 0.01), lip, V3(0.9, -0.56, 0))
        return made
    }
}
