import Foundation

struct RNode {
    var p: V2
    var edges: [Int] = []
    var signal = false
    var clear: Float = 6      // radius of the junction box (no markings / stop line distance)
}

struct REdge {
    var a: Int
    var b: Int
    var road: Int
    var width: Float
    var lanes: Int
    var oneway: Int          // 0 both, 1 a->b only, -1 b->a only
    var length: Float
    var dir: V2              // a -> b
    var kind: String
    var name: String
}

/// Road network used by traffic, police, pedestrians and the GPS.
final class RoadGraph {
    private(set) var nodes: [RNode] = []
    private(set) var edges: [REdge] = []
    static let laneWidth: Float = 3.3
    private var cell: Float = 60
    private var grid: [Int64: [Int]] = [:]

    init(_ data: CityData) {
        var nodeGrid: [Int64: [Int]] = [:]
        func key(_ x: Int, _ y: Int) -> Int64 { return (Int64(x) << 32) ^ Int64(UInt32(bitPattern: Int32(y))) }
        func nodeAt(_ p: V2) -> Int {
            let gx = Int((p.x / 2).rounded(.down)), gy = Int((p.y / 2).rounded(.down))
            for dx in -1...1 {
                for dy in -1...1 {
                    for n in nodeGrid[key(gx + dx, gy + dy)] ?? [] where distSq2(nodes[n].p, p) < 2.25 { return n }
                }
            }
            nodes.append(RNode(p: p))
            nodeGrid[key(gx, gy), default: []].append(nodes.count - 1)
            return nodes.count - 1
        }
        for (ri, r) in data.roads.enumerated() where r.kind != "plaza" && r.pts.count >= 2 {
            for i in 0..<(r.pts.count - 1) {
                let a = nodeAt(r.pts[i]), b = nodeAt(r.pts[i + 1])
                if a == b { continue }
                let d = nodes[b].p - nodes[a].p
                let e = REdge(a: a, b: b, road: ri, width: r.width, lanes: r.lanes, oneway: r.oneway,
                              length: len2(d), dir: norm2(d), kind: r.kind, name: r.name)
                edges.append(e)
                nodes[a].edges.append(edges.count - 1)
                nodes[b].edges.append(edges.count - 1)
            }
        }
        // Signals at real junctions (>= 3 arms, two different roads crossing at an angle).
        for i in 0..<nodes.count {
            let es = nodes[i].edges
            var maxW: Float = 0
            var roads = Set<Int>()
            var hasEW = false, hasNS = false
            for e in es {
                maxW = max(maxW, edges[e].width)
                roads.insert(edges[e].road)
                if abs(edges[e].dir.x) > 0.6 { hasEW = true }
                if abs(edges[e].dir.y) > 0.6 { hasNS = true }
            }
            nodes[i].clear = maxW * 0.5 + 2.5
            nodes[i].signal = es.count >= 3 && roads.count >= 2 && hasEW && hasNS
        }
        // Spatial grid of edges for nearest-edge queries.
        for (i, e) in edges.enumerated() {
            let pa = nodes[e.a].p, pb = nodes[e.b].p
            let steps = max(1, Int(e.length / (cell * 0.5)))
            var seen = Set<Int64>()
            for s in 0...steps {
                let p = pa + (pb - pa) * (Float(s) / Float(steps))
                let k = key(Int((p.x / cell).rounded(.down)), Int((p.y / cell).rounded(.down)))
                if seen.insert(k).inserted { grid[k, default: []].append(i) }
            }
        }
    }

    private func gkey(_ x: Int, _ y: Int) -> Int64 { return (Int64(x) << 32) ^ Int64(UInt32(bitPattern: Int32(y))) }

    // MARK: lanes
    func lanes(_ e: Int, forward: Bool) -> Int {
        let ed = edges[e]
        if ed.oneway == 1 { return forward ? max(1, ed.lanes) : 0 }
        if ed.oneway == -1 { return forward ? 0 : max(1, ed.lanes) }
        return max(1, ed.lanes / 2)
    }
    func allowed(_ e: Int, forward: Bool) -> Bool { return lanes(e, forward: forward) > 0 }
    func dir(_ e: Int, forward: Bool) -> V2 { return forward ? edges[e].dir : -edges[e].dir }
    func startNode(_ e: Int, forward: Bool) -> Int { return forward ? edges[e].a : edges[e].b }
    func endNode(_ e: Int, forward: Bool) -> Int { return forward ? edges[e].b : edges[e].a }

    /// Offset to the right of the travel direction for a lane (0 = innermost / leftmost).
    func laneOffset(_ e: Int, forward: Bool, lane: Int) -> Float {
        let ed = edges[e]
        let n = max(1, lanes(e, forward: forward))
        let l = Float(min(lane, n - 1))
        if ed.oneway != 0 {
            let w = min(RoadGraph.laneWidth, ed.width / Float(n))
            return (-Float(n - 1) * 0.5 + l) * w
        }
        let w = min(RoadGraph.laneWidth, ed.width * 0.5 / Float(n))
        return (l + 0.5) * w + 0.25
    }

    /// Point on a lane; `along` is metres from the start node in the travel direction.
    func lanePoint(_ e: Int, forward: Bool, lane: Int, along: Float) -> V2 {
        let d = dir(e, forward: forward)
        let s = nodes[startNode(e, forward: forward)].p
        return s + d * along + rightOf(d) * laneOffset(e, forward: forward, lane: lane)
    }

    func sidewalkOffset(_ e: Int) -> Float { return edges[e].width * 0.5 + 2.4 }

    /// Choose where to go at the end of an edge (prefers straight, avoids U-turns).
    func pickNext(from e: Int, forward: Bool, rng: inout RNG, vehicle: Bool) -> (edge: Int, forward: Bool)? {
        let node = endNode(e, forward: forward)
        let inDir = dir(e, forward: forward)
        var options: [(Int, Bool, Float)] = []
        for ne in nodes[node].edges where ne != e {
            let fwd = edges[ne].a == node
            if vehicle && !allowed(ne, forward: fwd) { continue }
            let d = dir(ne, forward: fwd)
            let straight = dot2(d, inDir)
            if straight < -0.7 { continue }
            let w: Float = straight > 0.7 ? 3.0 : 1.0
            options.append((ne, fwd, w))
        }
        if options.isEmpty {
            // dead end: allow turning back if legal
            if !vehicle || allowed(e, forward: !forward) { return (e, !forward) }
            return nil
        }
        let total = options.reduce(Float(0)) { $0 + $1.2 }
        var r = rng.float() * total
        for o in options {
            r -= o.2
            if r <= 0 { return (o.0, o.1) }
        }
        return (options[0].0, options[0].1)
    }

    func nearestEdge(_ p: V2, maxDist: Float = 400) -> (edge: Int, along: Float, dist: Float)? {
        let cx = Int((p.x / cell).rounded(.down)), cy = Int((p.y / cell).rounded(.down))
        var best: (Int, Float, Float)? = nil
        let rings = Int(maxDist / cell) + 1
        for ring in 0...rings {
            for dx in -ring...ring {
                for dy in -ring...ring where max(abs(dx), abs(dy)) == ring {
                    for e in grid[gkey(cx + dx, cy + dy)] ?? [] {
                        let a = nodes[edges[e].a].p, b = nodes[edges[e].b].p
                        let c = closestOnSegment(p, a, b)
                        let d = dist2(c.point, p)
                        if best == nil || d < best!.2 { best = (e, c.t * edges[e].length, d) }
                    }
                }
            }
            if let b = best, b.2 < Float(ring) * cell { break }
        }
        if let b = best { return (b.0, b.1, b.2) }
        return nil
    }

    func nearestNode(_ p: V2) -> Int? {
        guard let ne = nearestEdge(p) else { return nil }
        let e = edges[ne.edge]
        return distSq2(nodes[e.a].p, p) < distSq2(nodes[e.b].p, p) ? e.a : e.b
    }

    /// A* over nodes. Returns node list (inclusive) or empty.
    func route(from: Int, to: Int, vehicle: Bool) -> [Int] {
        if from == to { return [from] }
        var g = [Float](repeating: .greatestFiniteMagnitude, count: nodes.count)
        var came = [Int](repeating: -1, count: nodes.count)
        var closed = [Bool](repeating: false, count: nodes.count)
        var open: [(Int, Float)] = [(from, 0)]
        g[from] = 0
        let goal = nodes[to].p
        var iterations = 0
        while !open.isEmpty && iterations < 20000 {
            iterations += 1
            var bi = 0
            for i in 1..<open.count where open[i].1 < open[bi].1 { bi = i }
            let cur = open.remove(at: bi).0
            if cur == to { break }
            if closed[cur] { continue }
            closed[cur] = true
            for e in nodes[cur].edges {
                let ed = edges[e]
                let fwd = ed.a == cur
                if vehicle && !allowed(e, forward: fwd) { continue }
                let nb = fwd ? ed.b : ed.a
                if closed[nb] { continue }
                let ng = g[cur] + ed.length
                if ng < g[nb] {
                    g[nb] = ng
                    came[nb] = cur
                    open.append((nb, ng + dist2(nodes[nb].p, goal)))
                }
            }
        }
        if came[to] < 0 { return [] }
        var path = [to]
        var c = to
        while c != from && came[c] >= 0 {
            c = came[c]
            path.append(c)
        }
        return path.reversed()
    }

    func edgeBetween(_ a: Int, _ b: Int) -> Int? {
        for e in nodes[a].edges where (edges[e].a == a && edges[e].b == b) || (edges[e].b == a && edges[e].a == b) { return e }
        return nil
    }

    // MARK: signals — 32 s cycle: EW green 0-13, amber 13-16, NS green 16-29, amber 29-32
    static let cycle: Float = 32
    /// 0 green, 1 amber, 2 red for traffic travelling along `travelDir` into a signal node.
    func signalState(travelDir: Vector2Like, time: Float) -> Int {
        let ew = abs(travelDir.x) > abs(travelDir.y)
        let t = time.truncatingRemainder(dividingBy: RoadGraph.cycle)
        if ew {
            if t < 13 { return 0 }
            if t < 16 { return 1 }
            return 2
        } else {
            if t >= 16 && t < 29 { return 0 }
            if t >= 29 { return 1 }
            return 2
        }
    }
}

typealias Vector2Like = V2
