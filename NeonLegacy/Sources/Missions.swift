import Foundation

enum ObjectiveType { case goTo, enterVehicle, driveTo, loseWanted, follow, survive, travel, photo }

struct Objective {
    var type: ObjectiveType
    var text: String
    var city: String
    var target = V2(0, 0)        // metres, city-local
    var radius: Float = 6
    var timeLimit: Float = 0
    var setWanted = 0
    var duration: Float = 0
}

struct Mission {
    var title: String
    var intro: String
    var outro: String
    var reward: Int
    var objectives: [Objective]
}

/// NEON LEGACY story (original plot). Missions are scripted in Resources/missions.json
/// (English original + Arabic translation) so the story can be edited without touching the engine.
enum Story {
    static func mia(_ n: Float) -> Float { return -(n - 5) * 103 }
    static func ny(_ n: Float) -> Float { return -(n - 34) * 80.5 }

    private static func type(_ s: String) -> ObjectiveType {
        switch s {
        case "enterVehicle": return .enterVehicle
        case "driveTo": return .driveTo
        case "loseWanted": return .loseWanted
        case "follow": return .follow
        case "survive": return .survive
        case "travel": return .travel
        case "photo": return .photo
        default: return .goTo
        }
    }

    static func missions() -> [Mission] {
        guard let url = Bundle.main.url(forResource: "missions", withExtension: "json"),
              let data = try? Data(contentsOf: url),
              let root = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any],
              let list = root["missions"] as? [[String: Any]] else { return [] }
        func pick(_ v: Any?) -> String {
            guard let a = v as? [String], a.count == 2 else { return v as? String ?? "" }
            return L(a[0], a[1])
        }
        func num(_ v: Any?) -> Float { return (v as? NSNumber)?.floatValue ?? 0 }
        return list.map { m in
            let objs = (m["objectives"] as? [[String: Any]] ?? []).map { o in
                Objective(type: type(o["type"] as? String ?? ""),
                          text: L(o["en"] as? String ?? "", o["ar"] as? String ?? ""),
                          city: o["city"] as? String ?? "Miami",
                          target: V2(num(o["x"]), num(o["y"])),
                          radius: num(o["radius"]) > 0 ? num(o["radius"]) : 7,
                          timeLimit: num(o["time"]),
                          setWanted: Int(num(o["wanted"])),
                          duration: num(o["duration"]))
            }
            return Mission(title: pick(m["title"]), intro: pick(m["intro"]), outro: pick(m["outro"]),
                           reward: Int(num(m["reward"])), objectives: objs)
        }
    }
}
