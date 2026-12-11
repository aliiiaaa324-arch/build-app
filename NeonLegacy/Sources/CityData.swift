import Foundation

// City description generated from real street geography (see Tools/generate_city_data.py
// in the Unreal project). Units in the file are centimetres; everything here is metres.

struct RoadData {
    var name: String
    var pts: [V2]
    var width: Float
    var oneway: Int      // 0 two-way, 1 along point order, -1 against it
    var kind: String     // avenue / street / plaza
    var lanes: Int
}

struct BuildingData {
    var name: String
    var height: Float
    var pts: [V2]
    var color: V3
    var tiers: [(scale: Float, top: Float)]
    var crown: String
}

struct AreaData { var type: String; var name: String; var pts: [V2] }
struct TreeData { var p: V2; var palm: Bool }
struct BillboardData { var p: V2; var z: Float; var yaw: Float; var w: Float; var h: Float; var seed: Int }
struct DistrictData { var name: String; var p: V2; var r: Float }
struct PoiData { var type: String; var name: String; var p: V2 }
struct PropData { var type: String; var p: V2; var yaw: Float }

final class CityData {
    let key: String
    var displayName = ""
    var isMiami: Bool { return key == "Miami" }
    var boundsMin = V2(0, 0)
    var boundsMax = V2(0, 0)
    var spawn = V2(0, 0)
    var roads: [RoadData] = []
    var buildings: [BuildingData] = []
    var areas: [AreaData] = []
    var trees: [TreeData] = []
    var billboards: [BillboardData] = []
    var districts: [DistrictData] = []
    var pois: [PoiData] = []
    var props: [PropData] = []

    init(key: String) { self.key = key }

    static func load(_ key: String, bundle: Bundle = .main) -> CityData? {
        guard let url = bundle.url(forResource: key, withExtension: "json"),
              let raw = try? Data(contentsOf: url) else { return nil }
        return parse(key: key, data: raw)
    }

    static func parse(key: String, data raw: Data) -> CityData? {
        guard let obj = try? JSONSerialization.jsonObject(with: raw) as? [String: Any] else { return nil }
        let c = CityData(key: key)
        func num(_ a: Any?) -> Float {
            if let n = a as? NSNumber { return n.floatValue }
            if let d = a as? Double { return Float(d) }
            if let i = a as? Int { return Float(i) }
            return 0
        }
        func p2(_ a: Any?) -> V2 {
            guard let arr = a as? [Any], arr.count >= 2 else { return V2(0, 0) }
            return V2(num(arr[0]) / 100, num(arr[1]) / 100)
        }
        func poly(_ a: Any?) -> [V2] { return (a as? [Any] ?? []).map { p2($0) } }

        c.displayName = obj["displayName"] as? String ?? key
        if let b = obj["bounds"] as? [Any], b.count == 4 {
            c.boundsMin = V2(num(b[0]) / 100, num(b[1]) / 100)
            c.boundsMax = V2(num(b[2]) / 100, num(b[3]) / 100)
        }
        c.spawn = p2(obj["spawn"])
        for r in obj["roads"] as? [[String: Any]] ?? [] {
            c.roads.append(RoadData(name: r["name"] as? String ?? "",
                                    pts: poly(r["pts"]),
                                    width: num(r["w"]) / 100,
                                    oneway: Int(num(r["oneway"])),
                                    kind: r["kind"] as? String ?? "street",
                                    lanes: max(1, Int(num(r["lanes"])))))
        }
        for b in obj["buildings"] as? [[String: Any]] ?? [] {
            let col = b["c"] as? [Any] ?? []
            let color = col.count >= 3 ? V3(num(col[0]), num(col[1]), num(col[2])) : V3(0.6, 0.6, 0.6)
            var tiers: [(scale: Float, top: Float)] = []
            for t in b["tiers"] as? [Any] ?? [] {
                if let ta = t as? [Any], ta.count >= 2 { tiers.append((num(ta[0]), num(ta[1]) / 100)) }
            }
            let h = num(b["h"]) / 100
            if tiers.isEmpty { tiers = [(1, h)] }
            c.buildings.append(BuildingData(name: b["name"] as? String ?? "", height: max(h, tiers.last!.top),
                                            pts: poly(b["pts"]), color: color, tiers: tiers,
                                            crown: b["crown"] as? String ?? ""))
        }
        for a in obj["areas"] as? [[String: Any]] ?? [] {
            c.areas.append(AreaData(type: a["type"] as? String ?? "", name: a["name"] as? String ?? "", pts: poly(a["pts"])))
        }
        for t in obj["trees"] as? [Any] ?? [] {
            if let ta = t as? [Any], ta.count >= 2 {
                c.trees.append(TreeData(p: V2(num(ta[0]) / 100, num(ta[1]) / 100), palm: ta.count > 2 && num(ta[2]) > 0.5))
            }
        }
        for b in obj["billboards"] as? [[String: Any]] ?? [] {
            let p = b["p"] as? [Any] ?? []
            guard p.count >= 3 else { continue }
            c.billboards.append(BillboardData(p: V2(num(p[0]) / 100, num(p[1]) / 100), z: num(p[2]) / 100,
                                              yaw: num(b["yaw"]), w: num(b["w"]) / 100, h: num(b["h"]) / 100,
                                              seed: Int(num(b["seed"]))))
        }
        for d in obj["districts"] as? [[String: Any]] ?? [] {
            c.districts.append(DistrictData(name: d["name"] as? String ?? "", p: p2(d["p"]), r: num(d["r"]) / 100))
        }
        for p in obj["pois"] as? [[String: Any]] ?? [] {
            c.pois.append(PoiData(type: p["type"] as? String ?? "", name: p["name"] as? String ?? "", p: p2(p["p"])))
        }
        for p in obj["props"] as? [[String: Any]] ?? [] {
            c.props.append(PropData(type: p["type"] as? String ?? "", p: p2(p["p"]), yaw: num(p["yaw"])))
        }
        return c
    }

    func poi(_ type: String) -> V2 {
        return pois.first(where: { $0.type == type })?.p ?? spawn
    }

    func district(at p: V2) -> String {
        var best = ""
        var bestR = Float.greatestFiniteMagnitude
        for d in districts where dist2(d.p, p) < d.r && d.r < bestR {
            best = d.name
            bestR = d.r
        }
        return best.isEmpty ? displayName : best
    }

    func contains(_ p: V2, margin: Float = 0) -> Bool {
        return p.x > boundsMin.x - margin && p.x < boundsMax.x + margin && p.y > boundsMin.y - margin && p.y < boundsMax.y + margin
    }
}
