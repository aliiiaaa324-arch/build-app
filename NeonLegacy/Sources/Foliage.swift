import SceneKit
import UIKit

/// Vegetation: leaf-card broadleaf trees with spherical (soft, volumetric) normals,
/// arching palms with leaflet fronds and ringed trunks. Alpha-tested, so no sorting problems.
enum Foliage {
    /// Cluster of small leaves on transparent background (greyscale; tinted by vertex colour).
    static let leafTexture: UIImage = {
        let S: CGFloat = 256
        let fmt = UIGraphicsImageRendererFormat(); fmt.scale = 1; fmt.opaque = false
        return UIGraphicsImageRenderer(size: CGSize(width: S, height: S), format: fmt).image { c in
            let ctx = c.cgContext
            var r = RNG(91)
            for _ in 0..<260 {
                // denser in the middle so card edges fade out
                let a = r.range(0, 6.283), d = pow(r.float(), 0.7) * 0.46
                let x = CGFloat(0.5 + cos(a) * d) * S, y = CGFloat(0.5 + sin(a) * d) * S
                let v = CGFloat(r.range(0.55, 1.0))
                ctx.saveGState()
                ctx.translateBy(x: x, y: y)
                ctx.rotate(by: CGFloat(r.range(0, 6.283)))
                let L = CGFloat(r.range(13, 22)), W = L * 0.45
                ctx.setFillColor(UIColor(red: v * 0.92, green: v, blue: v * 0.85, alpha: 1).cgColor)
                ctx.fillEllipse(in: CGRect(x: -L / 2, y: -W / 2, width: L, height: W))
                ctx.setFillColor(UIColor(white: v * 0.6, alpha: 1).cgColor)
                ctx.fill(CGRect(x: -L / 2, y: -0.6, width: L * 0.8, height: 1.2))
                ctx.restoreGState()
            }
        }.rgba
    }()

    /// Palm frond: a rib along u with leaflets angled toward the tip, tapering at both ends.
    static let frondTexture: UIImage = {
        let W: CGFloat = 512, H: CGFloat = 128
        let fmt = UIGraphicsImageRendererFormat(); fmt.scale = 1; fmt.opaque = false
        return UIGraphicsImageRenderer(size: CGSize(width: W, height: H), format: fmt).image { c in
            let ctx = c.cgContext
            ctx.setLineCap(.round)
            var r = RNG(17)
            var x: CGFloat = 18
            while x < W - 6 {
                let t = x / W
                let reach = H * 0.5 * CGFloat(sin(Double(t) * Double.pi) * 0.85 + 0.12)
                for side: CGFloat in [-1, 1] {
                    let v = CGFloat(r.range(0.7, 1.0))
                    ctx.setStrokeColor(UIColor(red: v * 0.9, green: v, blue: v * 0.8, alpha: 1).cgColor)
                    ctx.setLineWidth(CGFloat(r.range(3.5, 5.5)))
                    ctx.move(to: CGPoint(x: x, y: H / 2))
                    ctx.addQuadCurve(to: CGPoint(x: x + reach * 0.75, y: H / 2 + side * reach * 0.95),
                                     control: CGPoint(x: x + reach * 0.15, y: H / 2 + side * reach * 0.6))
                    ctx.strokePath()
                }
                x += CGFloat(r.range(5, 8))
            }
            ctx.setStrokeColor(UIColor(red: 0.75, green: 0.72, blue: 0.5, alpha: 1).cgColor)
            ctx.setLineWidth(4)
            ctx.move(to: CGPoint(x: 0, y: H / 2)); ctx.addLine(to: CGPoint(x: W, y: H / 2))
            ctx.strokePath()
        }.rgba
    }()

    /// Alpha-tested foliage material (cut-out, lit from both sides via the card normals).
    static func cutout(_ img: UIImage) -> SCNMaterial {
        let m = SCNMaterial()
        m.lightingModel = .physicallyBased
        m.diffuse.contents = img
        m.diffuse.mipFilter = .linear
        m.diffuse.wrapS = .clamp; m.diffuse.wrapT = .clamp
        m.roughness.contents = 0.75
        m.metalness.contents = 0.0
        m.blendMode = .replace
        m.isDoubleSided = false
        m.shaderModifiers = [.geometry: windSway, .surface: """
        #pragma body
        if (_surface.diffuse.a < 0.42) { discard_fragment(); }
        _surface.diffuse.a = 1.0;
        """]
        return m
    }

    /// Gentle wind: displacement grows with height above 3 m (model space = world space for the city mesh).
    static let windSway = """
    #pragma body
    float3 gp = _geometry.position.xyz;
    float hgt = max(0.0, gp.y - 3.0);
    float t = scn_frame.time;
    _geometry.position.x += sin(t * 1.3 + gp.x * 0.31 + gp.z * 0.17) * 0.018 * hgt;
    _geometry.position.z += cos(t * 1.07 + gp.z * 0.29 - gp.x * 0.11) * 0.014 * hgt;
    _geometry.position.y += sin(t * 2.3 + gp.x * 0.7) * 0.006 * hgt;
    """

    /// One side of a frond segment (rib a0→a1, edge pa→pb), both windings.
    private static func halfFrond(_ fol: MeshBuilder, _ a0: V3, _ a1: V3, _ pa: V3, _ pb: V3, _ nn: V3, _ na: V3,
                                  _ m0: V2, _ m1: V2, _ ua: V2, _ ub: V2) {
        fol.rawTri(a0, pa, pb, nn, na, na, m0, ua, ub)
        fol.rawTri(a0, pb, a1, nn, na, nn, m0, ub, m1)
        fol.rawTri(a0, pb, pa, nn, na, na, m0, ub, ua)
        fol.rawTri(a0, a1, pb, nn, nn, na, m0, m1, ub)
    }

    /// Card with explicit normal on both faces (so the back side is lit like the front).
    static func card(_ b: MeshBuilder, _ c: V3, _ u: V3, _ v: V3, normalAt: (V3) -> V3) {
        let cu0: V3 = c - u, cu1: V3 = c + u
        let p: [V3] = [cu0 - v, cu1 - v, cu1 + v, cu0 + v]
        let t = [V2(0, 1), V2(1, 1), V2(1, 0), V2(0, 0)]
        let n = p.map(normalAt)
        b.rawTri(p[0], p[1], p[2], n[0], n[1], n[2], t[0], t[1], t[2])
        b.rawTri(p[0], p[2], p[3], n[0], n[2], n[3], t[0], t[2], t[3])
        b.rawTri(p[0], p[2], p[1], n[0], n[2], n[1], t[0], t[2], t[1])
        b.rawTri(p[0], p[3], p[2], n[0], n[3], n[2], t[0], t[3], t[2])
    }

    /// Broadleaf tree: trunk + branches + several leaf clusters, each made of crossed cards.
    static func tree(_ b: MeshBuilder, _ fol: MeshBuilder, at p: V2, height h: Float, rng r: inout RNG, trunkSection: Int, leafSection: Int, coreSection: Int, nyStyle: Bool) {
        b.section = trunkSection
        b.setColor(V3(1, 1, 1))
        let trunkTop = h * 0.5
        b.cylinder(v3(p, 0), radius: 0.18, height: trunkTop, segments: 7, topRadius: 0.12, caps: false)
        let crown = v3(p, h * 0.66)
        let R = h * (nyStyle ? 0.3 : 0.34)
        var clusters: [V3] = [crown + V3(0, R * 0.35, 0)]
        let nc = 6
        for k in 0..<nc {
            let a = Float(k) / Float(nc) * 6.283 + r.range(0, 0.6)
            let up = r.range(-0.25, 0.45)
            clusters.append(crown + V3(cos(a) * R * 0.62, up * R, sin(a) * R * 0.62))
        }
        // dark opaque core so the crown never looks hollow
        b.section = coreSection
        let g = r.range(0.75, 1.0)
        let base = nyStyle ? V3(0.2, 0.36, 0.13) : V3(0.22, 0.4, 0.14)
        b.setColor(base * (g * 0.55))
        b.sphere(crown + V3(0, R * 0.1, 0), radius: R * 0.62, scaleY: 0.85, rings: 5, segments: 8)
        // leaf cards
        fol.section = leafSection
        let center = crown + V3(0, R * 0.15, 0)
        for c in clusters {
            let tint = base * (g * r.range(0.85, 1.12))
            for _ in 0..<7 {
                let yaw = r.range(0, 6.283), pitch = r.range(-0.9, 0.9)
                let cp: Float = cos(pitch)
                let fwd = V3(cos(yaw) * cp, sin(pitch), sin(yaw) * cp)
                var u = norm3(cross3(fwd, V3(0, 1, 0)))
                if len3(u) < 0.01 { u = V3(1, 0, 0) }
                let v = norm3(cross3(u, fwd))
                let s = R * r.range(0.5, 0.68)
                let ox: Float = r.range(-1, 1), oy: Float = r.range(-0.6, 0.6), oz: Float = r.range(-1, 1)
                let off: V3 = V3(ox, oy, oz) * (R * 0.22)
                // brighter on top / outside (fake light transmission + occlusion)
                let rel: Float = (c.y - crown.y) / R
                let lift: Float = clampf(rel * 0.5 + 0.5, 0, 1)
                fol.setColor(tint * (0.8 + 0.35 * lift))
                card(fol, c + off, u * s, v * s) { q in
                    let n = norm3(q - center)
                    return norm3(n + V3(0, 0.35, 0))
                }
            }
        }
    }

    /// Palm: curved ringed trunk, arching fronds with leaflets, coconuts.
    static func palm(_ b: MeshBuilder, _ fol: MeshBuilder, shadow: MeshBuilder, at p: V2, rng r: inout RNG, trunkSection: Int, frondSection: Int, nutSection: Int) {
        let h = r.range(7.5, 12.5)
        let lean = dirOf(r.range(0, 6.283)) * r.range(0.4, 1.8)
        let segs = 12
        var prev = v3(p, 0)
        for s in 0..<segs {
            let f1 = Float(s + 1) / Float(segs), f0 = Float(s) / Float(segs)
            let top = v3(p + lean * (f1 * f1), h * f1)
            // alternating ring bands of the bark
            b.section = trunkSection
            let band: Float = s % 2 == 0 ? 1.0 : 0.82
            b.setColor(V3(band, band * 0.97, band * 0.92))
            b.cylinder(prev, radius: 0.24 - 0.08 * f0, height: top.y - prev.y, segments: 8, topRadius: 0.21 - 0.08 * f1, caps: false)
            prev = V3(top.x, top.y, top.z)
        }
        let crown = prev
        // coconuts
        b.section = nutSection
        b.setColor(V3(0.42, 0.3, 0.12))
        for k in 0..<3 {
            let a = Float(k) * 2.1 + r.range(0, 0.5)
            b.sphere(crown + V3(cos(a) * 0.2, -0.35, sin(a) * 0.2), radius: 0.14, rings: 4, segments: 6)
        }
        // fronds: arching strips, folded along the rib
        fol.section = frondSection
        let tone: Float = r.range(0.8, 1.05)
        let nf = 13
        for k in 0..<nf {
            let young = k >= nf - 3
            let jitter: Float = r.range(-0.15, 0.15)
            let extra: Float = young ? Float(k) * 1.7 : 0
            let a: Float = Float(k) / Float(nf - 3) * 6.283 + jitter + extra
            let dir = V3(cos(a), 0, sin(a))
            let side = V3(-sin(a), 0, cos(a))
            let L: Float = young ? r.range(2.2, 3) : r.range(4.2, 5.4)
            let rise: Float = young ? r.range(1.2, 1.8) : r.range(0.9, 1.4)
            let droop: Float = young ? 0.4 : r.range(2.6, 3.6)
            let shade: Float = young ? 1.12 : r.range(0.85, 1.05)
            let k2: Float = tone * shade
            let tint = V3(0.3 * k2, 0.52 * k2, 0.17 * k2)
            fol.setColor(tint)
            let n = 7
            var spine: [V3] = []
            for i in 0...n {
                let t = Float(i) / Float(n)
                // rises first, then droops (quadratic arch)
                let hy: Float = rise * t * 2 - (rise + droop) * t * t
                let along: V3 = dir * (L * t)
                spine.append(crown + along + V3(0, hy, 0))
            }
            // opaque, invisible shadow caster (alpha-tested cards may not cut their shadows)
            shadow.tri(spine[0], spine[n / 2] + side * 0.45, spine[n / 2] - side * 0.45)
            shadow.tri(spine[n / 2] + side * 0.45, spine[n], spine[n / 2] - side * 0.45)
            for i in 0..<n {
                let t0 = Float(i) / Float(n), t1 = Float(i + 1) / Float(n)
                let s0: Float = sin(t0 * Float.pi) * 0.9 + 0.15
                let s1: Float = sin(t1 * Float.pi) * 0.9 + 0.15
                let w0: Float = 0.75 * max(0.08, s0)
                let w1: Float = 0.75 * max(0.08, s1)
                let fold: Float = 0.18
                let a0: V3 = spine[i], a1: V3 = spine[i + 1]
                let drop0 = V3(0, w0 * fold, 0), drop1 = V3(0, w1 * fold, 0)
                let sw0: V3 = side * w0, sw1: V3 = side * w1
                let l0: V3 = a0 + sw0 - drop0
                let r0: V3 = a0 - sw0 - drop0
                let l1: V3 = a1 + sw1 - drop1
                let r1: V3 = a1 - sw1 - drop1
                let tan: V3 = norm3(a1 - a0)
                let nUp: V3 = norm3(cross3(tan, side))
                let nn: V3 = nUp.y < 0 ? -nUp : nUp
                let tilt: V3 = side * 0.35
                let nL: V3 = norm3(nn + tilt)
                let nR: V3 = norm3(nn - tilt)
                let u0 = V2(t0, 0), u1 = V2(t1, 0), v0 = V2(t0, 1), v1 = V2(t1, 1)
                let m0 = V2(t0, 0.5), m1 = V2(t1, 0.5)
                halfFrond(fol, a0, a1, l0, l1, nn, nL, m0, m1, u0, u1)
                halfFrond(fol, a0, a1, r0, r1, nn, nR, m0, m1, v0, v1)
            }
        }
    }
}

extension MeshBuilder {
    /// Triangle with given winding and normals (no automatic flipping): used for two-sided foliage cards.
    func rawTri(_ a: V3, _ b: V3, _ c: V3, _ na: V3, _ nb: V3, _ nc: V3, _ ua: V2, _ ub: V2, _ uc: V2) {
        appendRaw([a, b, c], [na, nb, nc], [ua, ub, uc])
    }
}
