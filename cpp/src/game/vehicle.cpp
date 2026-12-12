#include "vehicle.h"
#include "../render/gltf.h"
#include <cmath>
#include <array>
#include <map>
#include <unordered_map>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <functional>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Vehicle/VehicleConstraint.h>
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>

namespace nl {

static JPH::Vec3 jv(vec3 v) { return JPH::Vec3(v.x, v.y, v.z); }
static vec3 nv(JPH::Vec3Arg v) { return vec3(v.GetX(), v.GetY(), v.GetZ()); }
static JPH::Quat jq(quat q) { return JPH::Quat(q.x, q.y, q.z, q.w); }
static float smooth01(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// centre of mass height above the ground-level car origin (the body's origin is the car's ground-level origin)
static const float COM_Y = 0.55f;

// ------------------------------------------------------------------ procedural model

namespace {

struct Profile {
    float L, W, H, clearance, hood, belt, deck, nose, tail, wsBase, wsTop, rwTop, rwBase, wheelR, wheelbase;
};

Profile profileOf(CarType t) {
    //            L     W     H     clr   hood  belt  deck  nose  tail  wsBase wsTop rwTop rwBase  R     wb
    switch (t) {
    case CarType::SUV:    return {4.75f, 1.92f, 1.78f, 0.40f, 1.08f, 1.12f, 1.1f, 0.92f, 1.0f, 0.95f, 0.25f, -1.65f, -2.2f, 0.38f, 2.85f};
    case CarType::Sports: return {4.45f, 1.9f, 1.22f, 0.2f, 0.72f, 0.8f, 0.82f, 0.55f, 0.72f, 0.45f, -0.35f, -0.95f, -1.75f, 0.33f, 2.6f};
    default:              return {4.65f, 1.84f, 1.46f, 0.27f, 0.88f, 0.95f, 0.96f, 0.68f, 0.84f, 0.75f, -0.05f, -0.95f, -1.55f, 0.33f, 2.75f};
    }
}

void addBox(std::vector<Vertex>& v, std::vector<uint32_t>& idx, vec3 c, vec3 h) {
    MeshBuilder b;
    b.box(c, vec3(h.x, 0, 0), vec3(0, h.y, 0), vec3(0, 0, h.z));
    uint32_t base = uint32_t(v.size());
    v.insert(v.end(), b.v.begin(), b.v.end());
    for (auto i : b.idx) idx.push_back(base + i);
}

/// a closed cylinder from a to c (any direction), for hoses, pulleys, caps, reservoirs
void cylinder(MeshBuilder& b, vec3 a, vec3 c, float r, int seg = 14, bool caps = true) {
    vec3 ax = c - a;
    float L = nl::length(ax);
    if (L < 1e-5f) return;
    ax = ax * (1.0f / L);
    vec3 u = std::fabs(ax.y) < 0.9f ? normalize(cross(ax, vec3(0, 1, 0))) : normalize(cross(ax, vec3(1, 0, 0)));
    vec3 w = cross(ax, u);
    uint32_t base = uint32_t(b.v.size());
    for (int i = 0; i <= seg; i++) {
        float t = 6.2831853f * float(i) / float(seg);
        vec3 n = u * std::cos(t) + w * std::sin(t);
        b.add(a + n * r, n, vec2(float(i) / seg, 0));
        b.add(c + n * r, n, vec2(float(i) / seg, 1));
    }
    for (int i = 0; i < seg; i++) {
        uint32_t k = base + uint32_t(i) * 2;
        float t = 6.2831853f * (i + 0.5f) / seg;
        vec3 n = u * std::cos(t) + w * std::sin(t);
        b.tri(k, k + 1, k + 3, n); b.tri(k, k + 3, k + 2, n);
    }
    if (!caps) return;
    for (int e = 0; e < 2; e++) {
        vec3 o = e ? c : a, n = e ? ax : ax * -1.0f;
        uint32_t ctr = b.add(o, n, vec2(0.5f, 0.5f)), first = uint32_t(b.v.size());
        for (int i = 0; i <= seg; i++) {
            float t = 6.2831853f * float(i) / float(seg);
            b.add(o + (u * std::cos(t) + w * std::sin(t)) * r, n, vec2(0.5f + 0.5f * std::cos(t), 0.5f + 0.5f * std::sin(t)));
        }
        for (int i = 0; i < seg; i++) b.tri(ctr, first + uint32_t(i), first + uint32_t(i) + 1, n);
    }
}

/// a bent hose through a few points (rubber)
void hose(MeshBuilder& b, std::initializer_list<vec3> pts, float r) {
    const vec3* prev = nullptr;
    for (const vec3& p : pts) { if (prev) { cylinder(b, *prev, p, r, 10, false); cylinder(b, p, p + vec3(0.0001f, 0, 0), r, 10, false); } prev = &p; }
    // round the joints: a short fat ring at every bend
    for (const vec3& p : pts) { vec3 q = p; cylinder(b, q - vec3(0, r, 0), q + vec3(0, r, 0), r * 1.02f, 10, true); }
}



/// what sits round the engine in a real bay: radiator (fins, tanks, fan shroud and fans) behind the grille, strut
/// towers with top mounts, battery with its terminals and cables, fuse box, coolant / brake fluid / washer
/// reservoirs and the radiator hoses. Colours by vertex: `metal` and `plastic` are the two materials
void buildBayDressing(MeshBuilder& metal, MeshBuilder& plastic, float x0, float x1, float yF, float yT, float zc, float bw) {
    float L = x1 - x0, H = yT - yF;
    auto C = [](MeshBuilder& b, float r, float g, float bl) { b.color = vec4(r, g, bl, 1); };
    auto box = [](MeshBuilder& b, vec3 c, vec3 h) { b.box(c, vec3(h.x, 0, 0), vec3(0, h.y, 0), vec3(0, 0, h.z)); };
    float rx = x1 - 0.04f, rz = bw * 0.82f, ry0 = yF + 0.04f, ry1 = yT - 0.05f;
    C(plastic, 0.06f, 0.06f, 0.065f);
    box(plastic, vec3(rx, ry1 - 0.025f, zc), vec3(0.03f, 0.025f, rz));     // top tank
    box(plastic, vec3(rx, ry0 + 0.025f, zc), vec3(0.03f, 0.025f, rz));     // bottom tank
    C(metal, 0.32f, 0.32f, 0.33f);
    for (float z = -rz + 0.01f; z < rz; z += 0.012f) box(metal, vec3(rx, (ry0 + ry1) * 0.5f, zc + z), vec3(0.022f, (ry1 - ry0) * 0.5f - 0.05f, 0.0015f));
    C(plastic, 0.035f, 0.035f, 0.04f);
    box(plastic, vec3(rx - 0.05f, (ry0 + ry1) * 0.5f, zc), vec3(0.012f, (ry1 - ry0) * 0.5f - 0.03f, rz * 0.92f));   // shroud
    for (float sd : {-1.0f, 1.0f}) cylinder(plastic, vec3(rx - 0.065f, (ry0 + ry1) * 0.5f, zc + sd * rz * 0.4f), vec3(rx - 0.1f, (ry0 + ry1) * 0.5f, zc + sd * rz * 0.4f), 0.05f, 16);
    for (float sd : {-1.0f, 1.0f}) {   // strut towers, top mounts, three studs
        float tz = zc + sd * bw * 0.9f, tx = x0 + L * 0.3f;
        C(metal, 0.12f, 0.12f, 0.13f);
        cylinder(metal, vec3(tx, yF, tz), vec3(tx, yT - 0.08f, tz), 0.075f, 18);
        C(metal, 0.5f, 0.5f, 0.52f);
        cylinder(metal, vec3(tx, yT - 0.08f, tz), vec3(tx, yT - 0.065f, tz), 0.055f, 18);
        for (int k = 0; k < 3; k++) {
            float a = k * 2.094f;
            cylinder(metal, vec3(tx + std::cos(a) * 0.045f, yT - 0.065f, tz + std::sin(a) * 0.045f), vec3(tx + std::cos(a) * 0.045f, yT - 0.045f, tz + std::sin(a) * 0.045f), 0.007f, 8);
        }
    }
    // battery: black case, red + / black - terminals and their cables
    float bx = x1 - 0.26f, bz = zc - bw * 0.78f, bt = yF + H * 0.62f;
    C(plastic, 0.04f, 0.04f, 0.045f);
    box(plastic, vec3(bx, bt - 0.09f, bz), vec3(0.11f, 0.09f, 0.07f));
    C(plastic, 0.12f, 0.12f, 0.13f);
    box(plastic, vec3(bx, bt + 0.005f, bz), vec3(0.105f, 0.006f, 0.066f));
    C(plastic, 0.75f, 0.06f, 0.05f);
    cylinder(plastic, vec3(bx + 0.07f, bt, bz + 0.035f), vec3(bx + 0.07f, bt + 0.03f, bz + 0.035f), 0.014f, 12);
    hose(plastic, {vec3(bx + 0.07f, bt + 0.03f, bz + 0.035f), vec3(bx + 0.12f, bt + 0.02f, bz + 0.07f), vec3(bx + 0.14f, yF + 0.05f, bz + 0.12f)}, 0.009f);
    C(plastic, 0.02f, 0.02f, 0.02f);
    cylinder(plastic, vec3(bx - 0.07f, bt, bz + 0.035f), vec3(bx - 0.07f, bt + 0.03f, bz + 0.035f), 0.014f, 12);
    hose(plastic, {vec3(bx - 0.07f, bt + 0.03f, bz + 0.035f), vec3(bx - 0.13f, bt - 0.05f, bz + 0.03f), vec3(bx - 0.15f, yF + 0.02f, bz)}, 0.009f);
    C(plastic, 0.06f, 0.06f, 0.065f);
    box(plastic, vec3(bx - 0.21f, bt - 0.04f, bz + 0.01f), vec3(0.07f, 0.04f, 0.055f));   // fuse box
    C(plastic, 0.1f, 0.1f, 0.11f);
    box(plastic, vec3(bx - 0.21f, bt + 0.002f, bz + 0.01f), vec3(0.072f, 0.004f, 0.057f));
    // coolant expansion tank (milky plastic, pink coolant line), brake fluid (amber), washer (blue cap)
    float cx = x0 + L * 0.66f, cz = zc + bw * 0.8f;
    C(plastic, 0.86f, 0.8f, 0.78f);
    box(plastic, vec3(cx, yF + H * 0.66f, cz), vec3(0.06f, 0.05f, 0.045f));
    C(plastic, 0.85f, 0.35f, 0.5f);
    box(plastic, vec3(cx, yF + H * 0.62f, cz), vec3(0.061f, 0.025f, 0.046f));
    C(plastic, 0.03f, 0.03f, 0.03f);
    cylinder(plastic, vec3(cx, yF + H * 0.66f + 0.05f, cz), vec3(cx, yF + H * 0.66f + 0.075f, cz), 0.025f, 16);
    C(plastic, 0.82f, 0.68f, 0.3f);
    box(plastic, vec3(x0 + 0.08f, yT - 0.12f, zc - bw * 0.78f), vec3(0.035f, 0.035f, 0.04f));
    C(plastic, 0.85f, 0.75f, 0.15f);
    cylinder(plastic, vec3(x0 + 0.08f, yT - 0.085f, zc - bw * 0.78f), vec3(x0 + 0.08f, yT - 0.07f, zc - bw * 0.78f), 0.02f, 14);
    C(plastic, 0.9f, 0.9f, 0.88f);
    box(plastic, vec3(x1 - 0.14f, yF + H * 0.55f, zc + bw * 0.84f), vec3(0.05f, 0.08f, 0.04f));
    C(plastic, 0.1f, 0.35f, 0.85f);
    cylinder(plastic, vec3(x1 - 0.14f, yF + H * 0.55f + 0.08f, zc + bw * 0.84f), vec3(x1 - 0.14f, yF + H * 0.55f + 0.1f, zc + bw * 0.84f), 0.022f, 14);
    // radiator hoses towards the engine
    C(plastic, 0.025f, 0.025f, 0.025f);
    hose(plastic, {vec3(rx - 0.02f, ry1 - 0.03f, zc + rz * 0.5f), vec3(rx - 0.16f, ry1 - 0.02f, zc + rz * 0.35f), vec3(rx - 0.24f, ry1 - 0.06f, zc + rz * 0.2f)}, 0.022f);
    hose(plastic, {vec3(rx - 0.02f, ry0 + 0.05f, zc - rz * 0.5f), vec3(rx - 0.14f, ry0 + 0.06f, zc - rz * 0.35f), vec3(rx - 0.22f, ry0 + 0.1f, zc - rz * 0.25f)}, 0.022f);
}

/// a real engine model (assets/engines, CC-BY: see CREDITS.md) cut into the parts the workshop can add: stage 0 is
/// the engine itself, 1 the cold-air intake (pod filter), 2 the intercooler and its pipes. Parts are the connected
/// pieces of the mesh (welded by position). Source frame: y up, front of the engine at -z
struct EnginePiece { std::vector<Vertex> v; std::vector<uint32_t> i; int mat = 0, stage = 0; };
struct EngineKit { std::vector<EnginePiece> pieces; std::vector<Material> mats; vec3 bmin{1e9f}, bmax{-1e9f}; bool ok = false; };

const EngineKit& engineKit(const std::string& name) {
    static std::map<std::string, EngineKit> cache;
    auto found = cache.find(name);
    if (found != cache.end()) return found->second;
    EngineKit& k = cache[name];
    GltfModel G = GltfModel::load("engines/" + name + ".glb");
    if (!G.ok) { std::fprintf(stderr, "engine %s: not found\n", name.c_str()); return k; }
    for (auto& g : G.materials) {
        Material mt;
        mt.albedo = g.albedo; mt.normal = g.normal; mt.rough = g.rough; mt.metalMap = g.metal; mt.emissive = g.emissive;
        mt.tint = vec3(g.baseColor.x, g.baseColor.y, g.baseColor.z);
        mt.roughness = g.roughness; mt.metallic = g.metal ? g.metallic : std::min(g.metallic, 0.7f);
        mt.specular = 0.6f; mt.twoSided = true; mt.alphaTest = g.mask;
        if (!g.albedo && name == "v8diesel") { mt.tint = vec3(0.16f, 0.17f, 0.18f); mt.metallic = 0.55f; mt.roughness = 0.5f; }   // cast iron, oily
        k.mats.push_back(mt);
    }
    if (k.mats.empty()) k.mats.push_back(Material());
    std::map<std::pair<int, int>, EnginePiece> merged;   // (material, stage) -> piece
    for (auto& part : G.parts) {
        int mat = part.material < 0 ? 0 : part.material;
        const std::string& mname = size_t(mat) < G.materials.size() ? G.materials[size_t(mat)].name : std::string();
        if (name == "boxer6" && mname == "typeBlinn1SG") continue;   // painted lettering
        // weld by position (1 mm), then union the triangles' corners into pieces
        size_t nv = part.verts.size();
        std::vector<uint32_t> par(nv);
        for (size_t q = 0; q < nv; q++) par[q] = uint32_t(q);
        std::function<uint32_t(uint32_t)> root = [&](uint32_t a) { while (par[a] != a) { par[a] = par[par[a]]; a = par[a]; } return a; };
        auto join = [&](uint32_t a, uint32_t b) { a = root(a); b = root(b); if (a != b) par[a] = b; };
        std::unordered_map<uint64_t, uint32_t> weld;
        for (size_t q = 0; q < nv; q++) {
            const vec3& p = part.verts[q].p;
            uint64_t key = (uint64_t(uint32_t(int32_t(std::lround(p.x * 1000.0f)) & 0x1fffff)) << 42) |
                           (uint64_t(uint32_t(int32_t(std::lround(p.y * 1000.0f)) & 0x1fffff)) << 21) |
                            uint64_t(uint32_t(int32_t(std::lround(p.z * 1000.0f)) & 0x1fffff));
            auto [it, fresh] = weld.emplace(key, uint32_t(q));
            if (!fresh) join(uint32_t(q), it->second);
        }
        for (size_t t = 0; t + 2 < part.idx.size(); t += 3) { join(part.idx[t], part.idx[t + 1]); join(part.idx[t], part.idx[t + 2]); }
        std::unordered_map<uint32_t, std::vector<uint32_t>> comp;   // root -> triangle starts
        for (size_t t = 0; t + 2 < part.idx.size(); t += 3) comp[root(part.idx[t])].push_back(uint32_t(t));
        for (auto& [r, tris] : comp) {
            vec3 mn(1e9f), mx(-1e9f);
            for (uint32_t t : tris) for (int c = 0; c < 3; c++) { const vec3& p = part.verts[part.idx[t + c]].p; mn = min(mn, p); mx = max(mx, p); }
            vec3 ce = (mn + mx) * 0.5f;
            if (name == "boxer6" && ce.z < -15.5f) continue;   // the exhaust silencers hang off the back of the block
            int stage = 0;
            if (name == "i6turbo") {
                if (mname == "2jzfilter") stage = 1;
                else if (mn.z < -0.6f || std::fabs(ce.x) > 0.68f) stage = 2;
            }
            EnginePiece& P = merged[{mat, stage}];
            P.mat = mat; P.stage = stage;
            std::unordered_map<uint32_t, uint32_t> remap;
            for (uint32_t t : tris) for (int c = 0; c < 3; c++) {
                uint32_t o = part.idx[t + c];
                auto [it, fresh] = remap.emplace(o, uint32_t(P.v.size()));
                if (fresh) { Vertex vx = part.verts[o]; vx.c = vec4(1, 1, 1, 1); P.v.push_back(vx); }
                P.i.push_back(it->second);
            }
            if (stage == 0) { k.bmin = min(k.bmin, mn); k.bmax = max(k.bmax, mx); }
        }
    }
    for (auto& [key, P] : merged) k.pieces.push_back(std::move(P));
    k.ok = k.bmax.x > k.bmin.x;
    std::fprintf(stderr, "engine %s: %zu pieces, %zu materials\n", name.c_str(), k.pieces.size(), k.mats.size());
    return k;
}

/// which engine a car carries: big diesels in trucks and off-roaders, a flat six in the sports cars, a turbo
/// straight six in everything else
std::string engineFor(const std::string& id) {
    if (const char* e = getenv("NL_ENGINE")) return e;   // shots: try another engine in a bay
    for (const char* s : {"pickup", "suv", "military", "ontario", "truck", "van", "overland", "offroad", "doixe"}) if (id.find(s) != std::string::npos) return "v8diesel";
    for (const char* s : {"coupe", "naran", "goblin"}) if (id.find(s) != std::string::npos) return "boxer6";
    return "i6turbo";
}

/// fit a kit into the bay (x0 bulkhead .. x1 radiator, floor yF, opening yT, half width bw about zc) and append its
/// pieces (only those with stage in [stageMin, stageMax]) as sub-meshes; materials are appended to `mats`
void fitEngine(const EngineKit& k, float realLen, float x0, float x1, float yF, float yT, float zc, float bw, int stageMin, int stageMax,
               std::vector<Vertex>& ev, std::vector<uint32_t>& ei, std::vector<SubMesh>& subs, std::vector<int>& stages,
               std::vector<Material>& mats) {
    if (!k.ok) return;
    vec3 ext = k.bmax - k.bmin;   // engine length is along z, width along x
    // real size first (the engine's own length in metres), then shrunk only if the bay is too small for it
    float sReal = realLen / ext.z;
    float sFit = std::min({(x1 - x0) * 0.97f / ext.z, (yT + 0.12f - yF) / ext.y, bw * 2.0f / ext.x});
    float s = std::min(sReal, sFit);
    vec3 c = (k.bmin + k.bmax) * 0.5f;
    float cx = (x0 + x1) * 0.5f;
    int mat0 = int(mats.size());
    for (auto& m : k.mats) mats.push_back(m);
    for (auto& P : k.pieces) {
        if (P.stage < stageMin || P.stage > stageMax) continue;
        uint32_t b = uint32_t(ev.size()), first = uint32_t(ei.size());
        for (const Vertex& q : P.v) {
            Vertex o = q;
            vec3 r = q.p - c;
            o.p = vec3(cx - r.z * s, yF + 0.02f + (q.p.y - k.bmin.y) * s, zc + r.x * s);   // front (-z) to the nose (+x)
            o.n = vec3(-q.n.z, q.n.y, q.n.x);
            ev.push_back(o);
        }
        for (uint32_t i : P.i) ei.push_back(b + i);
        subs.push_back({first, uint32_t(ei.size()) - first, mat0 + P.mat});
        stages.push_back(P.stage);
    }
}

}  // namespace

CarModel* CarModel::get(CarType t) {
    static std::map<int, std::unique_ptr<CarModel>> cache;
    auto& slot = cache[int(t)];
    if (slot) return slot.get();
    slot.reset(new CarModel());
    CarModel& m = *slot;
    m.type = t;
    Profile p = profileOf(t);
    m.length = p.L; m.width = p.W; m.height = p.H; m.wheelR = p.wheelR; m.wheelbase = p.wheelbase;
    m.track = p.W - 0.2f;
    m.mass = t == CarType::SUV ? 1900.0f : (t == CarType::Sports ? 1400.0f : 1450.0f);
    m.maxForce = t == CarType::Sports ? 9500.0f : (t == CarType::SUV ? 8000.0f : 6800.0f);
    m.topSpeed = t == CarType::Sports ? 75.0f : (t == CarType::SUV ? 50.0f : 58.0f);
    float hl = p.L * 0.5f, hw = p.W * 0.5f;
    const int M = 40, K = 28;
    float wx[2] = {p.wheelbase * 0.5f, -p.wheelbase * 0.5f};
    auto halfW = [&](float x) {
        float u = std::fabs(x) / hl;
        return hw * std::pow(std::max(0.0f, 1.0f - std::pow(u, 5.0f)), 0.22f);
    };
    // lower body: top line (nose -> hood -> belt -> deck -> tail), bottom with wheel arches
    auto topY = [&](float x) {
        float front = smooth01(hl, hl - 0.55f, x);            // 0 at the nose tip .. 1 behind it
        float y = lerpf(p.nose, p.hood, front);
        y = lerpf(y, p.belt, smooth01(p.wsBase + 0.5f, p.wsBase, x));
        y = lerpf(y, p.deck, smooth01(p.rwBase + 0.2f, p.rwBase - 0.3f, x));
        y = lerpf(y, p.tail, smooth01(-hl + 0.5f, -hl, x));
        return y;
    };
    auto botY = [&](float x) {
        float y = p.clearance + 0.06f * smooth01(hl - 0.5f, hl, std::fabs(x));
        for (float w : wx) {
            float d = std::fabs(x - w) / (p.wheelR + 0.07f);
            if (d < 1.0f) y = std::max(y, (p.wheelR * 2.0f + 0.04f) * std::sqrt(1.0f - d * d) * 0.97f + p.clearance * (1 - std::sqrt(1.0f - d * d)));
        }
        return y;
    };
    MeshBuilder body;
    std::vector<std::vector<uint32_t>> rings;
    for (int i = 0; i <= M; i++) {
        float x = hl - p.L * float(i) / M;
        float w = halfW(x), yt = topY(x), yb = botY(x);
        float mid = (yt + yb) * 0.5f, hh = (yt - yb) * 0.5f;
        std::vector<uint32_t> ring;
        for (int k = 0; k < K; k++) {
            float a = float(k) / K * 2.0f * PI;
            float c = std::cos(a), s = std::sin(a);
            // rounded box section with tumblehome (narrower toward the top)
            float zz = w * (c < 0 ? -1.0f : 1.0f) * std::pow(std::fabs(c), 0.32f);
            float yy = mid + hh * (s < 0 ? -1.0f : 1.0f) * std::pow(std::fabs(s), 0.45f);
            zz *= 1.0f - 0.06f * clampf((yy - mid) / std::max(hh, 0.01f), 0.0f, 1.0f);
            if (yy < yb + 0.02f) zz *= 0.97f;
            ring.push_back(body.add(vec3(x, yy, zz), vec3(0, 0, 1), vec2(float(i) / M, float(k) / K)));
        }
        rings.push_back(ring);
    }
    for (int i = 0; i < M; i++)
        for (int k = 0; k < K; k++) {
            uint32_t a = rings[i][k], b = rings[i][(k + 1) % K], c = rings[i + 1][(k + 1) % K], d = rings[i + 1][k];
            vec3 pa = body.v[a].p, pc = body.v[c].p;
            vec3 out = vec3(0, (pa.y + pc.y) * 0.5f - 0.6f, (pa.z + pc.z) * 0.5f);
            body.tri(a, b, c, out);
            body.tri(a, c, d, out);
        }
    for (int e = 0; e < 2; e++) {
        auto& r = rings[e ? M : 0];
        vec3 cen;
        for (auto i : r) cen = cen + body.v[i].p;
        cen = cen / float(K);
        uint32_t ci = body.add(cen, vec3(e ? -1.0f : 1.0f, 0, 0), vec2(0.5f, 0.5f));
        for (int k = 0; k < K; k++) body.tri(ci, r[k], r[(k + 1) % K], vec3(e ? -1.0f : 1.0f, 0, 0));
    }
    // greenhouse: glass sides / windscreen / rear window, roof panel in paint
    MeshBuilder glass;
    const int G = 18;
    auto roofY = [&](float x) {
        float rise = smooth01(p.wsBase, p.wsTop, x);          // windscreen slope
        float fall = smooth01(p.rwBase, p.rwTop, x);          // rear window slope
        return lerpf(topY(x), p.H, std::min(rise, fall));
    };
    std::vector<std::array<uint32_t, 4>> gr;
    std::vector<std::array<uint32_t, 2>> roofRing;
    for (int i = 0; i <= G; i++) {
        float x = p.wsBase - (p.wsBase - p.rwBase) * float(i) / G;
        float yb = topY(x) - 0.005f, yt = roofY(x);
        float wb = halfW(x) * 0.93f, wt = halfW(x) * (0.93f - 0.2f * smooth01(0.0f, 0.25f, yt - yb));
        std::array<uint32_t, 4> q = {glass.add(vec3(x, yb, -wb), vec3(0, 0, -1), vec2(0, 0)), glass.add(vec3(x, yt, -wt), vec3(0, 0, -1), vec2(0, 1)),
                                     glass.add(vec3(x, yt, wt), vec3(0, 0, 1), vec2(1, 1)), glass.add(vec3(x, yb, wb), vec3(0, 0, 1), vec2(1, 0))};
        gr.push_back(q);
        roofRing.push_back({body.add(vec3(x, yt + 0.012f, -wt - 0.01f), vec3(0, 1, 0), vec2(0, 0)), body.add(vec3(x, yt + 0.012f, wt + 0.01f), vec3(0, 1, 0), vec2(0, 0))});
    }
    for (int i = 0; i < G; i++) {
        auto& a = gr[i];
        auto& b = gr[i + 1];
        glass.tri(a[0], a[1], b[1], vec3(0, 0, -1)); glass.tri(a[0], b[1], b[0], vec3(0, 0, -1));   // left side
        glass.tri(a[3], b[3], b[2], vec3(0, 0, 1)); glass.tri(a[3], b[2], a[2], vec3(0, 0, 1));     // right side
        float x0 = glass.v[a[1]].p.x, x1 = glass.v[b[1]].p.x;
        float y0 = glass.v[a[1]].p.y, y1 = glass.v[b[1]].p.y;
        vec3 up = normalize(vec3(-(y1 - y0), x0 - x1, 0)) * (x0 > x1 ? 1.0f : -1.0f);
        if (up.y < 0) up = up * -1.0f;
        // roof skin (flat part) is paint, sloped front / rear parts are glass
        bool flat = std::fabs(y1 - y0) < 0.01f && std::fabs(y0 - p.H) < 0.02f;
        if (flat) {
            body.tri(roofRing[i][0], roofRing[i][1], roofRing[i + 1][1], vec3(0, 1, 0));
            body.tri(roofRing[i][0], roofRing[i + 1][1], roofRing[i + 1][0], vec3(0, 1, 0));
        } else {
            glass.tri(a[1], a[2], b[2], up); glass.tri(a[1], b[2], b[1], up);
        }
    }
    body.smoothNormals();
    glass.smoothNormals();
    m.bodyVerts = body.v; m.bodyIdx = body.idx;
    m.glassVerts = glass.v; m.glassIdx = glass.idx;
    // trim: bumpers, grille, side skirts, mirrors, B-pillars; lights
    float by = p.clearance + 0.2f;
    addBox(m.trimVerts, m.trimIdx, vec3(hl - 0.04f, by, 0), vec3(0.07f, 0.11f, hw * 0.9f));
    addBox(m.trimVerts, m.trimIdx, vec3(-hl + 0.04f, by, 0), vec3(0.07f, 0.11f, hw * 0.9f));
    addBox(m.trimVerts, m.trimIdx, vec3(hl - 0.02f, (p.nose + by) * 0.5f + 0.05f, 0), vec3(0.03f, 0.08f, hw * 0.42f));
    for (float s : {-1.0f, 1.0f}) {
        addBox(m.trimVerts, m.trimIdx, vec3(p.wsBase - 0.12f, p.belt + 0.1f, s * (halfW(p.wsBase) + 0.08f)), vec3(0.08f, 0.06f, 0.08f));
        addBox(m.trimVerts, m.trimIdx, vec3((p.wsTop + p.rwTop) * 0.5f, (p.belt + p.H) * 0.5f, s * halfW(0.0f) * 0.86f), vec3(0.05f, (p.H - p.belt) * 0.48f, 0.012f));
        addBox(m.lightVerts, m.lightIdx, vec3(hl - 0.1f, p.nose + 0.03f, s * hw * 0.68f), vec3(0.08f, 0.05f, 0.16f));
        addBox(m.tailVerts, m.tailIdx, vec3(-hl + 0.06f, p.tail - 0.06f, s * hw * 0.7f), vec3(0.05f, 0.05f, 0.17f));
    }
    if (t == CarType::Taxi) addBox(m.trimVerts, m.trimIdx, vec3(-0.3f, p.H + 0.08f, 0), vec3(0.18f, 0.07f, 0.35f));
    if (t == CarType::Police) {
        addBox(m.lightVerts, m.lightIdx, vec3(-0.3f, p.H + 0.06f, -0.3f), vec3(0.12f, 0.06f, 0.28f));
        addBox(m.tailVerts, m.tailIdx, vec3(-0.3f, p.H + 0.06f, 0.3f), vec3(0.12f, 0.06f, 0.28f));
    }
    // wheel: tyre (torus-like band with sidewalls) + 5-spoke rim; axle along z
    MeshBuilder tyre, rim;
    const int S = 32;
    float R = p.wheelR, w2 = 0.115f, rr = R * 0.66f;
    for (int i = 0; i < S; i++) {
        float a0 = float(i) / S * 2 * PI, a1 = float(i + 1) / S * 2 * PI;
        vec3 d0(std::cos(a0), std::sin(a0), 0), d1(std::cos(a1), std::sin(a1), 0);
        // tread (slightly rounded) and sidewalls
        for (int sd = -1; sd <= 1; sd += 2) {
            float z = w2 * sd;
            vec3 q[4] = {d0 * R + vec3(0, 0, z * 0.85f), d1 * R + vec3(0, 0, z * 0.85f), d1 * (R - 0.03f) + vec3(0, 0, z), d0 * (R - 0.03f) + vec3(0, 0, z)};
            tyre.quad(q, normalize(d0 + vec3(0, 0, float(sd))));
            vec3 s4[4] = {d0 * (R - 0.03f) + vec3(0, 0, z), d1 * (R - 0.03f) + vec3(0, 0, z), d1 * rr + vec3(0, 0, z * 0.9f), d0 * rr + vec3(0, 0, z * 0.9f)};
            tyre.quad(s4, vec3(0, 0, float(sd)));
        }
        vec3 tq[4] = {d0 * R + vec3(0, 0, -w2 * 0.85f), d1 * R + vec3(0, 0, -w2 * 0.85f), d1 * R + vec3(0, 0, w2 * 0.85f), d0 * R + vec3(0, 0, w2 * 0.85f)};
        tyre.quad(tq, d0);
        // rim barrel lip
        vec3 lq[4] = {d0 * rr + vec3(0, 0, w2 * 0.9f), d1 * rr + vec3(0, 0, w2 * 0.9f), d1 * (rr - 0.02f) + vec3(0, 0, w2 * 0.6f), d0 * (rr - 0.02f) + vec3(0, 0, w2 * 0.6f)};
        rim.quad(lq, vec3(0, 0, 1));
    }
    for (int k = 0; k < 5; k++) {
        float a = float(k) / 5 * 2 * PI;
        vec3 d(std::cos(a), std::sin(a), 0), s(-std::sin(a), std::cos(a), 0);
        rim.box(d * (rr * 0.5f) + vec3(0, 0, w2 * 0.62f), d * (rr * 0.48f), s * 0.025f, vec3(0, 0, 0.02f));
    }
    rim.box(vec3(0, 0, w2 * 0.62f), vec3(0.06f, 0, 0), vec3(0, 0.06f, 0), vec3(0, 0, 0.03f));
    std::vector<Vertex> wv = tyre.v;
    std::vector<uint32_t> wi = tyre.idx;
    m.tyreSub = {0, uint32_t(wi.size()), 0};
    uint32_t base = uint32_t(wv.size());
    wv.insert(wv.end(), rim.v.begin(), rim.v.end());
    for (auto i : rim.idx) wi.push_back(base + i);
    m.rimSub = {uint32_t(tyre.idx.size()), uint32_t(rim.idx.size()), 0};
    m.wheel.upload(wv, wi);
    return slot.get();
}

// ------------------------------------------------------------------ vehicle

// ------------------------------------------------------------------ real models (CC0 glb)

std::string CarModel::pickId(CarType t, uint32_t seed) {
    // modelled cars (Sketchfab, CC BY; tools/sf_cars.py) for everyday traffic; credits in assets/vehicles/CREDITS.md
    static const char* sedans[] = {"sf_hatch", "sf_hatch2", "sf_gourami", "sedan_silver", "sf_ontario", "sf_naran", "sf_smallsuv", "lux_sedan",
                                   "sf_yukon", "sf_van", "sf_yukon", "sf_hatch2"};
    static const char* suvs[] = {"sf_smallsuv", "sf_ontario", "sf_pickup", "sf_goblin", "sf_overland", "sf_offroad", "sf_overland", "sf_offroad"};
    static const char* taxis[] = {"sf_hatch2", "sf_gourami", "sf_yukon"};   // real models in taxi colours
    static const char* sports[] = {"sf_goblin", "sf_coupe", "sf_naran"};
    switch (t) {
    case CarType::Taxi: return taxis[seed % 3];
    case CarType::Police: return seed % 3 ? "police" : "police_suv";
    case CarType::SUV: return suvs[seed % 8];
    case CarType::Sports: return sports[seed % 3];
    default: return sedans[seed % 12];
    }
}

// Models whose wheels are baked into the body mesh: find each tyre from the faces touching the ground (the contact
// chord gives the radius), then move every face inside that wheel's cylinder into its own part so it can turn.
/// the game's own instrument cluster on a dash (centre dl.c, facing dl.n, half width hw): a sharp drawn face (speed
/// and revs), live needles, a housing, recessed wells with chrome rims, needle caps and cover glass
static void buildCluster(CarInterior& in, const CarInterior::Dial& dl, float hw) {
                            // the printed cluster is a small, soft picture: cover it with the game's own sharp one
                            // (speedometer and rev counter drawn at 1024 px) and put live needles on both dials
    const vec3 n = dl.n;
    float hh = hw / 2.56f;
                            vec3 C0 = dl.c + n * 0.002f, R = dl.right * hw, U = dl.up * hh;
                            {
                                std::vector<Vertex> qv(4);
                                const vec3 cp[4] = {C0 - R + U, C0 + R + U, C0 + R - U, C0 - R - U};
                                const vec2 cu[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
                                for (int k = 0; k < 4; k++) { qv[size_t(k)].p = cp[k]; qv[size_t(k)].n = n; qv[size_t(k)].uv = cu[k]; }
                                std::vector<uint32_t> qi = {0, 1, 2, 0, 2, 3};
                                if (dot(cross(cp[1] - cp[0], cp[2] - cp[0]), n) < 0) qi = {0, 2, 1, 0, 3, 2};
                                in.clusterMesh.upload(qv, qi);
                                in.hasCluster = true;
                            }
                            for (int d = 0; d < 2; d++) {
                                CarInterior::Dial g = dl;
                                g.c = C0 + R * (2.0f * ((d ? 774.0f : 250.0f) / 1024.0f) - 1.0f) - U * 0.125f + n * 0.003f;
                                g.r = 150.0f / 1024.0f * 2.0f * hw;
                                g.kind = d;
                                g.maxV = d ? 8000.0f : 260.0f;
                                in.dials.push_back(g);
                            }
                            {   // depth: a housing round the cluster, recessed wells and chrome rims for each dial, needle caps, cover glass
                                MeshBuilder bz, wl, ln;
                                const int SEG = 48;
                                auto tube = [&](MeshBuilder& b, vec3 c, vec3 X, vec3 Y, vec3 N, float rad, float z0, float z1, bool inward) {
                                    for (int k = 0; k < SEG; k++) {
                                        float t0 = TAU * k / SEG, t1 = TAU * (k + 1) / SEG;
                                        vec3 d0 = X * std::cos(t0) + Y * std::sin(t0), d1 = X * std::cos(t1) + Y * std::sin(t1);
                                        vec3 q[4] = {c + d0 * rad + N * z0, c + d1 * rad + N * z0, c + d1 * rad + N * z1, c + d0 * rad + N * z1};
                                        vec3 nn = normalize(d0 + d1) * (inward ? -1.0f : 1.0f);
                                        b.quad(q, nn);
                                    }
                                };
                                auto discF = [&](MeshBuilder& b, vec3 c, vec3 X, vec3 Y, vec3 N, float rad) {
                                    uint32_t ci = b.add(c, N, vec2(0.5f, 0.5f));
                                    for (int k = 0; k < SEG; k++) {
                                        float t0 = TAU * k / SEG, t1 = TAU * (k + 1) / SEG;
                                        uint32_t a = b.add(c + (X * std::cos(t0) + Y * std::sin(t0)) * rad, N, vec2(0, 0));
                                        uint32_t e = b.add(c + (X * std::cos(t1) + Y * std::sin(t1)) * rad, N, vec2(1, 0));
                                        b.tri(ci, a, e, N);
                                    }
                                };
                                auto torus = [&](MeshBuilder& b, vec3 c, vec3 X, vec3 Y, vec3 N, float R0, float r0) {
                                    const int M = 10;
                                    uint32_t base = uint32_t(b.v.size());
                                    for (int k = 0; k <= SEG; k++) {
                                        float t = TAU * k / SEG;
                                        vec3 d = X * std::cos(t) + Y * std::sin(t);
                                        for (int j = 0; j <= M; j++) {
                                            float ph = TAU * j / M;
                                            vec3 nn = d * std::cos(ph) + N * std::sin(ph);
                                            b.add(c + d * R0 + nn * r0, nn, vec2(float(k) / SEG, float(j) / M));
                                        }
                                    }
                                    for (int k = 0; k < SEG; k++)
                                        for (int j = 0; j < M; j++) {
                                            uint32_t a = base + uint32_t(k * (M + 1) + j), bb = a + uint32_t(M + 1);
                                            vec3 fc = b.v[a].n;
                                            b.tri(a, bb, bb + 1, fc); b.tri(a, bb + 1, a + 1, fc);
                                        }
                                };
                                vec3 Rd = dl.right, Ud = dl.up;
                                // housing: a raised lip round the drawn panel so it sits in the dash, not on it
                                const float lip = 0.006f, dep = 0.012f;
                                vec3 hx = Rd * (hw + lip), hy = Ud * (hh + lip);
                                wl.box(C0 + Ud * (hh + lip * 0.5f) + n * dep * 0.5f, Rd * (hw + lip), Ud * (lip * 0.5f), n * (dep * 0.5f));
                                wl.box(C0 - Ud * (hh + lip * 0.5f) + n * dep * 0.5f, Rd * (hw + lip), Ud * (lip * 0.5f), n * (dep * 0.5f));
                                wl.box(C0 + Rd * (hw + lip * 0.5f) + n * dep * 0.5f, Rd * (lip * 0.5f), Ud * hh, n * (dep * 0.5f));
                                wl.box(C0 - Rd * (hw + lip * 0.5f) + n * dep * 0.5f, Rd * (lip * 0.5f), Ud * hh, n * (dep * 0.5f));
                                (void)hx; (void)hy;
                                for (int d = 0; d < 2; d++) {
                                    vec3 c = C0 + R * (2.0f * ((d ? 774.0f : 250.0f) / 1024.0f) - 1.0f) - U * 0.125f;
                                    float r = 150.0f / 1024.0f * 2.0f * hw;
                                    tube(wl, c, Rd, Ud, n, r * 1.03f, 0.0005f, 0.008f, true);      // well wall
                                    tube(wl, c, Rd, Ud, n, r * 1.03f + 0.0035f, 0.0005f, 0.008f, false);
                                    torus(bz, c, Rd, Ud, n, r * 1.03f + 0.0018f, 0.0022f);         // chrome rim
                                    tube(wl, c, Rd, Ud, n, r * 0.07f, 0.004f, 0.0085f, false);      // needle cap
                                    discF(wl, c + n * 0.0085f, Rd, Ud, n, r * 0.07f);
                                    discF(bz, c + n * 0.0087f, Rd, Ud, n, r * 0.035f);
                                }
                                // cover glass, just proud of the rims
                                vec3 Cg = C0 + n * 0.0125f;
                                const vec3 gq[4] = {Cg - Rd * (hw + lip) + Ud * (hh + lip), Cg + Rd * (hw + lip) + Ud * (hh + lip), Cg + Rd * (hw + lip) - Ud * (hh + lip), Cg - Rd * (hw + lip) - Ud * (hh + lip)};
                                ln.quad(gq, n);
                                in.bezelMesh = bz.build(); in.bezelN = uint32_t(bz.idx.size());
                                in.wellMesh = wl.build();  in.wellN = uint32_t(wl.idx.size());
                                in.lensMesh = ln.build();  in.lensN = uint32_t(ln.idx.size());
                            }
}

static int splitBakedWheels(GltfModel& G, bool force, float* radii) {
    bool has = false;
    for (auto& pt : G.parts) if (pt.node.rfind("wheel_", 0) == 0) has = true;
    if (has && !force) return 4;
    float y0 = G.bmin.y, midZ = (G.bmin.z + G.bmax.z) * 0.5f;
    static const char* names[4] = {"wheel_FL", "wheel_FR", "wheel_RL", "wheel_RR"};
    auto quad = [&](vec3 p) { return (p.z > midZ ? 0 : 2) + (p.x > 0 ? 0 : 1); };
    vec3 mn[4], mx[4];
    for (int i = 0; i < 4; i++) { mn[i] = vec3(1e9f); mx[i] = vec3(-1e9f); }
    for (auto& pt : G.parts) for (auto& q : pt.verts) if (q.p.y < y0 + 0.045f) { int k = quad(q.p); mn[k] = min(mn[k], q.p); mx[k] = max(mx[k], q.p); }
    int found = 0;
    struct W { float zc, R, xin, xout; bool ok; } w[4];
    for (int k = 0; k < 4; k++) {
        w[k].ok = mn[k].x <= mx[k].x;
        if (!w[k].ok) continue;
        // radius: the circle around (zc, y0 + R) that the most tyre vertices lie on (tread and sidewall rings)
        float zc = (mn[k].z + mx[k].z) * 0.5f, xin = std::min(std::fabs(mn[k].x), std::fabs(mx[k].x)), xout = std::max(std::fabs(mn[k].x), std::fabs(mx[k].x));
        int best = -1; float R = 0.33f;
        for (float r = 0.25f; r <= 0.53f; r += 0.005f) {
            int n = 0;
            for (auto& pt : G.parts) for (auto& q : pt.verts) {
                if (quad(q.p) != k) continue;
                float ax = std::fabs(q.p.x);
                if (ax < xin - 0.06f || ax > xout + 0.02f) continue;
                float dz = q.p.z - zc, dy = q.p.y - (y0 + r);
                if (std::fabs(std::sqrt(dz * dz + dy * dy) - r) < 0.01f && q.p.y > y0 + r * 0.3f) n++;
            }
            if (n > best) { best = n; R = r; }
        }
        w[k] = {(mn[k].z + mx[k].z) * 0.5f, R, std::min(std::fabs(mn[k].x), std::fabs(mx[k].x)), std::max(std::fabs(mn[k].x), std::fabs(mx[k].x)), true};
        radii[k] = R;
        found++;
    }
    if (found < 4) return found;
    std::vector<GltfPart> out;
    GltfPart wheels[4];
    for (int k = 0; k < 4; k++) wheels[k].node = names[k];
    for (auto& pt : G.parts) {
        if (pt.node.rfind("wheel_", 0) == 0) continue;   // (forced re-split of a split model: drop its own wheels)
        GltfPart body = pt; body.idx.clear();
        for (int k = 0; k < 4; k++) wheels[k].material = pt.material;
        for (size_t t = 0; t + 2 < pt.idx.size(); t += 3) {
            int k = -1;
            bool in = true;
            for (int e = 0; e < 3 && in; e++) {
                vec3 p = pt.verts[pt.idx[t + e]].p;
                int kk = quad(p);
                if (k < 0) k = kk; else if (kk != k) { in = false; break; }
                float ax = std::fabs(p.x);
                if (ax < w[k].xin - 0.2f || ax > w[k].xout + 0.09f) in = false;
                float dz = p.z - w[k].zc, dy = p.y - (y0 + w[k].R);
                if (dz * dz + dy * dy > w[k].R * w[k].R * 1.06f) in = false;
            }
            if (in && k >= 0) {
                GltfPart& W_ = wheels[k];
                for (int e = 0; e < 3; e++) { W_.verts.push_back(pt.verts[pt.idx[t + e]]); W_.idx.push_back(uint32_t(W_.verts.size() - 1)); }
            } else {
                for (int e = 0; e < 3; e++) body.idx.push_back(pt.idx[t + e]);
            }
        }
        out.push_back(std::move(body));
    }
    for (auto& W_ : wheels) if (!W_.idx.empty()) out.push_back(std::move(W_));
    G.parts = std::move(out);
    return 4;
}

CarModel* CarModel::getGlb(const std::string& id, CarType t) {
    static std::map<std::string, std::unique_ptr<CarModel>> cache;
    auto it = cache.find(id);
    if (it != cache.end()) return it->second.get();
    GltfModel G = GltfModel::load("vehicles/" + id + ".glb");
    if (!G.ok) { cache[id] = nullptr; return nullptr; }
    float radii[4] = {0, 0, 0, 0};
    int split = splitBakedWheels(G, getenv("NL_RESPLIT") != nullptr, radii);
    if (getenv("NL_RESPLIT")) std::fprintf(stderr, "split %s: %d wheels, R %.2f %.2f %.2f %.2f\n", id.c_str(), split, radii[0], radii[1], radii[2], radii[3]);
    auto* m = new CarModel();
    cache[id].reset(m);
    CarModel* proc = get(t);            // tuning numbers (mass, force, top speed) from the type
    m->type = t; m->mass = proc->mass; m->maxForce = proc->maxForce; m->topSpeed = proc->topSpeed;
    m->glb = true;
    // glb: +z forward, +x left  ->  engine: +x forward, +z right
    auto cv = [](vec3 p) { return vec3(p.z, p.y, -p.x); };
    float y0 = G.bmin.y;
    vec3 bmn(1e9f), bmx(-1e9f);
    // wheels: centre, radius
    static const char* wn[4] = {"wheel_FL", "wheel_FR", "wheel_RL", "wheel_RR"};
    // some models carry a piece of the body (a bumper corner, a diffuser) inside a wheel's node: it would spin with
    // the wheel and spoil its centre and radius (the car then rides on a too-big wheel, floating off the road).
    // The tyre is the part whose side view is a near-square disc; anything reaching clear outside it is body.
    for (int i = 0; i < 4; i++) {
        struct B { vec3 mn{1e9f}, mx{-1e9f}; };
        std::vector<std::pair<GltfPart*, B>> mine;
        for (auto& pt : G.parts) if (pt.node == wn[i]) {
            B b;
            for (auto& q : pt.verts) { vec3 p = cv(q.p); b.mn = min(b.mn, p); b.mx = max(b.mx, p); }
            mine.push_back({&pt, b});
        }
        if (mine.size() < 2) continue;
        int tyre = -1; float best = 0;
        for (size_t k = 0; k < mine.size(); k++) {
            vec3 e = mine[k].second.mx - mine[k].second.mn;
            float disc = std::min(e.x, e.y) * (std::fabs(e.x - e.y) < 0.12f * std::max(e.x, e.y) ? 1.0f : 0.3f);
            if (disc > best) { best = disc; tyre = int(k); }
        }
        if (tyre < 0) continue;
        B t = mine[size_t(tyre)].second;
        for (size_t k = 0; k < mine.size(); k++) {
            if (int(k) == tyre) continue;
            const B& b = mine[k].second;
            bool inside = b.mn.x > t.mn.x - 0.03f && b.mx.x < t.mx.x + 0.03f && b.mn.y > t.mn.y - 0.03f && b.mx.y < t.mx.y + 0.03f;
            if (!inside) mine[k].first->node = "body";
        }
    }
    int wheelsFound = 0; float rSum = 0;
    for (int i = 0; i < 4; i++) {
        std::vector<Vertex> v; std::vector<uint32_t> idx; std::vector<SubMesh> subs;
        vec3 mn(1e9f), mx_(-1e9f);
        for (auto& pt : G.parts) if (pt.node == wn[i]) for (auto& q : pt.verts) { vec3 p = cv(q.p) - vec3(0, y0, 0); mn = min(mn, p); mx_ = max(mx_, p); }
        if (mn.x > mx_.x) continue;
        vec3 c = (mn + mx_) * 0.5f;
        m->wheelAt[i] = c; wheelsFound++; rSum += (mx_.y - mn.y) * 0.5f;
        std::map<int, std::vector<uint32_t>> byMat;
        for (auto& pt : G.parts) if (pt.node == wn[i]) {
            uint32_t base = uint32_t(v.size());
            for (auto q : pt.verts) { q.p = cv(q.p) - vec3(0, y0, 0) - c; q.n = cv(q.n); v.push_back(q); }
            for (auto k : pt.idx) byMat[pt.material].push_back(base + k);
        }
        for (auto& [mt, l] : byMat) { subs.push_back({uint32_t(idx.size()), uint32_t(l.size()), std::max(0, mt)}); idx.insert(idx.end(), l.begin(), l.end()); }
        m->glbWheel[i].upload(v, idx);
        m->glbWheel[i].subs = subs;
    }
    // body: everything else; window glass (dark, colourless texels above the belt line) gets its own material
    const int GLASS = int(G.materials.size());
    // models fitted by tools/sf_cars.py name their materials by role (nl_paint first, nl_glass, nl_head, nl_tail):
    // clean, separately modelled parts need none of the atlas guesswork below
    const bool clean = !G.materials.empty() && G.materials[0].name.rfind("nl_", 0) == 0;
    auto roleOf = [&](int mi) -> int {
        if (mi < 0 || mi >= int(G.materials.size())) return -1;
        const std::string& n = G.materials[size_t(mi)].name;
        if (n.rfind("nl_glass", 0) == 0) return GLASS;
        if (n.rfind("nl_head", 0) == 0) return GLASS + 1;
        if (n.rfind("nl_tail", 0) == 0) return GLASS + 2;
        return -1;
    };
    std::vector<Vertex> v; std::map<int, std::vector<uint32_t>> byMat;
    float H = G.bmax.y - G.bmin.y;
    auto dark = [&](vec2 uv) {
        if (G.albedoPixels.empty()) return false;
        float u = uv.x - std::floor(uv.x), w = uv.y - std::floor(uv.y);
        int x = std::min(G.albedoW - 1, int(u * G.albedoW)), y = std::min(G.albedoH - 1, int(w * G.albedoH));
        const uint8_t* px = &G.albedoPixels[(size_t(y) * G.albedoW + x) * 4];
        float l = 0.299f * px[0] + 0.587f * px[1] + 0.114f * px[2];
        int mxc = std::max(px[0], std::max(px[1], px[2])), mnc = std::min(px[0], std::min(px[1], px[2]));
        return l < 46 && mxc - mnc < 26;
    };
    // the atlas' typical paint colour (ignoring the black background): lamps must stand out from it
    float avgL = 100, avgRed = 0;
    if (!G.albedoPixels.empty()) {
        double sl = 0, sr = 0; int n = 0;
        for (size_t i = 0; i < G.albedoPixels.size(); i += 4 * 37) {
            const uint8_t* q = &G.albedoPixels[i];
            float l = 0.299f * q[0] + 0.587f * q[1] + 0.114f * q[2];
            if (l < 25) continue;
            sl += l; sr += q[0] - 0.5f * (q[1] + q[2]); n++;
        }
        if (n) { avgL = float(sl / n); avgRed = float(sr / n); }
    }
    for (auto& pt : G.parts) {
        if (pt.node.rfind("wheel_", 0) == 0 || pt.node == "nl_steer" || pt.node == "nl_wheel") continue;
        uint32_t base = uint32_t(v.size());
        for (auto q : pt.verts) { q.p = cv(q.p) - vec3(0, y0, 0); q.n = cv(q.n); bmn = min(bmn, q.p); bmx = max(bmx, q.p); v.push_back(q); }
        if (clean) {
            int r = roleOf(pt.material);
            if (r == GLASS + 1 || r == GLASS + 2) {
                // one lamp material can cover both ends: the nose half lights white, the tail half red
                float mx = 0.5f * (G.bmin.z + G.bmax.z);   // glb +z is the nose (engine +x)
                for (size_t k = 0; k + 2 < pt.idx.size(); k += 3) {
                    float cz = (pt.verts[pt.idx[k]].p.z + pt.verts[pt.idx[k + 1]].p.z + pt.verts[pt.idx[k + 2]].p.z) / 3.0f;
                    auto& l = byMat[cz > mx ? GLASS + 1 : GLASS + 2];
                    for (int e = 0; e < 3; e++) l.push_back(base + pt.idx[k + e]);
                }
                continue;
            }
            auto& l = byMat[r >= 0 ? r : std::max(0, pt.material)];
            for (auto k : pt.idx) l.push_back(base + k);
            continue;
        }
        for (size_t k = 0; k + 2 < pt.idx.size(); k += 3) {
            const Vertex &a = v[base + pt.idx[k]], &b = v[base + pt.idx[k + 1]], &c = v[base + pt.idx[k + 2]];
            float cy = (a.p.y + b.p.y + c.p.y) / 3.0f;
            bool glass = cy > H * 0.5f && cy < H * 0.985f && pt.material == 0 && dark((a.uv + b.uv + c.uv) * (1.0f / 3.0f)) && dark(a.uv) && dark(b.uv) && dark(c.uv);
            if (glass) {   // glass faces are mostly steep (windows) or the sloped screens; skip flat roof panels
                vec3 n = normalize(cross(b.p - a.p, c.p - a.p));
                if (std::fabs(n.y) > 0.93f) glass = false;
                // dark paint looks like tinted glass in the atlas: then only the greenhouse counts (side windows above the
                // belt line, screens high up), so the bonnet and wings stay paint
                if (avgL < 80.0f) {
                    float ny = std::fabs(n.y);
                    if (ny > 0.45f ? cy < H * 0.69f : cy < H * 0.6f) glass = false;
                    if (ny > 0.8f) glass = false;   // roof panels (screens are steeper)
                }
            }
            int cls = glass ? GLASS : std::max(0, pt.material);
            if (!glass && pt.material == 0 && !G.albedoPixels.empty()) {
                // lamps: bright white / amber texels at the nose, red texels at the tail
                vec3 cpos = (a.p + b.p + c.p) * (1.0f / 3.0f);
                vec2 uv = (a.uv + b.uv + c.uv) * (1.0f / 3.0f);
                float u = uv.x - std::floor(uv.x), w = uv.y - std::floor(uv.y);
                int x = std::min(G.albedoW - 1, int(u * G.albedoW)), y = std::min(G.albedoH - 1, int(w * G.albedoH));
                const uint8_t* px = &G.albedoPixels[(size_t(y) * G.albedoW + x) * 4];
                float lum = 0.299f * px[0] + 0.587f * px[1] + 0.114f * px[2];
                float zLen = G.bmax.z - G.bmin.z;   // glb forward axis is +z
                float gz = (cpos.x);                // engine x = glb z
                if (cpos.y > H * 0.28f && cpos.y < H * 0.75f) {
                    if (gz > G.bmax.z - zLen * 0.1f && lum > std::max(190.0f, avgL + 75.0f)) cls = GLASS + 1;
                    else if (avgRed < 30 && gz < G.bmin.z + zLen * 0.09f && px[0] > 140 && px[1] < 90 && px[2] < 90) cls = GLASS + 2;
                }
            }
            auto& l = byMat[cls];
            l.push_back(base + pt.idx[k]); l.push_back(base + pt.idx[k + 1]); l.push_back(base + pt.idx[k + 2]);
        }
    }
    // too many "lamp" faces means a light paint colour fooled the detector: keep them as body
    if (!clean && byMat.count(GLASS + 1) && byMat[GLASS + 1].size() / 3 > 140) { auto& b = byMat[0]; b.insert(b.end(), byMat[GLASS + 1].begin(), byMat[GLASS + 1].end()); byMat.erase(GLASS + 1); }
    // see-through windows need a trustworthy glass split: on dark paint the detector cannot tell paint from glass,
    // and too many "glass" faces means it took body panels; those cars keep opaque, dark reflective glass
    size_t bodyTris = 0;
    for (auto& [mt, l] : byMat) bodyTris += l.size() / 3;
    size_t glassTris = byMat.count(GLASS) ? byMat[GLASS].size() / 3 : 0;
    m->glassClear = clean ? glassTris > 10 : glassTris > 10 && glassTris < bodyTris * 0.16;
    m->clean = clean;
    std::fprintf(stderr, "car %s glass %zu / %zu tris, paint L %.0f -> %s\n", id.c_str(), glassTris, bodyTris, avgL, m->glassClear ? "clear" : "opaque");
    // detailed interior fitted inside the greenhouse (glass bounds when the split found the windows, else the body)
    {
        vec3 gmn = vec3(bmn.x + (bmx.x - bmn.x) * 0.25f, H * 0.5f, bmn.z), gmx = vec3(bmn.x + (bmx.x - bmn.x) * 0.68f, H * 0.95f, bmx.z);
        if (glassTris > 10) {
            vec3 a(1e9f, 1e9f, 1e9f), c(-1e9f, -1e9f, -1e9f);
            for (uint32_t i : byMat[GLASS]) { a = min(a, v[i].p); c = max(c, v[i].p); }
            if (c.x - a.x > 1.2f && c.x - a.x < (bmx.x - bmn.x) * 0.8f) { gmn = a; gmx = c; }
        }
        CabinFit f;
        f.halfW = (bmx.z - bmn.z) * 0.5f - 0.2f;
        f.floorY = std::max(0.16f, H * 0.13f);
        f.roofY = std::min(gmx.y, bmx.y) - 0.15f;   // headliner stays under the roof skin
        f.x0 = gmn.x + 0.3f;
        f.x1 = gmx.x - 0.3f;
        { uint32_t hsh = 2166136261u; for (char ch : id) hsh = (hsh ^ uint8_t(ch)) * 16777619u; f.style = int(hsh % 6); }
        // a fitted model with an empty shell for a cabin (no seats, dash or wheel modelled) gets the generated one
        size_t cabinPts = 0;
        for (const Vertex& q : v) if (std::fabs(q.p.x) < 0.9f && q.p.y > 0.45f && q.p.y < 1.0f && q.p.z > -0.65f && q.p.z < -0.15f) cabinPts++;
        const bool emptyCabin = clean && cabinPts < 40;
        if ((!clean || emptyCabin) && f.x1 - f.x0 > 1.2f && f.roofY - f.floorY > 0.8f) m->interior.build(f);
        if (emptyCabin) std::fprintf(stderr, "car %s: empty cabin, generated interior (style %d)\n", id.c_str(), f.style);
        // cabins too sparse in the source models for a driver's view (checked from the seat): the chase camera only
        m->noCockpit = id == "sf_naran" || id == "sf_goblin" || id == "sf_hatch2";
        if (clean && !emptyCabin) {
            // the model's own cabin: seat the driver behind its steering wheel (marker node nl_steer)
            vec3 st(0), smn(1e9f), smx(-1e9f);
            for (auto& pt : G.parts) if (pt.node == "nl_steer" && pt.verts.size() >= 2) {
                smn = smx = cv(pt.verts[0].p) - vec3(0, y0, 0);
                m->steerAxis = normalize(cv(pt.verts[1].p - pt.verts[0].p));
            }
            {   // the model's own steering wheel, kept in model space
                std::vector<Vertex> sv; std::vector<uint32_t> si; std::vector<SubMesh> ss;
                std::map<int, std::vector<uint32_t>> bm;
                for (auto& pt : G.parts) if (pt.node == "nl_wheel") {
                    uint32_t b0 = uint32_t(sv.size());
                    for (auto q : pt.verts) { q.p = cv(q.p) - vec3(0, y0, 0); q.n = cv(q.n); sv.push_back(q); }
                    for (auto k : pt.idx) bm[std::max(0, pt.material)].push_back(b0 + k);
                }
                for (auto& [mt, l] : bm) { ss.push_back({uint32_t(si.size()), uint32_t(l.size()), mt}); si.insert(si.end(), l.begin(), l.end()); }
                if (!si.empty()) {
                    m->steerMesh.upload(sv, si); m->steerMesh.subs = ss;
                    // rim radius: the farthest rim points from the hub, across the column
                    vec3 c0(1e9f), c1(-1e9f);
                    for (auto& q : sv) { c0 = min(c0, q.p); c1 = max(c1, q.p); }
                    m->interior.wheelRadius = clampf(std::max(c1.y - c0.y, c1.z - c0.z) * 0.5f, 0.15f, 0.22f);
                }
            }
            {   // a model whose cluster is a picture on its "media" texture: a live needle over its rev dial
                static const struct { const char* car; float u, v, r, maxV; int kind; } known[] = {{"sf_coupe", 810.0f / 1024, 88.0f / 1024, 40.0f / 1024, 8000.0f, 1}};
                for (auto& kd : known) {
                    if (id != kd.car) continue;
                    for (auto& pt : G.parts) {
                        if (pt.material < 0 || G.materials[size_t(pt.material)].name != "media") continue;
                        for (size_t t = 0; t + 2 < pt.idx.size(); t += 3) {
                            const Vertex &A = pt.verts[pt.idx[t]], &B = pt.verts[pt.idx[t + 1]], &C = pt.verts[pt.idx[t + 2]];
                            vec2 e1 = B.uv - A.uv, e2 = C.uv - A.uv, q = vec2(kd.u, kd.v) - A.uv;
                            float det = e1.x * e2.y - e1.y * e2.x;
                            if (std::fabs(det) < 1e-9f) continue;
                            float b1 = (q.x * e2.y - q.y * e2.x) / det, b2 = (e1.x * q.y - e1.y * q.x) / det;
                            if (b1 < -0.01f || b2 < -0.01f || b1 + b2 > 1.01f) continue;
                            vec3 pa = cv(A.p) - vec3(0, y0, 0), pb = cv(B.p) - vec3(0, y0, 0), pc = cv(C.p) - vec3(0, y0, 0);
                            // affine map uv -> position: dP/du, dP/dv
                            vec3 f1 = pb - pa, f2 = pc - pa;
                            vec3 dPdu = (f1 * e2.y - f2 * e1.y) * (1.0f / det), dPdv = (f2 * e1.x - f1 * e2.x) * (1.0f / det);
                            vec3 n = normalize(cross(f1, f2));
                            if (n.x > 0) n = n * -1.0f;   // toward the driver (the nose is +x)
                            CarInterior::Dial dl;
                            dl.n = n;
                            dl.c = pa + f1 * b1 + f2 * b2 + n * 0.003f;
                            vec3 up = vec3(0, 1, 0) - n * n.y;
                            dl.up = nl::length(up) > 1e-4f ? normalize(up) : vec3(0, 1, 0);
                            dl.right = normalize(cross(dl.up, n));
                            if (dl.right.z < 0) dl.right = dl.right * -1.0f;   // the driver's right is +z
                            float hw = 0.5f * 325.0f / 1024.0f * nl::length(dPdu);
                            buildCluster(m->interior, dl, hw);
                            (void)kd.r; (void)kd.maxV; (void)kd.kind;
                            break;
                        }
                        if (!m->interior.dials.empty()) break;
                    }
                }
            }
            if (smn.x <= smx.x) {
                st = (smn + smx) * 0.5f;
                // markers that missed the wheel in the source (checked on side views of the cabins)
                static const struct { const char* car; vec3 c; } wheelAt[] = {{"sf_pickup", {0.92f, 1.10f, -0.386f}}, {"sf_smallsuv", {0.42f, 1.00f, -0.387f}}};
                for (auto& wa : wheelAt) if (id == wa.car) st = wa.c;
                if (const char* e = getenv("NL_WHEELAT")) std::sscanf(e, "%f,%f,%f", &st.x, &st.y, &st.z);
                m->interior.wheelCentre = st;
                // a column marker pointing down or forward is flipped/odd in the source: rake it back and up as usual
                if (m->steerAxis.y < 0.1f || m->steerAxis.x > -0.5f) m->steerAxis = normalize(vec3(-0.92f, 0.38f, 0.0f));
                // how far the seat sits behind the wheel differs per cabin (checked from the driver's view)
                static const struct { const char* car; float back; } seatBack[] = {{"sf_smallsuv", 0.66f}};
                float back = 0.72f;
                for (auto& sb : seatBack) if (id == sb.car) back = sb.back;
                if (const char* e = getenv("NL_SEATBACK")) back = float(atof(e));
                m->interior.driverHip = vec3(st.x - back, std::max(0.3f, st.y - 0.42f), st.z);
                m->interior.eye = m->interior.driverHip + vec3(0.05f, 0.68f, 0);
                if (!m->interior.hasCluster) {
                    // every cabin gets live dials: look from the eyes through the gap above the wheel's hub and put
                    // the cluster on the first dash surface behind the rim
                    vec3 eye = m->interior.eye, ax = m->steerAxis;
                    vec3 upW = vec3(0, 1, 0) - ax * ax.y;
                    upW = nl::length(upW) > 1e-4f ? normalize(upW) : vec3(0, 1, 0);
                    vec3 aim = st + upW * (m->interior.wheelRadius * 0.55f);
                    vec3 dir = normalize(aim - eye);
                    float tMin = nl::length(aim - eye) + 0.04f, best = tMin + 0.7f;
                    bool hit = false;
                    for (auto& [mt, l] : byMat) {
                        if (mt >= GLASS) continue;
                        for (size_t k = 0; k + 2 < l.size(); k += 3) {
                            vec3 p0 = v[l[k]].p, e1 = v[l[k + 1]].p - p0, e2 = v[l[k + 2]].p - p0;
                            vec3 pv = cross(dir, e2);
                            float det = dot(e1, pv);
                            if (std::fabs(det) < 1e-9f) continue;
                            float inv = 1.0f / det;
                            vec3 tv = eye - p0;
                            float uu = dot(tv, pv) * inv;
                            if (uu < 0 || uu > 1) continue;
                            vec3 qv = cross(tv, e1);
                            float vv = dot(dir, qv) * inv;
                            if (vv < 0 || uu + vv > 1) continue;
                            float t = dot(e2, qv) * inv;
                            if (t > tMin && t < best) { best = t; hit = true; }
                        }
                    }
                    if (hit) {
                        CarInterior::Dial dl;
                        vec3 hp = eye + dir * best;
                        dl.n = normalize(eye - hp);
                        vec3 up = vec3(0, 1, 0) - dl.n * dl.n.y;
                        dl.up = nl::length(up) > 1e-4f ? normalize(up) : vec3(0, 1, 0);
                        dl.right = normalize(cross(dl.up, dl.n));
                        if (dl.right.z < 0) dl.right = dl.right * -1.0f;
                        dl.c = hp + dl.n * 0.004f;
                        buildCluster(m->interior, dl, clampf(m->interior.wheelRadius * 0.62f, 0.09f, 0.13f));
                        std::fprintf(stderr, "car %s: drawn cluster at %.2f %.2f %.2f (%.2f m behind the rim)\n", id.c_str(), hp.x, hp.y, hp.z, best - tMin + 0.04f);
                    }
                }
                m->interior.roofLine = std::min(bmx.y - 0.08f, m->interior.eye.y + 0.3f);
                m->interior.built = true;   // no generated cabin geometry: the model's own seats, dash and wheel show
            }
        }
    }
    // surface fairing: the generated meshes are lumpy (wobbly reflections on what should be smooth panels). Taubin
    // smoothing (shrink-free) over welded vertices irons out the bumps; normals are rebuilt from the faired faces,
    // keeping hard edges (faces more than ~55 degrees apart are not averaged)
    // off by default: the downloaded models are already clean, and fairing melts their panel lines, handles and grilles
    if (!clean && getenv("NL_FAIR")) {
        std::unordered_map<uint64_t, uint32_t> weld;
        std::vector<uint32_t> wid(v.size());
        std::vector<vec3> wp;
        for (size_t i = 0; i < v.size(); i++) {
            vec3 p = v[i].p;
            uint64_t key = (uint64_t(uint32_t(int(std::floor(p.x * 2000.0f)) & 0x1fffff)) << 42) | (uint64_t(uint32_t(int(std::floor(p.y * 2000.0f)) & 0x1fffff)) << 21) | uint64_t(uint32_t(int(std::floor(p.z * 2000.0f)) & 0x1fffff));
            auto it = weld.find(key);
            if (it == weld.end()) { it = weld.emplace(key, uint32_t(wp.size())).first; wp.push_back(p); }
            wid[i] = it->second;
        }
        std::vector<std::vector<uint32_t>> nb(wp.size());
        std::vector<uint32_t> all;
        for (auto& [mt, l] : byMat) all.insert(all.end(), l.begin(), l.end());
        for (size_t k = 0; k + 2 < all.size(); k += 3)
            for (int e = 0; e < 3; e++) {
                uint32_t a = wid[all[k + e]], b = wid[all[k + (e + 1) % 3]];
                if (a == b) continue;
                nb[a].push_back(b); nb[b].push_back(a);
            }
        // boundary / seam vertices (an edge used once) stay put so panel gaps and openings keep their outline
        std::vector<char> pin(wp.size(), 0);
        {
            std::unordered_map<uint64_t, int> edges;
            for (size_t k = 0; k + 2 < all.size(); k += 3)
                for (int e = 0; e < 3; e++) {
                    uint32_t a = wid[all[k + e]], b = wid[all[k + (e + 1) % 3]];
                    if (a > b) std::swap(a, b);
                    edges[(uint64_t(a) << 32) | b]++;
                }
            for (auto& [key, n] : edges) if (n == 1) { pin[key >> 32] = 1; pin[key & 0xffffffffu] = 1; }
        }
        for (auto& n : nb) { std::sort(n.begin(), n.end()); n.erase(std::unique(n.begin(), n.end()), n.end()); }
        std::vector<vec3> tmp(wp.size());
        for (int it = 0; it < 22; it++)
            for (float lam : {0.5f, -0.53f}) {
                for (size_t i = 0; i < wp.size(); i++) {
                    if (nb[i].empty() || pin[i]) { tmp[i] = wp[i]; continue; }
                    vec3 avg;
                    for (uint32_t j : nb[i]) avg = avg + wp[j];
                    avg = avg * (1.0f / float(nb[i].size()));
                    tmp[i] = wp[i] + (avg - wp[i]) * lam;
                }
                wp.swap(tmp);
            }
        for (size_t i = 0; i < v.size(); i++) v[i].p = wp[wid[i]];
        // normals: area-weighted face normals per welded vertex, only from faces close to this corner's own face
        std::vector<vec3> fn(all.size() / 3);
        std::vector<std::vector<uint32_t>> vf(wp.size());
        for (size_t k = 0; k + 2 < all.size(); k += 3) {
            fn[k / 3] = cross(v[all[k + 1]].p - v[all[k]].p, v[all[k + 2]].p - v[all[k]].p);
            for (int e = 0; e < 3; e++) vf[wid[all[k + e]]].push_back(uint32_t(k / 3));
        }
        std::vector<vec3> nn(v.size());
        std::vector<char> done(v.size(), 0);
        for (size_t k = 0; k + 2 < all.size(); k += 3) {
            vec3 f0 = normalize(fn[k / 3] + vec3(1e-12f, 0, 0));
            for (int e = 0; e < 3; e++) {
                uint32_t vi = all[k + e];
                if (done[vi]) continue;
                vec3 sum;
                for (uint32_t f : vf[wid[vi]]) {
                    vec3 g = fn[f];
                    float gl = nl::length(g);
                    if (gl < 1e-12f || dot(g * (1.0f / gl), f0) < 0.57f) continue;
                    sum = sum + g;
                }
                if (nl::length(sum) > 1e-12f) {
                    vec3 nrm = normalize(sum);
                    if (dot(nrm, v[vi].n) < 0) nrm = nrm * -1.0f;   // keep the model's own facing
                    v[vi].n = nrm;
                }
                done[vi] = 1;
            }
        }
    }
    // side mirrors: housings that stand out past the body's flanks above the belt line, in the front half of the cabin
    {
        float cz = (bmx.z + bmn.z) * 0.5f, L = bmx.x - bmn.x;
        float flank = 0;   // widest point of the lower body (wings, doors, wheel arches)
        for (auto& [mt, l] : byMat)
            for (size_t k = 0; k + 2 < l.size(); k += 3) {
                vec3 ce = (v[l[k]].p + v[l[k + 1]].p + v[l[k + 2]].p) * (1.0f / 3.0f);
                if (ce.y > H * 0.22f && ce.y < H * 0.5f) flank = std::max(flank, std::fabs(ce.z - cz));
            }
        std::map<int, std::vector<uint32_t>> mm[2];
        size_t nm[2] = {0, 0};
        vec3 mn[2] = {vec3(1e9f), vec3(1e9f)}, mx[2] = {vec3(-1e9f), vec3(-1e9f)};
        for (auto& [mt, l] : byMat) {
            if (mt == GLASS + 1 || mt == GLASS + 2) continue;
            std::vector<uint32_t> keep;
            keep.reserve(l.size());
            for (size_t k = 0; k + 2 < l.size(); k += 3) {
                const vec3 &a = v[l[k]].p, &b = v[l[k + 1]].p, &c = v[l[k + 2]].p;
                vec3 ce = (a + b + c) * (1.0f / 3.0f);
                float side = ce.z - cz;
                bool in = flank > 0.3f && std::fabs(side) > flank + 0.015f && ce.y > H * 0.5f && ce.y < H * 0.85f &&
                          ce.x > bmn.x + L * 0.4f && ce.x < bmn.x + L * 0.8f;
                if (!in) { keep.push_back(l[k]); keep.push_back(l[k + 1]); keep.push_back(l[k + 2]); continue; }
                int sd = side < 0 ? 0 : 1;
                // the faces that look backwards are the mirror glass itself: its own silvered material
                for (int e = 0; e < 3; e++) { mm[sd][mt].push_back(l[k + e]); mn[sd] = min(mn[sd], v[l[k + e]].p); mx[sd] = max(mx[sd], v[l[k + e]].p); }
                nm[sd]++;
            }
            l.swap(keep);
        }
        for (int sd = 0; sd < 2; sd++) {
            vec3 ext = mx[sd] - mn[sd];
            bool ok = nm[sd] >= 12 && ext.x < 0.6f && ext.y < 0.45f && ext.z < 0.45f;
            if (!ok) { for (auto& [mt, l] : mm[sd]) byMat[mt].insert(byMat[mt].end(), l.begin(), l.end()); continue; }
            vec3 piv = (mn[sd] + mx[sd]) * 0.5f;
            // faces of the housing the region test missed (a triangle of the glass straddling its edge): anything wholly
            // inside the housing's box joins it
            for (auto& [mt, l] : byMat) {
                if (mt == GLASS + 1 || mt == GLASS + 2) continue;
                std::vector<uint32_t> keep;
                keep.reserve(l.size());
                for (size_t k = 0; k + 2 < l.size(); k += 3) {
                    bool inside = true;
                    for (int e = 0; e < 3 && inside; e++) {
                        vec3 q = v[l[k + e]].p;
                        inside = q.x > mn[sd].x - 0.02f && q.x < mx[sd].x + 0.02f && q.y > mn[sd].y - 0.02f && q.y < mx[sd].y + 0.02f &&
                                 q.z > mn[sd].z - 0.02f && q.z < mx[sd].z + 0.02f;
                    }
                    auto& dst = inside ? mm[sd][mt] : keep;
                    dst.push_back(l[k]); dst.push_back(l[k + 1]); dst.push_back(l[k + 2]);
                }
                l.swap(keep);
            }
            // the mirror glass: faces across the car's length in the rear part of the housing (the scans' winding and
            // normals are not reliable, so by position) get their own silvered material
            for (auto& [mt, l] : mm[sd]) {
                if (mt == GLASS + 3) continue;
                std::vector<uint32_t> keep;
                for (size_t k = 0; k + 2 < l.size(); k += 3) {
                    const vec3 &a = v[l[k]].p, &b = v[l[k + 1]].p, &c = v[l[k + 2]].p;
                    vec3 fn = cross(b - a, c - a);
                    float ln = std::sqrt(dot(fn, fn));
                    bool glassFace = ln > 1e-9f && std::fabs(fn.x) / ln > 0.5f && (a.x + b.x + c.x) / 3.0f < piv.x;
                    auto& dst = glassFace ? mm[sd][GLASS + 3] : keep;
                    dst.push_back(l[k]); dst.push_back(l[k + 1]); dst.push_back(l[k + 2]);
                }
                l.swap(keep);
            }
            std::vector<Vertex> mvv;
            std::vector<uint32_t> mi;
            std::unordered_map<uint32_t, uint32_t> remap;
            for (auto& [mt, l] : mm[sd]) {
                uint32_t start = uint32_t(mi.size());
                for (uint32_t id0 : l) {
                    auto it = remap.find(id0);
                    if (it == remap.end()) { Vertex q = v[id0]; q.p = q.p - piv; it = remap.emplace(id0, uint32_t(mvv.size())).first; mvv.push_back(q); }
                    mi.push_back(it->second);
                }
                m->glbMirror[sd].subs.push_back({start, uint32_t(l.size()), mt});
            }
            if (getenv("NL_MIRDBG")) {
                std::fprintf(stderr, "mirror %s sd%d box %.2f %.2f %.2f .. %.2f %.2f %.2f\n", id.c_str(), sd, mn[sd].x, mn[sd].y, mn[sd].z, mx[sd].x, mx[sd].y, mx[sd].z);
                for (auto& [mt, l] : mm[sd]) std::fprintf(stderr, "  mat %d tris %zu\n", mt, l.size() / 3);
            }
            m->glbMirror[sd].upload(mvv, mi);
            m->mirrorAt[sd] = piv;
            m->mirrorHalf[sd] = max(ext * 0.5f, vec3(0.03f));
            m->hasMirror[sd] = true;
        }
        if (nm[0] + nm[1]) std::fprintf(stderr, "car %s mirrors %zu / %zu tris (%s %s)\n", id.c_str(), nm[0], nm[1], m->hasMirror[0] ? "L" : "-", m->hasMirror[1] ? "R" : "-");
    }
    // driver's door (left, -z): the body faces over the front door are split into their own mesh hinged at the
    // A-pillar, so the door can swing open when someone gets in or out
    std::map<int, std::vector<uint32_t>> doorMat;
    if (m->interior.built && !clean) {
        float hipX = m->interior.driverHip.x;
        float dx1 = std::min(hipX + 1.05f, bmx.x - (bmx.x - bmn.x) * 0.3f), dx0 = hipX - 0.42f;
        float dy0 = H * 0.16f, dy1 = m->interior.roofLine;
        float zOut = bmn.z + (bmx.z - bmn.z) * 0.2f;
        size_t moved = 0;
        for (auto& [mt, l] : byMat) {
            if (mt == GLASS + 1 || mt == GLASS + 2) continue;
            std::vector<uint32_t> keep;
            keep.reserve(l.size());
            for (size_t k = 0; k + 2 < l.size(); k += 3) {
                const vec3 &a = v[l[k]].p, &b = v[l[k + 1]].p, &c = v[l[k + 2]].p;
                vec3 ce = (a + b + c) * (1.0f / 3.0f);
                vec3 n = cross(b - a, c - a);
                float nl = nl::length(n);
                bool in = ce.x > dx0 && ce.x < dx1 && ce.y > dy0 && ce.y < dy1 && ce.z < zOut && nl > 1e-9f && n.z / nl < -0.15f;
                auto& dst = in ? doorMat[mt] : keep;
                dst.push_back(l[k]); dst.push_back(l[k + 1]); dst.push_back(l[k + 2]);
                moved += in;
            }
            l.swap(keep);
        }
        if (moved > 30) {
            std::vector<uint32_t> di;
            for (auto& [mt, l] : doorMat) { m->glbDoor.subs.push_back({uint32_t(di.size()), uint32_t(l.size()), mt}); di.insert(di.end(), l.begin(), l.end()); }
            m->glbDoor.upload(v, di);
            m->doorHinge = vec3(dx1, 0, bmn.z + 0.08f);
            m->hasDoor = true;
            std::fprintf(stderr, "car %s door %zu tris\n", id.c_str(), moved);
        } else {   // put them back: no clean door
            for (auto& [mt, l] : doorMat) byMat[mt].insert(byMat[mt].end(), l.begin(), l.end());
        }
    }
    // bonnet and boot lid: upward-facing paint panels ahead of the windscreen / behind the rear window
    {
        float gx0 = 1e9f, gx1 = -1e9f, gy0 = 1e9f;
        for (int gm : {GLASS}) {
            auto it = byMat.find(gm);
            if (it == byMat.end()) continue;
            // the cabin's windows only: headlamp lenses on some models share the glass material, low on the nose
            float yWin = bmn.y + 0.64f * (bmx.y - bmn.y);
            const auto& gl = it->second;
            for (size_t k = 0; k + 2 < gl.size(); k += 3) {
                if ((v[gl[k]].p.y + v[gl[k + 1]].p.y + v[gl[k + 2]].p.y) * (1.0f / 3.0f) < yWin) continue;
                for (int e = 0; e < 3; e++) { const vec3& q = v[gl[k + size_t(e)]].p; gx0 = std::min(gx0, q.x); gx1 = std::max(gx1, q.x); gy0 = std::min(gy0, q.y); }
            }
        }
        float hw = (bmx.z - bmn.z) * 0.5f, zc = (bmx.z + bmn.z) * 0.5f;
        bool bed = id.find("pickup") != std::string::npos;   // an open bed has no boot lid
        if (gx1 > gx0) for (int end = 0; end < 2; end++) {
            if (end == 1 && bed) continue;
            std::map<int, std::vector<uint32_t>> lid;
            size_t moved = 0;
            float lx0 = 1e9f, lx1 = -1e9f, ly1 = -1e9f;
            for (auto& [mt, l] : byMat) {
                // paint only: lamps, grilles and badges stay on the body. Some models keep almost nothing in the paint
                // slot (the pickup's panels are its 'aluminium' material): then every panel material but glass and lamps
                if (mt != 0) {
                    auto p0 = byMat.find(0);
                    bool thinPaint = p0 == byMat.end() || p0->second.size() < 900;
                    if (!thinPaint || mt == GLASS) continue;
                    const std::string& mn = size_t(mt) < G.materials.size() ? G.materials[size_t(mt)].name : std::string();
                    if (mn.rfind("nl_", 0) == 0) continue;   // glass, head and tail lamps, steering wheel
                }
                std::vector<uint32_t> keep;
                keep.reserve(l.size());
                // the lid's outline: a box in plan (x along the car, z across). Panels that cross it are cut along
                // its edges, so the opening and the lid get straight, clean edges instead of a saw of whole triangles
                float xa = end == 0 ? gx1 + 0.03f : bmn.x + 0.14f, xb = end == 0 ? bmx.x - 0.16f : gx0 - 0.03f;
                float za = zc - hw * 0.74f, zb = zc + hw * 0.74f;
                // half-planes: inside when d >= 0
                auto dist = [&](int pl, const vec3& q) { return pl == 0 ? q.x - xa : pl == 1 ? xb - q.x : pl == 2 ? q.z - za : zb - q.z; };
                auto lerpV = [](const Vertex& A, const Vertex& B, float t) {
                    Vertex o;
                    o.p = A.p + (B.p - A.p) * t; o.n = normalize(A.n + (B.n - A.n) * t);
                    o.uv = A.uv + (B.uv - A.uv) * t; o.c = A.c + (B.c - A.c) * t;
                    return o;
                };
                auto clip = [&](const std::vector<Vertex>& P, int pl, bool keepInside) {
                    std::vector<Vertex> o;
                    for (size_t q = 0; q < P.size(); q++) {
                        const Vertex& A = P[q]; const Vertex& B = P[(q + 1) % P.size()];
                        float da = dist(pl, A.p), db = dist(pl, B.p);
                        if (!keepInside) { da = -da; db = -db; }
                        if (da >= 0) o.push_back(A);
                        if ((da >= 0) != (db >= 0)) o.push_back(lerpV(A, B, da / (da - db)));
                    }
                    return o;
                };
                auto emit = [&](const std::vector<Vertex>& P, std::vector<uint32_t>& dst) {
                    if (P.size() < 3) return;
                    uint32_t b0 = uint32_t(v.size());
                    for (auto& q : P) v.push_back(q);
                    for (uint32_t q = 1; q + 1 < P.size(); q++) { dst.push_back(b0); dst.push_back(b0 + q); dst.push_back(b0 + q + 1); }
                };
                for (size_t k = 0; k + 2 < l.size(); k += 3) {
                    vec3 a = v[l[k]].p, b = v[l[k + 1]].p, c = v[l[k + 2]].p;
                    vec3 ce = (a + b + c) * (1.0f / 3.0f);
                    vec3 n = cross(b - a, c - a);
                    float nl = nl::length(n);
                    bool cand = ce.y > gy0 - 0.3f && nl > 1e-9f && std::fabs(n.y) / nl > 0.62f;
                    int inside = 0, outside = 0;
                    for (const vec3* q : {&a, &b, &c}) {
                        bool ins = true;
                        for (int pl = 0; pl < 4; pl++) ins = ins && dist(pl, *q) >= 0;
                        inside += ins;
                        bool out = false;
                        for (int pl = 0; pl < 4; pl++) out = out || dist(pl, *q) < 0;
                        outside += out;
                    }
                    auto& lidL = lid[mt];
                    if (!cand || inside == 0) {
                        // no corner inside: still cut it if it spans the box (a long sliver across the bonnet)
                        bool overlap = cand && std::max({a.x, b.x, c.x}) > xa && std::min({a.x, b.x, c.x}) < xb && std::max({a.z, b.z, c.z}) > za && std::min({a.z, b.z, c.z}) < zb;
                        if (!overlap) { keep.push_back(l[k]); keep.push_back(l[k + 1]); keep.push_back(l[k + 2]); continue; }
                    }
                    if (inside == 3) {
                        lidL.push_back(l[k]); lidL.push_back(l[k + 1]); lidL.push_back(l[k + 2]);
                    } else {
                        std::vector<Vertex> P = {v[l[k]], v[l[k + 1]], v[l[k + 2]]};
                        for (int pl = 0; pl < 4 && P.size() >= 3; pl++) {
                            emit(clip(P, pl, false), keep);   // the part beyond this edge stays on the body
                            P = clip(P, pl, true);
                        }
                        if (P.size() < 3) continue;
                        emit(P, lidL);
                    }
                    moved++; lx0 = std::min(lx0, std::max(ce.x, xa)); lx1 = std::max(lx1, std::min(ce.x, xb)); ly1 = std::max(ly1, ce.y);
                }
                l.swap(keep);
            }
            if (moved > 40 && lx1 - lx0 > 0.35f) {
                {   // the opening's real extent: the lid's vertices (centroids of long triangles sit well inside its edges)
                    float vx0 = 1e9f, vx1 = -1e9f;
                    for (auto& [mt, l] : lid) for (uint32_t k : l) { vx0 = std::min(vx0, v[k].p.x); vx1 = std::max(vx1, v[k].p.x); }
                    if (vx0 < vx1) { lx0 = std::max(vx0, end == 0 ? gx1 - 0.05f : bmn.x); lx1 = std::min(vx1, end == 0 ? bmx.x : gx0 + 0.05f); }
                }
                Mesh& M = end == 0 ? m->glbHood : m->glbBoot;
                std::vector<uint32_t> li;
                for (auto& [mt, l] : lid) { M.subs.push_back({uint32_t(li.size()), uint32_t(l.size()), mt}); li.insert(li.end(), l.begin(), l.end()); }
                M.upload(v, li);
                for (auto& [mt, l] : lid) if (mt != 0) m->lidMatIds.push_back(mt);   // seen from below when up: two-sided (below)
                // the bonnet hinges at the scuttle (its rear edge), the boot lid at the rear window (its front edge)
                if (end == 0) { m->hoodHinge = vec3(lx0, ly1, zc); m->hasHood = true; }
                else { m->bootHinge = vec3(lx1, ly1, zc); m->hasBoot = true; }
                // what is under it: an engine bay (block, cam cover, battery, reservoirs, strut towers) or a carpeted floor
                std::vector<Vertex> bv; std::vector<uint32_t> bi;
                // kept well inside the panels (the wings and bumper taper towards the ends)
                float x0 = lx0 + 0.06f, x1 = lx1 - 0.08f, depth = 0.3f, yTop = gy0 - 0.16f, bw = hw * (end == 0 ? 0.68f : 0.56f);   // the bay fills the bonnet's opening
                // the engine bay goes down to the subframe (about the axle line); the boot floor stays shallow
                if (end == 0) depth = std::clamp(yTop - std::max(m->wheelAt[0].y * 0.8f, m->wheelAt[0].y + 0.06f - 0.12f * (m->wheelAt[0].y < 0.38f)), 0.3f, 0.75f);
                std::fprintf(stderr, "bay %s end%d x0 %.2f x1 %.2f yTop %.2f depth %.2f bw %.2f hw %.2f wheelY %.2f ly1 %.2f\n", id.c_str(), end, x0, x1, yTop, depth, bw, hw, m->wheelAt[0].y, ly1);
                if (end == 0) {
                    // some models are closed shells: panels inside the bay (under the bonnet) would hide the engine.
                    // Nothing in there is seen with the bonnet shut, so the bay's volume is cleared
                    size_t cleared = 0;
                    // the bay's volume: a box in x (along), z (across) and above the tub floor. Panels inside it go;
                    // big panels that only cross it (a deck spanning the whole nose) are cut along the box's faces
                    float bx0 = x0 + 0.02f, bx1 = x1 - 0.02f, bz0 = zc - hw * 0.7f, bz1 = zc + hw * 0.7f, by0 = yTop - depth + 0.02f;
                    auto bd = [&](int pl, const vec3& q) {
                        return pl == 0 ? q.x - bx0 : pl == 1 ? bx1 - q.x : pl == 2 ? q.z - bz0 : pl == 3 ? bz1 - q.z : q.y - by0;
                    };
                    auto lerpB = [](const Vertex& A, const Vertex& B, float t) {
                        Vertex o;
                        o.p = A.p + (B.p - A.p) * t; o.n = normalize(A.n + (B.n - A.n) * t);
                        o.uv = A.uv + (B.uv - A.uv) * t; o.c = A.c + (B.c - A.c) * t;
                        return o;
                    };
                    auto clipB = [&](const std::vector<Vertex>& P, int pl, bool keepInside) {
                        std::vector<Vertex> o;
                        for (size_t q = 0; q < P.size(); q++) {
                            const Vertex& A = P[q]; const Vertex& B = P[(q + 1) % P.size()];
                            float da = bd(pl, A.p), db = bd(pl, B.p);
                            if (!keepInside) { da = -da; db = -db; }
                            if (da >= 0) o.push_back(A);
                            if ((da >= 0) != (db >= 0)) o.push_back(lerpB(A, B, da / (da - db)));
                        }
                        return o;
                    };
                    for (auto& [mt, l] : byMat) {
                        if (mt == GLASS) continue;
                        std::vector<uint32_t> keep;
                        keep.reserve(l.size());
                        for (size_t k = 0; k + 2 < l.size(); k += 3) {
                            const vec3 &a = v[l[k]].p, &b = v[l[k + 1]].p, &c = v[l[k + 2]].p;
                            int ins = 0; bool touches = true;
                            for (const vec3* q : {&a, &b, &c}) { bool in = true; for (int pl = 0; pl < 5; pl++) in = in && bd(pl, *q) >= 0; ins += in; }
                            for (int pl = 0; pl < 5 && touches; pl++) touches = std::max({bd(pl, a), bd(pl, b), bd(pl, c)}) > 0;
                            if (ins == 3) { cleared++; continue; }
                            if (!touches) { keep.push_back(l[k]); keep.push_back(l[k + 1]); keep.push_back(l[k + 2]); continue; }
                            // crosses the box: keep only what lies outside it
                            std::vector<Vertex> P = {v[l[k]], v[l[k + 1]], v[l[k + 2]]};
                            bool cut = false;
                            for (int pl = 0; pl < 5 && P.size() >= 3; pl++) {
                                std::vector<Vertex> out = clipB(P, pl, false);
                                if (out.size() >= 3) {
                                    uint32_t b0 = uint32_t(v.size());
                                    for (auto& q : out) v.push_back(q);
                                    for (uint32_t q = 1; q + 1 < out.size(); q++) { keep.push_back(b0); keep.push_back(b0 + q); keep.push_back(b0 + q + 1); }
                                }
                                P = clipB(P, pl, true);
                                cut = true;
                            }
                            if (cut) cleared++;
                        }
                        l.swap(keep);
                    }
                    if (cleared) std::fprintf(stderr, "car %s: %zu tris cleared from the engine bay\n", id.c_str(), cleared);
                }
                float cx = (x0 + x1) * 0.5f, len = (x1 - x0) * 0.5f;
                // how high the opening's edges are (the lowest point of the lid along each edge): the walls go up to
                // just under them, so no gap shows the road or the inside of the body when the lid is up
                float eSide = 1e9f, eBack = 1e9f, eFront = 1e9f;
                for (auto& [mt, l] : lid)
                    for (uint32_t k : l) {
                        const vec3& q = v[k].p;
                        if (std::fabs(q.z - zc) > hw * 0.62f) eSide = std::min(eSide, q.y);
                        if (q.x < lx0 + 0.12f) eBack = std::min(eBack, q.y);
                        if (q.x > lx1 - 0.12f) eFront = std::min(eFront, q.y);
                    }
                auto wallTop = [&](float e) { return e < 1e8f ? std::max(yTop, e - 0.015f) : yTop; };
                float ySide = wallTop(eSide), yBack = wallTop(eBack), yFront = wallTop(eFront);
                float bwOpen = hw * 0.73f;
                addBox(bv, bi, vec3(cx, yTop - depth, zc), vec3(len, 0.02f, bw));               // tub floor
                for (float sd : {-1.0f, 1.0f}) {
                    float yB = yTop - depth;
                    addBox(bv, bi, vec3(cx, (yB + ySide) * 0.5f, zc + sd * bw), vec3(len, (ySide - yB) * 0.5f, 0.02f));   // inner wings
                    // the wing tops: a ledge from the inner wing out to the edge of the opening, just under it
                    if (bwOpen > bw + 0.01f) addBox(bv, bi, vec3(cx, ySide, zc + sd * (bw + bwOpen) * 0.5f), vec3(len, 0.012f, (bwOpen - bw) * 0.5f));
                }
                addBox(bv, bi, vec3(x0, (yTop - depth + yBack) * 0.5f, zc), vec3(0.02f, (yBack - (yTop - depth)) * 0.5f, bwOpen));    // bulkhead
                addBox(bv, bi, vec3(x1, (yTop - depth + yFront) * 0.5f, zc), vec3(0.02f, (yFront - (yTop - depth)) * 0.5f, bw));  // radiator panel (the nose narrows: no wider than the tub)
                // scuttle: from the bulkhead back to where the lid starts (under the windscreen wipers)
                if (end == 0 && x0 > lx0 - 0.1f) addBox(bv, bi, vec3((x0 + lx0 - 0.06f) * 0.5f, yBack, zc), vec3((x0 - lx0 + 0.06f) * 0.5f + 0.02f, 0.012f, bwOpen));
                if (end == 1 && x1 < lx1 + 0.1f) addBox(bv, bi, vec3((x1 + lx1 + 0.06f) * 0.5f, yFront, zc), vec3((lx1 + 0.06f - x1) * 0.5f + 0.02f, 0.012f, bwOpen));
                if (end == 0) {
                    // the engine: a real model by car, the workshop's intake and intercooler from the turbo six's kit
                    m->engineName = engineFor(id);
                    std::vector<Vertex> ev; std::vector<uint32_t> ei;
                    m->engineMesh.subs.clear(); m->engStage.clear(); m->engMats.clear();
                    const EngineKit& kit = engineKit(m->engineName);
                    float ex1 = x1 - 0.11f, ebw = bw * 0.74f;   // in front: the radiator; at the sides: battery, reservoirs, towers
                    // real lengths of the block with its accessories (m): straight six, big V8 diesel, flat six
                    float realLen = m->engineName == "v8diesel" ? 1.05f : m->engineName == "boxer6" ? 0.78f : 0.88f;
                    float ex0 = x0 - std::clamp(realLen - (ex1 - x0), 0.0f, 0.3f);   // a bay shorter than the engine: its back runs under the cowl
                    fitEngine(kit, realLen, ex0, ex1, yTop - depth, yTop, zc, ebw, 0, 2, ev, ei, m->engineMesh.subs, m->engStage, m->engMats);
                    if (m->engineName != "i6turbo")
                        fitEngine(engineKit("i6turbo"), 0.88f * std::min(1.0f, (ex1 - x0) * 0.97f / 0.88f), x0, ex1, yTop - depth, yTop, zc, ebw, 1, 2, ev, ei, m->engineMesh.subs, m->engStage, m->engMats);
                    {   // the rest of the bay round it
                        MeshBuilder metal, plastic;
                        buildBayDressing(metal, plastic, x0, x1, yTop - depth, yTop, zc, bw);
                        static Material dMetal, dPlastic;
                        dMetal.metallic = 0.8f; dMetal.roughness = 0.4f; dMetal.specular = 0.7f; dMetal.twoSided = true;
                        dPlastic.metallic = 0.0f; dPlastic.roughness = 0.55f; dPlastic.specular = 0.45f; dPlastic.twoSided = true;
                        int m0 = int(m->engMats.size());
                        m->engMats.push_back(dMetal); m->engMats.push_back(dPlastic);
                        for (int q = 0; q < 2; q++) {
                            MeshBuilder& b = q ? plastic : metal;
                            uint32_t b0 = uint32_t(ev.size()), first = uint32_t(ei.size());
                            for (auto& vx : b.v) ev.push_back(vx);
                            for (auto k2 : b.idx) ei.push_back(b0 + k2);
                            m->engineMesh.subs.push_back({first, uint32_t(ei.size()) - first, m0 + q});
                            m->engStage.push_back(0);
                        }
                    }
                    if (!ei.empty()) m->engineMesh.upload(ev, ei);
                }
                m->bayMesh.subs.clear();
                // the two ends share one mesh: append
                static std::vector<Vertex> accV; static std::vector<uint32_t> accI; static CarModel* accFor = nullptr;
                if (accFor != m) { accV.clear(); accI.clear(); accFor = m; }
                uint32_t base = uint32_t(accV.size());
                for (auto& q : bv) accV.push_back(q);
                for (auto k : bi) accI.push_back(base + k);
                m->bayMesh.subs.push_back({0, uint32_t(accI.size()), 0});
                m->bayMesh.upload(accV, accI);
                std::fprintf(stderr, "car %s %s %zu tris\n", id.c_str(), end == 0 ? "bonnet" : "boot", moved);
                if (getenv("NL_LIDDUMP")) for (auto& [mt, l] : lid) {
                    float y0_ = 1e9f, y1_ = -1e9f, z0_ = 1e9f, z1_ = -1e9f, xx0 = 1e9f, xx1 = -1e9f;
                    for (uint32_t k : l) { y0_ = std::min(y0_, v[k].p.y); y1_ = std::max(y1_, v[k].p.y); z0_ = std::min(z0_, v[k].p.z); z1_ = std::max(z1_, v[k].p.z); xx0 = std::min(xx0, v[k].p.x); xx1 = std::max(xx1, v[k].p.x); }
                    std::fprintf(stderr, "  lid mat %d %s: %zu tris x %.2f..%.2f y %.2f..%.2f z %.2f..%.2f\n", mt, size_t(mt) < G.materials.size() ? G.materials[size_t(mt)].name.c_str() : "?", l.size() / 3, xx0, xx1, y0_, y1_, z0_, z1_);
                }
            } else {
                for (auto& [mt, l] : lid) byMat[mt].insert(byMat[mt].end(), l.begin(), l.end());
            }
        }
    }
    std::vector<uint32_t> idx;
    for (auto& [mt, l] : byMat) { m->glbBody.subs.push_back({uint32_t(idx.size()), uint32_t(l.size()), mt}); idx.insert(idx.end(), l.begin(), l.end()); }
    m->glbBody.upload(v, idx);
    m->glbV = v;
    m->glbI = idx;
    if (byMat.count(GLASS)) {   // texture density on the windows (for the crack pattern's scale)
        double ua = 0, wa = 0;
        auto& gl = byMat[GLASS];
        for (size_t k = 0; k + 2 < gl.size(); k += 3) {
            const Vertex &a = v[gl[k]], &b = v[gl[k + 1]], &c = v[gl[k + 2]];
            wa += nl::length(cross(b.p - a.p, c.p - a.p));
            vec2 e1 = b.uv - a.uv, e2 = c.uv - a.uv;
            ua += std::fabs(e1.x * e2.y - e1.y * e2.x);
        }
        if (wa > 1e-6) m->glassUvPerM = float(std::sqrt(ua / wa));
    }
    // paint mask: texels of the model's own body colour become an even grey shade (alpha = 1), so each car can
    // wear a clean factory paint; trim, lamps, grilles, tyres and badges keep their texture (alpha = 0)
    Texture* paintAlbedo = nullptr;
    bool livery = id.rfind("taxi", 0) == 0 || id.rfind("police", 0) == 0 || id == "ambulance";
    if (!clean && !livery && !G.albedoPixels.empty()) {
        // reference colour: median of texels under door / wing faces at mid height
        std::vector<float> rs, gs, bs;
        std::vector<std::pair<int, int>> sampleXY;   // texels under the door / wing faces (the paint test's check)
        for (auto& pt : G.parts) {
            if (pt.material != 0 || pt.node.rfind("wheel_", 0) == 0) continue;
            for (size_t k = 0; k + 2 < pt.idx.size(); k += 3) {
                const Vertex &a = pt.verts[pt.idx[k]], &b = pt.verts[pt.idx[k + 1]], &c = pt.verts[pt.idx[k + 2]];
                float cy = (a.p.y + b.p.y + c.p.y) / 3.0f - y0;
                vec3 n = normalize(cross(b.p - a.p, c.p - a.p));
                if (cy < H * 0.3f || cy > H * 0.6f || std::fabs(n.y) > 0.5f) continue;
                vec2 uv = (a.uv + b.uv + c.uv) * (1.0f / 3.0f);
                float u = uv.x - std::floor(uv.x), w = uv.y - std::floor(uv.y);
                int x = std::min(G.albedoW - 1, int(u * G.albedoW)), y = std::min(G.albedoH - 1, int(w * G.albedoH));
                const uint8_t* q = &G.albedoPixels[(size_t(y) * G.albedoW + x) * 4];
                rs.push_back(q[0]); gs.push_back(q[1]); bs.push_back(q[2]);
                sampleXY.push_back({x, y});
            }
        }
        if (rs.size() > 20) {
            auto med = [](std::vector<float>& v) { std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
            float R0 = med(rs), G0 = med(gs), B0 = med(bs);
            float L0 = std::max(8.0f, 0.299f * R0 + 0.587f * G0 + 0.114f * B0);
            float cr0 = R0 / L0, cg0 = G0 / L0, cb0 = B0 / L0;
            // hue as chromaticity (rgb / sum): stays put as a saturated paint goes from shade to highlight
            float S0 = std::max(1.0f, R0 + G0 + B0), hr0 = R0 / S0, hg0 = G0 / S0, hb0 = B0 / S0;
            float sat0 = std::fabs(hr0 - 1.0f / 3) + std::fabs(hg0 - 1.0f / 3) + std::fabs(hb0 - 1.0f / 3);
            std::vector<uint8_t> px = G.albedoPixels;
            // pass 1: paint likelihood per texel; pass 2: a 5x5 vote cleans speckles (no blotchy paint), then colour
            const int AW = G.albedoW, AH = G.albedoH;
            std::vector<float> km(size_t(AW) * AH), kc(km.size());
            for (size_t i = 0; i < km.size(); i++) {
                float r = px[i * 4], g = px[i * 4 + 1], b = px[i * 4 + 2];
                float L = std::max(1.0f, 0.299f * r + 0.587f * g + 0.114f * b);
                float chroma = std::fabs(r / L - cr0) + std::fabs(g / L - cg0) + std::fabs(b / L - cb0);
                if (sat0 > 0.12f) {   // coloured paint (red, yellow, blue): compare hue, scaled to the same range
                    float S = std::max(1.0f, r + g + b);
                    chroma = (std::fabs(r / S - hr0) + std::fabs(g / S - hg0) + std::fabs(b / S - hb0)) * 2.4f;
                }
                // dark paints (black, graphite): the scan's colour ratios are noisy near black, so the hue test widens and
                // the absolute floor follows the paint's own brightness
                float cw = L0 < 50.0f ? 0.35f : 0.0f;
                float lo = std::min(22.0f, L0 * (L0 < 50.0f ? 0.12f : 0.35f)), hi = std::min(40.0f, L0 * (L0 < 50.0f ? 0.3f : 0.7f));
                km[i] = (1.0f - smoothstep(0.22f + cw, 0.45f + cw * 1.6f, chroma)) * smoothstep(0.18f, 0.32f, L / L0) * smoothstep(lo, hi, L);
            }
            // badges and emblems: small islands inside painted panels are painted over (a wide box vote via a summed-area
            // table); big parts (lamps, grilles, windows, tyres) are far wider than the vote and keep their texture
            {
                std::vector<double> sat(size_t(AW + 1) * (AH + 1), 0.0);
                for (int y = 0; y < AH; y++) {
                    double row = 0;
                    for (int x = 0; x < AW; x++) { row += km[size_t(y) * AW + x] > 0.5f ? 1.0 : 0.0; sat[size_t(y + 1) * (AW + 1) + x + 1] = sat[size_t(y) * (AW + 1) + x + 1] + row; }
                }
                int R = std::max(3, AW / (L0 < 50.0f ? 60 : 90));
                std::vector<float> fill(km.size());
                for (int y = 0; y < AH; y++)
                    for (int x = 0; x < AW; x++) {
                        int x0 = std::max(0, x - R), x1 = std::min(AW, x + R + 1), y0_ = std::max(0, y - R), y1 = std::min(AH, y + R + 1);
                        double s = sat[size_t(y1) * (AW + 1) + x1] - sat[size_t(y0_) * (AW + 1) + x1] - sat[size_t(y1) * (AW + 1) + x0] + sat[size_t(y0_) * (AW + 1) + x0];
                        fill[size_t(y) * AW + x] = float(s / double((x1 - x0) * (y1 - y0_)));
                    }
                const float f0 = L0 < 50.0f ? 0.55f : 0.72f;
                for (size_t i = 0; i < km.size(); i++) km[i] = std::max(km[i], smoothstep(f0, f0 + 0.14f, fill[i]));
                double cov = 0; for (float k : km) cov += k;
                std::fprintf(stderr, "car %s paint L0 %.0f mask %.0f%%\n", id.c_str(), L0, 100.0 * cov / double(km.size()));
            }
            for (int y = 0; y < AH; y++)
                for (int x = 0; x < AW; x++) {
                    float sum = 0; int n = 0;
                    for (int dy = -2; dy <= 2; dy++)
                        for (int dx = -2; dx <= 2; dx++) {
                            int xx = x + dx, yy = y + dy;
                            if (xx < 0 || yy < 0 || xx >= AW || yy >= AH) continue;
                            sum += km[size_t(yy) * AW + xx]; n++;
                        }
                    kc[size_t(y) * AW + x] = smoothstep(0.3f, 0.6f, sum / float(n));
                }
            for (size_t i = 0; i < px.size(); i += 4) {
                float r = px[i], g = px[i + 1], b = px[i + 2];
                float L = std::max(1.0f, 0.299f * r + 0.587f * g + 0.114f * b);
                float ratio = L / L0;
                float chroma = std::fabs(r / L - cr0) + std::fabs(g / L - cg0) + std::fabs(b / L - cb0);
                // one full colour: every texel near the body hue is paint (its baked highlights and shadows too); only clearly
                // different parts stay (black trim and grilles, chrome, lamps, badges)
                (void)chroma;
                float k = kc[i / 4];
                // shade: a softened version of the scan's light and dark (keeps panel lines and creases readable)
                float sh = 0.84f * std::sqrt(clampf(ratio, 0.9f, 1.0f));   // even factory paint (only deep creases stay a touch darker)
                uint8_t gv = uint8_t(clampf(sh * 255.0f, 0, 255));
                px[i] = uint8_t(lerpf(r, gv, k)); px[i + 1] = uint8_t(lerpf(g, gv, k)); px[i + 2] = uint8_t(lerpf(b, gv, k));
                px[i + 3] = uint8_t(k * 255.0f);
            }
            // only repaint when the mask really covers the panels: a partial mask leaves the factory colour showing
            // through in patches (camouflage look); such a model keeps its own clean factory paint instead
            size_t hitN = 0;
            for (auto& [sx, sy] : sampleXY) hitN += kc[size_t(sy) * AW + sx] > 0.5f;
            float panelCov = sampleXY.empty() ? 0.0f : float(hitN) / float(sampleXY.size());
            std::fprintf(stderr, "car %s panels painted %.0f%%%s\n", id.c_str(), panelCov * 100.0f, panelCov < 0.9f ? " -> factory colour" : "");
            if (panelCov >= 0.9f) paintAlbedo = TextureCache::fromPixels("vehicles/" + id + "#paint", G.albedoW, G.albedoH, px.data(), true);
        }
    }
    for (auto& g : G.materials) {
        Material mt;
        mt.albedo = g.albedo; mt.normal = g.normal; mt.rough = g.rough; mt.metalMap = g.metal; mt.emissive = g.emissive;
        mt.tint = vec3(g.baseColor.x, g.baseColor.y, g.baseColor.z);
        mt.roughness = g.roughness; mt.metallic = g.metal ? g.metallic : std::min(g.metallic, 0.6f);
        mt.specular = 0.6f; mt.twoSided = g.doubleSided; mt.alphaTest = g.mask;
        if (g.emissive) mt.emission = 1.0f;
        if (g.name.find("aluminum") != std::string::npos || g.name.find("alumin") != std::string::npos) {
            // alloy rims are silver-lacquered: bright grey with a clear sheen, not a bare mirror of the brown road
            mt.metallic = 0.25f; mt.roughness = 0.28f; mt.specular = 0.8f; mt.tint = vec3(0.6f, 0.61f, 0.62f);
        }
        if (g.name == "roch_wheel") {
            // the Ontario's steel wheels are drawn in tan on its atlas and exported strongly metallic: gold-plated in
            // the sun. Silver wheel paint instead (the tan pulled to neutral grey), with a lacquer sheen
            mt.tint = vec3(0.68f, 0.94f, 1.4f); mt.metallic = 0.2f; mt.metalMap = nullptr; mt.roughness = 0.35f; mt.specular = 0.7f;
        }
        m->glbMats.push_back(mt);
    }
    if (m->glbMats.empty()) m->glbMats.push_back(Material());
    for (int mt : m->lidMatIds) if (size_t(mt) < m->glbMats.size()) m->glbMats[size_t(mt)].twoSided = true;
    Material glass;    // tinted, mirror-smooth window glass
    glass.tint = vec3(0.03f, 0.036f, 0.04f); glass.roughness = 0.05f; glass.metallic = 0.0f; glass.specular = 1.0f; glass.shading = Shading::CarPaint;
    m->glbMats.push_back(glass);
    m->glbMats.push_back(m->glbMats[0]);   // head lamps (per-car copy with emission in Vehicle)
    m->glbMats.push_back(m->glbMats[0]);   // tail lamps
    {   // GLASS + 3: wing-mirror glass, silvered (it shows the bright sky behind more than the road: kept mid-grey)
        Material mg;
        mg.tint = lin(vec3(0.42f, 0.45f, 0.48f)); mg.roughness = 0.04f; mg.metallic = 1.0f; mg.specular = 1.0f;
        m->glbMats.push_back(mg);
    }
    if (clean) {   // the model's own lamp and glass materials (first of each role)
        for (size_t i = 0; i < G.materials.size(); i++) {
            int r = roleOf(int(i));
            if (r == GLASS + 1 && m->glbMats[size_t(GLASS + 1)].albedo == m->glbMats[0].albedo) m->glbMats[size_t(GLASS + 1)] = m->glbMats[i];
            if (r == GLASS + 2 && m->glbMats[size_t(GLASS + 2)].albedo == m->glbMats[0].albedo) m->glbMats[size_t(GLASS + 2)] = m->glbMats[i];
        }
    }
    m->glassSub = GLASS; m->lightSub = GLASS + 1; m->tailSub = GLASS + 2;
    // body paint: a glossier clear-coat look than the scanned atlas suggests
    m->glbMats[0].roughness *= 0.85f; m->glbMats[0].specular = 0.6f; m->glbMats[0].shading = Shading::CarPaint; m->glbMats[0].patch = 1.0f;
    m->glbMats[GLASS].patch = 1.0f;
    // tyres and rims: the original atlas with plain PBR (no clear coat, no repaint): black rubber, bright alloy
    m->wheelMat = m->glbMats[0];
    m->wheelMat.shading = Shading::Standard;
    m->wheelMat.patch = 0.0f;
    m->wheelMat.specular = 0.45f;
    m->wheelMat.roughness = 0.75f;
    // paint is a smooth clear coat: the scanned normal map's noise is toned down
    m->glbMats[0].normalScale = 0.0f;
    if (clean && !G.materials[0].albedo) {
        // plain colour paint: an even grey that every car colour can be laid over
        static const uint8_t grey[16 * 4] = {
#define NLG 214, 214, 214, 255
            NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG, NLG
#undef NLG
        };
        m->glbMats[0].albedo = TextureCache::fromPixels("vehicles/#cleanpaint", 4, 4, grey, true);
        m->glbMats[0].tint = vec3(1.0f);
        m->glbMats[0].paint = vec4(0.5f, 0.5f, 0.5f, 0.0f);
        m->paintable = true;
    }
    if (m->glassClear) { m->glbMats[GLASS].opacity = 0.6f; m->glbMats[GLASS].twoSided = true; m->glbMats[0].twoSided = true; }
    if (m->interior.built) for (auto& mt : m->glbMats) if (mt.opacity >= 1.0f) mt.twoSided = true;   // trim seen from inside
    if (paintAlbedo) { m->glbMats[0].albedo = paintAlbedo; m->glbMats[0].paint = vec4(0.5f, 0.5f, 0.5f, 0.0f); m->paintable = true; }
    m->length = bmx.x - bmn.x; m->width = bmx.z - bmn.z; m->height = bmx.y - bmn.y;
    m->noseX = bmx.x; m->tailX = bmn.x;
    if (wheelsFound == 4) {
        m->wheelR = rSum / 4;
        m->wheelbase = (m->wheelAt[0].x + m->wheelAt[1].x - m->wheelAt[2].x - m->wheelAt[3].x) * 0.5f;
        m->track = (m->wheelAt[1].z - m->wheelAt[0].z + m->wheelAt[3].z - m->wheelAt[2].z) * 0.5f;
    } else {
        cache[id].reset();          // wheels baked into the body: not drivable, use another model
        return nullptr;
    }
    { int nl = 0, nt = 0, ng = 0; for (auto& sm : m->glbBody.subs) { if (sm.material == m->lightSub) nl = sm.count / 3; if (sm.material == m->tailSub) nt = sm.count / 3; if (sm.material == m->glassSub) ng = sm.count / 3; }
      std::fprintf(stderr, "car %s lamps %d tail %d glass %d\n", id.c_str(), nl, nt, ng); }
    // exhaust system: a muffler behind the rear axle, a pipe forward along the floor, one tail pipe (two on sports
    // cars and big engines) ending in a chrome tip just under the rear bumper
    {
        MeshBuilder chrome, steel;
        auto tube = [](MeshBuilder& b, vec3 a, vec3 c, float r, int seg, bool open) {
            vec3 ax = normalize(c - a);
            vec3 u = std::fabs(ax.y) < 0.9f ? normalize(cross(ax, vec3(0, 1, 0))) : vec3(1, 0, 0);
            vec3 w = cross(ax, u);
            uint32_t base = uint32_t(b.v.size());
            for (int i = 0; i <= seg; i++) {
                float t = 6.2831853f * float(i) / float(seg);
                vec3 n = u * std::cos(t) + w * std::sin(t);
                b.add(a + n * r, n, vec2(float(i) / seg, 0));
                b.add(c + n * r, n, vec2(float(i) / seg, 1));
            }
            for (int i = 0; i < seg; i++) {
                uint32_t k = base + uint32_t(i) * 2;
                b.tri(k, k + 1, k + 3, u * std::cos(6.2831853f * (i + 0.5f) / seg) + w * std::sin(6.2831853f * (i + 0.5f) / seg));
                b.tri(k, k + 3, k + 2, u * std::cos(6.2831853f * (i + 0.5f) / seg) + w * std::sin(6.2831853f * (i + 0.5f) / seg));
            }
            if (open) {   // the pipe's sooty inside, seen down the tip
                uint32_t ib = uint32_t(b.v.size());
                vec4 keep = b.color; b.color = vec4(0.05f, 0.045f, 0.04f, 1);
                for (int i = 0; i <= seg; i++) {
                    float t = 6.2831853f * float(i) / float(seg);
                    vec3 n = u * std::cos(t) + w * std::sin(t);
                    b.add(a + n * (r * 0.86f), n * -1.0f, vec2(0, 0));
                    b.add(c + n * (r * 0.86f), n * -1.0f, vec2(0, 1));
                }
                for (int i = 0; i < seg; i++) {
                    uint32_t k = ib + uint32_t(i) * 2;
                    vec3 inward = (u * std::cos(6.2831853f * (i + 0.5f) / seg) + w * std::sin(6.2831853f * (i + 0.5f) / seg)) * -1.0f;
                    b.tri(k, k + 1, k + 3, inward); b.tri(k, k + 3, k + 2, inward);
                }
                // the lip: a ring joining the outer and inner walls at the open end
                for (int i = 0; i < seg; i++) {
                    uint32_t o0 = base + uint32_t(i) * 2, o1 = o0 + 2, i0 = ib + uint32_t(i) * 2, i1 = i0 + 2;
                    b.tri(o0, o1, i1, ax * -1.0f); b.tri(o0, i1, i0, ax * -1.0f);
                }
                b.color = keep;
            }
        };
        bool twin = id.find("coupe") != std::string::npos || id.find("naran") != std::string::npos || id.find("goblin") != std::string::npos ||
                    id.find("lux") != std::string::npos || t == CarType::Sports;
        float rearX = (m->wheelAt[2].x + m->wheelAt[3].x) * 0.5f, frontX = (m->wheelAt[0].x + m->wheelAt[1].x) * 0.5f;
        float zc = (m->wheelAt[2].z + m->wheelAt[3].z) * 0.5f, tr = std::fabs(m->wheelAt[3].z - m->wheelAt[2].z);
        // tucked up under the floor (the models carry their own tail-pipe finishers in the bumper); the fumes leave
        // from the bumper's exhaust outlets
        float yPipe = std::max(0.24f, m->wheelR * 0.8f), yTip = std::max(yPipe + 0.04f, m->wheelR * 0.95f);
        float side = -1.0f;   // the driver's side (left, -z) is where most single pipes leave
        float tipR = twin ? 0.042f : 0.036f, tipLen = 0.2f;
        float tipEnd = m->tailX + 0.035f;
        int tips = twin ? 2 : 1;
        float zMuff = zc + side * tr * 0.12f;
        // muffler: a flattened can across the car behind the rear axle
        float mx0 = rearX - 0.2f, mx1 = std::max(tipEnd + tipLen + 0.15f, rearX - 0.75f);
        steel.color = vec4(0.22f, 0.21f, 0.2f, 1);
        steel.box(vec3((mx0 + mx1) * 0.5f, yPipe + 0.06f, zc), vec3((mx0 - mx1) * 0.5f, 0, 0), vec3(0, 0.06f, 0), vec3(0, 0, tr * 0.24f));
        // front pipe: from the engine back under the floor to the muffler
        tube(steel, vec3(frontX - 0.35f, yPipe + 0.02f, zMuff), vec3(mx0, yPipe + 0.02f, zMuff), 0.026f, 10, false);
        for (int k = 0; k < tips; k++) {
            float zt = tips == 2 ? zc + (k == 0 ? -1.0f : 1.0f) * tr * 0.33f : zc + side * tr * 0.33f;
            // tail pipe from the muffler out to the tip, then the polished tip itself
            tube(steel, vec3(mx1, yPipe + 0.03f, zc + (zt - zc) * 0.5f), vec3(tipEnd + tipLen, yTip, zt), 0.024f, 10, false);
            (void)tipR;
            m->exhTip[k] = vec3(tipEnd - 0.05f, yTip, zt);
        }
        m->exhTips = tips;
        std::vector<Vertex> ev = chrome.v; std::vector<uint32_t> ei = chrome.idx;
        uint32_t nc = uint32_t(ei.size()), base = uint32_t(ev.size());
        for (auto& q : steel.v) ev.push_back(q);
        for (auto k : steel.idx) ei.push_back(base + k);
        m->exhMesh.subs = {{0, std::max(nc, 0u), 0}, {nc, uint32_t(ei.size()) - nc, 1}};
        m->exhMesh.upload(ev, ei);
    }
    std::fprintf(stderr, "car %s: L %.2f W %.2f H %.2f R %.2f wb %.2f tr %.2f, %d parts\n", id.c_str(), m->length, m->width, m->height, m->wheelR, m->wheelbase, m->track, int(G.parts.size()));
    return m;
}

Vehicle::FactoryPaint Vehicle::pickFactoryPaint(uint32_t random) {
    // sRGB colour, flake, weight (share of cars on the road, per 1000): whites, blacks, greys and silvers lead,
    // then blues and reds, with a few rich specials so a street has some colour
    struct P { float r, g, b, flake, w; };
    static const P paints[] = {
        {0.94f, 0.94f, 0.92f, 0.00f, 120}, {0.91f, 0.90f, 0.86f, 0.35f, 90},    // solid white, pearl white
        {0.03f, 0.03f, 0.035f, 0.00f, 70}, {0.05f, 0.05f, 0.06f, 0.65f, 110},   // solid black, black metallic
        {0.36f, 0.37f, 0.39f, 0.65f, 110}, {0.22f, 0.23f, 0.25f, 0.65f, 60},    // grey metallic, gunmetal
        {0.70f, 0.71f, 0.73f, 0.70f, 120},                                       // silver
        {0.07f, 0.13f, 0.32f, 0.65f, 55}, {0.16f, 0.30f, 0.52f, 0.60f, 25},    // deep blue, bright blue metallic
        {0.06f, 0.08f, 0.14f, 0.55f, 20},                                        // midnight blue
        {0.62f, 0.04f, 0.05f, 0.45f, 45}, {0.36f, 0.03f, 0.06f, 0.60f, 20},    // candy red, burgundy
        {0.64f, 0.60f, 0.52f, 0.60f, 25}, {0.33f, 0.24f, 0.17f, 0.55f, 15},    // champagne, bronze
        {0.06f, 0.17f, 0.12f, 0.55f, 12}, {0.30f, 0.36f, 0.30f, 0.20f, 10},    // racing green, sage
        {0.85f, 0.42f, 0.08f, 0.25f, 6},  {0.92f, 0.72f, 0.10f, 0.10f, 5},     // sunset orange, yellow
        {0.30f, 0.50f, 0.55f, 0.50f, 8},  {0.50f, 0.52f, 0.47f, 0.00f, 8},     // teal, nardo-style flat grey
    };
    float total = 0;
    for (auto& p : paints) total += p.w;
    float r = float(random % 100000u) / 100000.0f * total;
    for (auto& p : paints) {
        if (r < p.w) return {lin(vec3(p.r, p.g, p.b)), p.flake};
        r -= p.w;
    }
    return {lin(vec3(paints[0].r, paints[0].g, paints[0].b)), 0.0f};
}

void Vehicle::respray(vec3 color, int fin) {
    paintRGB = color;
    finish = fin;
    paintMat.tint = color;
    if (!model || !model->glb || !model->paintable) return;
    float metal = fin == 1 ? 0.7f : (fin == 2 ? 0.4f : 0.0f);
    bodyPaint.paint = vec4(color.x, color.y, color.z, metal);
    bodyPaint.patch = fin == 3 ? 0.0f : 1.0f;
}

void Vehicle::setTint(int level) {
    static const float op[4] = {0.1f, 0.42f, 0.66f, 0.88f};   // 0: clear factory glass
    tintLevel = std::max(0, std::min(3, level));
    if (model && model->glassClear) glbGlass.opacity = op[tintLevel];
}

bool Vehicle::hasCabin() const { return model && model->glb && model->interior.built && model->glassClear; }
bool Vehicle::cockpitAvailable() const {
    return model && model->glb && model->interior.built && !model->noCockpit;
}
vec3 Vehicle::driverSeatWorld() const { return xf.point(model->interior.driverHip) - vec3(0, sink, 0); }
void Vehicle::addLights(std::vector<PointLight>& out) const {
    if (!lightsOn || health <= 0) return;
    float nose = model->glb ? model->noseX : model->length * 0.5f, tail = model->glb ? model->tailX : -model->length * 0.5f;
    float hw = model->width * 0.33f, hy = model->height * 0.42f;
    vec3 f = forward();
    vec3 beam = normalize(f - vec3(0, 0.09f, 0));
    for (float sd : {-1.0f, 1.0f}) {
        PointLight L;
        L.pos = localToWorld(vec3(nose + 0.05f, hy, sd * hw));
        L.dir = beam;
        L.spot = 0.86f;                       // ~30 degree half-angle beam
        L.radius = 38.0f;
        L.color = vec3(95.0f, 90.0f, 80.0f);   // halogen-white
        L.downward = 0.0f;
        out.push_back(L);
    }
    PointLight T;   // tail lights: a red glow on the road behind, brighter when braking
    T.pos = localToWorld(vec3(tail - 0.55f, hy * 0.6f, 0));   // behind the bumper, low: no red spill into the cabin
    T.radius = brakeLit ? 7.0f : 4.5f;
    T.color = brakeLit ? vec3(28.0f, 1.5f, 1.0f) : vec3(9.0f, 0.5f, 0.4f);
    T.downward = 0.0f;
    out.push_back(T);
}

vec3 Vehicle::doorStandWorld() const {
    vec3 h = model->interior.driverHip;
    return localToWorld(vec3(h.x + 0.15f, 0, -model->width * 0.5f - 0.55f));
}
vec3 Vehicle::eyeWorld() const { return xf.point(model->interior.eye) - vec3(0, sink, 0); }

Vehicle::~Vehicle() { destroyPhysics(); }

void Vehicle::destroyPhysics() {
    if (!phys) return;
    for (auto& sh : shards) phys->remove(sh.id);
    shards.clear();
    for (int sd = 0; sd < 2; sd++) if (!mirrorBody[sd].IsInvalid()) phys->remove(mirrorBody[sd]);
    if (veh) {
        phys->system().RemoveStepListener(veh);
        phys->system().RemoveConstraint(veh);
        veh->Release();
        veh = nullptr;
        ctrl = nullptr;
    }
    if (tester) { tester->Release(); tester = nullptr; }
    phys->remove(chassis);
}

void Vehicle::launch(vec3 v) {
    if (chassis.IsInvalid()) return;
    phys->bodies().ActivateBody(chassis);
    phys->setVelocity(chassis, v);
    lastVel = v;
}

void Vehicle::dampen(float lin, float ang) {
    if (chassis.IsInvalid()) return;
    phys->setVelocity(chassis, phys->velocity(chassis) * lin);
    phys->setAngularVelocity(chassis, phys->angularVelocity(chassis) * ang);
}

void Vehicle::create(PhysicsWorld& w, CarType t, vec3 p, float yaw, vec3 paint, bool physicalCar, const char* modelId) {
    phys = &w;
    type = t;
    uint32_t seed = uint32_t(paint.x * 9173.0f + paint.y * 5521.0f + paint.z * 3329.0f + p.x * 13.0f + p.z * 7.0f);
    seed ^= seed >> 16; seed *= 0x7feb352dU; seed ^= seed >> 15;   // mix, so nearby spawns do not pick the same model
    model = modelId ? CarModel::getGlb(modelId, t) : nullptr;
    for (uint32_t k = 0; !model && k < 6; k++) {
        std::string pid = CarModel::pickId(t, seed + k);
        model = CarModel::getGlb(pid, t);   // skip models without split wheels
    }
    if (!model) model = CarModel::get(t);
    dented = model->bodyVerts;
    bodyMesh.upload(dented, model->bodyIdx);
    glassMesh.upload(model->glassVerts, model->glassIdx);
    trimMesh.upload(model->trimVerts, model->trimIdx);
    lightMesh.upload(model->lightVerts, model->lightIdx);
    tailMesh.upload(model->tailVerts, model->tailIdx);
    paintRGB = paint;
    paintMat.tint = paint;
    paintMat.patch = 1.0f;
    paintMat.roughness = 0.14f;   // fresh clear coat: crisp reflections
    paintMat.metallic = 0.45f;
    paintMat.specular = 0.7f;
    glassMat.tint = vec3(0.025f, 0.03f, 0.035f);
    glassMat.roughness = 0.04f;
    glassMat.metallic = 0.9f;
    trimMat.tint = vec3(0.035f, 0.035f, 0.038f);
    trimMat.roughness = 0.55f;
    lightMat.tint = t == CarType::Police ? vec3(0.1f, 0.2f, 1.0f) : vec3(0.95f, 0.95f, 0.9f);
    lightMat.roughness = 0.1f;
    lightMat.emission = 0.4f;
    tailMat.tint = vec3(0.8f, 0.04f, 0.03f);
    tailMat.roughness = 0.15f;
    tailMat.emission = 0.6f;
    tailTint0 = tailMat.tint;
    tyreMat.tint = vec3(0.03f, 0.03f, 0.03f);
    tyreMat.roughness = 0.88f;
    rimMat.tint = vec3(0.72f, 0.72f, 0.74f);
    rimMat.metallic = 1.0f;
    rimMat.roughness = 0.25f;
    if (model->glb) {
        bodyPaint = model->glbMats[0];
        if (model->interior.built) bodyPaint.twoSided = true;   // seen from inside (cockpit, open door)
        if (model->paintable) {
            // realistic factory colours: the requested tint picks a paint (metallic for the light and mid tones)
            float lum = 0.3f * paint.x + 0.59f * paint.y + 0.11f * paint.z;
            float flake = paintFlake >= 0 ? paintFlake : (lum > 0.35f && lum < 0.8f ? 0.65f : (lum >= 0.8f ? 0.15f : 0.35f));
            bodyPaint.paint = vec4(paint.x, paint.y, paint.z, flake);
        }
        glbGlass = model->glbMats[model->glassSub];
        if (model->glassClear) {
            // clear, colourless factory glass by default (tint is an option at the workshop)
            glbGlass.tint = lin(vec3(0.16f, 0.18f, 0.18f));
            glbGlass.roughness = 0.03f;
            glbGlass.opacity = 0.1f;
            tintLevel = 0;
        }
        cockpitGlass = glbGlass;
        cockpitGlass.opacity = 0.06f;
        cockpitGlass.twoSided = true;
        cabinMat = Material();
        cabinMat.roughness = 0.9f;
        if (model->clean) {
            // lamps glow in their own colour: warm white at the nose, red at the tail
            static const uint8_t white[4 * 4] = {255, 246, 228, 255, 255, 246, 228, 255, 255, 246, 228, 255, 255, 246, 228, 255};
            static const uint8_t red[4 * 4] = {255, 18, 10, 255, 255, 18, 10, 255, 255, 18, 10, 255, 255, 18, 10, 255};
            lightMat = model->glbMats[size_t(model->lightSub)]; lightMat.emissive = TextureCache::fromPixels("vehicles/#lampwhite", 2, 2, white, true); lightMat.emission = 0.25f;
            tailMat = model->glbMats[size_t(model->tailSub)]; tailMat.emissive = TextureCache::fromPixels("vehicles/#lampred", 2, 2, red, true); tailMat.emission = 0.6f;
            if (tailMat.albedo == model->glbMats[0].albedo) tailMat.tint = vec3(0.5f, 0.02f, 0.02f);
        } else {
            lightMat = model->glbMats[0]; lightMat.emissive = lightMat.albedo; lightMat.emission = 0.4f;
            tailMat = model->glbMats[0]; tailMat.emissive = tailMat.albedo; tailMat.emission = 0.6f;
        }
        tailTint0 = tailMat.tint;
    }
    pos = p;
    yawK = yaw;
    buildPhysics(p, quat::axisAngle(vec3(0, 1, 0), yaw), physicalCar, vec3());
    xf = mat4::translate(p) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), yaw));
}

void Vehicle::buildPhysics(vec3 at, quat rot, bool physicalCar, vec3 vel) {
    using namespace JPH;
    // keep the shards: they are loose bodies of their own
    if (veh) {
        phys->system().RemoveStepListener(veh);
        phys->system().RemoveConstraint(veh);
        veh->Release();
        veh = nullptr;
        ctrl = nullptr;
    }
    if (tester) { tester->Release(); tester = nullptr; }
    phys->remove(chassis);
    // the body: a box over the wheels, its centre of mass pulled down to COM_Y (stable, like a real car's)
    float boxCy = (model->height + 0.35f) * 0.5f - 0.08f;
    Ref<Shape> box = new BoxShape(Vec3(model->length * 0.48f, (model->height - 0.35f) * 0.5f, model->width * 0.47f), 0.05f);
    Ref<Shape> placed = RotatedTranslatedShapeSettings(Vec3(0, boxCy, 0), Quat::sIdentity(), box).Create().Get();
    Ref<Shape> shape = OffsetCenterOfMassShapeSettings(Vec3(0, COM_Y - boxCy, 0), placed).Create().Get();
    BodyCreationSettings bs(shape, RVec3(jv(at)), jq(rot), physicalCar ? EMotionType::Dynamic : EMotionType::Kinematic, Layers::DYNAMIC);
    bs.mFriction = 0.6f;
    bs.mRestitution = 0.05f;
    bs.mAllowSleeping = false;
    bs.mLinearDamping = 0.02f;
    bs.mAngularDamping = 0.3f;
    bs.mMotionQuality = physicalCar ? EMotionQuality::LinearCast : EMotionQuality::Discrete;
    if (physicalCar) {
        bs.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
        bs.mMassPropertiesOverride.mMass = model->mass;
    }
    BodyInterface& bi = phys->bodies();
    chassis = bi.CreateAndAddBody(bs, EActivation::Activate);
    if (!physicalCar) return;
    bi.SetLinearVelocity(chassis, jv(vel));
    // wheels: suspension from an attachment point above the hub, spring / damper, tyre curves, steering at the front
    VehicleConstraintSettings vs;
    vs.mUp = Vec3(0, 1, 0);
    vs.mForward = Vec3(1, 0, 0);
    vs.mMaxPitchRollAngle = JPH_PI;
    float R = model->wheelR;
    const float minLen = 0.06f, maxLen = 0.34f;
    attachY = R + 0.22f;
    bool suv = type == CarType::SUV;
    for (int i = 0; i < 4; i++) {
        bool front = i < 2;
        float x = (front ? 0.5f : -0.5f) * model->wheelbase;
        float z = (i % 2 ? 0.5f : -0.5f) * model->track;
        if (model->glb) { x = model->wheelAt[i].x; z = model->wheelAt[i].z; }
        WheelSettingsWV* w = new WheelSettingsWV();
        w->mPosition = Vec3(x, attachY, z);
        w->mSuspensionForcePoint = Vec3(x, R, z);
        w->mEnableSuspensionForcePoint = true;
        w->mSuspensionDirection = Vec3(0, -1, 0);
        w->mSteeringAxis = Vec3(0, 1, 0);
        w->mWheelUp = Vec3(0, 1, 0);
        w->mWheelForward = Vec3(1, 0, 0);
        w->mSuspensionMinLength = minLen;
        w->mSuspensionMaxLength = maxLen;
        w->mSuspensionSpring.mFrequency = suv ? 1.35f : 1.65f;
        w->mSuspensionSpring.mDamping = 0.55f;
        w->mRadius = R;
        w->mWidth = 0.22f;
        w->mMaxSteerAngle = front ? 0.6f : 0.0f;
        w->mMaxBrakeTorque = 2600.0f;
        w->mMaxHandBrakeTorque = front ? 0.0f : 5000.0f;
        vs.mWheels.push_back(w);
    }
    vs.mAntiRollBars.resize(2);
    vs.mAntiRollBars[0].mLeftWheel = 0; vs.mAntiRollBars[0].mRightWheel = 1; vs.mAntiRollBars[0].mStiffness = 9000.0f;
    vs.mAntiRollBars[1].mLeftWheel = 2; vs.mAntiRollBars[1].mRightWheel = 3; vs.mAntiRollBars[1].mStiffness = 6000.0f;
    WheeledVehicleControllerSettings* cs = new WheeledVehicleControllerSettings();
    // engine from the model's pull at the wheels in first gear (a ~190-330 Nm car engine)
    baseTorque = model->maxForce * R / (3.4f * 3.7f) * 1.35f;
    cs->mEngine.mMaxTorque = baseTorque * stageTorque(engineStage);
    cs->mEngine.mMinRPM = 850.0f;
    cs->mEngine.mMaxRPM = 7000.0f;
    cs->mTransmission.mMode = ETransmissionMode::Auto;
    cs->mTransmission.mGearRatios = {3.4f, 2.1f, 1.45f, 1.1f, 0.86f};
    cs->mTransmission.mReverseGearRatios = {-3.1f};
    cs->mTransmission.mShiftUpRPM = 6100.0f;
    cs->mTransmission.mShiftDownRPM = 2300.0f;
    cs->mDifferentials.resize(1);
    cs->mDifferentials[0].mLeftWheel = 2;     // rear-wheel drive
    cs->mDifferentials[0].mRightWheel = 3;
    cs->mDifferentials[0].mDifferentialRatio = 3.7f;
    vs.mController = cs;
    BodyLockWrite lock(phys->system().GetBodyLockInterface(), chassis);
    if (!lock.Succeeded()) return;
    veh = new VehicleConstraint(lock.GetBody(), vs);
    veh->AddRef();
    tester = new VehicleCollisionTesterCastCylinder(Layers::WHEEL);
    tester->AddRef();
    veh->SetVehicleCollisionTester(tester);
    // tyre grip: worn tyres, and the handbrake locks and slides the rear
    veh->SetCombineFriction([this](JPH::uint wheel, float& lon, float& lat, const Body& other, const SubShapeID&) {
        float g = (1.0f - 0.3f * tyreWear) * std::sqrt(std::max(0.05f, other.GetFriction()));
        if (handIn && wheel >= 2) { lon *= 0.55f; lat *= 0.5f; }
        lon *= g * 1.1f;
        lat *= g * 1.15f;
    });
    ctrl = static_cast<WheeledVehicleController*>(veh->GetController());
    phys->system().AddConstraint(veh);
    phys->system().AddStepListener(veh);
}

void Vehicle::setEngineStage(int s) {
    engineStage = std::clamp(s, 0, 3);
    if (ctrl && baseTorque > 0) ctrl->GetEngine().mMaxTorque = baseTorque * stageTorque(engineStage);
}

void Vehicle::makePhysical() {
    if (veh) return;
    buildPhysics(pos, phys->rotation(chassis), true, forward() * spd);
}

vec3 Vehicle::forward() const { return vec3(std::cos(yawK), 0, -std::sin(yawK)); }
float Vehicle::yaw() const { return yawK; }

void Vehicle::drive(float throttle, float steer, bool handbrake) {
    throttleIn = clampf(throttle, -1, 1);
    steerIn = clampf(steer, -1, 1);
    handIn = handbrake;
}

void Vehicle::place(vec3 p, float y, float speed, float dt) {
    // front wheels steer with the path's curvature (bicycle model: tan(steer) = wheelbase * yaw rate / speed)
    if (dt > 0 && std::fabs(speed) > 0.3f) {
        float dy = y - yawK;
        while (dy > 3.14159265f) dy -= 6.2831853f;
        while (dy < -3.14159265f) dy += 6.2831853f;
        float wb = model->glb ? std::max(1.5f, model->wheelbase) : 2.7f;
        float target = clampf(std::atan(wb * (dy / dt) / speed), -0.6f, 0.6f);
        kinSteer += (target - kinSteer) * std::min(1.0f, dt * 8.0f);
    } else if (dt > 0) kinSteer *= std::max(0.0f, 1.0f - dt * 2.0f);
    pos = p;
    yawK = y;
    spd = speed;
    wheelSpin += speed * dt / model->wheelR;
    if (!chassis.IsInvalid()) {
        // kinematic: moved to the target over the frame so it pushes physical bodies with the right velocity
        JPH::Quat q = jq(quat::axisAngle(vec3(0, 1, 0), y));
        if (dt > 0) phys->bodies().MoveKinematic(chassis, JPH::RVec3(jv(p)), q, dt);
        else phys->bodies().SetPositionAndRotation(chassis, JPH::RVec3(jv(p)), q, JPH::EActivation::Activate);
    }
    xf = mat4::translate(p) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), y));
}

void Vehicle::dent(vec3 lp, vec3 dir, float amount) {
    amount = std::min(amount, 0.18f);
    if (model->glb) {
        // real models share one mesh: the first hit gives this car its own copy to crumple
        if (!ownBody) {
            ownV = model->glbV;
            ownMesh.upload(ownV, model->glbI);
            ownMesh.subs = model->glbBody.subs;
            ownBody = true;
        }
        for (auto& v : ownV) {
            float d = length(v.p - lp);
            if (d > 0.8f) continue;
            float f = 1.0f - d / 0.8f;
            f = f * f;
            float wr = std::sin(v.p.x * 31.0f + v.p.y * 17.0f + v.p.z * 23.0f) * 0.3f + 0.7f;
            v.p = v.p + dir * (amount * f * wr);
        }
        ownMesh.updateVertices(ownV);
        return;
    }
    for (auto& v : dented) {
        float d = length(v.p - lp);
        if (d > 0.75f) continue;
        float f = (1.0f - d / 0.75f);
        f = f * f;
        // crumple: inward push with a little wrinkling so panels buckle instead of moving as a block
        float wr = std::sin(v.p.x * 31.0f + v.p.y * 17.0f) * 0.25f + 0.75f;
        v.p = v.p + dir * (amount * f * wr);
    }
    bodyMesh.updateVertices(dented);
}

namespace {
/// crazed safety glass: a spider web of radial cracks and rings around a few impact points, as a tiling normal map
Texture* crackAlbedoTex = nullptr;
Texture* crackNormal() {
    const int N = 512;
    std::vector<float> h(size_t(N) * N, 0.0f);
    Rng rng(4242);
    auto stamp = [&](float x0, float y0, float x1, float y1, float w) {
        int steps = int(std::max(std::fabs(x1 - x0), std::fabs(y1 - y0)) * 1.5f) + 1;
        for (int i = 0; i <= steps; i++) {
            float t = float(i) / steps, x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
            for (int dy = -2; dy <= 2; dy++)
                for (int dx = -2; dx <= 2; dx++) {
                    float d = std::sqrt(float(dx * dx + dy * dy));
                    if (d > w + 1) continue;
                    int px = ((int(x) + dx) % N + N) % N, py = ((int(y) + dy) % N + N) % N;
                    h[size_t(py) * N + px] = std::max(h[size_t(py) * N + px], clampf(1.0f - d / (w + 1), 0.0f, 1.0f));
                }
        }
    };
    for (int c = 0; c < 3; c++) {
        vec2 o(rng.range(60.0f, 450.0f), rng.range(60.0f, 450.0f));
        int rays = 9 + rng.below(6);
        std::vector<float> ang(static_cast<size_t>(rays), 0.0f);
        for (int r = 0; r < rays; r++) ang[size_t(r)] = TAU * (r + rng.range(-0.3f, 0.3f)) / rays;
        float maxR = rng.range(150.0f, 260.0f);
        for (int r = 0; r < rays; r++) {   // jagged radial cracks
            vec2 p = o;
            float a = ang[size_t(r)], len = 0;
            while (len < maxR) {
                float seg = rng.range(10.0f, 26.0f);
                a += rng.range(-0.25f, 0.25f);
                vec2 q = p + vec2(std::cos(a), std::sin(a)) * seg;
                stamp(p.x, p.y, q.x, q.y, len < 30 ? 1.6f : 0.9f);
                p = q;
                len += seg;
            }
        }
        for (float rr = 18.0f; rr < maxR; rr *= rng.range(1.35f, 1.7f))   // concentric rings joining the rays
            for (int r = 0; r < rays; r++) {
                float a0 = ang[size_t(r)], a1 = ang[size_t((r + 1) % rays)] + (r + 1 == rays ? TAU : 0);
                if (rng.chance(0.25f)) continue;
                float r0 = rr * rng.range(0.85f, 1.15f), r1 = rr * rng.range(0.85f, 1.15f);
                stamp(o.x + std::cos(a0) * r0, o.y + std::sin(a0) * r0, o.x + std::cos(a1) * r1, o.y + std::sin(a1) * r1, 0.7f);
            }
        // crushed centre
        for (int i = 0; i < 40; i++) { vec2 q = o + vec2(rng.range(-14.0f, 14.0f), rng.range(-14.0f, 14.0f)); stamp(o.x, o.y, q.x, q.y, 1.2f); }
    }
    std::vector<uint8_t> px(size_t(N) * N * 4);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float hx = h[size_t(y) * N + (x + 1) % N] - h[size_t(y) * N + (x + N - 1) % N];
            float hy = h[size_t((y + 1) % N) * N + x] - h[size_t((y + N - 1) % N) * N + x];
            vec3 n = normalize(vec3(-hx * 3.0f, -hy * 3.0f, 1.0f));
            uint8_t* o = &px[(size_t(y) * N + x) * 4];
            o[0] = uint8_t((n.x * 0.5f + 0.5f) * 255); o[1] = uint8_t((n.y * 0.5f + 0.5f) * 255); o[2] = uint8_t((n.z * 0.5f + 0.5f) * 255); o[3] = 255;
        }
    std::vector<uint8_t> al(size_t(N) * N * 4);
    for (size_t i = 0; i < size_t(N) * N; i++) {
        uint8_t v = uint8_t(clampf(0.07f + 0.93f * h[i], 0.0f, 1.0f) * 255.0f);
        al[i * 4] = al[i * 4 + 1] = al[i * 4 + 2] = v; al[i * 4 + 3] = 255;
    }
    crackAlbedoTex = TextureCache::fromPixels("glass_crack_a", N, N, al.data(), false);
    return TextureCache::fromPixels("glass_crack_n", N, N, px.data(), false);
}
}  // namespace

void Vehicle::crackGlass(float dv, vec3 lp, vec3 ld) {
    (void)ld;
    if (!model->glb || model->glassSub < 0 || glassBroken) return;
    glassCrack = std::min(1.0f, glassCrack + (dv - 3.5f) / 6.0f);
    if (glassCrack <= 0.0f) return;
    if (dv > 6.5f || (glassCrack >= 0.6f && dv > 4.5f)) {
        // shatter: the windows go, tempered glass falls out as a shower of small cubes and slivers
        glassBroken = true;
        glbGlass.hidden = cockpitGlass.hidden = true;
        Rng rng(uint32_t(dv * 1000.0f) ^ uint32_t(pos.x * 7.0f));
        std::vector<vec3> pts;
        const SubMesh* gs = nullptr;
        for (auto& sm : model->glbBody.subs) if (sm.material == model->glassSub) gs = &sm;
        if (gs)
            for (uint32_t k = 0; k + 2 < gs->count; k += 3 * std::max(1u, gs->count / 3 / 160)) {
                const vec3& a = model->glbV[model->glbI[gs->first + k]].p;
                const vec3& b = model->glbV[model->glbI[gs->first + k + 1]].p;
                const vec3& c = model->glbV[model->glbI[gs->first + k + 2]].p;
                pts.push_back((a + b + c) * (1.0f / 3.0f));
            }
        // each piece is a small Jolt body: tempered side / rear glass bursts into cubes, with a few longer slivers;
        // they fly off with the car's speed plus the blow, tumble, bounce and skitter, then settle on the road
        using namespace JPH;
        vec3 carV = lastVel;
        BodyInterface& bi = phys->bodies();
        static Ref<Shape> cubeS[3], sliverS[2];
        if (!cubeS[0]) {
            const float cs[3] = {0.011f, 0.016f, 0.022f};
            for (int k = 0; k < 3; k++) cubeS[k] = new BoxShape(Vec3(cs[k], cs[k] * 0.55f, cs[k]), 0.002f);
            sliverS[0] = new BoxShape(Vec3(0.045f, 0.003f, 0.018f), 0.002f);
            sliverS[1] = new BoxShape(Vec3(0.07f, 0.003f, 0.025f), 0.002f);
        }
        int budget = std::max(0, 420 - int(shards.size()));
        for (size_t i = 0; i < pts.size() && budget > 0; i++)
            for (int j = 0; j < 4 && budget > 0; j++, budget--) {
                Shard sh;
                sh.sliver = rng.uniform() < 0.12f;
                int k = rng.uniform() < 0.5f ? 1 : (rng.uniform() < 0.5f ? 0 : 2);
                const float cs[3] = {0.011f, 0.016f, 0.022f};
                sh.half = sh.sliver ? (rng.uniform() < 0.5f ? vec3(0.045f, 0.003f, 0.018f) : vec3(0.07f, 0.003f, 0.025f)) : vec3(cs[k], cs[k] * 0.55f, cs[k]);
                vec3 lpnt = pts[i] + vec3(rng.range(-0.1f, 0.1f), rng.range(-0.06f, 0.06f), rng.range(-0.1f, 0.1f));
                vec3 away = normalize(lpnt - lp + vec3(0, 0.3f, 0));
                vec3 v = carV * 0.75f + xf.dir(away) * rng.range(2.5f, 7.0f) * std::min(2.0f, dv / 8.0f) + vec3(rng.range(-1.5f, 1.5f), rng.range(1.0f, 3.5f), rng.range(-1.5f, 1.5f));
                quat q = quat::axisAngle(normalize(vec3(rng.range(-1, 1), rng.range(-1, 1), rng.range(-1, 1))), rng.range(0.0f, TAU));
                BodyCreationSettings bs(sh.sliver ? sliverS[sh.half.x > 0.05f ? 1 : 0] : cubeS[k], RVec3(jv(localToWorld(lpnt))), jq(q), EMotionType::Dynamic, Layers::DEBRIS);
                bs.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
                bs.mMassPropertiesOverride.mMass = 2500.0f * 8.0f * sh.half.x * sh.half.y * sh.half.z;
                bs.mFriction = 0.45f;
                bs.mRestitution = 0.3f;
                bs.mLinearDamping = 0.1f;
                bs.mAngularDamping = 0.15f;
                bs.mLinearVelocity = jv(v);
                bs.mAngularVelocity = Vec3(rng.range(-25, 25), rng.range(-25, 25), rng.range(-25, 25));
                sh.id = bi.CreateAndAddBody(bs, EActivation::Activate);
                if (sh.id.IsInvalid()) break;
                sh.life = rng.range(20.0f, 35.0f);
                shards.push_back(sh);
            }
        shardMat = Material();
        shardMat.tint = vec3(0.42f, 0.52f, 0.5f);      // tempered glass: a faint green at the edges
        shardMat.roughness = 0.06f;
        shardMat.specular = 1.0f;
        shardMat.opacity = 0.62f;
        shardMat.twoSided = true;
        shardMat.castShadow = false;
        return;
    }
    // crazed: the web of cracks catches the light, the glass turns milky where it is shattered but still held
    static Texture* cn = crackNormal();
    for (Material* g : {&glbGlass, &cockpitGlass}) {
        g->normal = cn;
        g->normalScale = 0.4f + 1.4f * glassCrack;
        float k = 1.0f / (0.9f * std::max(0.01f, model->glassUvPerM));   // one web of cracks ~0.9 m across
        g->uvScale = vec2(k, k);
        g->albedo = crackAlbedoTex;
        g->roughness = std::max(g->roughness, 0.15f + 0.35f * glassCrack);
        if (g->opacity < 1.0f) g->opacity = std::max(g->opacity, std::min(0.9f, 0.3f + 0.45f * glassCrack));
        g->tint = lerp(g->tint, vec3(0.75f, 0.78f, 0.8f), 0.8f * glassCrack);
    }
}

void Vehicle::updateShards(float dt) {
    for (auto& s : shards) {
        s.life -= dt;
        if (s.life <= 0) phys->remove(s.id);
    }
    shards.erase(std::remove_if(shards.begin(), shards.end(), [](const Shard& s) { return s.id.IsInvalid(); }), shards.end());
}

void Vehicle::drawShards(Renderer& r) {
    // every piece as a small box in its simulated pose; cubes catch the light on their bevelled faces
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    v.reserve(shards.size() * 24);
    static const vec3 N[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (auto& s : shards) {
        mat4 m = phys->transform(s.id);
        for (int f = 0; f < 6; f++) {
            vec3 n = N[f], a = std::fabs(n.y) > 0.5f ? vec3(1, 0, 0) : vec3(0, 1, 0), b = cross(n, a);
            vec3 c = vec3(n.x * s.half.x, n.y * s.half.y, n.z * s.half.z);
            vec3 ea(a.x * s.half.x, a.y * s.half.y, a.z * s.half.z), eb(b.x * s.half.x, b.y * s.half.y, b.z * s.half.z);
            uint32_t base = uint32_t(v.size());
            vec3 wn = normalize(m.dir(n));
            const float su[4] = {-1, 1, 1, -1}, sv[4] = {-1, -1, 1, 1};
            for (int k = 0; k < 4; k++) {
                Vertex x;
                x.p = m.point(c + ea * su[k] + eb * sv[k]);
                x.n = wn;
                x.uv = vec2(su[k] * 0.5f + 0.5f, sv[k] * 0.5f + 0.5f);
                v.push_back(x);
            }
            idx.insert(idx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
        }
    }
    if (idx.empty()) return;
    shardMesh.upload(v, idx);
    DrawItem d;
    d.mesh = &shardMesh;
    d.sub = {0, uint32_t(idx.size()), 0};
    d.mat = &shardMat;
    d.model = mat4();
    r.submit(d);
}

bool Vehicle::mirrorWorld(int sd, vec3& out) const {
    if (!model || !model->hasMirror[sd] || mirrorOff[sd]) return false;
    out = xf.point(model->mirrorAt[sd]) - vec3(0, sink, 0);
    return true;
}

bool Vehicle::contains(vec3 p, float margin) const {
    if (!model) return false;
    vec3 lp = xf.inverse().point(p + vec3(0, sink, 0));
    return lp.x > model->tailX - margin && lp.x < model->noseX + margin && std::fabs(lp.z) < model->width * 0.5f - 0.12f + margin &&
           lp.y > 0.1f && lp.y < model->height + margin;
}

void Vehicle::tearMirror(int sd, vec3 kick) {
    using namespace JPH;
    mirrorOff[sd] = true;
    std::fprintf(stderr, "mirror %d torn off\n", sd);
    if (!phys) return;
    vec3 half = model->mirrorHalf[sd];
    Ref<Shape> box = new BoxShape(Vec3(half.x, half.y, half.z), 0.005f);
    vec3 at = xf.point(model->mirrorAt[sd]) - vec3(0, sink, 0);
    static Rng rng(9191);
    BodyCreationSettings bs(box, RVec3(at.x, at.y, at.z), Quat::sIdentity(), EMotionType::Dynamic, Layers::DEBRIS);
    quat q = phys->rotation(chassis);
    bs.mRotation = Quat(q.x, q.y, q.z, q.w);
    bs.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
    bs.mMassPropertiesOverride.mMass = 1.6f;
    bs.mFriction = 0.6f;
    bs.mRestitution = 0.25f;
    bs.mLinearDamping = 0.05f;
    bs.mAngularDamping = 0.2f;
    vec3 side = xf.dir(vec3(0, 0, sd == 0 ? -1.0f : 1.0f));
    vec3 vel = phys->velocity(chassis) * 0.8f + kick + side * 2.0f + vec3(0, 2.5f, 0);
    bs.mLinearVelocity = Vec3(vel.x, vel.y, vel.z);
    bs.mAngularVelocity = Vec3(rng.range(-14, 14), rng.range(-14, 14), rng.range(-14, 14));
    mirrorBody[sd] = phys->bodies().CreateAndAddBody(bs, EActivation::Activate);
    mirrorLife[sd] = 40.0f;
}

bool Vehicle::toggleLid(vec3 wp) {
    if (!model || !model->glb) return false;
    vec3 lp = xf.inverse().point(wp + vec3(0, sink, 0));
    if (std::fabs(lp.z) > model->width * 0.5f + 0.6f) return false;
    if (model->hasHood && lp.x > model->noseX - 0.5f && lp.x < model->noseX + 1.4f) { hoodTarget = hoodTarget > 0.5f ? 0.0f : 1.0f; return true; }
    if (model->hasBoot && lp.x < model->tailX + 0.5f && lp.x > model->tailX - 1.4f) { bootTarget = bootTarget > 0.5f ? 0.0f : 1.0f; return true; }
    return false;
}

bool Vehicle::punch(vec3 from, vec3 dir, float power) {
    if (!model) return false;
    // the fist travels along the arm until it meets the body
    for (float t = 0.0f; t < 1.1f; t += 0.04f) {
        vec3 p = from + dir * t;
        if (!contains(p, 0.03f)) continue;
        mat4 inv = xf.inverse();
        vec3 lp = inv.point(p + vec3(0, sink, 0));
        vec3 ld = normalize(inv.dir(dir));
        power = clampf(power, 0.0f, 1.0f);
        // a window above the belt line: a weak punch crazes it, a strong one (or a few) puts it in
        if (lp.y > model->height * 0.64f && model->glb && !glassBroken) crackGlass(4.6f + power * 2.4f + glassCrack * 1.5f, lp, ld);
        else dent(lp, ld, 0.012f + 0.05f * power);
        health = std::max(0.0f, health - (1.0f + 3.0f * power));
        if (alarmT <= 0 && !occupied) alarmT = 20.0f;   // the alarm goes off
        if (physical()) phys->impulseAt(chassis, dir * (120.0f + 380.0f * power), p);
        return true;
    }
    return false;
}

void Vehicle::update(float dt) {
    doorOpen += clampf(doorTarget - doorOpen, -dt * 2.2f, dt * 2.2f);
    hoodOpen += clampf(hoodTarget - hoodOpen, -dt * 1.4f, dt * 1.1f);
    bootOpen += clampf(bootTarget - bootOpen, -dt * 1.4f, dt * 1.1f);
    // the cluster: switching on sweeps both needles to the stop and back (a self-test, as real cars do); after that
    // they follow speed and revs through a light, damped spring, so they swing up and settle instead of jumping
    if (occupied && !wasOccupied && health > 0) sweepT = 0;
    wasOccupied = occupied;
    if (!model->interior.dials.empty()) {
        float tgt[2];
        if (sweepT >= 0) {
            sweepT += dt;
            float k = sweepT < 0.6f ? sweepT / 0.6f : sweepT < 0.9f ? 1.0f : std::max(0.0f, 1.0f - (sweepT - 0.9f) / 0.6f);
            tgt[0] = tgt[1] = k * k * (3.0f - 2.0f * k);
            if (sweepT > 1.5f) sweepT = -1;
        } else {
            float topKmh = 260.0f, topRpm = 8000.0f;
            for (const auto& dl : model->interior.dials) (dl.kind == 0 ? topKmh : topRpm) = dl.maxV;
            tgt[0] = clampf(std::fabs(spd) * 3.6f / topKmh, 0.0f, 1.0f);
            tgt[1] = clampf((occupied && health > 0 ? rpmV : 0.0f) / topRpm, 0.0f, 1.0f);
        }
        for (int q = 0; q < 2; q++) {   // spring: ~7 Hz, slightly under-damped (a small overshoot on a blip)
            float w = q == 1 ? 46.0f : 30.0f, zeta = 0.72f;
            needleV[q] += (w * w * (tgt[q] - needleF[q]) - 2.0f * zeta * w * needleV[q]) * std::min(dt, 0.02f);
            needleF[q] = clampf(needleF[q] + needleV[q] * std::min(dt, 0.02f), -0.01f, 1.01f);
        }
    }
    if (!shards.empty()) updateShards(dt);
    for (int sd = 0; sd < 2; sd++)
        if (!mirrorBody[sd].IsInvalid() && (mirrorLife[sd] -= dt) <= 0) phys->remove(mirrorBody[sd]);
    if (!veh) return;
    mat4 T = phys->transform(chassis);
    vec3 c = vec3(T(0, 3), T(1, 3), T(2, 3));
    vec3 fw = normalize(T.dir(vec3(1, 0, 0)));
    yawK = std::atan2(-fw.z, fw.x);
    vec3 vel = phys->velocity(chassis);
    spd = dot(vel, fw);
    // collision damage: a sudden velocity change means an impact; the contact the physics reported decides where
    float dv = length(vel - lastVel);
    if (dv > 3.5f && dt > 0) {
        float best = 0;
        vec3 hp, hn;
        for (const ContactReport& ct : phys->contacts()) {
            bool a = ct.a == chassis, b = ct.b == chassis;
            if (!a && !b) continue;
            if (ct.speed > best) {
                best = ct.speed;
                hp = ct.point;
                hn = ct.normal * (a ? -1.0f : 1.0f);   // from what it hit into the car (the dent's direction)
            }
        }
        if (best > 0) {
            mat4 inv = T.inverse();
            vec3 lp = inv.point(hp);
            vec3 ld = normalize(inv.point(hp + hn) - lp);
            dent(lp, ld, (dv - 3.5f) * 0.035f);
            crackGlass(dv, lp, ld);
            // side mirrors: a swipe near one (or any heavy crash) snaps it off its arm
            for (int sd = 0; sd < 2; sd++) {
                if (!model->hasMirror[sd] || mirrorOff[sd]) continue;
                vec3 ma = model->mirrorAt[sd];
                float near_ = std::sqrt((lp.x - ma.x) * (lp.x - ma.x) + (lp.z - ma.z) * (lp.z - ma.z) * 0.25f);
                bool sideHit = (sd == 0) == (lp.z < 0);
                if ((sideHit && near_ < 1.4f && dv > 4.5f) || (sideHit && dv > 9.0f) || dv > 16.0f)
                    tearMirror(sd, hn * std::min(6.0f, dv * 0.45f));
            }
            if (dv > hitDv) { hitDv = dv; hitAt = hp; hitNormal = hn; }
        }
        health = std::max(0.0f, health - (dv - 3.5f) * 7.0f);
    }
    lastVel = vel;
    // driver input to the Jolt controller: it runs the engine torque curve, clutch, automatic gearbox and differential
    bool alive = health > 0 && fuel > 0;
    float fwdIn = 0, brake = 0;
    if (throttleIn > 0.01f) {
        if (spd < -0.5f) brake = throttleIn;
        else if (spd < model->topSpeed) fwdIn = throttleIn;
    } else if (throttleIn < -0.01f) {
        if (spd > 0.8f) brake = -throttleIn;
        else if (spd > -9.0f) fwdIn = throttleIn;
    }
    if (!alive) fwdIn = 0;
    fuel = std::max(0.0f, fuel - (std::fabs(throttleIn) * 0.012f + 0.0004f) * dt);
    tyreWear = std::min(1.0f, tyreWear + (std::fabs(steerIn) * std::fabs(spd) * 2e-6f + (handIn ? std::fabs(spd) * 2e-5f : 0.0f)) * dt);
    float maxSteer = 0.6f / (1.0f + std::fabs(spd) / 16.0f);
    steerV += (steerIn * maxSteer - steerV) * damp(6.0f, dt);
    ctrl->SetDriverInput(fwdIn, steerV / 0.6f, brake, handIn ? 1.0f : 0.0f);
    phys->bodies().ActivateBody(chassis);
    rpmV = ctrl->GetEngine().GetCurrentRPM();
    gearNo = std::max(1, ctrl->GetTransmission().GetCurrentGear());
    // aerodynamic drag
    phys->force(chassis, vel * (-0.42f * length(vel)));
    pos = c;
    xf = T;
    brake *= 60.0f;
    brakeLit = brake > 10.0f;
    // tail lamps: unlit they are deep red glass over a silver reflector (no glow in daylight); the running lamp is a
    // soft red, the brake lamp a strong one
    {
        bool run = lightsOn, stop = brake > 10.0f;
        tailMat.emission = stop ? 3.2f : (run ? 0.9f : 0.0f);
        tailMat.tint = (stop || run) ? tailTint0 : tailTint0 * vec3(0.42f, 0.30f, 0.30f);
        tailMat.roughness = 0.05f;
        tailMat.specular = 0.9f;
        tailMat.metallic = (stop || run) ? 0.0f : 0.25f;
    }
    // lamps off: clear lens over a chrome reflector (no flat white glow in daylight)
    lightMat.emission = lightsOn ? 5.0f : 0.0f;
    lightMat.metallic = lightsOn ? 0.0f : 0.85f;
    lightMat.roughness = 0.06f;
}

void Vehicle::submit(Renderer& r, const Camera& cam) {
    r.setOwner(this);
    struct Clear { Renderer& r; ~Clear() { r.setOwner(nullptr); } } clearOwner{r};
    const mat4 X = mat4::translate(vec3(0, -sink, 0)) * xf;
    vec3 c = pos;
    float ext = model->length * 0.6f;
    auto put = [&](const Mesh& m, SubMesh s, Material* mt, const mat4& model_) {
        if (s.count == 0) return;
        DrawItem d;
        d.mesh = &m;
        d.sub = s;
        d.mat = mt;
        d.model = model_;
        d.hasBounds = true;
        d.bmin = c - vec3(ext, 0.5f, ext);
        d.bmax = c + vec3(ext, 2.5f, ext);
        r.submit(d);
    };
    if (model->glb) {
        const Mesh& bodyM = ownBody ? ownMesh : model->glbBody;
        for (const SubMesh& sm : bodyM.subs)
            put(bodyM, sm, sm.material == model->lightSub ? &lightMat : sm.material == model->tailSub ? &tailMat : sm.material == 0 ? &bodyPaint : sm.material == model->glassSub ? (cockpit ? &cockpitGlass : &glbGlass) : &model->glbMats[sm.material], X);
        if (!shards.empty()) drawShards(r);
        for (int sd = 0; sd < 2; sd++) {
            if (!model->hasMirror[sd]) continue;
            mat4 M;
            if (!mirrorOff[sd]) M = X * mat4::translate(model->mirrorAt[sd]);
            else if (!mirrorBody[sd].IsInvalid()) M = phys->transform(mirrorBody[sd]);
            else continue;
            for (const SubMesh& sm : model->glbMirror[sd].subs) {
                Material* mt = sm.material == 0 ? &bodyPaint : sm.material == model->glassSub ? &glbGlass : &model->glbMats[sm.material];
                if (mirrorOff[sd]) {   // loose: its own bounds
                    DrawItem d; d.mesh = &model->glbMirror[sd]; d.sub = sm; d.mat = mt; d.model = M;
                    vec3 wp(M(0, 3), M(1, 3), M(2, 3));
                    d.hasBounds = true; d.bmin = wp - vec3(0.5f); d.bmax = wp + vec3(0.5f);
                    r.submit(d);
                } else put(model->glbMirror[sd], sm, mt, M);
            }
        }
        if (model->hasDoor) {
            // swings about the A-pillar hinge (vertical axis), outwards
            mat4 D = X * mat4::translate(model->doorHinge) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), doorAngle())) * mat4::translate(model->doorHinge * -1.0f);
            for (const SubMesh& sm : model->glbDoor.subs)
                put(model->glbDoor, sm, sm.material == 0 ? &bodyPaint : sm.material == model->glassSub ? (cockpit ? &cockpitGlass : &glbGlass) : &model->glbMats[sm.material], D);
            if (model->interior.built)
                for (const SubMesh& sm : model->interior.doorMesh.subs) put(model->interior.doorMesh, sm, &model->interior.mats[sm.material], D);
        }
        // bonnet and boot lid on their hinges (eased: they rise slowly onto the gas struts and drop shut)
        {
            lidPaint = bodyPaint;
            lidPaint.twoSided = true;
            auto lidMat = [&](const SubMesh& sm) { return sm.material == 0 ? &lidPaint : &model->glbMats[size_t(sm.material)]; };
            auto ease = [](float t) { return t * t * (3.0f - 2.0f * t); };
            if (model->hasHood) {
                mat4 Hm = X * mat4::translate(model->hoodHinge) * mat4::rotate(quat::axisAngle(vec3(0, 0, 1), ease(hoodOpen) * 1.0f)) * mat4::translate(model->hoodHinge * -1.0f);
                for (const SubMesh& sm : model->glbHood.subs) put(model->glbHood, sm, lidMat(sm), Hm);
            }
            if (model->hasBoot) {
                mat4 Bm = X * mat4::translate(model->bootHinge) * mat4::rotate(quat::axisAngle(vec3(0, 0, 1), -ease(bootOpen) * 1.15f)) * mat4::translate(model->bootHinge * -1.0f);
                for (const SubMesh& sm : model->glbBoot.subs) put(model->glbBoot, sm, lidMat(sm), Bm);
            }
            if (!model->exhMesh.subs.empty()) {
                exhChrome.tint = vec3(0.92f, 0.92f, 0.94f); exhChrome.metallic = 1.0f; exhChrome.roughness = 0.12f; exhChrome.specular = 1.0f;
                exhSteel.tint = vec3(0.32f, 0.3f, 0.28f); exhSteel.metallic = 0.7f; exhSteel.roughness = 0.6f;   // heat-browned steel
                exhChrome.twoSided = true;
                if (model->exhMesh.subs[0].count) put(model->exhMesh, model->exhMesh.subs[0], &exhChrome, X);
                put(model->exhMesh, model->exhMesh.subs[1], &exhSteel, X);
            }
            if (hoodOpen > 0.01f && !model->engineMesh.subs.empty()) {
                // the engine, and the upgrade parts this car has been fitted with
                for (size_t q = 0; q < model->engineMesh.subs.size(); q++) {
                    int st = model->engStage[q];
                    if (st > engineStage) continue;
                    const SubMesh& sm = model->engineMesh.subs[q];
                    put(model->engineMesh, sm, &model->engMats[size_t(sm.material)], X);
                }
            }
            if ((hoodOpen > 0.01f || bootOpen > 0.01f) && !model->bayMesh.subs.empty()) {
                // the bay is painted in the body colour at the factory, a little duller (no clear coat polish) and
                // dusty; the engine sits in it in its own metal and plastic colours
                // (models with a painted livery texture: their colour is not known here, a dark graphite primer instead)
                bayPaint.tint = model->paintable ? paintRGB * 0.45f + vec3(0.012f, 0.012f, 0.012f) : vec3(0.07f, 0.072f, 0.075f);
                bayPaint.roughness = 0.42f; bayPaint.metallic = 0.15f; bayPaint.specular = 0.5f; bayPaint.twoSided = true;
                put(model->bayMesh, model->bayMesh.subs[0], &bayPaint, X);
            }
        }
        if (model->clean && !model->steerMesh.subs.empty()) {
            // the model's own steering wheel turns about its column (about 1.5 turns lock to lock)
            const vec3 wc = model->interior.wheelCentre;
            mat4 Sw = X * mat4::translate(wc) * mat4::rotate(quat::axisAngle(model->steerAxis, steerV * 3.0f)) * mat4::translate(wc * -1.0f);
            for (const SubMesh& sm : model->steerMesh.subs) put(model->steerMesh, sm, &model->glbMats[size_t(sm.material)], Sw);
        }
        // live needles over the cluster: speed and revs (drawn when you can see the dash)
        if (!model->interior.dials.empty() && (cockpit || doorOpen > 0.01f || length(cam.pos - pos) < 4.5f)) {
            static Mesh needle, hubCap;
            static uint32_t needleN = 0, hubN = 0;
            static Material hubMat;
            static Material needleMat;
            if (!needleN) {
                MeshBuilder nb;
                // a tapered blade from just behind the hub (-0.15) to the tip (1.0), unit length along +x, in the x/y plane
                vec3 nn(0, 0, 1);
                uint32_t a = nb.add(vec3(-0.15f, -0.035f, 0), nn, vec2(0, 0)), b = nb.add(vec3(1.0f, -0.008f, 0), nn, vec2(1, 0));
                uint32_t c2 = nb.add(vec3(1.0f, 0.008f, 0), nn, vec2(1, 1)), d = nb.add(vec3(-0.15f, 0.035f, 0), nn, vec2(0, 1));
                nb.tri(a, b, c2, nn); nb.tri(a, c2, d, nn);
                needle = nb.build();
                needleN = uint32_t(nb.idx.size());
                // the hub cap over the needle's pivot: a small domed disc (unit radius, raised a touch toward the eye)
                MeshBuilder hb;
                uint32_t c0 = hb.add(vec3(0, 0, 0.5f), nn, vec2(0.5f, 0.5f));
                for (int k = 0; k < 20; k++) {
                    float a0 = TAU * k / 20.0f, a1 = TAU * (k + 1) / 20.0f;
                    uint32_t p0 = hb.add(vec3(std::cos(a0), std::sin(a0), 0.2f), nn, vec2(0, 0)), p1 = hb.add(vec3(std::cos(a1), std::sin(a1), 0.2f), nn, vec2(1, 0));
                    hb.tri(c0, p0, p1, nn);
                }
                hubCap = hb.build();
                hubN = uint32_t(hb.idx.size());
                hubMat.tint = vec3(0.025f, 0.025f, 0.028f); hubMat.roughness = 0.3f; hubMat.metallic = 0.6f; hubMat.twoSided = true; hubMat.castShadow = false;
                needleMat.tint = vec3(1.0f, 0.32f, 0.04f);
                needleMat.emissive = TextureCache::solid(255, 110, 20);
                needleMat.emission = 2.2f;
                needleMat.twoSided = true;
                needleMat.castShadow = false;
            }
            if (model->interior.hasCluster) {
                static Material clusterMat;
                if (!clusterMat.albedo) {
                    clusterMat.albedo = clusterMat.emissive = gaugeTexture();
                    clusterMat.tint = vec3(0.08f, 0.08f, 0.08f);
                    clusterMat.emission = 1.1f;
                    clusterMat.roughness = 0.15f;
                    clusterMat.castShadow = false;
                }
                const Mesh& cm = model->interior.clusterMesh;
                put(cm, {0, 6, 0}, &clusterMat, X);
                static Material chromeMat, wellMat, lensMat;
                if (!chromeMat.albedo) {
                    chromeMat.albedo = TextureCache::solid(255, 255, 255);
                    chromeMat.tint = vec3(0.78f, 0.79f, 0.80f); chromeMat.metallic = 1.0f; chromeMat.roughness = 0.14f; chromeMat.castShadow = false;
                    wellMat.albedo = chromeMat.albedo;
                    wellMat.tint = vec3(0.018f, 0.019f, 0.021f); wellMat.roughness = 0.42f; wellMat.specular = 0.4f; wellMat.castShadow = false;
                    lensMat.albedo = chromeMat.albedo;
                    lensMat.tint = vec3(0.10f, 0.11f, 0.12f); lensMat.roughness = 0.04f; lensMat.opacity = 0.035f; lensMat.castShadow = false;
                }
                const CarInterior& ci = model->interior;
                if (ci.wellN) put(ci.wellMesh, {0, ci.wellN, 0}, &wellMat, X);
                if (ci.bezelN) put(ci.bezelMesh, {0, ci.bezelN, 0}, &chromeMat, X);
                if (ci.lensN) put(ci.lensMesh, {0, ci.lensN, 0}, &lensMat, X);
            }
            const float a0 = PI * 0.75f, sweep = PI * 1.5f;   // 7:30 round to 4:30, as printed on the dials
            for (const auto& dl : model->interior.dials) {
                float f = clampf(needleF[dl.kind == 0 ? 0 : 1], 0.0f, 1.0f);
                float an = a0 + sweep * f;
                vec3 dir = dl.right * std::cos(an) - dl.up * std::sin(an);   // screen y grows down
                vec3 side = normalize(cross(dl.n, dir));
                mat4 L;
                L.m[0] = dir.x * dl.r; L.m[1] = dir.y * dl.r; L.m[2] = dir.z * dl.r; L.m[3] = 0;
                L.m[4] = side.x * dl.r; L.m[5] = side.y * dl.r; L.m[6] = side.z * dl.r; L.m[7] = 0;
                L.m[8] = dl.n.x; L.m[9] = dl.n.y; L.m[10] = dl.n.z; L.m[11] = 0;
                L.m[12] = dl.c.x; L.m[13] = dl.c.y; L.m[14] = dl.c.z; L.m[15] = 1;
                put(needle, {0, needleN, 0}, &needleMat, X * L);
                mat4 Hc;
                float hr = dl.r * 0.075f;
                Hc.m[0] = dl.right.x * hr; Hc.m[1] = dl.right.y * hr; Hc.m[2] = dl.right.z * hr; Hc.m[3] = 0;
                Hc.m[4] = dl.up.x * hr; Hc.m[5] = dl.up.y * hr; Hc.m[6] = dl.up.z * hr; Hc.m[7] = 0;
                Hc.m[8] = dl.n.x * hr * 0.05f; Hc.m[9] = dl.n.y * hr * 0.05f; Hc.m[10] = dl.n.z * hr * 0.05f; Hc.m[11] = 0;
                vec3 hp = dl.c + dl.n * (hr * 0.04f);
                Hc.m[12] = hp.x; Hc.m[13] = hp.y; Hc.m[14] = hp.z; Hc.m[15] = 1;
                put(hubCap, {0, hubN, 0}, &hubMat, X * Hc);
            }
            // the gear in the centre window, between the two dials (N, 1-6, R from the gearbox)
            if (model->interior.dials.size() >= 2) {
                static Mesh gearQuads;
                static Material gearMat;
                if (!gearMat.albedo) {
                    std::vector<Vertex> gv; std::vector<uint32_t> gi;
                    for (int k = 0; k < 8; k++) {
                        float u0 = k / 8.0f, u1 = (k + 1) / 8.0f;
                        const vec3 cp[4] = {{-1, 1, 0}, {1, 1, 0}, {1, -1, 0}, {-1, -1, 0}};
                        const vec2 cu[4] = {{u0, 0}, {u1, 0}, {u1, 1}, {u0, 1}};
                        uint32_t b0 = uint32_t(gv.size());
                        for (int q = 0; q < 4; q++) { Vertex vx; vx.p = cp[q]; vx.n = vec3(0, 0, 1); vx.uv = cu[q]; gv.push_back(vx); }
                        for (uint32_t q : {0u, 2u, 1u, 0u, 3u, 2u}) gi.push_back(b0 + q);
                    }
                    gearQuads.upload(gv, gi);
                    gearMat.albedo = gearMat.emissive = gearTexture();
                    gearMat.tint = vec3(0.08f, 0.08f, 0.08f); gearMat.emission = 1.1f; gearMat.roughness = 0.15f;
                    gearMat.twoSided = true; gearMat.castShadow = false;
                }
                const auto& d0 = model->interior.dials[0];
                const auto& d1 = model->interior.dials[1];
                int cell = gearNo < 0 ? 7 : gearNo == 0 ? 0 : std::min(gearNo, 6);
                if (!occupied) cell = 0;
                float hs = d0.r * 0.31f;
                vec3 gc = (d0.c + d1.c) * 0.5f + d0.up * (d0.r * 0.267f) + d0.n * 0.0015f;
                mat4 G;
                G.m[0] = d0.right.x * hs; G.m[1] = d0.right.y * hs; G.m[2] = d0.right.z * hs; G.m[3] = 0;
                G.m[4] = d0.up.x * hs; G.m[5] = d0.up.y * hs; G.m[6] = d0.up.z * hs; G.m[7] = 0;
                G.m[8] = d0.n.x; G.m[9] = d0.n.y; G.m[10] = d0.n.z; G.m[11] = 0;
                G.m[12] = gc.x; G.m[13] = gc.y; G.m[14] = gc.z; G.m[15] = 1;
                put(gearQuads, {uint32_t(cell * 6), 6, 0}, &gearMat, X * G);
            }
        }
        // the cabin is drawn when you are in it, a door is open, or you stand at the window (tinted glass hides it beyond)
        if (model->interior.built && (cockpit || doorOpen > 0.01f || (model->glassClear && length(cam.pos - pos) < 4.5f))) {
            CarInterior& in = model->interior;
            for (const SubMesh& sm : in.mesh.subs) put(in.mesh, sm, &in.mats[sm.material], X);
            if (!model->hasDoor)
                for (const SubMesh& sm : in.doorMesh.subs) put(in.doorMesh, sm, &in.mats[sm.material], X);
            // the steering wheel turns about its column (about 1.5 turns lock to lock: ~14:1 to the road wheels)
            mat4 Wm = X * mat4::translate(in.wheelCentre) * mat4::rotate(quat::axisAngle(vec3(1, 0, 0), -steerV * 3.0f)) * mat4::translate(in.wheelCentre * -1.0f);
            for (const SubMesh& sm : in.wheelMesh.subs) put(in.wheelMesh, sm, &in.mats[sm.material], Wm);
        }
        for (int i = 0; i < 4; i++) {
            mat4 wm;
            if (veh) {
                // the model's own hub and rim orientation; suspension travel, steering angle and roll from the solver
                const JPH::Wheel* wi = veh->GetWheel(unsigned(i));
                float travel = clampf(attachY - wi->GetSuspensionLength() - model->wheelR, -0.12f, 0.12f);
                wm = X * mat4::translate(model->wheelAt[i] + vec3(0, travel, 0)) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), wi->GetSteerAngle()))
                        * mat4::rotate(quat::axisAngle(vec3(0, 0, 1), -wi->GetRotationAngle()));
            } else {
                float st = model->wheelAt[i].x > 0 ? kinSteer : 0.0f;
                wm = X * mat4::translate(model->wheelAt[i]) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), st)) * mat4::rotate(quat::axisAngle(vec3(0, 0, 1), -wheelSpin));
            }
            for (const SubMesh& sm : model->glbWheel[i].subs) put(model->glbWheel[i], sm, model->clean ? &model->glbMats[size_t(sm.material)] : &model->wheelMat, wm);
        }
        return;
    }
    put(bodyMesh, {0, uint32_t(model->bodyIdx.size()), 0}, &paintMat, X);
    put(glassMesh, {0, uint32_t(model->glassIdx.size()), 0}, &glassMat, X);
    put(trimMesh, {0, uint32_t(model->trimIdx.size()), 0}, &trimMat, X);
    put(lightMesh, {0, uint32_t(model->lightIdx.size()), 0}, &lightMat, X);
    put(tailMesh, {0, uint32_t(model->tailIdx.size()), 0}, &tailMat, X);
    for (int i = 0; i < 4; i++) {
        mat4 wm;
        bool left = i % 2 == 0;
        if (veh) {
            JPH::RMat44 m = veh->GetWheelWorldTransform(unsigned(i), JPH::Vec3(0, 0, 1), JPH::Vec3(0, 1, 0));
            for (int r = 0; r < 4; r++)
                for (int k = 0; k < 4; k++) wm(r, k) = m(unsigned(r), unsigned(k));
            wm = mat4::translate(vec3(0, -sink, 0)) * wm;
        } else {
            bool front = i < 2;
            vec3 lp((front ? 0.5f : -0.5f) * model->wheelbase, model->wheelR, (left ? -0.5f : 0.5f) * model->track);
            wm = X * mat4::translate(lp) * mat4::rotate(quat::axisAngle(vec3(0, 0, 1), -wheelSpin));
        }
        // the wheel mesh's rim faces +z: mirror it for the left side
        if (left) wm = wm * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), PI));
        put(model->wheel, model->tyreSub, &tyreMat, wm);
        put(model->wheel, model->rimSub, &rimMat, wm);
    }
}

}  // namespace nl
