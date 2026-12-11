import SceneKit
import UIKit

/// Builds merged triangle meshes (one draw call per material section).
final class MeshBuilder {
    private(set) var pos: [V3] = []
    private(set) var nrm: [V3] = []
    private(set) var uv: [V2] = []
    private(set) var col: [SIMD4<Float>] = []
    private var sections: [[UInt32]]
    var section = 0
    var color = SIMD4<Float>(1, 1, 1, 1)

    init(sections: Int = 1) { self.sections = Array(repeating: [], count: max(1, sections)) }

    var isEmpty: Bool { return sections.allSatisfy { $0.isEmpty } }
    var vertexCount: Int { return pos.count }

    func setColor(_ c: V3, _ a: Float = 1) { color = SIMD4<Float>(c.x, c.y, c.z, a) }

    func tri(_ a: V3, _ b0: V3, _ c0: V3, _ ua: V2 = V2(0, 0), _ ub0: V2 = V2(1, 0), _ uc0: V2 = V2(1, 1), facing: V3? = nil) {
        var b = b0, c = c0, ub = ub0, uc = uc0
        var n = norm3(cross3(b - a, c - a))
        if let f = facing, dot3(n, f) < 0 {
            swap(&b, &c)
            swap(&ub, &uc)
            n = -n
        }
        let base = UInt32(pos.count)
        pos.append(a); pos.append(b); pos.append(c)
        nrm.append(n); nrm.append(n); nrm.append(n)
        uv.append(ua); uv.append(ub); uv.append(uc)
        col.append(color); col.append(color); col.append(color)
        sections[section].append(base)
        sections[section].append(base + 1)
        sections[section].append(base + 2)
    }

    func appendRaw(_ p: [V3], _ n: [V3], _ t: [V2]) {
        let base = UInt32(pos.count)
        for i in 0..<3 {
            pos.append(p[i]); nrm.append(n[i]); uv.append(t[i]); col.append(color)
            sections[section].append(base + UInt32(i))
        }
    }

    /// Triangle with explicit (smooth) vertex normals; winding is fixed to match them.
    func triN(_ a: V3, _ b0: V3, _ c0: V3, _ na: V3, _ nb0: V3, _ nc0: V3,
              _ ua: V2 = V2(0, 0), _ ub0: V2 = V2(0, 0), _ uc0: V2 = V2(0, 0)) {
        var b = b0, c = c0, nb = nb0, nc = nc0, ub = ub0, uc = uc0
        let fn = cross3(b - a, c - a)
        if dot3(fn, na + nb + nc) < 0 { swap(&b, &c); swap(&nb, &nc); swap(&ub, &uc) }
        let base = UInt32(pos.count)
        pos.append(a); pos.append(b); pos.append(c)
        nrm.append(na); nrm.append(nb); nrm.append(nc)
        uv.append(ua); uv.append(ub); uv.append(uc)
        col.append(color); col.append(color); col.append(color)
        sections[section].append(base)
        sections[section].append(base + 1)
        sections[section].append(base + 2)
    }

    /// Smooth-shaded surface through a grid of points P[row][col].
    /// `outward` gives a direction that normals must agree with; `sectionFor(row, col)` picks the material per cell.
    func grid(_ P: [[V3]], closedCols: Bool = false, sectionFor: ((Int, Int) -> Int)? = nil, outward: (V3) -> V3) {
        let rows = P.count
        guard rows >= 2 else { return }
        let cols = P[0].count
        guard cols >= 2 else { return }
        var N = Array(repeating: Array(repeating: V3(0, 1, 0), count: cols), count: rows)
        for i in 0..<rows {
            for j in 0..<cols {
                let du = P[min(i + 1, rows - 1)][j] - P[max(i - 1, 0)][j]
                let jp = closedCols ? (j + 1) % cols : min(j + 1, cols - 1)
                let jm = closedCols ? (j - 1 + cols) % cols : max(j - 1, 0)
                let dv = P[i][jp] - P[i][jm]
                var n = cross3(du, dv)
                let o = outward(P[i][j])
                if len3(n) < 1e-6 { n = o }
                n = norm3(n)
                if dot3(n, o) < 0 { n = -n }
                N[i][j] = n
            }
        }
        let saved = section
        let colCells = closedCols ? cols : cols - 1
        for i in 0..<(rows - 1) {
            for j in 0..<colCells {
                let j1 = (j + 1) % cols
                if let f = sectionFor { section = f(i, j) }
                let a = P[i][j], b = P[i + 1][j], c = P[i + 1][j1], d = P[i][j1]
                let ua = V2(Float(j) / Float(cols - 1), Float(i) / Float(rows - 1))
                let ub = V2(Float(j) / Float(cols - 1), Float(i + 1) / Float(rows - 1))
                let uc = V2(Float(j + 1) / Float(cols - 1), Float(i + 1) / Float(rows - 1))
                let ud = V2(Float(j + 1) / Float(cols - 1), Float(i) / Float(rows - 1))
                if len3(cross3(b - a, c - a)) > 1e-9 { triN(a, b, c, N[i][j], N[i + 1][j], N[i + 1][j1], ua, ub, uc) }
                if len3(cross3(c - a, d - a)) > 1e-9 { triN(a, c, d, N[i][j], N[i + 1][j1], N[i][j1], ua, uc, ud) }
            }
        }
        section = saved
    }

    /// Surface of revolution around the Y axis through `center`; profile points are (radius, y).
    func lathe(_ profile: [V2], center: V3 = V3(0, 0, 0), segments: Int = 24) {
        var P: [[V3]] = []
        for p in profile {
            var ring: [V3] = []
            for s in 0..<segments {
                let a = Float(s) / Float(segments) * 2 * Float.pi
                ring.append(center + V3(cos(a) * p.x, p.y, sin(a) * p.x))
            }
            P.append(ring)
        }
        // outward = away from the profile's own centroid (works for tyres, discs, domes)
        let rc = profile.reduce(Float(0)) { $0 + $1.x } / Float(profile.count)
        let yc = profile.reduce(Float(0)) { $0 + $1.y } / Float(profile.count)
        grid(P, closedCols: true) { q in
            let rv = V3(q.x - center.x, 0, q.z - center.z)
            let r = len3(rv)
            let radial = r > 1e-4 ? rv / r : V3(0, 0, 0)
            return radial * (r - rc) + V3(0, q.y - center.y - yc, 0)
        }
    }

    /// Quad a-b-c-d (in order around the face).
    func quad(_ a: V3, _ b: V3, _ c: V3, _ d: V3,
              _ ua: V2 = V2(0, 1), _ ub: V2 = V2(1, 1), _ uc: V2 = V2(1, 0), _ ud: V2 = V2(0, 0), facing: V3? = nil) {
        tri(a, b, c, ua, ub, uc, facing: facing)
        tri(a, c, d, ua, uc, ud, facing: facing)
    }

    /// Flat polygon (any winding) at height y, facing up (or down).
    func polygon(_ poly: [V2], y: Float, uvScale: Float = 10, down: Bool = false) {
        let t = triangulate(poly)
        let f = down ? V3(0, -1, 0) : V3(0, 1, 0)
        var i = 0
        while i + 2 < t.count {
            let a = poly[t[i]], b = poly[t[i + 1]], c = poly[t[i + 2]]
            tri(v3(a, y), v3(b, y), v3(c, y), a / uvScale, b / uvScale, c / uvScale, facing: f)
            i += 3
        }
    }

    /// Flat strip along a segment (roads, markings).
    func strip(_ p0: V2, _ p1: V2, halfWidth: Float, y: Float, uvScale: Float = 10) {
        let d = norm2(p1 - p0)
        let r = rightOf(d) * halfWidth
        let a = p0 - r, b = p1 - r, c = p1 + r, e = p0 + r
        quad(v3(a, y), v3(b, y), v3(c, y), v3(e, y), a / uvScale, b / uvScale, c / uvScale, e / uvScale, facing: V3(0, 1, 0))
    }

    /// Oriented box: centre, half sizes (forward, up, right), heading in radians (0 = east).
    func box(_ c: V3, _ h: V3, heading: Float = 0, uvScale: Float = 0) {
        let f = dirOf(heading)
        let r = rightOf(f)
        let F = V3(f.x, 0, f.y) * h.x, U = V3(0, h.y, 0), R = V3(r.x, 0, r.y) * h.z
        func p(_ sf: Float, _ su: Float, _ sr: Float) -> V3 { return c + F * sf + U * su + R * sr }
        let s = uvScale > 0 ? uvScale : 1
        let lf = 2 * h.x / s, lu = 2 * h.y / s, lr = 2 * h.z / s
        // top / bottom
        quad(p(-1, 1, -1), p(1, 1, -1), p(1, 1, 1), p(-1, 1, 1), V2(0, 0), V2(lf, 0), V2(lf, lr), V2(0, lr), facing: V3(0, 1, 0))
        quad(p(-1, -1, -1), p(1, -1, -1), p(1, -1, 1), p(-1, -1, 1), facing: V3(0, -1, 0))
        // front/back
        let fN = V3(f.x, 0, f.y), rN = V3(r.x, 0, r.y)
        quad(p(1, -1, -1), p(1, -1, 1), p(1, 1, 1), p(1, 1, -1), V2(0, lu), V2(lr, lu), V2(lr, 0), V2(0, 0), facing: fN)
        quad(p(-1, -1, -1), p(-1, -1, 1), p(-1, 1, 1), p(-1, 1, -1), V2(0, lu), V2(lr, lu), V2(lr, 0), V2(0, 0), facing: -fN)
        quad(p(-1, -1, 1), p(1, -1, 1), p(1, 1, 1), p(-1, 1, 1), V2(0, lu), V2(lf, lu), V2(lf, 0), V2(0, 0), facing: rN)
        quad(p(-1, -1, -1), p(1, -1, -1), p(1, 1, -1), p(-1, 1, -1), V2(0, lu), V2(lf, lu), V2(lf, 0), V2(0, 0), facing: -rN)
    }

    func cylinder(_ base: V3, radius: Float, height: Float, segments: Int = 8, topRadius: Float? = nil, caps: Bool = true) {
        let rt = topRadius ?? radius
        for i in 0..<segments {
            let a0 = Float(i) / Float(segments) * 2 * Float.pi
            let a1 = Float(i + 1) / Float(segments) * 2 * Float.pi
            let d0 = V3(cos(a0), 0, sin(a0)), d1 = V3(cos(a1), 0, sin(a1))
            let b0 = base + d0 * radius, b1 = base + d1 * radius
            let t0 = base + d0 * rt + V3(0, height, 0), t1 = base + d1 * rt + V3(0, height, 0)
            let mid = (d0 + d1) * 0.5
            quad(b0, b1, t1, t0, V2(Float(i) / Float(segments), 1), V2(Float(i + 1) / Float(segments), 1),
                 V2(Float(i + 1) / Float(segments), 0), V2(Float(i) / Float(segments), 0), facing: mid)
            if caps {
                if rt > 0.001 { tri(base + V3(0, height, 0), t0, t1, facing: V3(0, 1, 0)) }
                tri(base, b0, b1, facing: V3(0, -1, 0))
            }
        }
    }

    func sphere(_ c: V3, radius: Float, scaleY: Float = 1, rings: Int = 5, segments: Int = 8) {
        for r in 0..<rings {
            let p0 = Float(r) / Float(rings) * Float.pi - Float.pi / 2
            let p1 = Float(r + 1) / Float(rings) * Float.pi - Float.pi / 2
            for s in 0..<segments {
                let a0 = Float(s) / Float(segments) * 2 * Float.pi
                let a1 = Float(s + 1) / Float(segments) * 2 * Float.pi
                func pt(_ p: Float, _ a: Float) -> V3 {
                    return c + V3(cos(p) * cos(a) * radius, sin(p) * radius * scaleY, cos(p) * sin(a) * radius)
                }
                let A = pt(p0, a0), B = pt(p0, a1), C = pt(p1, a1), D = pt(p1, a0)
                let center = (A + B + C + D) * 0.25 - c
                if r == 0 { tri(A, C, D, facing: center) }
                else if r == rings - 1 { tri(A, B, C, facing: center) }
                else { quad(A, B, C, D, facing: center) }
            }
        }
    }

    func geometry(_ materials: [SCNMaterial], vertexColors: Bool = true) -> SCNGeometry {
        let n = pos.count
        let vData = pos.withUnsafeBufferPointer { Data(buffer: $0) }
        let nData = nrm.withUnsafeBufferPointer { Data(buffer: $0) }
        let tData = uv.withUnsafeBufferPointer { Data(buffer: $0) }
        let s3 = MemoryLayout<V3>.stride
        var sources = [
            SCNGeometrySource(data: vData, semantic: .vertex, vectorCount: n, usesFloatComponents: true,
                              componentsPerVector: 3, bytesPerComponent: 4, dataOffset: 0, dataStride: s3),
            SCNGeometrySource(data: nData, semantic: .normal, vectorCount: n, usesFloatComponents: true,
                              componentsPerVector: 3, bytesPerComponent: 4, dataOffset: 0, dataStride: s3),
            SCNGeometrySource(data: tData, semantic: .texcoord, vectorCount: n, usesFloatComponents: true,
                              componentsPerVector: 2, bytesPerComponent: 4, dataOffset: 0, dataStride: MemoryLayout<V2>.stride)
        ]
        if vertexColors {
            let cData = col.withUnsafeBufferPointer { Data(buffer: $0) }
            sources.append(SCNGeometrySource(data: cData, semantic: .color, vectorCount: n, usesFloatComponents: true,
                                             componentsPerVector: 4, bytesPerComponent: 4, dataOffset: 0,
                                             dataStride: MemoryLayout<SIMD4<Float>>.stride))
        }
        var elements: [SCNGeometryElement] = []
        var mats: [SCNMaterial] = []
        for (i, s) in sections.enumerated() where !s.isEmpty {
            let d = s.withUnsafeBufferPointer { Data(buffer: $0) }
            elements.append(SCNGeometryElement(data: d, primitiveType: .triangles, primitiveCount: s.count / 3, bytesPerIndex: 4))
            mats.append(materials[min(i, materials.count - 1)])
        }
        let g = SCNGeometry(sources: sources, elements: elements)
        g.materials = mats
        return g
    }

    func node(_ materials: [SCNMaterial], name: String? = nil, vertexColors: Bool = true) -> SCNNode {
        let nd = SCNNode(geometry: geometry(materials, vertexColors: vertexColors))
        nd.name = name
        return nd
    }
}

// MARK: - Materials

enum Mat {
    static func pbr(_ color: UIColor, rough: CGFloat = 0.7, metal: CGFloat = 0, emission: UIColor? = nil) -> SCNMaterial {
        let m = SCNMaterial()
        m.lightingModel = .physicallyBased
        m.diffuse.contents = color
        m.roughness.contents = rough
        m.metalness.contents = metal
        if let e = emission { m.emission.contents = e }
        return m
    }
    static func unlit(_ color: UIColor) -> SCNMaterial {
        let m = SCNMaterial()
        m.lightingModel = .constant
        m.diffuse.contents = color
        return m
    }
    static func emissive(_ color: UIColor, intensity: CGFloat = 1) -> SCNMaterial {
        let m = SCNMaterial()
        m.lightingModel = .physicallyBased
        m.diffuse.contents = UIColor.black
        m.emission.contents = color
        m.emission.intensity = intensity
        return m
    }
    static func textured(_ img: UIImage, rough: Any = 0.8 as CGFloat, metal: CGFloat = 0, repeatUV: Bool = true) -> SCNMaterial {
        let m = SCNMaterial()
        m.lightingModel = .physicallyBased
        m.diffuse.contents = img
        m.roughness.contents = rough
        m.metalness.contents = metal
        if repeatUV {
            m.diffuse.wrapS = .repeat; m.diffuse.wrapT = .repeat
            m.roughness.wrapS = .repeat; m.roughness.wrapT = .repeat
        }
        m.diffuse.mipFilter = .linear
        m.diffuse.maxAnisotropy = 8
        return m
    }
}

extension Mat {
    /// CC0 photo-scanned material (Poly Haven): ph_<name>_diff/_nrm/_rough.jpg in the bundle.
    /// `scale` = texture repeats per UV unit.
    static func photo(_ name: String, scale: Float, tint: UIColor? = nil, normal: CGFloat = 1, fallback: () -> SCNMaterial) -> SCNMaterial {
        guard let d = Tex.bundled("ph_\(name)_diff") else { return fallback() }
        let m = SCNMaterial()
        m.lightingModel = .physicallyBased
        m.diffuse.contents = d
        if let n = Tex.bundled("ph_\(name)_nrm") { m.normal.contents = n; m.normal.intensity = normal }
        if let r = Tex.bundled("ph_\(name)_rough") { m.roughness.contents = r } else { m.roughness.contents = 0.85 }
        m.metalness.contents = 0.0
        if let t = tint { m.multiply.contents = t }
        let tr = SCNMatrix4MakeScale(scale, scale, 1)
        for p in [m.diffuse, m.normal, m.roughness] {
            p.wrapS = .repeat; p.wrapT = .repeat
            p.mipFilter = .linear; p.maxAnisotropy = 16
            p.contentsTransform = tr
        }
        return m
    }
}

extension UIColor {
    convenience init(hex: UInt32, alpha: CGFloat = 1) {
        self.init(red: CGFloat((hex >> 16) & 0xFF) / 255, green: CGFloat((hex >> 8) & 0xFF) / 255,
                  blue: CGFloat(hex & 0xFF) / 255, alpha: alpha)
    }
    convenience init(v: V3) { self.init(red: CGFloat(v.x), green: CGFloat(v.y), blue: CGFloat(v.z), alpha: 1) }
}

func hexV(_ hex: UInt32) -> V3 {
    return V3(Float((hex >> 16) & 0xFF) / 255, Float((hex >> 8) & 0xFF) / 255, Float(hex & 0xFF) / 255)
}

extension UIImage {
    /// Re-renders into an explicit 8-bit RGBA bitmap. UIGraphicsImageRenderer may pick a 1-channel
    /// grayscale format for gray-only drawings, which becomes R8Unorm_sRGB in Metal: unsupported
    /// on some GPUs (e.g. the iOS Simulator on CI) and crashes the renderer.
    var rgba: UIImage {
        guard let cg = cgImage else { return self }
        let w = cg.width, h = cg.height
        guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4,
                                  space: CGColorSpace(name: CGColorSpace.sRGB) ?? CGColorSpaceCreateDeviceRGB(),
                                  bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return self }
        ctx.draw(cg, in: CGRect(x: 0, y: 0, width: w, height: h))
        guard let out = ctx.makeImage() else { return self }
        return UIImage(cgImage: out, scale: 1, orientation: .up)
    }
}

extension SCNVector3 {
    var v: V3 { return V3(Float(x), Float(y), Float(z)) }
}
