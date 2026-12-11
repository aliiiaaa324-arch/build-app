import SceneKit
import UIKit

/// Wall segments (buildings, water edges) in a uniform grid for collision and line of sight.
final class Colliders {
    private(set) var segs: [(V2, V2)] = []
    private var grid: [Int64: [Int]] = [:]
    let cell: Float = 25

    private func key(_ x: Int, _ y: Int) -> Int64 { return (Int64(x) << 32) ^ Int64(UInt32(bitPattern: Int32(y))) }
    private func cellOf(_ p: V2) -> (Int, Int) { return (Int((p.x / cell).rounded(.down)), Int((p.y / cell).rounded(.down))) }

    func addLine(_ a: V2, _ b: V2) {
        let i = segs.count
        segs.append((a, b))
        let steps = max(1, Int(dist2(a, b) / (cell * 0.5)))
        var seen = Set<Int64>()
        for s in 0...steps {
            let p = a + (b - a) * (Float(s) / Float(steps))
            let c = cellOf(p)
            for dx in -1...1 {
                for dy in -1...1 {
                    let k = key(c.0 + dx, c.1 + dy)
                    if seen.insert(k).inserted { grid[k, default: []].append(i) }
                }
            }
        }
    }

    func addLoop(_ poly: [V2]) {
        for i in 0..<poly.count { addLine(poly[i], poly[(i + 1) % poly.count]) }
    }

    /// Pushes a circle out of walls. Returns the summed push normal (zero if no contact).
    @discardableResult
    func resolve(_ p: inout V2, radius: Float) -> V2 {
        let c = cellOf(p)
        var push = V2(0, 0)
        for s in grid[key(c.0, c.1)] ?? [] {
            let (a, b) = segs[s]
            let cl = closestOnSegment(p, a, b).point
            let d = p - cl
            let dd = len2(d)
            if dd < radius && dd > 1e-4 {
                let n = d / dd
                p += n * (radius - dd)
                push += n
            }
        }
        return push
    }

    /// True if the straight line a-b crosses a wall.
    func blocked(_ a: V2, _ b: V2) -> Bool {
        let n = max(1, Int(dist2(a, b) / (cell * 0.5)))
        var checked = Set<Int>()
        for s in 0...n {
            let p = a + (b - a) * (Float(s) / Float(n))
            let c = cellOf(p)
            for i in grid[key(c.0, c.1)] ?? [] where checked.insert(i).inserted {
                if segmentsIntersect(a, b, segs[i].0, segs[i].1) { return true }
            }
        }
        return false
    }
}

/// One playable district built at runtime from the JSON city description.
final class City {
    let data: CityData
    let graph: RoadGraph
    let root = SCNNode()
    let colliders = Colliders()
    private(set) var lampPositions: [V3] = []
    private(set) var leisureSpots: [V2] = []
    private(set) var footprints: [[V2]] = []          // for the minimap
    private var nightMaterials: [(SCNMaterial, CGFloat)] = []
    private var signalMats: [[SCNMaterial]] = []      // [axis 0 = EW, 1 = NS][0 green, 1 amber, 2 red]
    private var lastSignalState = [-1, -1]
    private var rng: RNG
    var isMiami: Bool { return data.isMiami }
    /// Rough distance to the Atlantic (east edge of Miami Beach); large for New York.
    func distanceToOcean(_ p: V2) -> Float { return isMiami ? max(0, data.boundsMax.x + 40 - p.x) : 1e6 }

    init(data: CityData) {
        self.data = data
        self.graph = RoadGraph(data)
        self.rng = RNG(data.isMiami ? 2027 : 2026)
        root.name = "City_\(data.key)"
    }

    // MARK: build
    func build() {
        buildGround()
        buildRoads()
        buildBuildings()
        buildSkylineFiller()
        buildVegetation()
        buildStreetFurniture()
        buildSignals()
        buildProps()
        buildAdvertising()
    }

    private func area(_ type: String) -> [AreaData] { return data.areas.filter { $0.type == type } }

    private func buildGround() {
        let miami = isMiami
        let mn = data.boundsMin - V2(600, 600), mx = data.boundsMax + V2(600, 600)
        let g = MeshBuilder()
        g.quad(V3(mn.x, 0, mn.y), V3(mx.x, 0, mn.y), V3(mx.x, 0, mx.y), V3(mn.x, 0, mx.y),
               mn / 4, V2(mx.x, mn.y) / 4, mx / 4, V2(mn.x, mx.y) / 4, facing: V3(0, 1, 0))
        let groundM = Mat.photo(miami ? "walk_mia" : "walk_ny", scale: miami ? 2.2 : 1.6, tint: miami ? UIColor(red: 1, green: 0.97, blue: 0.92, alpha: 1) : nil, normal: 1) {
            Mat.textured(Tex.sidewalk(miami: miami), rough: 0.9 as CGFloat)
        }
        let ground = g.node([groundM], name: "Ground", vertexColors: false)
        ground.castsShadow = false
        root.addChildNode(ground)

        // photo-scanned CC0 materials (grass and sand pre-graded to Miami colours)
        let grassM = Mat.photo("grass", scale: 2.5) { Mat.textured(Tex.grass(), rough: 0.95 as CGFloat) }
        grassM.shaderModifiers = [.surface: Shaders.grassVariation]
        grassM.multiply.contents = UIColor(red: 0.62, green: 0.66, blue: 0.5, alpha: 1)   // less saturated, more natural lawn
        let sandM = Mat.photo("sand", scale: 2.0) { Mat.textured(Tex.sand(), rough: 0.95 as CGFloat) }
        let plazaM = Mat.photo("plaza", scale: 3.0, tint: miami ? UIColor(red: 1.0, green: 0.95, blue: 0.9, alpha: 1) : nil) { Mat.textured(Tex.plaza(miami: miami), rough: 0.8 as CGFloat) }
        let waterM = Mat.pbr(miami ? UIColor(red: 0.05, green: 0.38, blue: 0.48, alpha: 1) : UIColor(red: 0.08, green: 0.16, blue: 0.2, alpha: 1), rough: 0.05, metal: 0.25)
        waterM.fresnelExponent = 2
        waterM.shaderModifiers = [.surface: Shaders.water]
        let b = MeshBuilder(sections: 4)
        for a in data.areas {
            switch a.type {
            case "park", "grass": b.section = 0; b.polygon(a.pts, y: 0.03, uvScale: 6)
            case "sand": b.section = 1; b.polygon(a.pts, y: 0.03, uvScale: 6)
            case "plaza": b.section = 2; b.polygon(a.pts, y: 0.06, uvScale: 6)
            case "water", "ocean":
                b.section = 3
                b.polygon(a.pts, y: -0.25, uvScale: 20)
                colliders.addLoop(a.pts)
            default: break
            }
            if ["park", "grass", "sand", "plaza"].contains(a.type) {
                // leisure spots for idle crowds
                let lo = a.pts.reduce(V2(1e9, 1e9)) { V2(min($0.x, $1.x), min($0.y, $1.y)) }
                let hi = a.pts.reduce(V2(-1e9, -1e9)) { V2(max($0.x, $1.x), max($0.y, $1.y)) }
                var tries = 0, found = 0
                while tries < 400 && found < 60 {
                    tries += 1
                    let p = V2(rng.range(lo.x, hi.x), rng.range(lo.y, hi.y))
                    if pointInPolygon(p, a.pts) { leisureSpots.append(p); found += 1 }
                }
            }
        }
        // Water around the island: Hudson & East River for Manhattan, Atlantic + Biscayne Bay for Miami Beach.
        b.section = 3
        if miami {
            b.polygon([V2(data.boundsMax.x + 40, mn.y - 2000), V2(mx.x + 3000, mn.y - 2000), V2(mx.x + 3000, mx.y + 2000), V2(data.boundsMax.x + 40, mx.y + 2000)], y: -0.25)
            b.polygon([V2(mn.x - 4000, mn.y - 2000), V2(data.boundsMin.x - 120, mn.y - 2000), V2(data.boundsMin.x - 120, mx.y + 2000), V2(mn.x - 4000, mx.y + 2000)], y: -0.25)
        } else {
            b.polygon([V2(mn.x - 3000, mn.y - 3000), V2(data.boundsMin.x - 420, mn.y - 3000), V2(data.boundsMin.x - 420, mx.y + 3000), V2(mn.x - 3000, mx.y + 3000)], y: -0.25)
            b.polygon([V2(data.boundsMax.x + 330, mn.y - 3000), V2(mx.x + 3000, mn.y - 3000), V2(mx.x + 3000, mx.y + 3000), V2(data.boundsMax.x + 330, mx.y + 3000)], y: -0.25)
        }
        let areas = b.node([grassM, sandM, plazaM, waterM], name: "Areas", vertexColors: false)
        areas.castsShadow = false
        root.addChildNode(areas)
        // world edge walls so nobody drives off the map
        let e0 = data.boundsMin - V2(30, 30), e1 = data.boundsMax + V2(30, 30)
        colliders.addLoop([e0, V2(e1.x, e0.y), e1, V2(e0.x, e1.y)])
    }

    /// Road surface; glossier at night and much glossier/darker in rain.
    private(set) var asphaltMaterial: SCNMaterial?
    private var nightLevel: Float = 0
    private var wetLevel: Float = 0

    func setWet(_ w: Float) {
        if abs(w - wetLevel) < 0.01 { return }
        wetLevel = w
        applyWetness()
    }

    private func applyWetness() {
        guard let m = asphaltMaterial else { return }
        m.roughness.intensity = CGFloat(clampf((1 - 0.35 * nightLevel) * (1 - 0.7 * wetLevel), 0.12, 1))
        m.multiply.contents = UIColor(white: CGFloat(1 - 0.12 * wetLevel), alpha: 1)
        SCNTransaction.begin()
        SCNTransaction.animationDuration = 0
        SCNTransaction.disableActions = true
        m.setValue(NSNumber(value: Float(wetLevel)), forKey: "wetness")
        SCNTransaction.commit()
    }

    private func buildRoads() {
        let asphalt = Mat.photo("road", scale: 2.4, normal: 1.2) { Mat.textured(Tex.asphalt(), rough: 0.85 as CGFloat) }
        asphalt.shaderModifiers = [.surface: Shaders.wetRoad]
        asphalt.setValue(NSNumber(value: Float(0)), forKey: "wetness")
        asphaltMaterial = asphalt
        let white = Mat.pbr(UIColor(white: 0.9, alpha: 1), rough: 0.6)
        let yellow = Mat.pbr(UIColor(red: 0.95, green: 0.72, blue: 0.1, alpha: 1), rough: 0.6)
        let curbM = Mat.pbr(UIColor(white: 0.72, alpha: 1), rough: 0.85)
        let b = MeshBuilder(sections: 4)
        for (ei, e) in graph.edges.enumerated() {
            let pa = graph.nodes[e.a].p, pb = graph.nodes[e.b].p
            let d = e.dir, r = rightOf(d)
            b.section = 0
            // extend slightly into junctions to avoid seams
            b.strip(pa - d * 1.0, pb + d * 1.0, halfWidth: e.width * 0.5, y: 0.05, uvScale: 12)
            let ca = graph.nodes[e.a].clear, cb = graph.nodes[e.b].clear
            let s0 = ca + 1.0, s1 = e.length - cb - 1.0
            if s1 <= s0 { continue }
            // curbs (only along the block, not across junctions)
            b.section = 3
            for side: Float in [-1, 1] {
                let off = r * (e.width * 0.5 + 0.12) * side
                let p0 = pa + d * (ca - 0.5) + off, p1 = pa + d * (e.length - cb + 0.5) + off
                let mid = (p0 + p1) * 0.5
                b.box(V3(mid.x, 0.07, mid.y), V3(dist2(p0, p1) * 0.5, 0.08, 0.15), heading: headingOf(d))
            }
            // centre line / lane lines
            if e.oneway == 0 {
                b.section = 2
                for o: Float in [-0.18, 0.18] {
                    b.strip(pa + d * s0 + r * o, pa + d * s1 + r * o, halfWidth: 0.06, y: 0.09)
                }
                for fwd in [true, false] {
                    let n = graph.lanes(ei, forward: fwd)
                    if n < 2 { continue }
                    for l in 0..<(n - 1) {
                        let o0 = graph.laneOffset(ei, forward: fwd, lane: l), o1 = graph.laneOffset(ei, forward: fwd, lane: l + 1)
                        let off = (o0 + o1) * 0.5 * (fwd ? 1 : -1)
                        dashed(b, pa + r * off, d, s0, s1)
                    }
                }
            } else {
                let fwd = e.oneway == 1
                let n = graph.lanes(ei, forward: fwd)
                if n >= 2 {
                    for l in 0..<(n - 1) {
                        let o0 = graph.laneOffset(ei, forward: fwd, lane: l), o1 = graph.laneOffset(ei, forward: fwd, lane: l + 1)
                        let off = (o0 + o1) * 0.5 * (fwd ? 1 : -1)
                        dashed(b, pa + r * off, d, s0, s1)
                    }
                }
                // edge line on the left (yellow) like NYC one-way avenues
                b.section = 2
                let lo = -e.width * 0.5 + 0.5
                let off = fwd ? lo : -lo
                b.strip(pa + d * s0 + r * off, pa + d * s1 + r * off, halfWidth: 0.07, y: 0.09)
            }
            // crosswalks + stop lines at signalised ends
            for atA in [true, false] {
                let node = atA ? e.a : e.b
                guard graph.nodes[node].signal else { continue }
                let c = atA ? ca : cb
                let into = atA ? d : -d          // direction from junction into this edge
                let base = graph.nodes[node].p + into * (c - 2.2)
                b.section = 1
                var x = -e.width * 0.5 + 0.4
                while x < e.width * 0.5 - 0.3 {
                    let p = base + r * x
                    b.strip(p - into * 1.5, p + into * 1.5, halfWidth: 0.28, y: 0.09)
                    x += 1.1
                }
                // stop line across lanes that drive INTO the junction
                let incomingFwd = !atA
                let lanesIn = graph.lanes(ei, forward: incomingFwd)
                if lanesIn > 0 {
                    let sp = graph.nodes[node].p + into * (c + 0.6)
                    let travel = incomingFwd ? d : -d
                    let rr = rightOf(travel)
                    let oFirst = graph.laneOffset(ei, forward: incomingFwd, lane: 0) - 1.6
                    let oLast = graph.laneOffset(ei, forward: incomingFwd, lane: lanesIn - 1) + 1.6
                    b.strip(sp + rr * oFirst, sp + rr * oLast, halfWidth: 0.25, y: 0.09)
                }
            }
        }
        let roads = b.node([asphalt, white, yellow, curbM], name: "Roads", vertexColors: false)
        roads.castsShadow = false
        root.addChildNode(roads)
    }

    private func dashed(_ b: MeshBuilder, _ origin: V2, _ d: V2, _ s0: Float, _ s1: Float) {
        b.section = 1
        var s = s0
        while s < s1 {
            let e = min(s + 3, s1)
            b.strip(origin + d * s, origin + d * e, halfWidth: 0.06, y: 0.09)
            s += 9
        }
    }

    // MARK: buildings
    private func facadeStyle(_ bd: BuildingData, _ i: Int) -> Int {
        if isMiami {
            if bd.height > 34 { return 1 }
            return bd.height > 24 && i % 3 == 0 ? 1 : 2
        }
        if bd.crown == "glass" { return 1 }
        if bd.name.isEmpty && bd.height > 110 && i % 3 != 0 { return 1 }
        if bd.height < 26 { return i % 4 == 0 ? 0 : 3 }
        if i % 5 == 0 && bd.height > 60 { return 1 }
        return (i % 3 == 1) ? 4 : 0
    }

    private func facadeMaterial(_ style: Int) -> SCNMaterial {
        let f = Tex.facade(style)
        let m = SCNMaterial()
        m.lightingModel = .physicallyBased
        m.diffuse.contents = f.diffuse
        m.emission.contents = f.emission
        m.emission.intensity = 0
        m.roughness.contents = f.roughness
        m.metalness.contents = f.metalness
        m.normal.contents = f.normal
        m.normal.intensity = 0.9
        for p in [m.diffuse, m.emission, m.roughness, m.metalness, m.normal] {
            p.wrapS = .repeat; p.wrapT = .repeat; p.mipFilter = .linear; p.maxAnisotropy = 8
        }
        nightMaterials.append((m, 1.6))
        return m
    }

    private func storefrontMaterial() -> SCNMaterial {
        let fmt = UIGraphicsImageRendererFormat(); fmt.scale = 1; fmt.preferredRange = .standard
        let img = UIGraphicsImageRenderer(size: CGSize(width: 512, height: 128), format: fmt).image { c in
            let ctx = c.cgContext
            ctx.setFillColor(UIColor(white: 0.85, alpha: 1).cgColor)
            ctx.fill(CGRect(x: 0, y: 0, width: 512, height: 128))
            var r = RNG(31)
            for i in 0..<4 {
                let x = CGFloat(i) * 128
                ctx.setFillColor(UIColor(red: 0.12, green: 0.14, blue: 0.17, alpha: 1).cgColor)
                ctx.fill(CGRect(x: x + 8, y: 34, width: 112, height: 90))
                ctx.setFillColor(UIColor(red: 0.55, green: 0.65, blue: 0.75, alpha: 0.25).cgColor)
                ctx.fill(CGRect(x: x + 8, y: 34, width: 112, height: 30))
                let awn = [UIColor(hex: 0x8B0000), UIColor(hex: 0x1B5E20), UIColor(hex: 0x0D47A1), UIColor(hex: 0x222222), UIColor(hex: 0xE65100)][r.int(5)]
                ctx.setFillColor(awn.cgColor)
                ctx.fill(CGRect(x: x + 4, y: 8, width: 120, height: 22))
            }
        }
        let em = UIGraphicsImageRenderer(size: CGSize(width: 512, height: 128), format: fmt).image { c in
            let ctx = c.cgContext
            ctx.setFillColor(UIColor.black.cgColor)
            ctx.fill(CGRect(x: 0, y: 0, width: 512, height: 128))
            for i in 0..<4 {
                ctx.setFillColor(UIColor(red: 1, green: 0.85, blue: 0.6, alpha: 1).cgColor)
                ctx.fill(CGRect(x: CGFloat(i) * 128 + 10, y: 36, width: 108, height: 86))
            }
        }
        let m = SCNMaterial()
        m.lightingModel = .physicallyBased
        m.diffuse.contents = img.rgba
        m.emission.contents = em.rgba
        m.emission.intensity = 0
        m.roughness.contents = 0.4
        m.diffuse.wrapS = .repeat; m.emission.wrapS = .repeat
        nightMaterials.append((m, 1.3))
        return m
    }

    private func buildBuildings() {
        let styles = isMiami ? [0, 1, 2] : [0, 1, 3, 4]
        var styleIndex: [Int: Int] = [:]
        var mats: [SCNMaterial] = []
        for (i, s) in styles.enumerated() { styleIndex[s] = i; mats.append(facadeMaterial(s)) }
        let storeSec = mats.count
        mats.append(storefrontMaterial())
        let roofSec = mats.count
        mats.append(Mat.pbr(UIColor(white: 0.55, alpha: 1), rough: 0.9))
        let metalSec = mats.count
        mats.append(Mat.pbr(UIColor(white: 0.78, alpha: 1), rough: 0.25, metal: 0.9))
        let woodSec = mats.count
        mats.append(Mat.pbr(UIColor(red: 0.45, green: 0.32, blue: 0.22, alpha: 1), rough: 0.9))
        let stoneSec = mats.count
        mats.append(Mat.pbr(UIColor(white: 0.88, alpha: 1), rough: 0.85))

        let b = MeshBuilder(sections: mats.count)
        let uS = Tex.bayWidth * Tex.baysPerTile, vS = Tex.floorHeight * Tex.baysPerTile
        for (bi, bd) in data.buildings.enumerated() {
            var foot = bd.pts
            if foot.count < 3 { continue }
            if signedArea(foot) < 0 { foot.reverse() }
            footprints.append(foot)
            colliders.addLoop(foot)
            let cen = centroid(foot)
            let style = facadeStyle(bd, bi)
            let sec = styleIndex[style] ?? 0
            // Slight per-building tint variation keeps blocks from looking cloned.
            var tint = bd.color
            let h = hashInt(bi)
            tint *= 0.9 + Float(h % 20) / 100
            // photo brick/glass keep their real colour; only painted stucco takes the strong pastel tint
            if style != 2 { tint = tint * 0.45 + V3(0.55, 0.55, 0.55) * (0.85 + Float(h % 30) / 100) }
            var z0: Float = 0
            for (ti, tier) in bd.tiers.enumerated() {
                let poly = foot.map { cen + ($0 - cen) * tier.scale }
                let z1 = tier.top
                if z1 <= z0 + 0.1 { continue }
                var u: Float = 0
                for i in 0..<poly.count {
                    let a = poly[i], c = poly[(i + 1) % poly.count]
                    let len = dist2(a, c)
                    if len < 0.05 { continue }
                    let out = V3(rightOf(norm2(c - a)).x, 0, rightOf(norm2(c - a)).y) * -1
                    // ground-floor shops on the first tier of streetside buildings
                    var wz0 = z0
                    if ti == 0 && z1 > 9 && (!isMiami || style != 1) {
                        b.section = storeSec
                        b.setColor(V3(1, 1, 1))
                        let su0 = u / 13.6, su1 = (u + len) / 13.6
                        b.quad(v3(a, 0), v3(c, 0), v3(c, 4.6), v3(a, 4.6), V2(su0, 1), V2(su1, 1), V2(su1, 0), V2(su0, 0), facing: out)
                        wz0 = 4.6
                    }
                    b.section = sec
                    b.setColor(tint)
                    let u1 = u + len
                    b.quad(v3(a, wz0), v3(c, wz0), v3(c, z1), v3(a, z1),
                           V2(u / uS, -wz0 / vS), V2(u1 / uS, -wz0 / vS), V2(u1 / uS, -z1 / vS), V2(u / uS, -z1 / vS), facing: out)
                    u = u1
                    // parapet cap
                    b.section = roofSec
                    b.setColor(V3(0.8, 0.8, 0.8))
                    b.quad(v3(a, z1), v3(c, z1), v3(c, z1 + 0.9), v3(a, z1 + 0.9), facing: out)
                    // projecting stone cornice at the top of each tier, a belt course over the shops,
                    // and floor bands on masonry facades: real depth that catches light and casts shadows
                    let glassy = style == 1
                    let stone = tint * 0.82 + V3(0.12, 0.12, 0.12)
                    if !glassy || ti == bd.tiers.count - 1 {
                        ledge(b, a, c, out: out, y: z1 - 0.35, depth: glassy ? 0.25 : 0.55, thick: glassy ? 0.3 : 0.7, sec: stoneSec, color: stone)
                    }
                    if wz0 > 0.1 {
                        ledge(b, a, c, out: out, y: wz0 - 0.05, depth: 0.7, thick: 0.4, sec: stoneSec, color: stone * 0.85)
                    }
                    // New York fire escapes on brick walk-ups and older masonry
                    if !isMiami && ti == 0 && (style == 3 || (style == 0 && z1 < 45)) && len > 9 && (bi + i) % 3 == 0 {
                        fireEscape(b, a, c, out: out, from: max(wz0, 4.6) + 3.0, to: z1 - 1.5, sec: metalSec)
                    }
                    if !glassy && len > 10 && z1 - wz0 > 14 && (bi % 2 == 0) {
                        var fy = wz0 + Tex.floorHeight * 3
                        while fy < z1 - 3 && fy < 48 {
                            ledge(b, a, c, out: out, y: fy, depth: 0.16, thick: 0.22, sec: stoneSec, color: stone * 0.92, caps: false)
                            fy += Tex.floorHeight * 3
                        }
                    }
                }
                b.section = roofSec
                b.setColor(V3(0.62, 0.62, 0.6))
                b.polygon(poly, y: z1 + 0.05, uvScale: 8)
                z0 = z1
            }
            let top = bd.tiers.last?.top ?? bd.height
            let topScale = bd.tiers.last?.scale ?? 1
            // crowns for landmarks
            switch bd.crown {
            case "spire":
                b.section = metalSec; b.setColor(V3(1, 1, 1))
                b.cylinder(v3(cen, top), radius: 2.2, height: 18, segments: 8, topRadius: 1.4)
                b.cylinder(v3(cen, top + 18), radius: 0.9, height: 46, segments: 6, topRadius: 0.15)
            case "art_deco":
                b.section = metalSec; b.setColor(V3(1, 1, 1))
                let r0 = max(4, sqrt(abs(signedArea(foot))) * topScale * 0.5)
                var y = top, r = r0
                for _ in 0..<5 {
                    b.cylinder(v3(cen, y), radius: r, height: 7, segments: 12, topRadius: r * 0.78)
                    y += 7; r *= 0.74
                }
                b.cylinder(v3(cen, y), radius: r, height: 28, segments: 8, topRadius: 0.1)
            case "glass":
                b.section = metalSec; b.setColor(V3(1, 1, 1))
                b.cylinder(v3(cen, top), radius: 1.0, height: 36, segments: 6, topRadius: 0.1)
            default:
                // rooftop clutter: HVAC, stair houses, NYC wooden water towers
                var r = RNG(h)
                let span = sqrt(abs(signedArea(foot))) * topScale
                if span > 10 {
                    b.section = roofSec; b.setColor(V3(0.7, 0.7, 0.68))
                    for _ in 0..<(1 + r.int(3)) {
                        let o = V2(r.range(-0.3, 0.3), r.range(-0.3, 0.3)) * span
                        b.box(v3(cen + o, top + 1.1), V3(r.range(1, 2.5), 1.1, r.range(1, 2.5)))
                    }
                    if !isMiami && top < 90 && top > 14 && r.chance(0.35) {
                        let o = V2(r.range(-0.25, 0.25), r.range(-0.25, 0.25)) * span
                        let p = cen + o
                        b.section = metalSec; b.setColor(V3(0.25, 0.25, 0.25))
                        for k in 0..<4 {
                            let lo = dirOf(Float(k) * Float.pi / 2 + 0.78) * 1.6
                            b.box(v3(p + lo, top + 1.6), V3(0.12, 1.6, 0.12))
                        }
                        b.section = woodSec; b.setColor(V3(1, 1, 1))
                        b.cylinder(v3(p, top + 3.2), radius: 2.3, height: 4.2, segments: 10)
                        b.cylinder(v3(p, top + 7.4), radius: 2.5, height: 1.8, segments: 10, topRadius: 0.2)
                    }
                }
            }
        }
        let node = b.node(mats, name: "Buildings")
        root.addChildNode(node)
    }

    /// Black steel fire escape: platforms per floor, railings, posts and zig-zag stairs.
    private func fireEscape(_ b: MeshBuilder, _ a: V2, _ c: V2, out: V3, from y0: Float, to y1: Float, sec: Int) {
        let dd = norm2(c - a)
        let o = V2(out.x, out.z)
        let m = (a + c) * 0.5
        let hd = headingOf(dd)
        b.section = sec
        b.setColor(V3(0.1, 0.1, 0.1))
        var fy = y0
        var flip: Float = 1
        while fy < y1 {
            b.box(v3(m + o * 0.62, fy), V3(2.6, 0.035, 0.6), heading: hd)                        // grated platform
            b.box(v3(m + o * 1.2, fy + 0.95), V3(2.6, 0.022, 0.022), heading: hd)                 // top rail
            b.box(v3(m + o * 1.2, fy + 0.5), V3(2.6, 0.015, 0.015), heading: hd)                  // mid rail
            for k: Float in [-1, 0, 1] {
                let pp: V2 = m + o * 1.2 + dd * (k * 2.57)
                b.box(v3(pp, fy + 0.48), V3(0.022, 0.48, 0.022), heading: hd)
            }
            for k: Float in [-1, 1] {
                let sp: V2 = m + dd * (k * 2.6) + o * 0.62
                b.box(v3(sp, fy + 0.95), V3(0.022, 0.022, 0.6), heading: hd)
            }
            // stair flight up to the next platform
            if fy + Tex.floorHeight < y1 {
                let steps = 9
                for st in 0..<steps {
                    let t = Float(st) / Float(steps - 1)
                    let along: Float = flip * (-1.9 + 3.6 * t)
                    let p: V2 = m + dd * along + o * 0.45
                    let sy: Float = fy + 0.2 + t * (Tex.floorHeight - 0.3)
                    b.box(v3(p, sy), V3(0.13, 0.018, 0.3), heading: hd)
                }
            }
            flip = -flip
            fy += Tex.floorHeight
        }
        // drop ladder hanging below the lowest platform
        for k: Float in [-1, 1] {
            let lp: V2 = m + dd * (1.8 + k * 0.22) + o
            b.box(v3(lp, y0 - 1.3), V3(0.018, 1.3, 0.018), heading: hd)
        }
    }

    /// Horizontal box strip projecting from a wall (cornice, belt course). Extended past both ends so corners close.
    private func ledge(_ b: MeshBuilder, _ a0: V2, _ c0: V2, out: V3, y: Float, depth: Float, thick: Float, sec: Int, color: V3, caps: Bool = true) {
        let d = norm2(c0 - a0)
        let a = a0 - d * depth, c = c0 + d * depth
        let o = V2(out.x, out.z) * depth
        let fa = a + o, fc = c + o
        b.section = sec
        b.setColor(color)
        b.quad(v3(fa, y), v3(fc, y), v3(fc, y + thick), v3(fa, y + thick), facing: out)
        b.setColor(color * 1.08)
        b.quad(v3(a, y + thick), v3(c, y + thick), v3(fc, y + thick), v3(fa, y + thick), facing: V3(0, 1, 0))
        b.setColor(color * 0.7)
        b.quad(v3(a, y), v3(c, y), v3(fc, y), v3(fa, y), facing: V3(0, -1, 0))
        guard caps else { return }
        // end caps
        b.setColor(color * 0.9)
        b.quad(v3(a, y), v3(fa, y), v3(fa, y + thick), v3(a, y + thick), facing: V3(-d.x, 0, -d.y))
        b.quad(v3(c, y), v3(fc, y), v3(fc, y + thick), v3(c, y + thick), facing: V3(d.x, 0, d.y))
    }

    /// Low-detail city beyond the playable bounds so the skyline does not end abruptly.
    private func buildSkylineFiller() {
        let mats = [facadeMaterial(isMiami ? 2 : 0), facadeMaterial(1)]
        let b = MeshBuilder(sections: 2)
        var r = RNG(isMiami ? 99 : 98)
        let mn = data.boundsMin, mx = data.boundsMax
        let uS = Tex.bayWidth * Tex.baysPerTile, vS = Tex.floorHeight * Tex.baysPerTile
        func tower(_ c: V2, _ w: Float, _ d: Float, _ h: Float, glass: Bool) {
            b.section = glass ? 1 : 0
            let g = Float(r.range(0.55, 0.9))
            b.setColor(glass ? V3(g * 0.8, g * 0.9, g) : V3(g, g * 0.95, g * 0.88))
            let p = [c + V2(-w, -d), c + V2(w, -d), c + V2(w, d), c + V2(-w, d)]
            var u: Float = 0
            for i in 0..<4 {
                let a = p[i], e = p[(i + 1) % 4]
                let out = v3(rightOf(norm2(e - a)) * -1, 0)
                let l = dist2(a, e)
                b.quad(v3(a, 0), v3(e, 0), v3(e, h), v3(a, h), V2(u / uS, 0), V2((u + l) / uS, 0), V2((u + l) / uS, -h / vS), V2(u / uS, -h / vS), facing: out)
                u += l
            }
            b.polygon(p, y: h)
        }
        if isMiami {
            // Downtown Miami / Brickell skyline across Biscayne Bay (west)
            for _ in 0..<70 {
                let c = V2(r.range(mn.x - 4200, mn.x - 2600), r.range(mn.y - 300, mx.y + 1500))
                tower(c, r.range(12, 26), r.range(12, 26), r.range(60, 240), glass: r.chance(0.8))
            }
            // Miami Beach continues north and south
            for _ in 0..<140 {
                let north = r.chance(0.6)
                let c = V2(r.range(mn.x + 50, mx.x - 120), north ? r.range(mn.y - 900, mn.y - 60) : r.range(mx.y + 60, mx.y + 500))
                tower(c, r.range(10, 22), r.range(10, 22), r.range(10, north ? 90 : 40), glass: r.chance(0.3))
            }
        } else {
            for _ in 0..<420 {
                let side = r.int(4)
                var c: V2
                switch side {
                case 0: c = V2(r.range(mn.x - 380, mx.x + 300), r.range(mx.y + 40, mx.y + 1600))       // south: Chelsea / Flatiron
                case 1: c = V2(r.range(mn.x - 380, mx.x + 300), r.range(mn.y - 1200, mn.y - 1150))     // far north (UES/UWS) beyond the park
                case 2: c = V2(r.range(mn.x - 400, mn.x - 60), r.range(mn.y, mx.y))                    // west: Hudson Yards
                default: c = V2(r.range(mx.x + 60, mx.x + 320), r.range(mn.y, mx.y))                   // east: Turtle Bay
                }
                let tall = r.chance(0.25)
                tower(c, r.range(12, 24), r.range(12, 30), tall ? r.range(90, 300) : r.range(20, 80), glass: tall && r.chance(0.7))
            }
        }
        let n = b.node(mats, name: "Skyline")
        n.castsShadow = false
        root.addChildNode(n)
    }

    // MARK: vegetation
    private func buildVegetation() {
        let trunk = Mat.pbr(UIColor(red: 0.34, green: 0.26, blue: 0.2, alpha: 1), rough: 0.95)
        let leaves = Foliage.cutout(Foliage.leafTexture)
        let core = Mat.pbr(UIColor.white, rough: 0.9)
        let palmTrunk = Mat.pbr(UIColor(red: 0.6, green: 0.53, blue: 0.43, alpha: 1), rough: 0.92)
        let fronds = Foliage.cutout(Foliage.frondTexture)
        let nut = Mat.pbr(UIColor.white, rough: 0.6)
        let b = MeshBuilder(sections: 6)
        let fol = MeshBuilder(sections: 6)
        let shadow = MeshBuilder()
        var r = RNG(7)
        for t in data.trees {
            if t.palm {
                Foliage.palm(b, fol, shadow: shadow, at: t.p, rng: &r, trunkSection: 3, frondSection: 4, nutSection: 5)
            } else {
                Foliage.tree(b, fol, at: t.p, height: r.range(5, 8), rng: &r, trunkSection: 0, leafSection: 1, coreSection: 2, nyStyle: !isMiami)
            }
            let p = t.p
            colliders.addLoop([p + V2(-0.3, -0.3), p + V2(0.3, -0.3), p + V2(0.3, 0.3), p + V2(-0.3, 0.3)])
        }
        let mats = [trunk, leaves, core, palmTrunk, fronds, nut]
        let n = b.node(mats, name: "Trees")
        n.castsShadow = true
        root.addChildNode(n)
        if !fol.isEmpty {
            let f = fol.node(mats, name: "Foliage")
            f.castsShadow = false
            root.addChildNode(f)
        }
        if !shadow.isEmpty {
            let hide = SCNMaterial()
            hide.colorBufferWriteMask = []
            hide.writesToDepthBuffer = false
            hide.isDoubleSided = true
            let s = shadow.node([hide], name: "FrondShadow", vertexColors: false)
            s.castsShadow = true
            root.addChildNode(s)
        }
    }

    // MARK: street furniture
    private func buildStreetFurniture() {
        let pole = Mat.pbr(isMiami ? UIColor(red: 0.12, green: 0.25, blue: 0.2, alpha: 1) : UIColor(white: 0.32, alpha: 1), rough: 0.5, metal: 0.7)
        let lampGlow = Mat.emissive(UIColor(red: 1, green: 0.82, blue: 0.55, alpha: 1), intensity: 0)
        lampGlow.diffuse.contents = UIColor(white: 0.9, alpha: 1)
        nightMaterials.append((lampGlow, 3))
        let red = Mat.pbr(UIColor(red: 0.75, green: 0.08, blue: 0.06, alpha: 1), rough: 0.5)
        let green = Mat.pbr(UIColor(red: 0.08, green: 0.35, blue: 0.15, alpha: 1), rough: 0.6)
        let blue = Mat.pbr(UIColor(red: 0.1, green: 0.25, blue: 0.6, alpha: 1), rough: 0.5)
        let subwayGlobe = Mat.emissive(UIColor(red: 0.2, green: 1, blue: 0.35, alpha: 1), intensity: 0.6)
        nightMaterials.append((subwayGlobe, 2))
        let b = MeshBuilder(sections: 6)
        var r = RNG(12)
        for (ei, e) in graph.edges.enumerated() {
            let pa = graph.nodes[e.a].p
            let d = e.dir, rt = rightOf(d)
            let sw = graph.sidewalkOffset(ei)
            let s0 = graph.nodes[e.a].clear + 4, s1 = e.length - graph.nodes[e.b].clear - 4
            if s1 <= s0 { continue }
            var s = s0 + 6
            var k = 0
            while s < s1 {
                for side: Float in [-1, 1] {
                    if (k + (side > 0 ? 0 : 1)) % 2 != 0 { continue }   // staggered
                    let base = pa + d * s + rt * (e.width * 0.5 + 0.7) * side
                    b.section = 0; b.setColor(V3(1, 1, 1))
                    b.cylinder(v3(base, 0), radius: 0.11, height: 8.2, segments: 6, topRadius: 0.08)
                    let armDir = rt * -side
                    let headP = base + armDir * 1.6
                    b.box(v3(base + armDir * 0.8, 8.1), V3(0.8, 0.05, 0.05), heading: headingOf(armDir))
                    b.section = 1
                    b.box(v3(headP, 7.95), V3(0.45, 0.12, 0.22), heading: headingOf(armDir))
                    lampPositions.append(v3(headP, 7.6))
                }
                // hydrants / bins / news boxes on the sidewalk
                if r.chance(0.35) {
                    let side: Float = r.chance(0.5) ? 1 : -1
                    let p = pa + d * (s + r.range(-8, 8)) + rt * (sw - 1.4) * side
                    switch r.int(3) {
                    case 0: b.section = 2; b.setColor(V3(1, 1, 1)); b.cylinder(v3(p, 0), radius: 0.16, height: 0.75, segments: 6); b.sphere(v3(p, 0.78), radius: 0.15, rings: 3, segments: 6)
                    case 1: b.section = 3; b.setColor(V3(1, 1, 1)); b.cylinder(v3(p, 0), radius: 0.3, height: 1.0, segments: 8)
                    default: b.section = 4; b.setColor(V3(1, 1, 1)); b.box(v3(p, 0.6), V3(0.3, 0.6, 0.25), heading: headingOf(d))
                    }
                }
                // parking meters along the curb (NY) and benches facing the street
                for side: Float in [-1, 1] {
                    if !isMiami && r.chance(0.6) {
                        for mtr in 0..<3 {
                            let along: Float = s + 6 + Float(mtr) * 7
                            let off: Float = (e.width * 0.5 + 0.45) * side
                            let p: V2 = pa + d * along + rt * off
                            b.section = 0; b.setColor(V3(0.5, 0.5, 0.5))
                            b.cylinder(v3(p, 0), radius: 0.035, height: 1.05, segments: 5)
                            b.box(v3(p, 1.18), V3(0.09, 0.14, 0.07), heading: headingOf(d))
                        }
                    }
                    if r.chance(isMiami ? 0.3 : 0.15) {
                        let off: Float = (sw - 0.9) * side
                        let p: V2 = pa + d * (s + 16) + rt * off
                        b.section = 3; b.setColor(V3(0.75, 0.7, 0.65))
                        b.box(v3(p, 0.45), V3(0.9, 0.025, 0.22), heading: headingOf(d))
                        b.box(v3(p + rt * (0.22 * side), 0.75), V3(0.9, 0.16, 0.025), heading: headingOf(d))
                        b.section = 0; b.setColor(V3(0.3, 0.3, 0.3))
                        for leg: Float in [-0.8, 0.8] { b.box(v3(p + d * leg, 0.22), V3(0.03, 0.22, 0.2), heading: headingOf(d)) }
                    }
                }
                s += 32
                k += 1
            }
            // bus shelters on avenues / main roads
            if (e.kind == "avenue" || isMiami) && ei % 5 == 2 && s1 - s0 > 40 {
                let side: Float = ei % 2 == 0 ? 1 : -1
                let off: Float = (sw - 0.6) * side
                let p: V2 = pa + d * ((s0 + s1) * 0.5) + rt * off
                let hd = headingOf(d)
                b.section = 0; b.setColor(V3(0.6, 0.6, 0.62))
                for k2: Float in [-1, 1] {
                    b.box(v3(p + d * (k2 * 1.9), 1.25), V3(0.04, 1.25, 0.04), heading: hd)
                    b.box(v3(p + d * (k2 * 1.9) + rt * (0.9 * side), 1.25), V3(0.04, 1.25, 0.04), heading: hd)
                }
                b.box(v3(p + rt * (0.45 * side), 2.52), V3(2.05, 0.05, 0.62), heading: hd)            // roof
                b.section = 4; b.setColor(V3(0.75, 0.85, 0.95))
                b.box(v3(p + rt * (0.9 * side), 1.3), V3(1.9, 1.0, 0.015), heading: hd)              // back glass
                b.section = 3; b.setColor(V3(0.8, 0.75, 0.7))
                b.box(v3(p + rt * (0.65 * side), 0.48), V3(1.4, 0.03, 0.18), heading: hd)            // seat
            }
            // subway entrances on Manhattan avenues
            if !isMiami && e.kind == "avenue" && ei % 4 == 0 && s1 - s0 > 30 {
                let p = pa + d * (s0 + 8) + rt * (sw - 0.8)
                b.section = 3; b.setColor(V3(0.15, 0.3, 0.18))
                b.box(v3(p, 0.55), V3(3.0, 0.55, 0.06), heading: headingOf(d))
                b.box(v3(p + rt * 1.4, 0.55), V3(3.0, 0.55, 0.06), heading: headingOf(d))
                b.section = 5; b.setColor(V3(1, 1, 1))
                b.cylinder(v3(p - d * 3, 0), radius: 0.06, height: 2.4, segments: 5)
                b.sphere(v3(p - d * 3, 2.55), radius: 0.22, rings: 4, segments: 6)
            }
        }
        root.addChildNode(b.node([pole, lampGlow, red, green, blue, subwayGlobe], name: "Furniture"))
    }

    // MARK: traffic signals
    private func buildSignals() {
        let colors: [UIColor] = [UIColor(red: 0.2, green: 1, blue: 0.45, alpha: 1), UIColor(red: 1, green: 0.7, blue: 0.1, alpha: 1), UIColor(red: 1, green: 0.12, blue: 0.08, alpha: 1)]
        signalMats = (0..<2).map { (_: Int) -> [SCNMaterial] in colors.map { (c: UIColor) -> SCNMaterial in
            let m = Mat.emissive(c, intensity: 0.05)
            m.diffuse.contents = UIColor(white: 0.08, alpha: 1)
            return m
        } }
        let head = Mat.pbr(isMiami ? UIColor(white: 0.12, alpha: 1) : UIColor(red: 0.85, green: 0.65, blue: 0.1, alpha: 1), rough: 0.5)
        let pole = Mat.pbr(UIColor(white: 0.25, alpha: 1), rough: 0.4, metal: 0.8)
        let b = MeshBuilder(sections: 8)
        for (ni, n) in graph.nodes.enumerated() where n.signal {
            _ = ni
            for e in n.edges {
                let ed = graph.edges[e]
                let incomingFwd = ed.b == ni
                if !graph.allowed(e, forward: incomingFwd) { continue }
                let travel = graph.dir(e, forward: incomingFwd)
                let rr = rightOf(travel)
                // pole on the far-right corner after the junction, head facing incoming traffic
                let corner = n.p + travel * (n.clear + 0.5) + rr * (ed.width * 0.5 + 1.0)
                b.section = 0; b.setColor(V3(1, 1, 1))
                b.cylinder(v3(corner, 0), radius: 0.12, height: 6.2, segments: 6)
                let armEnd = corner - rr * min(ed.width * 0.5, 7)
                let mid = (corner + armEnd) * 0.5
                b.box(v3(mid, 6.1), V3(dist2(corner, armEnd) * 0.5, 0.06, 0.06), heading: headingOf(-rr))
                b.section = 1
                let hp = armEnd
                b.box(v3(hp, 5.3), V3(0.22, 0.8, 0.22), heading: headingOf(travel))
                let axis = abs(travel.x) > abs(travel.y) ? 0 : 1
                for (li, yy) in [Float(5.85), 5.3, 4.75].enumerated() {
                    // red top (index 2), amber middle, green bottom
                    let state = [2, 1, 0][li]
                    b.section = 2 + axis * 3 + state
                    b.sphere(v3(hp - travel * 0.24, yy), radius: 0.15, rings: 3, segments: 6)
                }
            }
        }
        let mats = [pole, head] + signalMats[0] + signalMats[1]
        root.addChildNode(b.node(mats, name: "Signals", vertexColors: false))
    }

    func updateSignals(time: Float) {
        for axis in 0..<2 {
            let dirV = axis == 0 ? V2(1, 0) : V2(0, 1)
            let s = graph.signalState(travelDir: dirV, time: time)
            if s == lastSignalState[axis] { continue }
            lastSignalState[axis] = s
            for i in 0..<3 { signalMats[axis][i].emission.intensity = i == s ? 4 : 0.04 }
        }
    }

    // MARK: beach & props
    private func buildProps() {
        guard isMiami else { return }
        let hut = Mat.pbr(UIColor.white, rough: 0.6)
        let wood = Mat.pbr(UIColor(red: 0.55, green: 0.4, blue: 0.28, alpha: 1), rough: 0.9)
        let cloth = Mat.pbr(UIColor.white, rough: 0.8)
        cloth.isDoubleSided = true
        let b = MeshBuilder(sections: 3)
        let hutColors: [UInt32] = [0xFF6F91, 0x4FC3F7, 0xFFD54F, 0x81C784, 0xBA68C8, 0xFF8A65]
        for (i, p) in data.props.enumerated() where p.type == "lifeguard" {
            let yaw = p.yaw * Float.pi / 180
            b.section = 1; b.setColor(V3(1, 1, 1))
            for k in 0..<4 {
                let o = dirOf(Float(k) * Float.pi / 2 + 0.785) * 1.6
                b.box(v3(p.p + o, 0.9), V3(0.1, 0.9, 0.1))
            }
            b.box(v3(p.p + dirOf(yaw) * 3, 0.9), V3(1.6, 0.05, 0.6), heading: yaw)
            b.section = 0; b.setColor(hexV(hutColors[i % hutColors.count]))
            b.box(v3(p.p, 2.9), V3(1.5, 1.1, 1.5), heading: yaw)
            b.setColor(V3(0.95, 0.95, 0.95))
            b.box(v3(p.p, 4.15), V3(1.8, 0.15, 1.8), heading: yaw)
        }
        // umbrellas and towels on the sand
        var r = RNG(55)
        let umb: [UInt32] = [0xE53935, 0x1E88E5, 0xFDD835, 0xFFFFFF, 0x43A047, 0xFB8C00, 0x8E24AA]
        for a in area("sand") {
            let lo = a.pts.reduce(V2(1e9, 1e9)) { V2(min($0.x, $1.x), min($0.y, $1.y)) }
            let hi = a.pts.reduce(V2(-1e9, -1e9)) { V2(max($0.x, $1.x), max($0.y, $1.y)) }
            var placed = 0, tries = 0
            while placed < 160 && tries < 3000 {
                tries += 1
                let p = V2(r.range(lo.x, hi.x), r.range(lo.y, hi.y))
                if !pointInPolygon(p, a.pts) { continue }
                placed += 1
                b.section = 1; b.setColor(V3(0.9, 0.9, 0.9))
                b.cylinder(v3(p, 0), radius: 0.03, height: 2.2, segments: 4)
                b.section = 2; b.setColor(hexV(umb[r.int(umb.count)]))
                b.cylinder(v3(p, 1.9), radius: 1.3, height: 0.45, segments: 8, topRadius: 0.05, caps: false)
                let tp = p + dirOf(r.range(0, 6.28)) * 1.4
                b.setColor(hexV(umb[r.int(umb.count)]))
                b.box(v3(tp, 0.05), V3(0.9, 0.01, 0.45), heading: r.range(0, 3.14))
            }
        }
        root.addChildNode(b.node([hut, wood, cloth], name: "Beach"))
    }

    // MARK: advertising — fictional brands on towers, Times Square screens, Miami neon
    private var adCount = 0
    private let maxAds = 110

    private func addAd(_ img: UIImage, at p: V3, facing n: V2, w: Float, h: Float, glow: CGFloat = 1.0) {
        guard adCount < maxAds else { return }
        adCount += 1
        let plane = SCNPlane(width: CGFloat(w), height: CGFloat(h))
        let m = SCNMaterial()
        m.lightingModel = .constant
        m.diffuse.contents = img
        m.diffuse.intensity = glow
        m.diffuse.mipFilter = .linear
        plane.materials = [m]
        let node = SCNNode(geometry: plane)
        node.position = SCNVector3(p.x + n.x * 0.35, p.y, p.z + n.y * 0.35)
        node.eulerAngles.y = atan2(n.x, n.y)
        node.castsShadow = false
        root.addChildNode(node)
        // frame
        let frame = SCNNode(geometry: SCNBox(width: CGFloat(w + 0.4), height: CGFloat(h + 0.4), length: 0.3, chamferRadius: 0))
        frame.geometry?.firstMaterial = Mat.pbr(UIColor(white: 0.1, alpha: 1), rough: 0.4, metal: 0.6)
        frame.position = SCNVector3(p.x + n.x * 0.15, p.y, p.z + n.y * 0.15)
        frame.eulerAngles.y = node.eulerAngles.y
        root.addChildNode(frame)
    }

    /// The facade edge of a footprint that best faces `target`.
    private func faceToward(_ foot: [V2], _ target: V2) -> (mid: V2, normal: V2, len: Float)? {
        var best: (V2, V2, Float)? = nil
        var bestScore: Float = -1e9
        var f = foot
        if signedArea(f) < 0 { f.reverse() }
        let cen = centroid(f)
        for i in 0..<f.count {
            let a = f[i], c = f[(i + 1) % f.count]
            let l = dist2(a, c)
            if l < 6 { continue }
            var n = rightOf(norm2(c - a)) * -1
            let mid = (a + c) * 0.5
            if dot2(n, mid - cen) < 0 { n = -n }
            let score = dot2(n, norm2(target - mid)) * 2 + min(l, 40) / 40
            if score > bestScore { bestScore = score; best = (mid, n, l) }
        }
        if let b = best { return (b.0, b.1, b.2) }
        return nil
    }

    private func nearestRoadPoint(_ p: V2) -> V2 {
        guard let ne = graph.nearestEdge(p) else { return p + V2(10, 0) }
        let e = graph.edges[ne.edge]
        return graph.nodes[e.a].p + e.dir * ne.along
    }

    private func buildAdvertising() {
        var r = RNG(isMiami ? 501 : 500)
        // Times Square: data billboards + dense LED stacks around the bow-tie plaza
        if let ts = data.areas.first(where: { $0.name == "Times Square" }) {
            let tc = centroid(ts.pts)
            for (i, bb) in data.billboards.enumerated() {
                let target = nearestRoadPoint(bb.p)
                let n = norm2(target - bb.p)
                addAd(Tex.ad(bb.seed + i * 3, wide: bb.w >= bb.h), at: v3(bb.p, bb.z + bb.h * 0.5), facing: n, w: bb.w, h: bb.h)
            }
            for (bi, bd) in data.buildings.enumerated() {
                guard let first = bd.pts.first else { continue }
                if dist2(first, tc) > 190 || bd.height < 14 { continue }
                guard let face = faceToward(bd.pts, tc) else { continue }
                let layers = 1 + r.int(3)
                var y: Float = 8
                for l in 0..<layers {
                    let w = min(face.len * 0.85, r.range(10, 22))
                    let h = w * (r.chance(0.5) ? 0.5 : 0.75)
                    if y + h > bd.tiers[0].top - 2 { break }
                    addAd(Tex.ad(bi * 5 + l, wide: true), at: v3(face.mid, y + h * 0.5), facing: face.normal, w: w, h: h, glow: 1.15)
                    y += h + 1.5
                }
            }
        }
        // Tower crowns, mid-rise rooftop billboards
        for (bi, bd) in data.buildings.enumerated() {
            if adCount >= maxAds { break }
            let h = hashInt(bi * 31 + 7) % 100
            if bd.height > 60 && h < 15 {
                let target = nearestRoadPoint(centroid(bd.pts))
                let tier0 = bd.tiers.first?.top ?? bd.height
                let scale = bd.tiers.count > 1 ? bd.tiers.last!.scale : 1
                let cen = centroid(bd.pts)
                let scaled = bd.pts.map { cen + ($0 - cen) * scale }
                guard let face = faceToward(scaled, target) else { continue }
                let top = bd.tiers.last?.top ?? bd.height
                let w = min(face.len * 0.8, 30)
                _ = tier0
                addAd(Tex.ad(bi, wide: true), at: v3(face.mid, top - w * 0.3 - 3), facing: face.normal, w: w, h: w * 0.5, glow: 1.2)
            } else if bd.height > 18 && bd.height < 50 && h > 93 && bd.name.isEmpty && !isMiami {
                let target = nearestRoadPoint(centroid(bd.pts))
                guard let face = faceToward(bd.pts, target) else { continue }
                let top = bd.tiers.last?.top ?? bd.height
                let w = min(face.len * 0.7, 16)
                let p = face.mid - face.normal * 3
                addAd(Tex.ad(bi + 3, wide: true), at: v3(p, top + 2 + w * 0.25), facing: face.normal, w: w, h: w * 0.5)
            }
        }
        // Miami: neon hotel names along Ocean Drive (art deco district)
        if isMiami, let od = data.roads.first(where: { $0.name == "Ocean Drive" }) {
            let names = ["The Flamingo", "Palm Royale", "Starlite", "Casa Neon", "Breakwater", "Pelican", "Avalon", "Tropics", "Majestic", "Coral Sands", "Waldorf", "Cardozo", "Colony", "Leslie", "Edison", "Victor"]
            let neonColors: [UInt32] = [0xFF2EA6, 0x00E5FF, 0x76FF03, 0xFFEA00, 0xFF3D00, 0xD500F9]
            var k = 0
            for (bi, bd) in data.buildings.enumerated() where bd.height < 40 && bd.height > 8 {
                let c = centroid(bd.pts)
                var near = false
                for i in 0..<(od.pts.count - 1) where dist2(closestOnSegment(c, od.pts[i], od.pts[i + 1]).point, c) < 45 { near = true; break }
                if !near || c.x > od.pts[0].x { continue }
                guard let face = faceToward(bd.pts, c + V2(100, 0)) else { continue }
                let name = bd.name.isEmpty ? names[k % names.count] : bd.name
                let col = neonColors[(bi + k) % neonColors.count]
                let w = min(face.len * 0.8, 14)
                addAd(Tex.neon(name, color: col), at: v3(face.mid, (bd.tiers.last?.top ?? bd.height) - 2.2), facing: face.normal, w: w, h: w * 0.25, glow: 1.4)
                k += 1
                if k > 26 { break }
            }
        }
    }

    // MARK: runtime
    func setNight(_ n: Float) {
        // lights come on gradually after sunset, not at golden hour
        let lit = clampf((n - 0.3) / 0.6, 0, 1)
        for (m, k) in nightMaterials { m.emission.intensity = CGFloat(lit * lit * (3 - 2 * lit)) * k }
        nightLevel = n
        applyWetness()
    }

    func streetName(at p: V2) -> String {
        guard let ne = graph.nearestEdge(p, maxDist: 120) else { return "" }
        return graph.edges[ne.edge].name
    }

    func randomLeisureSpot(near p: V2, within: Float, rng: inout RNG) -> V2? {
        let c = leisureSpots.filter { distSq2($0, p) < within * within }
        return c.isEmpty ? nil : c[rng.int(c.count)]
    }

    /// A random lane position between `inner` and `outer` metres away.
    func randomLaneSpot(near p: V2, inner: Float, outer: Float, rng: inout RNG) -> (edge: Int, forward: Bool, lane: Int, along: Float)? {
        for _ in 0..<30 {
            let a = rng.range(0, 2 * Float.pi)
            let d = rng.range(inner, outer)
            let q = p + dirOf(a) * d
            guard let ne = graph.nearestEdge(q, maxDist: 80), ne.dist < 60 else { continue }
            let e = graph.edges[ne.edge]
            var fwd = rng.chance(0.5)
            if !graph.allowed(ne.edge, forward: fwd) { fwd.toggle() }
            if !graph.allowed(ne.edge, forward: fwd) { continue }
            let along = fwd ? ne.along : e.length - ne.along
            let ca = graph.nodes[graph.startNode(ne.edge, forward: fwd)].clear
            let cb = graph.nodes[graph.endNode(ne.edge, forward: fwd)].clear
            if along < ca + 3 || along > e.length - cb - 8 { continue }
            let lane = rng.int(graph.lanes(ne.edge, forward: fwd))
            let pt = graph.lanePoint(ne.edge, forward: fwd, lane: lane, along: along)
            let dd = dist2(pt, p)
            if dd < inner || dd > outer + 40 { continue }
            return (ne.edge, fwd, lane, along)
        }
        return nil
    }
}
