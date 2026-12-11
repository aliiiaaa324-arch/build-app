import Foundation

// Plain-Swift vector helpers (no simd import, so this file also builds on Linux for checks).
// World convention: metres, X = east, Z = south, Y = up. 2D map points use V2(x, z).
typealias V2 = SIMD2<Float>
typealias V3 = SIMD3<Float>

@inline(__always) func dot2(_ a: V2, _ b: V2) -> Float { return a.x * b.x + a.y * b.y }
@inline(__always) func len2(_ a: V2) -> Float { return (a.x * a.x + a.y * a.y).squareRoot() }
@inline(__always) func dist2(_ a: V2, _ b: V2) -> Float { return len2(a - b) }
@inline(__always) func distSq2(_ a: V2, _ b: V2) -> Float { let d = a - b; return d.x * d.x + d.y * d.y }
@inline(__always) func norm2(_ a: V2) -> V2 {
    let l = len2(a)
    return l > 1e-6 ? a / l : V2(1, 0)
}
/// Right-hand side of a travel direction (driving on the right, X east / Z south).
@inline(__always) func rightOf(_ d: V2) -> V2 { return V2(-d.y, d.x) }
@inline(__always) func cross2(_ a: V2, _ b: V2) -> Float { return a.x * b.y - a.y * b.x }

@inline(__always) func dot3(_ a: V3, _ b: V3) -> Float { return a.x * b.x + a.y * b.y + a.z * b.z }
@inline(__always) func cross3(_ a: V3, _ b: V3) -> V3 {
    return V3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x)
}
@inline(__always) func len3(_ a: V3) -> Float { return dot3(a, a).squareRoot() }
@inline(__always) func norm3(_ a: V3) -> V3 {
    let l = len3(a)
    return l > 1e-6 ? a / l : V3(0, 1, 0)
}
@inline(__always) func v3(_ p: V2, _ y: Float) -> V3 { return V3(p.x, y, p.y) }
@inline(__always) func flat(_ p: V3) -> V2 { return V2(p.x, p.z) }

@inline(__always) func lerpf(_ a: Float, _ b: Float, _ t: Float) -> Float { return a + (b - a) * t }
@inline(__always) func clampf(_ x: Float, _ lo: Float, _ hi: Float) -> Float { return min(max(x, lo), hi) }
@inline(__always) func smooth(_ x: Float) -> Float { let t = clampf(x, 0, 1); return t * t * (3 - 2 * t) }
func wrapAngle(_ a: Float) -> Float {
    var r = a
    while r > Float.pi { r -= 2 * Float.pi }
    while r < -Float.pi { r += 2 * Float.pi }
    return r
}
/// Exponential smoothing factor independent of frame rate.
@inline(__always) func damp(_ rate: Float, _ dt: Float) -> Float { return 1 - exp(-rate * dt) }
/// Heading (radians) of a 2D direction; 0 = east, +pi/2 = south.
@inline(__always) func headingOf(_ d: V2) -> Float { return atan2(d.y, d.x) }
@inline(__always) func dirOf(_ heading: Float) -> V2 { return V2(cos(heading), sin(heading)) }

/// Closest point on segment AB to P.
func closestOnSegment(_ p: V2, _ a: V2, _ b: V2) -> (point: V2, t: Float) {
    let ab = b - a
    let l2 = dot2(ab, ab)
    if l2 < 1e-8 { return (a, 0) }
    let t = clampf(dot2(p - a, ab) / l2, 0, 1)
    return (a + ab * t, t)
}

func segmentsIntersect(_ p1: V2, _ p2: V2, _ q1: V2, _ q2: V2) -> Bool {
    let d1 = cross2(q2 - q1, p1 - q1)
    let d2 = cross2(q2 - q1, p2 - q1)
    let d3 = cross2(p2 - p1, q1 - p1)
    let d4 = cross2(p2 - p1, q2 - p1)
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0))
}

func signedArea(_ poly: [V2]) -> Float {
    var a: Float = 0
    let n = poly.count
    if n < 3 { return 0 }
    for i in 0..<n {
        let p = poly[i], q = poly[(i + 1) % n]
        a += p.x * q.y - q.x * p.y
    }
    return a * 0.5
}

func pointInPolygon(_ p: V2, _ poly: [V2]) -> Bool {
    var inside = false
    var j = poly.count - 1
    for i in 0..<poly.count {
        let a = poly[i], b = poly[j]
        if (a.y > p.y) != (b.y > p.y) {
            let x = (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x
            if p.x < x { inside.toggle() }
        }
        j = i
    }
    return inside
}

func centroid(_ poly: [V2]) -> V2 {
    var c = V2(0, 0)
    for p in poly { c += p }
    return poly.isEmpty ? c : c / Float(poly.count)
}

/// Ear-clipping triangulation. Returns index triples into `poly`, wound like the input
/// after it is made counter-clockwise in (x, z) (positive signed area).
func triangulate(_ input: [V2]) -> [Int] {
    let n = input.count
    if n < 3 { return [] }
    var idx = Array(0..<n)
    if signedArea(input) < 0 { idx.reverse() }
    var out: [Int] = []
    var guardCount = 0
    while idx.count > 3 && guardCount < n * n {
        guardCount += 1
        var clipped = false
        let m = idx.count
        for i in 0..<m {
            let ia = idx[(i + m - 1) % m], ib = idx[i], ic = idx[(i + 1) % m]
            let a = input[ia], b = input[ib], c = input[ic]
            if cross2(b - a, c - b) <= 1e-6 { continue } // reflex
            var contains = false
            for j in idx where j != ia && j != ib && j != ic {
                let p = input[j]
                if cross2(b - a, p - a) >= 0 && cross2(c - b, p - b) >= 0 && cross2(a - c, p - c) >= 0 {
                    contains = true
                    break
                }
            }
            if contains { continue }
            out += [ia, ib, ic]
            idx.remove(at: i)
            clipped = true
            break
        }
        if !clipped { break }
    }
    if idx.count == 3 { out += [idx[0], idx[1], idx[2]] }
    return out
}

/// Small deterministic RNG (SplitMix64).
struct RNG {
    var state: UInt64
    init(_ seed: UInt64) { state = seed &+ 0x9E3779B97F4A7C15 }
    mutating func next() -> UInt64 {
        state = state &+ 0x9E3779B97F4A7C15
        var z = state
        z = (z ^ (z >> 30)) &* 0xBF58476D1CE4E5B9
        z = (z ^ (z >> 27)) &* 0x94D049BB133111EB
        return z ^ (z >> 31)
    }
    mutating func float() -> Float { return Float(next() >> 40) / Float(1 << 24) }
    mutating func range(_ a: Float, _ b: Float) -> Float { return a + (b - a) * float() }
    mutating func int(_ n: Int) -> Int { return n <= 0 ? 0 : Int(next() % UInt64(n)) }
    mutating func chance(_ p: Float) -> Bool { return float() < p }
    mutating func pick<T>(_ a: [T]) -> T { return a[int(a.count)] }
}

/// Hash for stable per-object variation.
func hashInt(_ x: Int) -> UInt64 {
    var r = RNG(UInt64(bitPattern: Int64(x)))
    return r.next()
}
