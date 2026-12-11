import SceneKit
import UIKit
import simd

/// Realistic skinned body (CC0 MakeHuman mesh baked by tools/make_human.py into Resources/human_*.bin).
/// Geometry sources are shared by every person; each person gets its own elements' materials and skinner.
final class HumanMeshData {
    let joints: [String: V3]
    let sections: [String]
    let sources: [SCNGeometrySource]
    let weights: SCNGeometrySource
    let indices: SCNGeometrySource
    let elements: [(section: String, element: SCNGeometryElement)]

    init(joints: [String: V3], sections: [String], sources: [SCNGeometrySource], weights: SCNGeometrySource,
         indices: SCNGeometrySource, elements: [(section: String, element: SCNGeometryElement)]) {
        self.joints = joints
        self.sections = sections
        self.sources = sources
        self.weights = weights
        self.indices = indices
        self.elements = elements
    }
}

enum HumanSkin {
    private static var cache: [String: HumanMeshData] = [:]
    private static var missing: Set<String> = []

    private static func u32(_ d: Data, _ at: Int) -> UInt32 {
        var v: UInt32 = 0
        _ = withUnsafeMutableBytes(of: &v) { d.copyBytes(to: $0, from: at..<(at + 4)) }
        return UInt32(littleEndian: v)
    }

    static func load(_ name: String) -> HumanMeshData? {
        if let c = cache[name] { return c }
        if missing.contains(name) { return nil }
        guard let url = Bundle.main.url(forResource: name, withExtension: "bin"),
              let data = try? Data(contentsOf: url), data.count > 16,
              String(data: data.prefix(4), encoding: .ascii) == "NLHM" else {
            missing.insert(name)
            return nil
        }
        let hlen = Int(u32(data, 4))
        guard let obj = try? JSONSerialization.jsonObject(with: data.subdata(in: 8..<(8 + hlen))),
              let js = obj as? [String: Any],
              let n = js["vertexCount"] as? Int,
              let sections = js["sections"] as? [String],
              let counts = js["sectionCounts"] as? [Int],
              let jd = js["joints"] as? [String: [Double]] else {
            missing.insert(name)
            return nil
        }
        var joints: [String: V3] = [:]
        for (k, v) in jd where v.count == 3 {
            joints[k] = V3(Float(v[0]), Float(v[1]), Float(v[2]))
        }
        var off = 8 + hlen
        func block(_ bytes: Int) -> Data {
            let b = data.subdata(in: off..<(off + bytes))
            off += bytes
            return b
        }
        let pos = block(n * 12), nrm = block(n * 12), uv = block(n * 8), col = block(n * 16)
        let bi = block(n * 8), bw = block(n * 16)
        func src(_ d: Data, _ sem: SCNGeometrySource.Semantic, comps: Int, float: Bool, bytes: Int) -> SCNGeometrySource {
            return SCNGeometrySource(data: d, semantic: sem, vectorCount: n, usesFloatComponents: float,
                                     componentsPerVector: comps, bytesPerComponent: bytes, dataOffset: 0,
                                     dataStride: comps * bytes)
        }
        let sources = [src(pos, .vertex, comps: 3, float: true, bytes: 4),
                       src(nrm, .normal, comps: 3, float: true, bytes: 4),
                       src(uv, .texcoord, comps: 2, float: true, bytes: 4),
                       src(col, .color, comps: 4, float: true, bytes: 4)]
        let weights = src(bw, .boneWeights, comps: 4, float: true, bytes: 4)
        let indices = src(bi, .boneIndices, comps: 4, float: false, bytes: 2)
        var elements: [(section: String, element: SCNGeometryElement)] = []
        for (k, c) in counts.enumerated() {
            let d = block(c * 4)
            if c < 3 || k >= sections.count { continue }
            let e = SCNGeometryElement(data: d, primitiveType: .triangles, primitiveCount: c / 3, bytesPerIndex: 4)
            elements.append((sections[k], e))
        }
        let m = HumanMeshData(joints: joints, sections: sections, sources: sources, weights: weights,
                              indices: indices, elements: elements)
        cache[name] = m
        return m
    }

    /// Rotation taking direction a onto direction b.
    static func align(_ a: V3, _ b: V3) -> simd_float4x4 {
        return simd_float4x4(simd_quatf(from: simd_normalize(a), to: simd_normalize(b)))
    }

    static func translate(_ t: V3) -> simd_float4x4 {
        var m = matrix_identity_float4x4
        m.columns.3 = SIMD4<Float>(t.x, t.y, t.z, 1)
        return m
    }

    static func scale(_ s: Float) -> simd_float4x4 {
        return simd_float4x4(diagonal: SIMD4<Float>(s, s, s, 1))
    }

    /// Rotate about a pivot point.
    static func about(_ p: V3, _ r: simd_float4x4) -> simd_float4x4 {
        return translate(p) * r * translate(-p)
    }

    static func apply(_ m: simd_float4x4, _ p: V3) -> V3 {
        let v = m * SIMD4<Float>(p.x, p.y, p.z, 1)
        return V3(v.x, v.y, v.z)
    }
}
