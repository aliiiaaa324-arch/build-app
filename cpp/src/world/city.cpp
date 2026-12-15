#include <algorithm>
#include <cstring>
#include "city.h"
#include "liberty.h"
#include "../render/gltf.h"
#include "../../third_party/json.hpp"
#include <cmath>
#include <cstdio>

namespace nl {

using json = nlohmann::json;

static const float CM = 0.01f;
static const float BAY_W = 13.6f;   // facade atlas: 4 bays across 13.6 m
static const float BAY_H = 14.0f;   // and 4 floors over 14 m
static const float CHUNK = 160.0f;


static vec2 gOff;   // world offset of the city being loaded (New York sits north of Miami)
static vec2 P(const json& pt) { return vec2(float(pt[0]) * CM, float(pt[1]) * CM) + gOff; }
static std::pair<int, int> chunkOf(vec2 p) { return {int(std::floor(p.x / CHUNK)), int(std::floor(p.y / CHUNK))}; }
static vec3 v3(vec2 p, float y) { return vec3(p.x, y, p.y); }

Material* City::mat(const Material& m) {
    materials.push_back(std::make_unique<Material>(m));
    return materials.back().get();
}

Material* City::groundMat(const std::string& name, float scale, vec3 tint) {
    static const std::map<std::string, std::pair<vec3, vec3>> tints = {
        {"grass", {{0.66f, 0.66f, 0.48f}, {0.88f, 0.78f, 0.56f}}}, {"sand", {{1.1f, 1.07f, 1.0f}, {1.0f, 0.96f, 0.88f}}},
        {"road", {{0.78f, 0.78f, 0.8f}, {0.92f, 0.9f, 0.88f}}},   {"plaza", {{0.9f, 0.88f, 0.84f}, {0.75f, 0.73f, 0.7f}}},
        {"walk_mia", {{0.95f, 0.93f, 0.9f}, {0.8f, 0.78f, 0.74f}}}, {"walk_ny", {{0.85f, 0.85f, 0.85f}, {0.7f, 0.7f, 0.7f}}}};
    Material m;
    m.albedo = TextureCache::load("textures/ph_" + name + "_diff.jpg", true);
    m.normal = TextureCache::load("textures/ph_" + name + "_nrm.jpg", false);
    m.rough = TextureCache::load("textures/ph_" + name + "_rough.jpg", false);
    m.uvMode = 1;
    m.uvScale = vec2(scale, scale);
    auto it = tints.find(name);
    vec3 a = it != tints.end() ? it->second.first : vec3(1, 1, 1), b = it != tints.end() ? it->second.second : vec3(0.9f, 0.9f, 0.9f);
    m.tint = lin(vec3(a.x * tint.x, a.y * tint.y, a.z * tint.z));
    m.tintB = lin(vec3(b.x * tint.x, b.y * tint.y, b.z * tint.z));
    m.patch = 0.6f;
    if (name == "road") { m.roughness = 1.55f; m.normalScale = 0.55f; m.roadDetail = true; }   // dry asphalt is matte (~0.8): the scan alone reads glossy and sparkles at night
    return mat(m);
}

void City::flush(std::map<std::pair<int, int>, MeshBuilder>& chunks, Material* m, bool shadow) {
    for (auto& [key, b] : chunks) {
        if (b.empty()) continue;
        auto batch = std::make_unique<Batch>();
        batch->mesh = b.build();
        batch->mat = m;
        b.bounds(batch->bmin, batch->bmax);
        batch->bmin = batch->bmin - vec3(0.1f, 0.1f, 0.1f);
        batch->bmax = batch->bmax + vec3(0.1f, 0.1f, 0.1f);
        triangleCount += b.idx.size() / 3;
        batches.push_back(std::move(batch));
    }
    (void)shadow;
    chunks.clear();
}

// ------------------------------------------------------------------ load

bool City::loadPart(const std::string& name, PhysicsWorld& phys, vec2 offset) {
    gOff = offset;
    std::string text = Assets::readText("data/" + name + ".json");
    if (text.empty()) { std::fprintf(stderr, "city: missing data/%s.json\n", name.c_str()); return false; }
    json d = json::parse(text, nullptr, false);
    if (d.is_discarded()) return false;
    miami = d.value("style", "Miami") == "Miami";
    spawns[name] = v3(P(d["spawn"]), 0);
    auto& b = d["bounds"];
    vec2 bmin = vec2(float(b[0]) * CM, float(b[1]) * CM) + offset, bmax = vec2(float(b[2]) * CM, float(b[3]) * CM) + offset;
    boundsMin = roads.empty() ? bmin : min(boundsMin, bmin);
    boundsMax = roads.empty() ? bmax : max(boundsMax, bmax);
    size_t r0 = roads.size(), a0 = areas.size();
    partR0 = r0;
    for (auto& r : d["roads"]) {
        CityRoad cr;
        cr.name = r.value("name", "");
        // streets are widened over the data (more room for traffic and parking); buildings that would stand on the
        // new asphalt or sidewalk are trimmed back below
        float w0 = float(r["w"]) * CM;
        cr.width = std::min(w0 * 1.4f, w0 + 9.0f);
        cr.avenue = r.value("kind", "street") == "avenue";
        cr.oneway = r.value("oneway", 0) != 0;
        cr.lanes = r.value("lanes", 2);
        for (auto& pt : r["pts"]) cr.pts.push_back(P(pt));
        roads.push_back(cr);
    }
    for (auto& a : d["areas"]) {
        CityArea ca;
        ca.type = a.value("type", "plaza");
        ca.name = a.value("name", "");
        for (auto& pt : a["pts"]) ca.pts.push_back(P(pt));
        areas.push_back(ca);
    }
    // ground plane under everything
    {
        vec2 a = bmin - vec2(300, 300), c = bmax + vec2(300, 300);
        std::map<std::pair<int, int>, MeshBuilder> ch;
        // split the ground into tiles so it culls and its depth precision stays good
        float step = 200.0f;
        for (float x = a.x; x < c.x; x += step)
            for (float z = a.y; z < c.y; z += step) {
                float x1 = std::min(x + step, c.x), z1 = std::min(z + step, c.y);
                vec3 q[4] = {{x, -0.075f, z}, {x1, -0.075f, z}, {x1, -0.075f, z1}, {x, -0.075f, z1}};
                ch[chunkOf(vec2(x, z))].quad(q, vec3(0, 1, 0));
            }
        // the open ground between plots: paving downtown (Miami's data covers it with areas), lawns in a city whose
        // data says so (Fort Lauderdale's blocks are houses in gardens)
        // ground layers are a few cm apart; far away the depth buffer cannot tell them apart, so each lower layer is
        // also pushed back in depth (grass 1, plazas 2, sand 3, sea 4, this ground 5, open ocean 6)
        Material* gm = d.value("ground", "plaza") == "grass" ? groundMat("grass", 0.3f, vec3(0.8f, 0.86f, 0.72f))
                                                             : groundMat("plaza", 0.25f, vec3(0.7f, 0.68f, 0.64f));
        gm->depthBias = 5.0f;
        flush(ch, gm);
    }
    this->phys = &phys;
    buildAreas(a0);
    buildRoads(r0);
    buildProps(phys);
    planLots(r0);
    buildBuildings(&d, phys);
    buildTrees(&d);
    buildBeach(a0, phys);
    batchCount = batches.size();
    gOff = vec2();
    std::fprintf(stderr, "city: %s %zu roads, %zu buildings, %zu batches, %zu triangles\n", name.c_str(), roads.size(),
                 footprints.size(), batchCount, triangleCount);
    return true;
}

// ------------------------------------------------------------------ landmarks

namespace {
/// tube between two points (radius r0 -> r1), capped
void tube(MeshBuilder& mb, vec3 a, vec3 b, float r0, float r1, int seg = 12) {
    vec3 ax = normalize(b - a);
    vec3 t = normalize(cross(ax, std::fabs(ax.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0)));
    vec3 u = cross(ax, t);
    uint32_t base = uint32_t(mb.v.size());
    for (int i = 0; i <= seg; i++) {
        float an = TAU * i / seg;
        vec3 d = t * std::cos(an) + u * std::sin(an);
        mb.add(a + d * r0, d, vec2(float(i) / seg, 0));
        mb.add(b + d * r1, d, vec2(float(i) / seg, 1));
    }
    for (int i = 0; i < seg; i++) {
        uint32_t k = base + uint32_t(i) * 2;
        vec3 d = mb.v[k].n;
        mb.tri(k, k + 2, k + 1, d);
        mb.tri(k + 1, k + 2, k + 3, d);
    }
}
void sphere(MeshBuilder& mb, vec3 c, vec3 r, int la = 10, int lo = 16) {
    uint32_t base = uint32_t(mb.v.size());
    for (int y = 0; y <= la; y++)
        for (int x = 0; x <= lo; x++) {
            float th = PI * y / la, ph = TAU * x / lo;
            vec3 n(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
            mb.add(c + vec3(n.x * r.x, n.y * r.y, n.z * r.z), n, vec2(float(x) / lo, float(y) / la));
        }
    for (int y = 0; y < la; y++)
        for (int x = 0; x < lo; x++) {
            uint32_t a = base + uint32_t(y * (lo + 1) + x), b = a + 1, c2 = a + uint32_t(lo + 1), d = c2 + 1;
            vec3 n = mb.v[a].n;
            mb.tri(a, c2, b, n);
            mb.tri(b, c2, d, n);
        }
}
}  // namespace

/// a sculpted classical face on an ellipsoid head (front = +z): brow ridge, deep-set eyes with lids, straight Greek
/// nose, full lips with a mouth line, strong chin, cheekbones, the jaw narrowing toward the chin; wavy hair at the sides
static void sculptHead(MeshBuilder& b, vec3 c, vec3 r) {
    const int NU = 72, NV = 96;
    auto g = [](float a, float s) { return std::exp(-(a / s) * (a / s)); };
    uint32_t base = uint32_t(b.v.size());
    for (int i = 0; i <= NU; i++)
        for (int j = 0; j <= NV; j++) {
            float phi = PI * float(i) / NU, th = TAU * float(j) / NV;
            vec3 d(std::sin(phi) * std::sin(th), std::cos(phi), std::sin(phi) * std::cos(th));
            float x = d.x, y = d.y;
            float front = smoothstep(0.25f, 0.75f, d.z);
            float disp = 0;
            disp += 0.06f * g(y - 0.3f, 0.07f) * g(x, 0.5f);                                      // brow ridge
            disp -= 0.11f * g(y - 0.15f, 0.07f) * (g(x - 0.32f, 0.11f) + g(x + 0.32f, 0.11f));      // eye sockets
            disp += 0.035f * g(y - 0.14f, 0.035f) * (g(x - 0.32f, 0.08f) + g(x + 0.32f, 0.08f));    // eyeballs / lids
            float nose = clampf((0.26f - y) / 0.46f, 0.0f, 1.0f);
            disp += 0.24f * nose * g(x, 0.06f + 0.07f * nose) * (1.0f - smoothstep(-0.2f, -0.24f, y) * 0.0f) * (y > -0.22f ? 1.0f : g(y + 0.22f, 0.03f));
            disp += 0.05f * g(y + 0.2f, 0.04f) * (g(x - 0.08f, 0.05f) + g(x + 0.08f, 0.05f));       // nostril wings
            disp += 0.055f * g(y + 0.35f, 0.035f) * g(x, 0.2f);                                     // upper lip
            disp -= 0.035f * g(y + 0.4f, 0.014f) * g(x, 0.2f);                                      // mouth line
            disp += 0.065f * g(y + 0.45f, 0.04f) * g(x, 0.16f);                                     // lower lip
            disp -= 0.03f * g(y + 0.53f, 0.03f) * g(x, 0.2f);                                       // groove under the lip
            disp += 0.09f * g(y + 0.66f, 0.08f) * g(x, 0.22f);                                      // chin
            disp += 0.05f * g(y + 0.02f, 0.14f) * (g(x - 0.52f, 0.14f) + g(x + 0.52f, 0.14f));      // cheekbones
            disp *= front;
            float jaw = 1.0f - 0.24f * smoothstep(-0.25f, -0.9f, y) * smoothstep(-0.2f, 0.6f, d.z);
            // hair: soft waves over the sides and back of the head, swept back from the forehead
            float hair = (1.0f - front) * smoothstep(-0.3f, 0.2f, y) * (0.05f + 0.035f * std::sin(th * 14.0f + y * 9.0f));
            vec3 p = c + vec3(d.x * r.x * jaw, d.y * r.y, d.z * r.z) * (1.0f + disp + hair);
            b.add(p, d, vec2(float(j) / NV, float(i) / NU));
        }
    for (int i = 0; i < NU; i++)
        for (int j = 0; j < NV; j++) {
            uint32_t a = base + uint32_t(i * (NV + 1) + j), bb = a + 1, cc = a + uint32_t(NV + 1), dd = cc + 1;
            vec3 n = b.v[a].n;
            b.tri(a, cc, bb, n);
            b.tri(bb, cc, dd, n);
        }
}

void City::buildLiberty(PhysicsWorld& phys, vec2 at) {
    // The Statue of Liberty (the 1886 monument is public domain; the mesh is built in liberty.cpp from its published
    // dimensions): star fort, granite pedestal with loggias, sculpted copper figure 46 m to the torch, verdigris,
    // gold-leaf flame lit at night. Stands on land at the south entrance of New York, facing the interstate.
    MeshBuilder stone, granite, copper, flame, dark;
    vec3 C = v3(at, 0.0f);
    float base = buildLibertyPedestal(C, stone, granite, dark);
    buildLibertyFigure(C + vec3(0, base, 0), copper, flame, dark);
    copper.smoothNormals();
    flame.smoothNormals();
    // materials
    Material stoneM;
    stoneM.albedo = TextureCache::load("textures/ph_plaza_diff.jpg", true);
    stoneM.tint = lin(vec3(0.78f, 0.74f, 0.66f));
    stoneM.roughness = 0.9f;
    Material graniteM = stoneM;
    graniteM.tint = lin(vec3(0.72f, 0.66f, 0.6f));
    Material copperM;
    copperM.tint = lin(vec3(0.36f, 0.58f, 0.5f));   // verdigris
    copperM.roughness = 0.62f;
    copperM.metallic = 0.25f;
    Material flameM;
    flameM.tint = lin(vec3(0.95f, 0.72f, 0.3f));
    flameM.metallic = 1.0f;
    flameM.roughness = 0.25f;
    flameM.emissive = TextureCache::solid(255, 190, 90);
    flameM.emission = 0.0f;
    std::map<std::pair<int, int>, MeshBuilder> ch;
    auto key = chunkOf(at);
    ch[key] = std::move(stone); flush(ch, mat(stoneM));
    ch[key] = std::move(granite); flush(ch, mat(graniteM));
    ch[key] = std::move(copper); flush(ch, mat(copperM));
    Material darkM;
    darkM.tint = lin(vec3(0.05f, 0.06f, 0.06f));
    darkM.roughness = 0.8f;
    ch[key] = std::move(dark); flush(ch, mat(darkM));
    ch[key] = std::move(flame);
    torchMat = mat(flameM);
    flush(ch, torchMat);
    // collision: fort and pedestal
    phys.addStaticBox(C + vec3(0, 4.0f, 0), vec3(31.0f, 4.0f, 31.0f), quat());
    phys.addStaticBox(C + vec3(0, 21.0f, 0), vec3(10.0f, 13.0f, 10.0f), quat());
    // floodlights around the base and the torch at night
    for (int i = 0; i < 4; i++) {
        float an = PI * 0.5f * i + 0.4f;
        PointLight L;
        L.pos = C + vec3(std::cos(an) * 14.0f, 10.0f, std::sin(an) * 14.0f);
        L.radius = 60.0f;
        L.color = vec3(260.0f, 240.0f, 210.0f);
        lights.push_back(L);
    }
}

bool City::load(const std::string& start, PhysicsWorld& phys) {
    // one continuous world: Miami at the origin, New York to the north, joined by an interstate you drive along
    phys.addGroundPlane(0.0f);
    miami = true;
    if (!loadPart("Miami", phys, vec2())) return false;
    miami = false;
    // the northern city: Fort Lauderdale (generated from a 3D city model by tools/city_from_stl.py), in the slot
    // the game calls "NewYork" internally
    size_t ftlAreas = areas.size();
    if (!loadPart("FortLauderdale", phys, kNewYorkOffset)) return false;
    buildHighway(phys);
    buildEdge(phys);
    // the New River: where its boats and the water shots go
    float best = 0;
    for (size_t i = ftlAreas; i < areas.size(); i++) {
        if (areas[i].type != "ocean") continue;
        float a = std::fabs(polygonArea(areas[i].pts));
        if (a <= best) continue;
        best = a;
        vec2 c;
        for (auto& p : areas[i].pts) c = c + p;
        c = c / float(areas[i].pts.size());
        // a point inside the river near its middle (the centroid of a bend can be on land)
        vec2 pick = areas[i].pts[0];
        float pd = 1e9f;
        for (int k = 0; k < 400; k++) {
            vec2 q = areas[i].pts[size_t(k) % areas[i].pts.size()] * 0.5f + areas[i].pts[(size_t(k) * 7 + 3) % areas[i].pts.size()] * 0.5f;
            if (pointInPolygon(q, areas[i].pts) && length(q - c) < pd) { pd = length(q - c); pick = q; }
        }
        libertyAt = pick;
    }
    miami = start != "NewYork";
    spawn = spawns[start == "NewYork" ? "FortLauderdale" : "Miami"];
    batchCount = batches.size();
    std::fprintf(stderr, "world: %zu roads, %zu buildings, %zu batches, %zu triangles\n", roads.size(), footprints.size(),
                 batchCount, triangleCount);
    return true;
}

void City::buildHarbor(PhysicsWorld& phys) {
    // harbour west of New York (boats, jet skis, swimming)
    vec2 o = kNewYorkOffset;
    CityArea water;
    water.type = "ocean";
    water.name = "Upper Bay";
    for (vec2 p : {vec2(-1800, -1000), vec2(-930, -1000), vec2(-930, 260), vec2(-1800, 260)}) water.pts.push_back(p + o);
    // Liberty Park: on land at the south entrance of the city, east of the interstate (you see it as you arrive)
    CityArea park;
    park.type = "park";
    park.name = "Liberty Park";
    vec2 ic = vec2(-60, 260) + o;
    for (int i = 0; i < 32; i++) {
        float an = TAU * i / 32.0f;
        park.pts.push_back(ic + vec2(std::cos(an) * 95.0f, std::sin(an) * 80.0f));
    }
    size_t a0 = areas.size();
    areas.push_back(water);
    areas.push_back(park);
    buildAreas(a0);
    libertyAt = ic;
    buildLiberty(phys, ic);
}

void City::buildHighway(PhysicsWorld& phys) {
    (void)phys;
    // Interstate from the north end of Washington Avenue (Miami) to the south end of 7th Avenue (New York), with
    // long gentle bends; four lanes, no sidewalks: guard rails, tall lamps, verges of grass and scattered trees
    vec2 a(-250.0f, -1328.7f), b = vec2(-280.0f, 112.7f) + kNewYorkOffset;
    CityRoad hw;
    hw.name = "Interstate 95";
    hw.width = 24.0f;
    hw.avenue = true;
    hw.highway = true;
    hw.lanes = 4;
    const int N = 14;
    for (int i = 0; i <= N; i++) {
        float t = float(i) / N;
        float bend = std::sin(t * PI) * 140.0f * std::sin(t * PI * 2.0f);   // S-curve, straight at both ends
        float ends = std::min(1.0f, std::min(t, 1.0f - t) * 8.0f);
        hw.pts.push_back(vec2(lerpf(a.x, b.x, t) + bend * ends, lerpf(a.y, b.y, t)));
    }
    size_t r0 = roads.size();
    roads.push_back(hw);
    // verge: grass ground under the whole corridor
    {
        std::map<std::pair<int, int>, MeshBuilder> ch;
        float z0 = b.y + 290.0f, z1 = a.y - 290.0f;
        // 25 m tiles, none over the sea (the verge sits above the water and would hide the coast)
        for (float z = z0; z < z1; z += 25.0f)
            for (float x = -700.0f; x < 300.0f; x += 25.0f) {
                float zz = std::min(z + 25.0f, z1), xx = x + 25.0f;
                if (isWater(vec2(x, z)) || isWater(vec2(xx, z)) || isWater(vec2(x, zz)) || isWater(vec2(xx, zz)) ||
                    isWater(vec2((x + xx) * 0.5f, (z + zz) * 0.5f))) continue;
                vec3 q[4] = {{x, -0.05f, z}, {xx, -0.05f, z}, {xx, -0.05f, zz}, {x, -0.05f, zz}};
                ch[chunkOf(vec2(x, z))].quad(q, vec3(0, 1, 0));
            }
        flush(ch, groundMat("grass", 0.3f, vec3(0.85f, 0.88f, 0.75f)));
    }
    buildRoads(r0);
}

void City::planLots(size_t from) {
    // walk the part's ordinary streets; every ~260 m along one, try a plot on alternating sides, clear of all asphalt
    // and water. Kinds cycle so each city gets fuel stations and a mix of shops
    static const int order[] = {0, 1, 2, 3, 0, 5, 4, 1, 2, 0, 3, 5};   // 5: beauty / make-up
    size_t first = lots.size();
    int next = 0;
    float carry = 120.0f;
    for (size_t r = from; r < roads.size() && lots.size() - first < 12; r++) {
        const CityRoad& rd = roads[r];
        if (rd.highway) continue;
        for (size_t k = 0; k + 1 < rd.pts.size() && lots.size() - first < 12; k++) {
            vec2 a = rd.pts[k], b = rd.pts[k + 1];
            float L = length(b - a);
            if (L < 40.0f) { carry -= L; continue; }
            vec2 al = (b - a) / L, nrm(-al.y, al.x);
            for (float t = std::max(20.0f, carry); t < L - 20.0f; t += 260.0f) {
                carry = 260.0f;
                int kind = order[next % 12];
                float w = kind == 0 ? 36.0f : 20.0f, dp = kind == 0 ? 30.0f : 16.0f;
                for (float side : {(next & 1) ? 1.0f : -1.0f, (next & 1) ? -1.0f : 1.0f}) {
                    vec2 out = nrm * side;
                    vec2 c = a + al * t + out * (rd.width * 0.5f + 4.5f + dp * 0.5f);
                    bool ok = true;
                    for (float u : {-0.5f, 0.0f, 0.5f})
                        for (float v : {-0.5f, 0.0f, 0.5f}) {
                            vec2 q = c + al * (u * w) + out * (v * dp);
                            if (onRoad(q, 1.5f) || isWater(q) || areaAt(q) == "ocean" || areaAt(q) == "sand") ok = false;
                        }
                    for (auto& o : lots) if (length(o.c - c) < 120.0f) ok = false;
                    if (!ok) continue;
                    CityLot lt;
                    lt.c = c; lt.along = al; lt.out = out; lt.w = w; lt.d = dp; lt.kind = kind; lt.ny = cityAt(c)[0] == 'N';
                    lots.push_back(lt);
                    next++;
                    break;
                }
                if (lots.size() - first >= 12) break;
            }
        }
    }
    std::fprintf(stderr, "lots: %zu stores planned \n", lots.size() - first);
}

bool City::inLot(const std::vector<vec2>& poly) const {
    auto inPoly = [&](vec2 p) {
        bool in = false;
        for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
            if (((poly[i].y > p.y) != (poly[j].y > p.y)) && p.x < (poly[j].x - poly[i].x) * (p.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x) in = !in;
        return in;
    };
    for (auto& l : lots) {
        float hw = l.w * 0.5f + 2.0f, hd = l.d * 0.5f + 2.0f;
        for (auto& p : poly) {
            vec2 d = p - l.c;
            if (std::fabs(dot(d, l.along)) < hw && std::fabs(dot(d, l.out)) < hd) return true;
        }
        for (float u : {-1.0f, 0.0f, 1.0f})
            for (float v : {-1.0f, 0.0f, 1.0f})
                if (inPoly(l.c + l.along * (u * hw) + l.out * (v * hd))) return true;
    }
    return false;
}

std::string City::areaAt(vec2 p) const {
    for (auto& a : areas)
        if (pointInPolygon(p, a.pts)) return a.type;
    return "";
}

bool City::isWater(vec2 p) const {
    bool sea = false;
    for (auto& a : areas) {
        if (!pointInPolygon(p, a.pts)) continue;
        if (a.type != "ocean") return false;
        sea = true;
    }
    return sea;
}

// ------------------------------------------------------------------ areas and roads

void City::buildAreas(size_t from) {
    Material water;
    water.normal = TextureCache::load("textures/ph_sand_nrm.jpg", false);
    water.shading = Shading::Water;
    water.castShadow = false;
    water.uvMode = 1;
    water.depthBias = 4.0f;
    Material* waterM = mat(water);
    Material* sandM = groundMat("sand", 0.2f);
    Material* grassM = groundMat("grass", 0.3f);
    Material* plazaM = groundMat("plaza", 0.25f);
    grassM->depthBias = 1.0f;
    plazaM->depthBias = 2.0f;
    sandM->depthBias = 3.0f;
    for (size_t ai = from; ai < areas.size(); ai++) {
        auto& a = areas[ai];
        Material* m = plazaM;
        // layers are 1.5 cm apart below the asphalt, which sits on the physics ground (y = 0): wheels and feet
        // touch what you see
        float y = -0.03f;
        if (a.type == "ocean") { m = waterM; y = -0.06f; }
        else if (a.type == "sand") { m = sandM; y = -0.045f; }
        else if (a.type == "grass" || a.type == "park") { m = grassM; y = -0.015f; }
        auto tris = triangulate(a.pts);
        std::map<std::pair<int, int>, MeshBuilder> ch;
        MeshBuilder& mb = ch[{0, 0}];
        for (auto& p : a.pts) mb.add(v3(p, y), vec3(0, 1, 0), p * 0.25f);
        for (size_t i = 0; i + 2 < tris.size(); i += 3) mb.tri(tris[i], tris[i + 1], tris[i + 2], vec3(0, 1, 0));
        flush(ch, m);
    }
}

/// band along segment a->b between offsets d0..d1 on normal n
static void band(MeshBuilder& mb, vec2 a, vec2 b, vec2 n, float d0, float d1, float y, float v0, float v1) {
    vec3 q[4] = {v3(a + n * d0, y), v3(a + n * d1, y), v3(b + n * d1, y), v3(b + n * d0, y)};
    vec2 uv[4] = {{0, v0}, {1, v0}, {1, v1}, {0, v1}};
    mb.quad(q, vec3(0, 1, 0), uv);
}

static const float kWalkY = 0.17f;

bool City::onRoad(vec2 q, float margin, int skip) const {
    for (size_t r = 0; r < roads.size(); r++) {
        if (int(r) == skip) continue;
        auto& rd = roads[r];
        for (size_t i = 0; i + 1 < rd.pts.size(); i++) {
            vec2 a = rd.pts[i], b = rd.pts[i + 1], d = b - a;
            float len = length(d);
            if (len < 1e-3f) continue;
            vec2 u = d / len;
            float al = dot(q - a, u), off = std::fabs(cross2(u, q - a));
            if (al > -0.5f && al < len + 0.5f && off < rd.width * 0.5f + margin) return true;
        }
    }
    return false;
}

bool City::onPavement(vec2 q, float margin) const {
    // the asphalt plus the 4 m sidewalks beside it (highways have none)
    for (auto& rd : roads) {
        float half = rd.width * 0.5f + (rd.highway ? 0.0f : 4.0f) + margin;
        for (size_t i = 0; i + 1 < rd.pts.size(); i++) {
            vec2 a = rd.pts[i], b = rd.pts[i + 1], d = b - a;
            float len = length(d);
            if (len < 1e-3f) continue;
            vec2 u = d / len;
            float al = dot(q - a, u), off = std::fabs(cross2(u, q - a));
            if (al > -half && al < len + half && off < half) return true;
        }
    }
    return false;
}

/// parts [t0, t1] of a sidewalk line (start p, direction dir, length l) that are not inside another road
std::vector<std::pair<float, float>> City::openIntervals(int self, vec2 p, vec2 dir, float l) const {
    std::vector<std::pair<float, float>> out;
    const float step = 0.5f;
    float start = -1;
    for (float t = 0; t <= l + 1e-3f; t += step) {
        vec2 q = p + dir * std::min(t, l);
        bool blocked = onRoad(q, 0.3f, self);
        if (!blocked && start < 0) start = t;
        if (blocked && start >= 0) { if (t - step - start > 0.4f) out.push_back({start, t - step}); start = -1; }
    }
    if (start >= 0 && l - start > 0.4f) out.push_back({start, l});
    return out;
}

void City::buildRoads(size_t from) {
    std::map<std::pair<int, int>, MeshBuilder> road, walk, paint, curb, poles, heads, rails;
    int ri = int(from);
    for (size_t rIdx = from; rIdx < roads.size(); rIdx++) {
        auto& r = roads[rIdx];
        float w = r.width, along = 0;
        // the asphalt is the physics ground; overlapping roads take turns by a millimetre or two (bounded, so a city
        // with hundreds of streets never lifts its roads off the ground the wheels roll on)
        float y = 0.002f + float(ri % 4) * 0.0015f;
        for (size_t i = 0; i + 1 < r.pts.size(); i++) {
            vec2 a = r.pts[i], b = r.pts[i + 1], d = b - a;
            float l = length(d);
            if (l < 0.01f) continue;
            vec2 n = vec2(-d.y, d.x) / l, dir = d / l;
            auto key = chunkOf((a + b) * 0.5f);
            band(road[key], a, b, n, -w * 0.5f, w * 0.5f, y, along / w, (along + l) / w);
            if (r.highway) {
                // edge lines, dashed lane lines, guard rails on posts, tall lamps every 60 m on both sides
                for (float sd : {-1.0f, 1.0f}) {
                    float o = (w * 0.5f - 0.6f) * sd;
                    band(paint[key], a, b, n, o - 0.08f, o + 0.08f, y + 0.006f, 0, 1);
                    float lane = w * 0.25f * sd;
                    for (float t = 1.0f; t < l - 1.0f; t += 12.0f) {
                        vec2 p0 = a + dir * t, p1 = a + dir * std::min(t + 4.0f, l - 1.0f);
                        band(paint[key], p0, p1, n, lane - 0.07f, lane + 0.07f, y + 0.006f, 0, 1);
                    }
                    vec2 ra = a + n * ((w * 0.5f + 0.8f) * sd), rb = b + n * ((w * 0.5f + 0.8f) * sd);
                    vec3 rm = v3((ra + rb) * 0.5f, 0.0f);
                    rails[key].box(rm + vec3(0, 0.62f, 0), v3(dir, 0) * (l * 0.5f), vec3(0, 0.17f, 0), v3(n, 0) * 0.04f);
                    for (float t = 0; t < l; t += 4.0f)
                        rails[key].box(v3(ra + dir * t, 0.0f) + vec3(0, 0.4f, 0), v3(dir, 0) * 0.05f, vec3(0, 0.4f, 0), v3(n, 0) * 0.05f);
                    for (float t = 20.0f; t < l; t += 60.0f) {
                        vec2 base = a + dir * t + n * ((w * 0.5f + 1.6f) * sd);
                        vec3 pb3 = v3(base, 0.0f);
                        vec3 ax = v3(n * -sd, 0), side = v3(dir, 0);
                        poles[key].box(pb3 + vec3(0, 5.0f, 0), vec3(0.1f, 0, 0), vec3(0, 5.0f, 0), vec3(0, 0, 0.1f));
                        poles[key].box(pb3 + vec3(0, 9.9f, 0) + ax * 1.4f, ax * 1.4f, vec3(0, 0.06f, 0), side * 0.06f);
                        vec3 head = pb3 + vec3(0, 9.8f, 0) + ax * 2.8f;
                        heads[key].box(head, ax * 0.4f, vec3(0, 0.1f, 0), side * 0.2f);
                        PointLight L;
                        L.pos = head - vec3(0, 0.4f, 0);
                        L.radius = 26.0f;
                        L.color = vec3(170.0f, 120.0f, 64.0f);
                        lights.push_back(L);
                        if (phys) phys->addStaticBox(pb3 + vec3(0, 5.0f, 0), vec3(0.12f, 5.0f, 0.12f), quat());
                    }
                    if (phys) {
                        float yaw = std::atan2(dir.x, dir.y);
                        phys->addStaticBox(rm + vec3(0, 0.5f, 0), vec3(0.08f, 0.5f, l * 0.5f), quat::axisAngle({0, 1, 0}, yaw));
                    }
                }
                along += l;
                continue;
            }
            {
                // junctions: zebra crossings in line with the cross street's sidewalks, a stop line before them on the
                // approaching (right-hand) side. A junction is where the sidewalk line on either side meets another road.
                std::vector<float> starts, ends;
                for (float sd : {-1.0f, 1.0f})
                    for (auto [t0, t1] : openIntervals(ri, a + n * ((w * 0.5f + 2.0f) * sd), dir, l)) {
                        if (t0 > 0.5f) starts.push_back(t0);
                        if (t1 < l - 0.5f) ends.push_back(t1);
                    }
                auto merge = [](std::vector<float>& v) {
                    std::sort(v.begin(), v.end());
                    std::vector<float> o;
                    for (float t : v) if (o.empty() || t - o.back() > 3.0f) o.push_back(t);
                    v.swap(o);
                };
                merge(starts); merge(ends);
                auto zebra = [&](float ta, float tb) {
                    ta = std::max(ta, 0.0f); tb = std::min(tb, l);
                    if (tb - ta < 1.5f) return;
                    vec2 p0 = a + dir * ta, p1 = a + dir * tb;
                    for (float o = -w * 0.5f + 0.7f; o + 0.5f < w * 0.5f - 0.5f; o += 1.1f)
                        band(paint[key], p0, p1, n, o, o + 0.5f, y + 0.006f, 0, 1);
                };
                auto stopLine = [&](float t, float sgn) {
                    if (t < 0.3f || t > l - 0.3f) return;
                    vec2 p0 = a + dir * (t - 0.2f), p1 = a + dir * (t + 0.2f);
                    band(paint[key], p0, p1, n, sgn > 0 ? 0.25f : -w * 0.5f + 0.4f, sgn > 0 ? w * 0.5f - 0.4f : -0.25f, y + 0.006f, 0, 1);
                };
                if (w >= 6.0f) {
                    for (float t : ends) { zebra(t - 3.6f, t - 0.4f); stopLine(t - 4.6f, -1.0f); }
                    for (float t : starts) { zebra(t + 0.4f, t + 3.6f); stopLine(t + 4.6f, 1.0f); }
                }
            }
            for (float sd : {-1.0f, 1.0f}) {
                float e0 = w * 0.5f * sd, e1 = (w * 0.5f + 4.0f) * sd;
                float o = (w * 0.5f - 0.35f) * sd;
                band(paint[key], a, b, n, o - 0.06f, o + 0.06f, y + 0.006f, 0, 1);
                // sidewalk pieces between crossing roads (intersections stay open asphalt)
                vec2 sa = a + n * ((e0 + e1) * 0.5f);
                for (auto [t0, t1] : openIntervals(ri, sa, dir, l)) {
                    vec2 pa = a + dir * t0, pb = a + dir * t1;
                    float seg = t1 - t0;
                    band(walk[key], pa, pb, n, std::min(e0, e1), std::max(e0, e1), kWalkY, (along + t0) / 4.0f, (along + t1) / 4.0f);
                    vec3 q[4] = {v3(pa + n * e0, y), v3(pb + n * e0, y), v3(pb + n * e0, kWalkY), v3(pa + n * e0, kWalkY)};
                    curb[key].quad(q, v3(n * -sd, 0));
                    // street lamps every ~30 m on the curb side: pole, arm over the road, lamp head + light
                    for (float t = t0 + 7.0f; t < t1 - 3.0f; t += 30.0f) {
                        vec2 base = a + dir * t + n * (e0 + 0.45f * sd);
                        vec2 toRoad = n * -sd;
                        vec3 pb3 = v3(base, kWalkY);
                        vec3 ax = v3(toRoad, 0), side = v3(dir, 0);
                        // modelled city street light (CC BY, kmb_jr): tapered pole on a plinth, curved arm, LED head.
                        // Model space: y up, arm along +z; node "pole" is metal, "head" the glowing lens.
                        static GltfModel lampG = GltfModel::load("props/street_light.glb");
                        vec3 head = pb3 + vec3(0, 7.05f, 0) + ax * 1.75f;
                        if (!lampG.parts.empty()) {
                            for (auto& pt : lampG.parts) {
                                MeshBuilder& mb = pt.node == "head" ? heads[key] : poles[key];
                                uint32_t b0 = uint32_t(mb.v.size());
                                for (auto q : pt.verts) {
                                    vec3 w = pb3 + side * q.p.x + vec3(0, q.p.y, 0) + ax * q.p.z;
                                    q.n = side * q.n.x + vec3(0, q.n.y, 0) + ax * q.n.z;
                                    q.p = w; q.c = vec4(1, 1, 1, 1);
                                    mb.v.push_back(q);
                                }
                                for (auto i : pt.idx) mb.idx.push_back(b0 + i);
                            }
                            head = pb3 + vec3(0, 7.7f, 0) + ax * 2.8f;
                        } else {
                            poles[key].box(pb3 + vec3(0, 3.6f, 0), vec3(0.07f, 0, 0), vec3(0, 3.6f, 0), vec3(0, 0, 0.07f));
                            poles[key].box(pb3 + vec3(0, 0.35f, 0), vec3(0.13f, 0, 0), vec3(0, 0.35f, 0), vec3(0, 0, 0.13f));
                            poles[key].box(pb3 + vec3(0, 7.15f, 0) + ax * 0.85f, ax * 0.85f, vec3(0, 0.05f, 0), side * 0.05f);
                            heads[key].box(head, ax * 0.32f, vec3(0, 0.08f, 0), side * 0.16f);
                        }
                        PointLight L;
                        L.pos = head - vec3(0, 0.3f, 0);
                        L.radius = 20.0f;
                        L.color = vec3(150.0f, 100.0f, 52.0f);   // warm sodium / LED
                        lights.push_back(L);
                        if (phys) phys->addStaticBox(pb3 + vec3(0, 3.9f, 0), vec3(0.14f, 3.9f, 0.14f), quat());
                        // between this lamp and the next: a spot by the curb and one by the buildings
                        if (t + 15.0f < t1 - 3.0f) {
                            vec2 m = a + dir * (t + 15.0f);
                            propSpots.push_back({m + n * (e0 + 0.6f * sd), toRoad, true});
                            propSpots.push_back({m + dir * 4.0f + n * (e1 - 0.55f * sd), toRoad, false});
                        }
                    }
                    if (phys) {   // raised sidewalk slab for walking / foot IK
                        vec2 c = (pa + pb) * 0.5f + n * ((e0 + e1) * 0.5f);
                        float yaw = std::atan2(dir.x, dir.y);
                        phys->addStaticBox(v3(c, kWalkY * 0.5f), vec3(2.0f, kWalkY * 0.5f, seg * 0.5f), quat::axisAngle({0, 1, 0}, yaw));
                    }
                }
            }
            if (r.avenue) {
                for (float o2 : {-0.12f, 0.12f}) band(paint[key], a, b, n, o2 - 0.05f, o2 + 0.05f, y + 0.006f, 0, 1);
            } else {
                for (float t = 1.5f; t < l - 1.5f; t += 7.5f) {
                    vec2 p0 = a + dir * t, p1 = a + dir * std::min(t + 3.0f, l - 1.5f);
                    band(paint[key], p0, p1, n, -0.06f, 0.06f, y + 0.006f, 0, 1);
                }
            }
            along += l;
        }
        ri++;
    }
    flush(road, groundMat("road", 0.3f));
    flush(walk, groundMat(miami ? "walk_mia" : "walk_ny", 0.3f));
    Material poleM;
    poleM.tint = lin(vec3(0.34f, 0.35f, 0.36f));   // galvanised steel
    poleM.roughness = 0.5f;
    poleM.metallic = 0.85f;
    flush(poles, mat(poleM));
    Material railM;
    railM.tint = lin(vec3(0.62f, 0.63f, 0.64f));
    railM.roughness = 0.35f;
    railM.metallic = 0.9f;
    flush(rails, mat(railM));
    Material headM;
    headM.tint = lin(vec3(0.3f, 0.3f, 0.3f));
    headM.emissive = TextureCache::solid(255, 214, 160);
    headM.roughness = 0.4f;
    lampMat = mat(headM);
    flush(heads, lampMat);
    Material curbM;
    curbM.tint = lin(vec3(0.72f, 0.71f, 0.68f));
    curbM.roughness = 0.9f;
    flush(curb, mat(curbM));
    Material paintM;
    paintM.tint = lin(vec3(0.92f, 0.9f, 0.82f));
    paintM.roughness = 0.65f;
    paintM.castShadow = false;
    flush(paint, mat(paintM));
}

// ------------------------------------------------------------------ buildings

static vec2 outward(const std::vector<vec2>& pts, vec2 a, vec2 b) {
    vec2 d = normalize(b - a);
    vec2 n(-d.y, d.x);
    if (pointInPolygon((a + b) * 0.5f + n * 0.2f, pts)) n = n * -1.0f;
    return n;
}

// ---- architectural details per building type (see the types in buildBuildings) ----
static void cylinder(MeshBuilder& mb, vec3 base, float r, float hgt, int seg, float topR = -1) {
    if (topR < 0) topR = r;
    uint32_t b0 = uint32_t(mb.v.size());
    for (int k = 0; k <= seg; k++) {
        float a = TAU * k / seg;
        vec3 d(std::cos(a), 0, std::sin(a));
        mb.add(base + d * r, d, vec2(float(k) / seg, 0));
        mb.add(base + d * topR + vec3(0, hgt, 0), d, vec2(float(k) / seg, 1));
    }
    for (int k = 0; k < seg; k++) {
        uint32_t a = b0 + uint32_t(k * 2);
        vec3 n = mb.v[a].n;
        mb.tri(a, a + 2, a + 3, n);
        mb.tri(a, a + 3, a + 1, n);
    }
}

static void addArchitecture(MeshBuilder& tb, const std::vector<vec2>& tp, float y0, float y1, int arch, vec3 tint, uint64_t hb, float h, Rng& rng) {
    const float FH = 3.5f;   // floor height of the facade atlas
    vec3 white = lin(vec3(0.95f, 0.95f, 0.93f)), metal = lin(vec3(0.16f, 0.16f, 0.17f)), accent = lin(lerp(tint, vec3(0.2f, 0.55f, 0.6f), 0.55f));
    if ((hb >> 20) % 3 == 1) accent = lin(lerp(tint, vec3(0.85f, 0.35f, 0.45f), 0.5f));
    // the longest edge is the main facade
    size_t main = 0;
    float best = 0;
    for (size_t k = 0; k < tp.size(); k++) { float l = length(tp[(k + 1) % tp.size()] - tp[k]); if (l > best) { best = l; main = k; } }
    for (size_t k = 0; k < tp.size(); k++) {
        vec2 a = tp[k], b = tp[(k + 1) % tp.size()];
        float l = length(b - a);
        if (l < 4.0f) continue;
        vec2 d2 = (b - a) / l, n2 = outward(tp, a, b);
        vec3 dir = v3(d2, 0), nrm = v3(n2, 0), mid = v3((a + b) * 0.5f, 0);
        int floors = int((y1 - y0) / FH);
        if (arch == 1) {
            // Art Deco: thin "eyebrow" sun shades over every window row, corner pilasters, a centre fin above the roof
            tb.color = vec4(white, 1);
            for (int f = 1; f < floors; f++) {
                float y = y0 + f * FH + 2.75f;
                if (y > y1 - 0.4f) break;
                tb.box(mid + vec3(0, y, 0) + nrm * 0.3f, dir * (l * 0.5f - 0.3f), vec3(0, 0.035f, 0), nrm * 0.3f);
            }
            tb.color = vec4(accent, 1);
            for (float sd : {-1.0f, 1.0f}) tb.box(mid + dir * sd * (l * 0.5f - 0.35f) + vec3(0, (y0 + y1) * 0.5f, 0) + nrm * 0.12f, dir * 0.35f, vec3(0, (y1 - y0) * 0.5f, 0), nrm * 0.12f);
            if (k == main) {
                float fh = y1 + 2.2f + float((hb >> 4) % 3);
                tb.color = vec4(white, 1);
                tb.box(mid + vec3(0, (y0 + 3.6f + fh) * 0.5f, 0) + nrm * 0.35f, dir * 0.55f, vec3(0, (fh - y0 - 3.6f) * 0.5f, 0), nrm * 0.35f);
                tb.color = vec4(accent, 1);
                for (int st = 0; st < 3; st++)   // stepped crown
                    tb.box(mid + vec3(0, y1 + 0.9f + st * 0.5f, 0) - nrm * 0.2f, dir * (2.6f - st * 0.8f), vec3(0, 0.25f, 0), nrm * 0.15f);
                // a band of accent colour over the entrance
                tb.box(mid + vec3(0, y0 + 3.9f, 0) + nrm * 0.25f, dir * std::min(4.0f, l * 0.4f), vec3(0, 0.25f, 0), nrm * 0.25f);
            }
        } else if (arch == 2 || arch == 4) {
            // balconies: slabs with railings on the main and opposite faces (towers: continuous white bands)
            bool band = arch == 4;
            if (!(band || k == main || l > best * 0.9f)) continue;
            int bays = band ? 1 : std::max(1, int(l / 7.0f));
            for (int f = 1; f < floors; f++) {
                float y = y0 + f * FH;
                if (y > y1 - 1.0f) break;
                for (int bi = 0; bi < bays; bi++) {
                    float w = band ? l * 0.5f - 0.2f : std::min(2.4f, l / bays * 0.4f);
                    vec3 c = band ? mid : v3(a + d2 * (l * (bi + 0.5f) / bays), 0);
                    float dep = band ? 1.1f : 1.0f;
                    tb.color = vec4(white, 1);
                    tb.box(c + vec3(0, y + 0.08f, 0) + nrm * dep * 0.5f, dir * w, vec3(0, 0.1f, 0), nrm * dep * 0.5f);
                    // railing: dark glass panel as a thin box, a top rail
                    tb.color = vec4(lin(vec3(0.28f, 0.36f, 0.42f)), 1);
                    tb.box(c + vec3(0, y + 0.65f, 0) + nrm * (dep - 0.03f), dir * w, vec3(0, 0.45f, 0), nrm * 0.02f);
                    tb.color = vec4(metal, 1);
                    tb.box(c + vec3(0, y + 1.12f, 0) + nrm * (dep - 0.03f), dir * w, vec3(0, 0.025f, 0), nrm * 0.035f);
                }
            }
        } else if (arch == 6 && k == main && floors >= 3 && l > 8.0f && (hb >> 12) % 2 == 0) {
            // New York fire escape: landings with railings on every floor and ladders between them
            float w = 2.2f, off = l * 0.25f;
            vec3 c = v3(a + d2 * off, 0);
            for (int f = 1; f < floors; f++) {
                float y = y0 + f * FH - 0.2f;
                if (y > y1 - 1.0f) break;
                tb.color = vec4(metal, 1);
                tb.box(c + vec3(0, y, 0) + nrm * 0.65f, dir * w, vec3(0, 0.04f, 0), nrm * 0.6f);
                tb.box(c + vec3(0, y + 0.9f, 0) + nrm * 1.23f, dir * w, vec3(0, 0.025f, 0), nrm * 0.025f);
                for (float sd : {-1.0f, 1.0f}) tb.box(c + dir * sd * w + vec3(0, y + 0.9f, 0) + nrm * 0.65f, dir * 0.025f, vec3(0, 0.025f, 0), nrm * 0.6f);
                for (int pp = -4; pp <= 4; pp++) tb.box(c + dir * (pp * w / 4.5f) + vec3(0, y + 0.45f, 0) + nrm * 1.23f, dir * 0.012f, vec3(0, 0.45f, 0), nrm * 0.012f);
                // the stair to the floor above: a diagonal stringer
                if (f + 1 < floors) {
                    vec3 s0 = c - dir * (w * 0.7f) + vec3(0, y, 0) + nrm * 0.9f, s1 = c + dir * (w * 0.5f) + vec3(0, y + FH, 0) + nrm * 0.9f;
                    vec3 sc = (s0 + s1) * 0.5f, ax = (s1 - s0) * 0.5f;
                    vec3 side = normalize(cross(ax, nrm)) * 0.04f;
                    tb.box(sc, ax, side, nrm * 0.3f);
                }
            }
        }
    }
    // roofs
    if (arch == 3 && tp.size() == 4) {
        // Mediterranean hip roof in terracotta tiles over a rectangle
        vec2 c = (tp[0] + tp[1] + tp[2] + tp[3]) * 0.25f;
        vec2 e0 = tp[1] - tp[0], e1 = tp[2] - tp[1];
        bool long0 = length(e0) >= length(e1);
        vec2 ax = normalize(long0 ? e0 : e1);
        float half = (long0 ? length(e0) : length(e1)) * 0.5f, sh = (long0 ? length(e1) : length(e0)) * 0.5f;
        float rise = std::min(3.0f, sh * 0.55f), ov = 0.5f;
        vec3 r0 = v3(c - ax * std::max(0.0f, half - sh), y1 + rise), r1 = v3(c + ax * std::max(0.0f, half - sh), y1 + rise);
        vec3 tile = lin(vec3(0.72f, 0.33f, 0.2f) * (0.9f + 0.2f * float((hb >> 24) % 5) / 5.0f));
        tb.color = vec4(tile, 1);
        vec2 sideV(-ax.y, ax.x);
        vec3 cc[4];
        vec2 corners[4] = {c - ax * (half + ov) - sideV * (sh + ov), c + ax * (half + ov) - sideV * (sh + ov), c + ax * (half + ov) + sideV * (sh + ov), c - ax * (half + ov) + sideV * (sh + ov)};
        for (int q = 0; q < 4; q++) cc[q] = v3(corners[q], y1 - 0.15f);
        auto face = [&](vec3 p0, vec3 p1, vec3 p2, vec3 p3) {
            vec3 n = normalize(cross(p1 - p0, p3 - p0));
            if (n.y < 0) n = n * -1.0f;
            vec3 q[4] = {p0, p1, p2, p3};
            tb.quad(q, n);
        };
        face(cc[0], cc[1], r1, r0);
        face(cc[2], cc[3], r0, r1);
        {   // hip ends (triangles)
            vec3 n0 = normalize(cross(cc[3] - cc[0], r0 - cc[0])); if (n0.y < 0) n0 = n0 * -1.0f;
            uint32_t i0 = tb.add(cc[0], n0, vec2()), i1 = tb.add(cc[3], n0, vec2()), i2 = tb.add(r0, n0, vec2());
            tb.tri(i0, i1, i2, n0);
            vec3 n1 = normalize(cross(cc[1] - cc[2], r1 - cc[2])); if (n1.y < 0) n1 = n1 * -1.0f;
            uint32_t j0 = tb.add(cc[1], n1, vec2()), j1 = tb.add(cc[2], n1, vec2()), j2 = tb.add(r1, n1, vec2());
            tb.tri(j0, j1, j2, n1);
        }
        // tile courses: thin ridges across the slopes
        tb.color = vec4(tile * 0.75f, 1);
        tb.box((r0 + r1) * 0.5f + vec3(0, 0.06f, 0), (r1 - r0) * 0.5f + v3(ax, 0) * 0.1f, vec3(0, 0.08f, 0), v3(sideV, 0) * 0.12f);
    }
    if (arch == 6 && h > 14.0f && h < 70.0f && (hb >> 14) % 3 == 0) {
        // wooden water tank on a steel stand
        vec2 c;
        for (auto& p : tp) c = c + p;
        c = c / float(tp.size());
        c = c + vec2(rng.range(-2, 2), rng.range(-2, 2));
        vec3 base = v3(c, y1);
        tb.color = vec4(metal, 1);
        for (int lg = 0; lg < 4; lg++) {
            float an = PI * 0.25f + lg * PI * 0.5f;
            tb.box(base + vec3(std::cos(an) * 1.3f, 1.4f, std::sin(an) * 1.3f), vec3(0.08f, 0, 0), vec3(0, 1.4f, 0), vec3(0, 0, 0.08f));
        }
        tb.box(base + vec3(0, 2.8f, 0), vec3(1.7f, 0, 0), vec3(0, 0.08f, 0), vec3(0, 0, 1.7f));
        tb.color = vec4(lin(vec3(0.42f, 0.3f, 0.2f)), 1);
        cylinder(tb, base + vec3(0, 2.88f, 0), 1.55f, 3.4f, 16);
        tb.color = vec4(metal, 1);
        for (float hy : {3.4f, 4.6f, 5.8f}) cylinder(tb, base + vec3(0, hy, 0), 1.58f, 0.08f, 16);
        tb.color = vec4(lin(vec3(0.3f, 0.22f, 0.16f)), 1);
        cylinder(tb, base + vec3(0, 6.28f, 0), 1.65f, 1.1f, 16, 0.05f);
    }
    if (arch == 5 || arch == 7) {
        // glass towers: a crown and roof plant
        vec2 c;
        for (auto& p : tp) c = c + p;
        c = c / float(tp.size());
        tb.color = vec4(lin(vec3(0.55f, 0.57f, 0.6f)), 1);
        tb.box(v3(c, y1 + 1.6f), vec3(3.0f, 0, 0), vec3(0, 1.6f, 0), vec3(0, 0, 2.4f));
        if (h > 80.0f) { tb.color = vec4(lin(vec3(0.75f, 0.76f, 0.78f)), 1); cylinder(tb, v3(c, y1 + 3.2f), 0.18f, 9.0f, 8, 0.05f); }
    }
}

void City::buildBuildings(const void* jp, PhysicsWorld& phys) {
    const json& d = *static_cast<const json*>(jp);
    std::map<int, std::map<std::pair<int, int>, MeshBuilder>> walls;
    std::map<std::pair<int, int>, MeshBuilder> roof, trim;
    Rng rng(77);
    static const vec3 awnings[] = {{0.1f, 0.45f, 0.45f}, {0.85f, 0.35f, 0.3f}, {0.12f, 0.18f, 0.35f}, {0.92f, 0.9f, 0.85f}, {0.95f, 0.75f, 0.25f}};
    int i = 0;
    for (auto& bd : d["buildings"]) {
        std::vector<vec2> pts;
        for (auto& pt : bd["pts"]) pts.push_back(P(pt));
        if (pts.size() < 3) continue;
        if (polygonArea(pts) < 0) std::reverse(pts.begin(), pts.end());
        if (!clipToStreets(pts)) continue;
        if (inLot(pts)) continue;   // fuel station / shop plot
        float h = float(bd["h"]) * CM;
        if (miami && !getenv("NL_NOKIT") && placeKit(pts, h, uint64_t(i) * 2654435761ull + 999)) {
            std::vector<vec3> hull;
            for (auto& p : pts) { hull.push_back(v3(p, 0)); hull.push_back(v3(p, h)); }
            phys.addStaticConvex(hull);
            footprints.push_back(pts);
            i++;
            continue;
        }
        json tiers = bd.contains("tiers") ? bd["tiers"] : json::array({json::array({1.0, bd["h"]})});
        int style = miami ? (h > 45.0f ? 1 : 2) : (h < 26.0f ? (i % 4 == 0 ? 0 : 3) : ((i % 5 == 0 && h > 60.0f) ? 1 : (i % 3 == 1 ? 4 : 0)));
        vec3 tint(bd["c"][0], bd["c"][1], bd["c"][2]);
        // architecture: each building gets a type so streets are not rows of identical boxes
        //   Miami low-rise: 0 plain stucco, 1 Art Deco (eyebrow shades, centre fin, pastel trim), 2 modern residential
        //   (balconies), 3 Mediterranean (tiled hip roof); Miami towers: 4 condo tower with balcony bands, 5 glass
        //   New York: 6 brick walk-up (fire escape, water tower), 7 office
        uint64_t hb = uint64_t(i) * 2654435761ull + 12345;
        int arch;
        float pick = float((hb >> 8) % 1000) / 1000.0f;
        if (miami) {
            if (style == 1) arch = pick < 0.6f ? 4 : 5;
            else if (h < 11.0f && pts.size() == 4) arch = pick < 0.45f ? 3 : (pick < 0.75f ? 1 : 0);
            else arch = pick < 0.4f ? 1 : (pick < 0.75f ? 2 : 0);
            static const vec3 pastel[8] = {{0.98f, 0.78f, 0.8f}, {0.7f, 0.92f, 0.84f}, {0.99f, 0.93f, 0.66f}, {0.72f, 0.85f, 0.97f},
                                           {0.86f, 0.78f, 0.95f}, {0.99f, 0.84f, 0.7f}, {0.96f, 0.95f, 0.9f}, {0.86f, 0.94f, 0.95f}};
            // stucco: the map's raw colours run to olive and mustard; real Miami walls are whites, creams, sand and soft
            // pastels, so the map colour only nudges a chosen wall colour
            static const vec3 stucco[8] = {{0.95f, 0.94f, 0.9f}, {0.93f, 0.89f, 0.8f}, {0.88f, 0.84f, 0.76f}, {0.86f, 0.87f, 0.86f},
                                           {0.96f, 0.9f, 0.84f}, {0.84f, 0.88f, 0.9f}, {0.92f, 0.86f, 0.86f}, {0.9f, 0.91f, 0.84f}};
            tint = lerp(stucco[(hb >> 20) % 8], tint, 0.18f);
            // Art Deco pastels read as olive / violet on big walls in shade: keep them soft (half way to white stucco)
            if (arch == 1) tint = lerp(pastel[(hb >> 16) % 8], vec3(0.97f, 0.96f, 0.93f), h > 14.0f ? 0.55f : 0.45f);
            else if (arch == 2 || arch == 4) tint = lerp(tint, vec3(0.96f, 0.95f, 0.92f), 0.65f);
            else if (arch == 3) tint = lerp(pastel[(hb >> 16) % 8], vec3(0.95f, 0.88f, 0.75f), 0.5f);
        } else arch = (style == 1 || style == 4) ? 7 : 6;
        if (style != 2) {
            float k = 0.85f + float(i % 30) / 100.0f;
            tint = tint * 0.45f + vec3(k, k, k) * 0.55f;
        }
        vec3 tl = lin(tint);
        vec2 centre;
        for (auto& p : pts) centre = centre + p;
        centre = centre / float(pts.size());
        auto key = chunkOf(centre);
        float y0 = 0;
        bool first = true;
        for (auto& t : tiers) {
            float s = float(t[0]), y1 = float(t[1]) * CM;
            std::vector<vec2> tp;
            for (auto& p : pts) tp.push_back(centre + (p - centre) * s);
            // walls (facade atlas, tinted by vertex colour)
            MeshBuilder& wb = walls[style][key];
            wb.color = vec4(tl, 1);
            float u = 0;
            for (size_t k = 0; k < tp.size(); k++) {
                vec2 a = tp[k], b = tp[(k + 1) % tp.size()];
                float l = length(b - a);
                if (l < 1e-3f) continue;
                float u1 = u + l / BAY_W;
                vec3 q[4] = {v3(a, y0), v3(b, y0), v3(b, y1), v3(a, y1)};
                vec2 uv[4] = {{u, -y0 / BAY_H}, {u1, -y0 / BAY_H}, {u1, -y1 / BAY_H}, {u, -y1 / BAY_H}};
                vec2 n2 = outward(tp, a, b);
                wb.quad(q, v3(n2, 0), uv);
                u = u1;
            }
            // roof cap
            auto tris = triangulate(tp);
            MeshBuilder& rb = roof[key];
            uint32_t base = uint32_t(rb.v.size());
            for (auto& p : tp) rb.add(v3(p, y1), vec3(0, 1, 0), p * 0.2f);
            for (size_t k = 0; k + 2 < tris.size(); k += 3) rb.tri(base + tris[k], base + tris[k + 1], base + tris[k + 2], vec3(0, 1, 0));
            // details: parapet, cornice, belt course, awnings, rooftop AC units
            MeshBuilder& tb = trim[key];
            vec3 trimCol = lin(lerp(tint, vec3(0.95f, 0.94f, 0.9f), 0.55f));
            vec3 awn = lin(awnings[rng.next() % 5]);
            bool glass = style == 1;
            for (size_t k = 0; k < tp.size(); k++) {
                vec2 a = tp[k], b = tp[(k + 1) % tp.size()];
                float l = length(b - a);
                if (l < 1.0f) continue;
                vec2 d2 = (b - a) / l, n2 = outward(tp, a, b);
                vec3 dir = v3(d2, 0), nrm = v3(n2, 0), mid = v3((a + b) * 0.5f, 0);
                tb.color = vec4(trimCol * 0.95f, 1);
                tb.box(mid + vec3(0, y1 + 0.45f, 0) - nrm * 0.12f, dir * (l * 0.5f), vec3(0, 0.45f, 0), nrm * 0.12f);
                if (glass) continue;
                tb.color = vec4(trimCol, 1);
                tb.box(mid + vec3(0, y1 - 0.3f, 0) + nrm * 0.14f, dir * (l * 0.5f + 0.2f), vec3(0, 0.22f, 0), nrm * 0.22f);
                if (first && y1 > 6.0f) {
                    tb.box(mid + vec3(0, 4.2f, 0) + nrm * 0.08f, dir * (l * 0.5f + 0.08f), vec3(0, 0.14f, 0), nrm * 0.12f);
                    if (miami && l > 6.0f && rng.uniform() < 0.55f) {
                        float w = std::min(l - 1.5f, 9.0f) * 0.5f;
                        vec3 q[4] = {mid + vec3(0, 3.7f, 0) - dir * w + nrm * 0.05f, mid + vec3(0, 3.7f, 0) + dir * w + nrm * 0.05f,
                                     mid + vec3(0, 3.05f, 0) + dir * w + nrm * 1.4f, mid + vec3(0, 3.05f, 0) - dir * w + nrm * 1.4f};
                        vec3 up = normalize(cross(q[1] - q[0], q[3] - q[0]));
                        if (up.y < 0) up = up * -1.0f;
                        tb.color = vec4(awn, 1);
                        tb.quad(q, up);
                        tb.color = vec4(awn * 0.7f, 1);
                        tb.quad(q, up * -1.0f);
                        tb.color = vec4(awn * 0.9f, 1);
                        tb.box(mid + vec3(0, 2.9f, 0) + nrm * 1.4f, dir * w, vec3(0, 0.15f, 0), nrm * 0.02f);
                    }
                }
            }
            if (first) addArchitecture(tb, tp, y0, y1, arch, tint, hb, h, rng);
            if (y1 > 5.0f) {
                vec2 c;
                for (auto& p : tp) c = c + p;
                c = c / float(tp.size());
                // roof plant: a stair / lift bulkhead in the wall colour, condenser units, vent stacks
                float span = 1e9f;
                for (auto& p : tp) span = std::min(span, length(p - c));
                if (span > 4.5f && rng.uniform() < 0.7f) {
                    vec2 bo(rng.range(-2, 2), rng.range(-2, 2));
                    if (!pointInPolygon(c + bo, tp)) bo = vec2();
                    tb.color = vec4(lin(lerp(tint, vec3(0.9f, 0.89f, 0.86f), 0.6f)) * 0.92f, 1);
                    tb.box(vec3(c.x + bo.x, y1 + 1.25f, c.y + bo.y), vec3(1.4f, 0, 0), vec3(0, 1.25f, 0), vec3(0, 0, 1.2f));
                    tb.color = vec4(lin(vec3(0.5f, 0.5f, 0.5f)), 1);
                    tb.box(vec3(c.x + bo.x, y1 + 2.55f, c.y + bo.y), vec3(1.5f, 0, 0), vec3(0, 0.06f, 0), vec3(0, 0, 1.3f));
                }
                for (int vs = 0; vs < 3; vs++) {
                    vec2 vo(rng.range(-span * 0.6f, span * 0.6f), rng.range(-span * 0.6f, span * 0.6f));
                    if (!pointInPolygon(c + vo, tp)) continue;
                    tb.color = vec4(lin(vec3(0.55f, 0.56f, 0.57f)), 1);
                    tb.box(vec3(c.x + vo.x, y1 + 0.35f, c.y + vo.y), vec3(0.09f, 0, 0), vec3(0, 0.35f, 0), vec3(0, 0, 0.09f));
                }
                int units = 2 + int(rng.next() % 4);
                for (int un = 0; un < units; un++) {
                    vec2 off(rng.range(-span * 0.55f, span * 0.55f), rng.range(-span * 0.55f, span * 0.55f));
                    if (!pointInPolygon(c + off, tp)) off = vec2();
                    float g = 0.62f * rng.range(0.85f, 1.05f);
                    tb.color = vec4(lin(vec3(g, g * 1.01f, g * 1.03f)), 1);
                    tb.box(vec3(c.x + off.x, y1 + 0.5f, c.y + off.y), vec3(rng.range(0.5f, 0.9f), 0, 0), vec3(0, 0.5f, 0), vec3(0, 0, rng.range(0.4f, 0.7f)));
                }
            }
            y0 = y1;
            first = false;
        }
        // collision: the base footprint as a prism
        std::vector<vec3> hull;
        for (auto& p : pts) { hull.push_back(v3(p, 0)); hull.push_back(v3(p, h)); }
        phys.addStaticConvex(hull);
        footprints.push_back(pts);
        i++;
    }
    if (!kitInsts.empty()) std::fprintf(stderr, "city: %zu modelled Miami buildings placed\n", kitInsts.size());
    for (auto& [style, ch] : walls) {
        std::string base = "textures/fc_" + std::to_string(style) + "_";
        Material m;
        m.albedo = TextureCache::load(base + "d.jpg", true);
        m.normal = TextureCache::load(base + "n.jpg", false);
        m.rough = TextureCache::load(base + "r.jpg", false);
        m.metalMap = TextureCache::load(base + "m.jpg", false);
        m.emissive = TextureCache::load(base + "e.jpg", true);
        m.metallic = 1.0f;
        m.emission = 0.0f;
        m.shading = Shading::Facade;            // interior-mapped windows, shopfronts, weathering (shaders.cpp)
        m.patch = style == 1 ? 0.55f : 0.0f;    // curtain-wall towers: coated, more reflective glass
        Material* mp = mat(m);
        facadeMats.push_back(mp);
        flush(ch, mp);
    }
    Material trimM;
    trimM.roughness = 0.85f;
    flush(trim, mat(trimM));
    flush(roof, groundMat("roof", 0.12f, vec3(0.95f, 0.95f, 0.93f)));   // light concrete / membrane roofs (CC0 ambientCG)
}

void City::setNight(float n) {
    for (auto* m : facadeMats) m->emission = n * 1.6f;
    for (auto* m : kitLit) m->emission = 0.15f + n * 2.5f;
    if (torchMat) torchMat->emission = 0.6f + n * 12.0f;
    if (lampMat) lampMat->emission = n * 40.0f;
}

// ------------------------------------------------------------------ vegetation

namespace {
struct TreeParts {
    MeshBuilder trunk, leaves, nuts;
    float height = 8;
};

/// Coconut palm: ringed, leaning trunk; keeled, arching fronds; a few dead fronds; coconuts.
TreeParts palmMesh(int variant) {
    TreeParts tp;
    Rng rng(uint64_t(100 + variant));
    float trunkH = rng.range(7.0f, 9.5f), lean = rng.range(0.4f, 1.2f);
    tp.height = trunkH + 2.0f;
    auto axis = [&](float t) { return vec3(lean * t * t, t * trunkH, 0.15f * lean * std::sin(t * 2.0f)); };
    const int segs = 10, rings = 16;
    for (int ring = 0; ring < rings; ring++) {
        float t0 = float(ring) / rings, t1 = float(ring + 1) / rings;
        for (int s = 0; s < segs; s++) {
            float a0 = TAU * s / segs, a1 = TAU * (s + 1) / segs;
            float r0 = 0.17f + 0.09f * std::pow(1.0f - t0, 6.0f), r1 = 0.17f + 0.09f * std::pow(1.0f - t1, 6.0f);
            vec3 c0 = axis(t0), c1 = axis(t1);
            vec3 q[4] = {c0 + vec3(std::cos(a0) * r0, 0, std::sin(a0) * r0), c0 + vec3(std::cos(a1) * r0, 0, std::sin(a1) * r0),
                         c1 + vec3(std::cos(a1) * r1, 0, std::sin(a1) * r1), c1 + vec3(std::cos(a0) * r1, 0, std::sin(a0) * r1)};
            vec2 uv[4] = {{float(s) / segs, t0 * trunkH / 1.6f}, {float(s + 1) / segs, t0 * trunkH / 1.6f},
                          {float(s + 1) / segs, t1 * trunkH / 1.6f}, {float(s) / segs, t1 * trunkH / 1.6f}};
            float am = (a0 + a1) * 0.5f;
            tp.trunk.quad(q, vec3(std::cos(am), 0, std::sin(am)), uv);
        }
    }
    tp.trunk.smoothNormals();
    vec3 crown = axis(1.0f);
    // coconuts: small spheres
    for (int k = 0; k < 5; k++) {
        float a = TAU * k / 5.0f + rng.uniform() * 0.5f;
        vec3 c = crown + vec3(std::cos(a) * 0.2f, -0.25f - rng.uniform() * 0.15f, std::sin(a) * 0.2f);
        const int la = 4, lo = 8;
        uint32_t base = uint32_t(tp.nuts.v.size());
        for (int y = 0; y <= la; y++)
            for (int x = 0; x <= lo; x++) {
                float th = PI * y / la, ph = TAU * x / lo;
                vec3 n(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
                tp.nuts.add(c + vec3(n.x * 0.11f, n.y * 0.12f, n.z * 0.11f), n, vec2(0, 0));
            }
        for (int y = 0; y < la; y++)
            for (int x = 0; x < lo; x++) {
                uint32_t a0 = base + uint32_t(y * (lo + 1) + x), a1 = a0 + 1, b0 = a0 + lo + 1, b1 = b0 + 1;
                vec3 out = tp.nuts.v[a0].n + tp.nuts.v[b1].n;
                tp.nuts.tri(a0, b0, b1, out);
                tp.nuts.tri(a0, b1, a1, out);
            }
    }
    const int nF = 18;
    for (int f = 0; f < nF + 4; f++) {
        bool dead = f >= nF;
        float ang = TAU * f / nF + rng.range(-0.15f, 0.15f);
        vec3 dir(std::cos(ang), 0, std::sin(ang)), side(-dir.z, 0, dir.x);
        float len = rng.range(3.6f, 4.6f) * (dead ? 0.8f : 1.0f);
        float rise = dead ? -1.5f : rng.range(0.6f, 1.6f), droop = dead ? 0.8f : rng.range(1.8f, 2.8f);
        float halfW = 0.85f;
        vec3 tint = dead ? lin(vec3(0.62f, 0.5f, 0.28f)) : vec3(1, 1, 1) * rng.range(0.85f, 1.05f);
        tp.leaves.color = vec4(tint, 1);
        const int steps = 8;
        vec3 prev;
        for (int s = 0; s <= steps; s++) {
            float t = float(s) / steps;
            vec3 c = crown + dir * (len * t) + vec3(0, rise * t - droop * t * t, 0);
            if (s > 0) {
                float t0 = float(s - 1) / steps;
                float w0 = halfW * (0.35f + 0.65f * std::sin(PI * std::min(t0 * 1.15f + 0.05f, 1.0f)));
                float w1 = halfW * (0.35f + 0.65f * std::sin(PI * std::min(t * 1.15f + 0.05f, 1.0f)));
                const float fold = 0.45f;
                vec3 p[6] = {prev - side * w0 - vec3(0, w0 * fold, 0), prev, prev + side * w0 - vec3(0, w0 * fold, 0),
                             c - side * w1 - vec3(0, w1 * fold, 0), c, c + side * w1 - vec3(0, w1 * fold, 0)};
                float v0 = 1.0f - t0, v1 = 1.0f - t;
                vec2 uv[6] = {{0, v0}, {0.5f, v0}, {1, v0}, {0, v1}, {0.5f, v1}, {1, v1}};
                vec3 up = normalize(cross(c - prev, side)) * -1.0f;
                if (up.y < 0) up = up * -1.0f;
                uint32_t b = uint32_t(tp.leaves.v.size());
                for (int k = 0; k < 6; k++) tp.leaves.add(p[k], up, uv[k]);
                tp.leaves.tri(b + 0, b + 1, b + 4, up);
                tp.leaves.tri(b + 0, b + 4, b + 3, up);
                tp.leaves.tri(b + 1, b + 2, b + 5, up);
                tp.leaves.tri(b + 1, b + 5, b + 4, up);
            }
            prev = c;
        }
    }
    tp.leaves.smoothNormals();
    return tp;
}

/// Street tree: trunk with limbs and a canopy of alpha leaf cards whose normals point out of the crown.
TreeParts streetTree(int variant) {
    TreeParts tp;
    tp.height = 7.0f;
    Rng rng(uint64_t(300 + variant));
    auto cylinder = [&](vec3 base, vec3 axisDir, float len, float r0, float r1, int segs) {
        vec3 a = normalize(axisDir);
        vec3 t = normalize(cross(std::fabs(a.y) > 0.9f ? vec3(1, 0, 0) : vec3(0, 1, 0), a));
        vec3 bi = cross(a, t);
        for (int s = 0; s < segs; s++) {
            float a0 = TAU * s / segs, a1 = TAU * (s + 1) / segs;
            vec3 n0 = t * std::cos(a0) + bi * std::sin(a0), n1 = t * std::cos(a1) + bi * std::sin(a1);
            vec3 q[4] = {base + n0 * r0, base + n1 * r0, base + a * len + n1 * r1, base + a * len + n0 * r1};
            vec2 uv[4] = {{float(s) / segs, 0}, {float(s + 1) / segs, 0}, {float(s + 1) / segs, len / 1.6f}, {float(s) / segs, len / 1.6f}};
            tp.trunk.quad(q, normalize(n0 + n1), uv);
        }
    };
    cylinder(vec3(0, 0, 0), vec3(0, 1, 0), 3.2f, 0.17f, 0.1f, 8);
    for (int k = 0; k < 4; k++) {
        float a = TAU * k / 4.0f + rng.uniform() * 0.6f;
        vec3 d(std::cos(a) * 0.6f, 0.8f, std::sin(a) * 0.6f);
        cylinder(vec3(0, 3.0f, 0), d, 1.8f, 0.07f, 0.03f, 6);
    }
    tp.trunk.smoothNormals();
    vec3 centre(0, 4.8f, 0);
    for (int k = 0; k < 46; k++) {
        vec3 dv = normalize(vec3(rng.range(-1, 1), rng.range(-0.6f, 1), rng.range(-1, 1)));
        float rr = rng.range(0.4f, 1.0f);
        vec3 p = centre + vec3(dv.x * 2.2f, dv.y * 1.6f, dv.z * 2.2f) * rr;
        float size = rng.range(1.1f, 1.7f);
        quat q = quat::axisAngle({0, 1, 0}, rng.uniform() * TAU) * quat::axisAngle({1, 0, 0}, rng.range(-0.6f, 0.6f));
        tp.leaves.color = vec4(vec3(1, 1, 1) * rng.range(0.8f, 1.1f), 1);
        const vec3 corners[4] = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
        const vec2 uvs[4] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
        uint32_t b = uint32_t(tp.leaves.v.size());
        for (int c = 0; c < 4; c++) {
            vec3 w = p + q.rotate(corners[c] * (size * 0.5f));
            tp.leaves.add(w, normalize(w - centre + vec3(0, 0.6f, 0)), uvs[c]);
        }
        vec3 fn = q.rotate(vec3(0, 0, 1));
        tp.leaves.tri(b, b + 1, b + 2, fn);
        tp.leaves.tri(b, b + 2, b + 3, fn);
    }
    return tp;
}
}  // namespace

/// keep a building footprint off the (widened) asphalt and its 4 m sidewalk: cut it along each nearby road's edge.
/// Returns false if too little of the building is left.
bool City::clipToStreets(std::vector<vec2>& pts) const {
    float a0 = std::fabs(polygonArea(pts));
    for (size_t ri = partR0; ri < roads.size(); ri++) {
        const CityRoad& r = roads[ri];
        float edge = r.width * 0.5f + 4.0f;
        for (size_t i = 0; i + 1 < r.pts.size(); i++) {
            vec2 a = r.pts[i], d = r.pts[i + 1] - a;
            float L = length(d);
            if (L < 0.01f) continue;
            vec2 dir = d / L, n(-dir.y, dir.x);
            vec2 c;
            for (vec2 p : pts) c = c + p;
            c = c / float(pts.size());
            float t = dot(c - a, dir), dist = dot(c - a, n);
            if (t < -6.0f || t > L + 6.0f || std::fabs(dist) > edge + 120.0f || std::fabs(dist) < edge * 0.6f) continue;
            float sd = dist > 0 ? 1.0f : -1.0f;
            bool cut = false;
            for (vec2 p : pts) if (sd * dot(p - a, n) < edge) { cut = true; break; }
            if (!cut) continue;
            // Sutherland-Hodgman against the half-plane sd * dot(p - a, n) >= edge
            std::vector<vec2> out;
            for (size_t k = 0; k < pts.size(); k++) {
                vec2 P = pts[k], Q = pts[(k + 1) % pts.size()];
                float dp = sd * dot(P - a, n) - edge, dq = sd * dot(Q - a, n) - edge;
                if (dp >= 0) out.push_back(P);
                if ((dp >= 0) != (dq >= 0)) out.push_back(P + (Q - P) * (dp / (dp - dq)));
            }
            pts.swap(out);
            if (pts.size() < 3) return false;
        }
    }
    float a1 = std::fabs(polygonArea(pts));
    return a1 > 25.0f && a1 > a0 * 0.2f;
}

void City::buildTrees(const void* jp) {
    const json& d = *static_cast<const json*>(jp);
    Rng rng(11);
    // variant -> chunk -> instance transforms
    std::map<int, std::map<std::pair<int, int>, std::vector<mat4>>> groups;
    for (auto& t : d["trees"]) {
        vec2 p = vec2(float(t[0]) * CM, float(t[1]) * CM) + gOff;
        // the streets were widened: a tree that is now on the asphalt moves back to the kerb side of the sidewalk
        for (size_t ri = partR0; ri < roads.size(); ri++) {
            const CityRoad& r = roads[ri];
            for (size_t i = 0; i + 1 < r.pts.size(); i++) {
                vec2 a = r.pts[i], d = r.pts[i + 1] - a;
                float L = length(d);
                if (L < 0.01f) continue;
                vec2 dir = d / L, n(-dir.y, dir.x);
                float tt = dot(p - a, dir), dist = dot(p - a, n);
                if (tt < 0 || tt > L || std::fabs(dist) > r.width * 0.5f + 0.8f) continue;
                p = p + n * ((dist >= 0 ? 1.0f : -1.0f) * (r.width * 0.5f + 1.0f) - dist);
            }
        }
        int v = int(rng.next() % 3);
        float s = rng.range(0.9f, 1.15f);
        mat4 xf = mat4::translate(v3(p, 0)) * mat4::rotateY(rng.uniform() * TAU) * mat4::scale(vec3(s, s, s));
        groups[v][chunkOf(p)].push_back(xf);
    }
    Material bark;
    bark.albedo = TextureCache::load("textures/palm_bark.png", true);
    bark.tint = miami ? lin(vec3(0.95f, 0.9f, 0.85f)) : lin(vec3(0.55f, 0.48f, 0.42f));
    bark.roughness = 0.95f;
    Material* barkM = mat(bark);
    Material leaf;
    leaf.albedo = TextureCache::load(miami ? "textures/palm_frond.png" : "textures/leaf_cluster.png", true);
    leaf.alphaTest = true;
    leaf.twoSided = true;
    leaf.shading = Shading::Foliage;
    leaf.roughness = 0.7f;
    Material nut;
    nut.tint = lin(vec3(0.32f, 0.26f, 0.12f));
    nut.roughness = 0.7f;
    Material* nutM = mat(nut);
    // Miami: scanned-quality palm models (CC BY, evolveduk): coconut palms and date palms, one batch per material
    struct PalmModel { std::vector<MeshBuilder> parts; std::vector<Material*> mats; float height = 0; };
    auto loadPalm = [&](const char* file, float scale) {
        PalmModel pm;
        GltfModel g = GltfModel::load(file);
        if (g.parts.empty()) return pm;
        pm.height = (g.bmax.y - g.bmin.y) * scale;
        pm.parts.resize(g.materials.size());
        for (auto& pt : g.parts) {
            if (pt.material < 0 || pt.material >= int(pm.parts.size())) continue;
            MeshBuilder& mb = pm.parts[size_t(pt.material)];
            uint32_t base = uint32_t(mb.v.size());
            for (auto q : pt.verts) { q.p = vec3(q.p.x * scale, (q.p.y - g.bmin.y) * scale, q.p.z * scale); q.c = vec4(1, 1, 1, 1); mb.v.push_back(q); }
            for (auto i : pt.idx) mb.idx.push_back(base + i);
        }
        for (auto& gm : g.materials) {
            Material mt;
            mt.albedo = gm.albedo; mt.normal = gm.normal; mt.rough = gm.rough;
            mt.tint = vec3(gm.baseColor.x, gm.baseColor.y, gm.baseColor.z);
            mt.roughness = std::max(gm.roughness, 0.6f); mt.metallic = 0;
            mt.alphaTest = gm.mask; mt.twoSided = gm.doubleSided || gm.mask;
            if (gm.mask) mt.shading = Shading::Foliage;
            // the whole crown sways together (fronds, stalks, coconuts); the trunk stays put
            mt.wind = vec2(0.05f, pm.height * 0.62f);
            pm.mats.push_back(mat(mt));
        }
        return pm;
    };
    PalmModel palms[2];
    if (miami) { palms[0] = loadPalm("props/palm_coconut.glb", 1.35f); palms[1] = loadPalm("props/palm_date.glb", 1.15f); }
    for (auto& [variant, chunks] : groups) {
        PalmModel* pm = miami && !palms[variant == 1 ? 1 : 0].parts.empty() ? &palms[variant == 1 ? 1 : 0] : nullptr;
        if (pm) {
            for (auto& [key, xfs] : chunks) {
                vec3 mn(1e9f, 1e9f, 1e9f), mx(-1e9f, -1e9f, -1e9f);
                for (auto& x : xfs) {
                    vec3 p(x(0, 3), x(1, 3), x(2, 3));
                    mn = vec3(std::min(mn.x, p.x - 6), 0.0f, std::min(mn.z, p.z - 6));
                    mx = vec3(std::max(mx.x, p.x + 6), pm->height * 1.2f, std::max(mx.z, p.z + 6));
                }
                for (size_t m = 0; m < pm->parts.size(); m++) {
                    if (pm->parts[m].empty()) continue;
                    auto batch = std::make_unique<Batch>();
                    batch->mesh = pm->parts[m].build();
                    batch->mesh.setInstances(xfs);
                    batch->mat = pm->mats[m];
                    batch->bmin = mn;
                    batch->bmax = mx;
                    triangleCount += pm->parts[m].idx.size() / 3 * xfs.size();
                    batches.push_back(std::move(batch));
                }
            }
            continue;
        }
        TreeParts tp = miami ? palmMesh(variant) : streetTree(variant);
        Material lv = leaf;
        lv.wind = miami ? vec2(0.05f, tp.height - 2.5f) : vec2(0.03f, 3.0f);
        Material* leafM = mat(lv);
        for (auto& [key, xfs] : chunks) {
            vec3 mn(1e9f, 1e9f, 1e9f), mx(-1e9f, -1e9f, -1e9f);
            for (auto& x : xfs) {
                vec3 p(x(0, 3), x(1, 3), x(2, 3));
                mn = vec3(std::min(mn.x, p.x - 6), 0.0f, std::min(mn.z, p.z - 6));
                mx = vec3(std::max(mx.x, p.x + 6), tp.height + 2.0f, std::max(mx.z, p.z + 6));
            }
            std::pair<const MeshBuilder*, Material*> parts[3] = {{&tp.trunk, barkM}, {&tp.leaves, leafM}, {&tp.nuts, nutM}};
            for (auto& [mb, m] : parts) {
                if (mb->empty()) continue;
                auto batch = std::make_unique<Batch>();
                batch->mesh = mb->build();
                batch->mesh.setInstances(xfs);
                batch->mat = m;
                batch->bmin = mn;
                batch->bmax = mx;
                triangleCount += mb->idx.size() / 3 * xfs.size();
                batches.push_back(std::move(batch));
            }
        }
    }
}

// ------------------------------------------------------------------ draw

void City::submit(Renderer& r) const {
    for (auto& k : kitInsts) {
        const KitKind& kk = *kitKinds[size_t(k.kind)];
        float d2 = dot(k.centre - viewPos, k.centre - viewPos);
        if (d2 > 900.0f * 900.0f) continue;
        const Mesh& m = d2 > 110.0f * 110.0f && kk.lod1.indexCount ? kk.lod1 : kk.lod0;
        for (auto& s : m.subs) {
            DrawItem d;
            d.mesh = &m; d.sub = s; d.mat = kitMats[size_t(s.material)];
            d.model = k.model;
            d.hasBounds = true; d.bmin = k.bmin; d.bmax = k.bmax;
            r.submit(d);
        }
    }
    for (auto& b : batches) {
        DrawItem d;
        d.mesh = &b->mesh;
        d.sub = b->mesh.subs[0];
        d.mat = b->mat;
        d.hasBounds = true;
        d.bmin = b->bmin;
        d.bmax = b->bmax;
        r.submit(d);
    }
}

}  // namespace nl

// ------------------------------------------------------------------ street furniture

namespace nl {
void City::buildProps(PhysicsWorld& phys) {
    struct Kind { const char* file; GltfModel g; std::vector<Material*> mats; size_t tris = 0; };
    static std::map<std::string, std::unique_ptr<Kind>> cache;
    auto kind = [&](const char* f) -> Kind* {
        auto& k = cache[f];
        if (!k) {
            k = std::make_unique<Kind>();
            k->file = f;
            k->g = GltfModel::load(std::string("props/") + f + ".glb");
            for (auto& pt : k->g.parts) k->tris += pt.idx.size() / 3;
            // centre on the footprint (kits such as the bench are modelled off-origin)
            vec3 c = (k->g.bmin + k->g.bmax) * 0.5f;
            for (auto& pt : k->g.parts) for (auto& q : pt.verts) { q.p.x -= c.x; q.p.z -= c.z; }
            k->g.bmin.x -= c.x; k->g.bmax.x -= c.x; k->g.bmin.z -= c.z; k->g.bmax.z -= c.z;
        }
        if (k->mats.empty() && !k->g.parts.empty())
            for (auto& g : k->g.materials) {
                Material mt;
                mt.albedo = g.albedo; mt.normal = g.normal; mt.rough = g.rough; mt.metalMap = g.metal;
                mt.tint = vec3(g.baseColor.x, g.baseColor.y, g.baseColor.z);
                mt.roughness = g.roughness; mt.metallic = g.metallic;
                mt.alphaTest = g.mask; mt.twoSided = g.doubleSided;
                k->mats.push_back(mat(mt));
            }
        return k->g.parts.empty() ? nullptr : k.get();
    };
    // chunked geometry per (model, material)
    std::map<std::pair<Kind*, int>, std::map<std::pair<int, int>, MeshBuilder>> out;
    size_t budget = 900000, used = 0;
    auto place = [&](Kind* k, vec2 at, vec2 front, float jitterYaw, bool solid) {
        if (!k || used + k->tris > budget) return;
        if (isWater(at) || onRoad(at, 0.3f)) return;
        used += k->tris;
        propsPlaced.push_back({at, front});
        float c = std::cos(jitterYaw), s = std::sin(jitterYaw);
        vec2 f = normalize(vec2(front.x * c - front.y * s, front.x * s + front.y * c));
        vec2 rt(f.y, -f.x);
        auto key = chunkOf(at);
        for (auto& pt : k->g.parts) {
            if (pt.material < 0 || pt.material >= int(k->mats.size())) continue;
            MeshBuilder& mb = out[{k, pt.material}][key];
            uint32_t base = uint32_t(mb.v.size());
            for (auto& q : pt.verts) {
                Vertex x = q;
                vec2 w = at + rt * q.p.x + f * q.p.z;
                x.p = vec3(w.x, q.p.y + kWalkY, w.y);
                vec2 nn = rt * q.n.x + f * q.n.z;
                x.n = vec3(nn.x, q.n.y, nn.y);
                x.c = vec4(1, 1, 1, 1);
                mb.v.push_back(x);
            }
            for (auto i : pt.idx) mb.idx.push_back(base + i);
        }
        if (solid) {
            vec3 e = (k->g.bmax - k->g.bmin) * 0.5f, cl = (k->g.bmax + k->g.bmin) * 0.5f;
            vec2 cw = at + rt * cl.x + f * cl.z;
            phys.addStaticBox(vec3(cw.x, kWalkY + e.y, cw.y), vec3(e.x, e.y, e.z), quat::axisAngle({0, 1, 0}, std::atan2(f.x, f.y)));
        }
    };
    Rng rng(0x51EE7F00ull + propSpots.size());
    // shuffled, so the triangle budget is shared by the whole city instead of spent on the first streets
    for (size_t i = propSpots.size(); i > 1; i--) std::swap(propSpots[i - 1], propSpots[size_t(rng.uniform() * i) % i]);
    for (auto& sp : propSpots) {
        float u = rng.uniform();
        if (sp.curb) {
            // front faces the road; long objects run along the curb
            if (u < 0.28f) place(kind("metal_trash_can"), sp.p, sp.toRoad, 0, true);
            else if (u < 0.40f) place(kind("modular_street_seating"), sp.p - sp.toRoad * 0.3f, sp.toRoad, 0, true);
            else if (u < 0.52f) place(kind(rng.uniform() < 0.5f ? "utility_box_01" : "utility_box_02"), sp.p, sp.toRoad * -1.0f, 0, true);
            else if (u < 0.62f) place(kind("planter_box_01"), sp.p, sp.toRoad, 0, true);
            else if (u < 0.74f) place(kind("shrub_03"), sp.p - sp.toRoad * 0.2f, sp.toRoad, rng.uniform() * 6.28f, false);
        } else {
            // against the buildings: boxes put out by the shops, a barrel or crates behind a restaurant
            vec2 along(sp.toRoad.y, -sp.toRoad.x);
            if (u < 0.10f) {
                place(kind("cardboard_box_01"), sp.p, sp.toRoad, rng.uniform() * 0.8f, false);
                if (rng.uniform() < 0.5f) place(kind("cardboard_box_01"), sp.p + along * 0.55f, sp.toRoad, rng.uniform() * 0.8f, false);
            } else if (u < 0.22f) {
                place(kind("barrel_03"), sp.p, sp.toRoad, rng.uniform() * 6.28f, true);
            } else if (u < 0.28f) {
                place(kind("wooden_crate_02"), sp.p, sp.toRoad, 1.57f + rng.uniform() * 0.2f, true);
                place(kind("plastic_crate_02"), sp.p + along * 0.8f, sp.toRoad, rng.uniform() * 0.6f, false);
            } else if (u < 0.38f) {
                // a cafe terrace: table and chairs a step out from the shop front
                place(kind("outdoor_table_chair_set_01"), sp.p + sp.toRoad * 1.1f, sp.toRoad, rng.uniform() * 0.6f, true);
            } else if (u < 0.48f) {
                place(kind("potted_plant_02"), sp.p, sp.toRoad, rng.uniform() * 6.28f, false);
                if (rng.uniform() < 0.6f) place(kind("potted_plant_02"), sp.p + along * 1.6f, sp.toRoad, rng.uniform() * 6.28f, false);
            } else if (u < 0.54f) {
                place(kind("planter_box_03"), sp.p, sp.toRoad, 0, true);
            } else if (u < 0.60f) {
                place(kind("exterior_aircon_unit"), sp.p, sp.toRoad, 0, true);
            }
        }
    }
    for (auto& [km, chunks] : out) flush(chunks, km.first->mats[size_t(km.second)]);
    std::fprintf(stderr, "city: props %zu triangles at %zu spots\n", used, propSpots.size());
    propSpots.clear();
}
}  // namespace nl

// ------------------------------------------------------------------ modelled Miami buildings

namespace nl {
void City::loadKit() {
    if (!kitKinds.empty() || getenv("NL_NOKIT")) return;
    GltfModel a = GltfModel::load("props/miami_kit.glb", 0), b = GltfModel::load("props/miami_kit.glb", 1);
    if (!a.ok) return;
    for (auto& g : a.materials) {
        Material mt;
        mt.albedo = g.albedo; mt.normal = g.normal; mt.rough = g.rough; mt.metalMap = g.metal;
        mt.tint = vec3(g.baseColor.x, g.baseColor.y, g.baseColor.z);
        mt.roughness = g.roughness; mt.metallic = g.metallic; mt.twoSided = g.doubleSided;
        bool lit = g.emissiveFactor.x + g.emissiveFactor.y + g.emissiveFactor.z > 0.01f;
        if (lit) {
            vec3 e = g.emissiveFactor;
            float k = std::max(e.x, std::max(e.y, e.z));
            uint8_t px[4] = {uint8_t(clampf(e.x / k, 0, 1) * 255), uint8_t(clampf(e.y / k, 0, 1) * 255), uint8_t(clampf(e.z / k, 0, 1) * 255), 255};
            mt.emissive = TextureCache::fromPixels("props/#kitlit_" + g.name, 1, 1, px, true);
        }
        if (g.blend) { mt.opacity = std::max(0.3f, g.baseColor.w); mt.patch = 1.0f; mt.castShadow = false; }
        Material* m = mat(mt);
        kitMats.push_back(m);
        if (lit) kitLit.push_back(m);
    }
    // group the parts by building: nodes are "<building>", "<building>__glass", "<building>_LOD1", ...
    auto base = [](std::string n) {
        size_t p = n.find("__"); if (p != std::string::npos) n = n.substr(0, p);
        for (const char* s : {"_LOD1", "_collider"}) { size_t q = n.find(s); if (q != std::string::npos) n = n.substr(0, q); }
        return n;
    };
    auto build = [&](GltfModel& G, const std::string& name, Mesh& out, vec3 shift, vec3* size, size_t* tris) {
        std::map<int, std::vector<uint32_t>> bm;
        std::vector<Vertex> v;
        vec3 lo(1e9f), hi(-1e9f);
        for (auto& pt : G.parts) {
            if (base(pt.node) != name || pt.node.find("collider") != std::string::npos || pt.material < 0) continue;
            uint32_t o = uint32_t(v.size());
            for (auto q : pt.verts) { q.p = q.p - shift; q.c = vec4(1, 1, 1, 1); lo = min(lo, q.p); hi = max(hi, q.p); v.push_back(q); }
            for (auto ix : pt.idx) bm[pt.material].push_back(o + ix);
        }
        if (v.empty()) return;
        std::vector<uint32_t> idx;
        std::vector<SubMesh> ss;
        for (auto& [mt, l] : bm) { ss.push_back({uint32_t(idx.size()), uint32_t(l.size()), mt}); idx.insert(idx.end(), l.begin(), l.end()); }
        out.upload(v, idx); out.subs = ss;
        if (size) *size = hi - lo;
        if (tris) *tris = idx.size() / 3;
    };
    std::vector<std::string> names;
    for (auto& pt : a.parts) { std::string n = base(pt.node); if (std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n); }
    for (auto& n : names) {
        // the building's own frame: x centred, street front at z = 0 (the kit lays them side by side along x)
        vec3 lo(1e9f), hi(-1e9f);
        for (auto& pt : a.parts) if (pt.node == n) for (auto& q : pt.verts) { lo = min(lo, q.p); hi = max(hi, q.p); }
        if (lo.x > hi.x) continue;
        auto k = std::make_unique<KitKind>();
        k->name = n;
        vec3 shift(0.5f * (lo.x + hi.x), 0, hi.z);
        build(a, n, k->lod0, shift, &k->size, &k->tris);
        build(b, n, k->lod1, vec3(0, 0, 0), nullptr, nullptr);   // the LOD library sits at the origin, already in its own frame
        std::fprintf(stderr, "city: kit %s %.1fx%.1fx%.1f m, %zu tris\n", n.c_str(), k->size.x, k->size.y, k->size.z, k->tris);
        kitKinds.push_back(std::move(k));
    }
}

bool City::placeKit(const std::vector<vec2>& pts, float h, uint64_t hb) {
    loadKit();
    if (kitKinds.empty() || h < 4.0f || h > 48.0f) return false;
    // oriented box of the footprint along its longest edge; the lot must be close to a rectangle
    size_t best = 0; float bl = 0;
    for (size_t k = 0; k < pts.size(); k++) { float l = length(pts[(k + 1) % pts.size()] - pts[k]); if (l > bl) { bl = l; best = k; } }
    vec2 ax = normalize(pts[(best + 1) % pts.size()] - pts[best]), ay(-ax.y, ax.x);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (auto& p : pts) { x0 = std::min(x0, dot(p, ax)); x1 = std::max(x1, dot(p, ax)); y0 = std::min(y0, dot(p, ay)); y1 = std::max(y1, dot(p, ay)); }
    float W = x1 - x0, D = y1 - y0;
    if (std::min(W, D) < 9.0f || std::max(W, D) > 95.0f) return false;
    if (std::fabs(polygonArea(pts)) < 0.72f * W * D) return false;
    vec2 c = ax * (0.5f * (x0 + x1)) + ay * (0.5f * (y0 + y1));
    // the street side: the face whose outside reaches a road first
    vec2 dirs[4] = {ay, ay * -1.0f, ax, ax * -1.0f};
    float half[4] = {D * 0.5f, D * 0.5f, W * 0.5f, W * 0.5f};
    int side = -1; float near = 1e9f;
    for (int s = 0; s < 4; s++)
        for (float r = 1.0f; r < 16.0f; r += 1.5f)
            if (onRoad(c + dirs[s] * (half[s] + r))) { if (r < near) { near = r; side = s; } break; }
    if (side < 0) return false;
    vec2 f = dirs[side], rt(f.y, -f.x);
    float fw = side < 2 ? W : D, fd = side < 2 ? D : W;
    if (fd < 9.0f || fd > 36.0f) return false;
    // a long frontage gets a row of buildings side by side (about 15 m each), like a real Miami block
    int n = std::max(1, int(std::round(fw / 15.5f)));
    float each = fw / float(n);
    if (each < 11.0f || each > 22.0f) return false;
    auto find = [&](const char* nm) { for (size_t k = 0; k < kitKinds.size(); k++) if (kitKinds[k]->name == nm) return int(k); return -1; };
    for (int b = 0; b < n; b++) {
        uint64_t r = hb * 6364136223846793005ull + uint64_t(b) * 1442695040888963407ull;
        r ^= r >> 29;
        int pick = int((r >> 16) % 2);
        const char* nm = h < 10.0f ? (pick ? "corner_bodega_2f" : "cafe_cuban_2f")
                       : h < 15.0f ? (pick ? "deco_hotel_3f" : "deco_apartments_4f")
                       : h < 24.0f ? (pick ? "deco_apartments_4f" : "deco_hotel_3f") : "modern_condo_8f";
        int kind = find(nm);
        if (kind < 0) return false;
        const KitKind& K = *kitKinds[size_t(kind)];
        float sx = each / K.size.x, sz = clampf(fd / K.size.z, 0.7f, 1.9f);
        float sy = clampf(std::sqrt(sx), 0.92f, 1.12f);
        if (h > 24.0f) sy = clampf(h / K.size.y, 0.9f, 1.5f);   // condo towers take the data's height
        vec2 front = c + f * (fd * 0.5f) + rt * ((float(b) + 0.5f) * each - fw * 0.5f);
        vec2 bc = front - f * (fd * 0.5f);
        mat4 M;
        M.m[0] = rt.x * sx; M.m[1] = 0; M.m[2] = rt.y * sx; M.m[3] = 0;
        M.m[4] = 0; M.m[5] = sy; M.m[6] = 0; M.m[7] = 0;
        M.m[8] = f.x * sz; M.m[9] = 0; M.m[10] = f.y * sz; M.m[11] = 0;
        M.m[12] = front.x; M.m[13] = 0.0f; M.m[14] = front.y; M.m[15] = 1;
        KitInst ki;
        ki.kind = kind; ki.model = M;
        float rr = 0.5f * std::sqrt(each * each + fd * fd) + 3.0f;
        ki.centre = vec3(bc.x, K.size.y * sy * 0.5f, bc.y);
        ki.bmin = vec3(bc.x - rr, -1.0f, bc.y - rr); ki.bmax = vec3(bc.x + rr, K.size.y * sy + 2.0f, bc.y + rr);
        kitInsts.push_back(ki);
        kitFronts.push_back({front, f});
        if (std::strncmp(nm, "deco_hotel", 10) == 0) hotelDoors.push_back({front + f * 1.8f, f});
        triangleCount += K.tris;
    }
    return true;
}
}  // namespace nl

namespace nl {
void City::buildEdge(PhysicsWorld& phys) {
    // the playable area: every city's ground (it reaches 300 m past its data) and the interstate between them
    vec2 lo = boundsMin, hi = boundsMax;
    for (auto& r : roads) for (auto& p : r.pts) { lo = min(lo, p); hi = max(hi, p); }
    edgeMin = lo - vec2(260, 260);
    edgeMax = hi + vec2(260, 260);
    // past it the sea runs to the horizon (below the cities' ground, so it only shows where there is no land)
    Material water;
    water.normal = TextureCache::load("textures/ph_sand_nrm.jpg", false);
    water.shading = Shading::Water;
    water.castShadow = false;
    water.uvMode = 1;
    water.depthBias = 6.0f;
    Material* waterM = mat(water);
    std::map<std::pair<int, int>, MeshBuilder> ch;
    vec2 a = edgeMin - vec2(6000, 6000), c = edgeMax + vec2(6000, 6000);
    const float step = 1000.0f;
    for (float x = a.x; x < c.x; x += step)
        for (float z = a.y; z < c.y; z += step) {
            float x1 = std::min(x + step, c.x), z1 = std::min(z + step, c.y);
            vec3 q[4] = {{x, -0.1f, z}, {x1, -0.1f, z}, {x1, -0.1f, z1}, {x, -0.1f, z1}};
            ch[chunkOf(vec2(x, z))].quad(q, vec3(0, 1, 0));
        }
    flush(ch, waterM);
    // invisible walls on all four sides, tall enough for the aircraft too
    vec2 m = (edgeMin + edgeMax) * 0.5f, e = (edgeMax - edgeMin) * 0.5f;
    const float H = 2500.0f, T = 20.0f;
    phys.addStaticBox(vec3(m.x, H * 0.5f - 50.0f, edgeMin.y - T), vec3(e.x + 2 * T, H * 0.5f, T));
    phys.addStaticBox(vec3(m.x, H * 0.5f - 50.0f, edgeMax.y + T), vec3(e.x + 2 * T, H * 0.5f, T));
    phys.addStaticBox(vec3(edgeMin.x - T, H * 0.5f - 50.0f, m.y), vec3(T, H * 0.5f, e.y + 2 * T));
    phys.addStaticBox(vec3(edgeMax.x + T, H * 0.5f - 50.0f, m.y), vec3(T, H * 0.5f, e.y + 2 * T));
    std::fprintf(stderr, "world: edge %.0f,%.0f .. %.0f,%.0f\n", edgeMin.x, edgeMin.y, edgeMax.x, edgeMax.y);
}
}  // namespace nl

// ------------------------------------------------------------------ beach furniture
namespace nl {
/// along every shore of the sand areas from `from`: rental sections of striped parasols with a pair of sun loungers
/// each (two rows back from the water), and stilted wooden lifeguard huts in pastel paint at intervals (original design)
void City::buildBeach(size_t from, PhysicsWorld& phys) {
    auto n2 = [](vec3 v) { return vec2(v.x, v.z); };
    std::map<std::pair<int, int>, MeshBuilder> cloth, metal, wood, paint, wet;
    auto hash = [](float a, float b) {
        uint32_t h = uint32_t(int(a * 10.0f)) * 73856093u ^ uint32_t(int(b * 10.0f)) * 19349663u;
        h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        return float(h & 0xffffff) / float(0x1000000);
    };
    std::vector<vec2> used;
    auto clear = [&](vec2 p, float r) {
        for (vec2 q : used) if (length(q - p) < r) return false;
        return true;
    };
    auto boxAt = [](MeshBuilder& m, vec3 c, vec3 t, vec3 n, vec3 h) { m.box(c, t * h.x, vec3(0, h.y, 0), n * h.z); };
    static const vec3 stripes[][2] = {{{0.92f, 0.9f, 0.86f}, {0.05f, 0.42f, 0.5f}},   // white / teal
                                      {{0.92f, 0.9f, 0.86f}, {0.85f, 0.32f, 0.26f}},  // white / coral
                                      {{0.95f, 0.78f, 0.25f}, {0.92f, 0.9f, 0.86f}},  // sun yellow / white
                                      {{0.08f, 0.16f, 0.36f}, {0.92f, 0.9f, 0.86f}}}; // navy / white
    static const vec3 pastel[] = {{0.93f, 0.6f, 0.62f}, {0.55f, 0.85f, 0.75f}, {0.97f, 0.83f, 0.45f}, {0.7f, 0.62f, 0.86f}, {0.45f, 0.78f, 0.88f}};
    int parasols = 0, towers = 0;
    auto parasol = [&](vec2 p, vec2 t2, int scheme, float rnd) {
        vec3 base = v3(p, 0.0f), t(t2.x, 0, t2.y), n(-t2.y, 0, t2.x);
        auto key = chunkOf(p);
        float H = 2.35f, R = 1.15f + 0.15f * rnd;
        vec3 tilt = t * (0.12f * (rnd - 0.5f));
        tube(metal[key], base - vec3(0, 0.3f, 0), base + vec3(0, H, 0) + tilt, 0.022f, 0.02f, 6);
        // canopy: eight panels in alternating colours, a shallow cone with a little sag between the ribs
        vec3 apex = base + vec3(0, H + 0.08f, 0) + tilt;
        MeshBuilder& c = cloth[key];
        const int K = 8;
        for (int i = 0; i < K; i++) {
            float a0 = TAU * i / K, a1 = TAU * (i + 1) / K, am = (a0 + a1) * 0.5f;
            vec3 r0 = apex + vec3(std::cos(a0) * R, -0.42f, std::sin(a0) * R);
            vec3 r1 = apex + vec3(std::cos(a1) * R, -0.42f, std::sin(a1) * R);
            vec3 mid = apex + vec3(std::cos(am) * R * 0.93f, -0.47f, std::sin(am) * R * 0.93f);
            c.color = vec4(stripes[scheme][i & 1].x, stripes[scheme][i & 1].y, stripes[scheme][i & 1].z, 1);
            vec3 up = normalize(cross(r1 - apex, r0 - apex));
            if (up.y < 0) up = -up;
            uint32_t ia = c.add(apex, vec3(0, 1, 0), {0.5f, 0}), i0 = c.add(r0, up, {0, 1}), im = c.add(mid, up, {0.5f, 1}), i1 = c.add(r1, up, {1, 1});
            c.tri(ia, i0, im, up);
            c.tri(ia, im, i1, up);
            tube(metal[key], apex - vec3(0, 0.04f, 0), r0 - vec3(0, 0.02f, 0), 0.008f, 0.006f, 3);   // rib
        }
        c.color = vec4(1, 1, 1, 1);
        // a pair of sun loungers either side, foot end toward the sea
        for (float sd : {-1.0f, 1.0f}) {
            vec3 lc = base + t * (sd * 0.95f) - n * (0.15f + 0.2f * rnd);
            MeshBuilder& w = metal[key];
            boxAt(w, lc + vec3(0, 0.3f, 0) + n * 0.15f, t, n, {0.33f, 0.025f, 0.78f});           // frame
            for (float e : {-0.62f, 0.85f})
                for (float q : {-0.28f, 0.28f}) boxAt(w, lc + vec3(0, 0.14f, 0) + n * e + t * q, t, n, {0.018f, 0.14f, 0.018f});
            MeshBuilder& cu = cloth[key];
            cu.color = vec4(stripes[scheme][1].x * 0.9f, stripes[scheme][1].y * 0.9f, stripes[scheme][1].z * 0.9f, 1);
            boxAt(cu, lc + vec3(0, 0.36f, 0) + n * 0.32f, t, n, {0.3f, 0.035f, 0.6f});           // cushion
            vec3 bc = lc + vec3(0, 0.6f, 0) - n * 0.5f;                                          // back rest, rising inland
            vec3 bz = normalize(n * -0.72f + vec3(0, 0.69f, 0));
            cu.box(bc, t * 0.3f, normalize(cross(bz, t)) * -0.035f, bz * 0.33f);
            cu.color = vec4(1, 1, 1, 1);
        }
        used.push_back(p);
        parasols++;
    };
    auto tower = [&](vec2 p, vec2 t2, float rnd) {
        vec3 base = v3(p, 0.0f), t(t2.x, 0, t2.y), n(-t2.y, 0, t2.x);   // n points to the sea
        auto key = chunkOf(p);
        const float S = 1.75f;   // deck height
        for (float a : {-1.0f, 1.0f})
            for (float b : {-1.0f, 1.0f}) {
                vec3 q = base + t * (a * 1.15f) + n * (b * 1.15f);
                boxAt(wood[key], q + vec3(0, S * 0.5f - 0.2f, 0), t, n, {0.07f, S * 0.5f + 0.2f, 0.07f});
                phys.addStaticBox(q + vec3(0, S * 0.5f, 0), vec3(0.08f, S * 0.5f, 0.08f));
            }
        for (float a : {-1.0f, 1.0f}) boxAt(wood[key], base + vec3(0, 0.8f, 0) + t * (a * 1.15f), t, n, {0.04f, 0.05f, 1.15f});   // bracing
        boxAt(wood[key], base + vec3(0, S, 0) + n * 0.45f, t, n, {1.4f, 0.06f, 1.85f});                                  // deck
        vec3 hc = base + vec3(0, S + 1.1f, 0) - n * 0.25f;
        MeshBuilder& pm = paint[key];
        vec3 col = pastel[int(rnd * 5.0f) % 5];
        pm.color = vec4(col.x, col.y, col.z, 1);
        boxAt(pm, hc, t, n, {1.1f, 1.05f, 1.0f});                                                                      // hut
        pm.color = vec4(0.94f, 0.94f, 0.92f, 1);
        boxAt(pm, hc + n * 1.0f + vec3(0, 0.15f, 0), t, n, {0.75f, 0.5f, 0.02f});                                      // window frame
        pm.color = vec4(0.1f, 0.13f, 0.15f, 1);
        boxAt(pm, hc + n * 1.015f + vec3(0, 0.15f, 0), t, n, {0.66f, 0.42f, 0.02f});                                   // dark glass
        pm.color = vec4(0.95f, 0.95f, 0.93f, 1);
        for (float a : {-1.0f, 1.0f})                                                                                  // white corner trims
            for (float b : {-1.0f, 1.0f}) boxAt(pm, hc + t * (a * 1.1f) + n * (b * 1.0f), t, n, {0.05f, 1.06f, 0.05f});
        boxAt(pm, hc - n * 1.0f - vec3(0, 0.15f, 0), t, n, {0.46f, 0.9f, 0.025f});                                    // back door frame
        pm.color = vec4(col.x * 0.8f, col.y * 0.8f, col.z * 0.8f, 1);
        boxAt(pm, hc - n * 1.02f - vec3(0, 0.17f, 0), t, n, {0.4f, 0.85f, 0.02f});                                    // door
        pm.color = vec4(0.95f, 0.95f, 0.93f, 1);
        // roof: a shallow gable with eaves
        for (float sd : {-1.0f, 1.0f}) {
            vec3 rz = normalize(t * sd * 1.0f + vec3(0, -0.32f, 0));
            vec3 ry = normalize(cross(n, rz)); if (ry.y < 0) ry = -ry;
            pm.box(hc + vec3(0, 1.22f, 0) + t * (sd * 0.62f), rz * 0.68f, ry * 0.04f, n * 1.25f);
        }
        // flag pole at the front corner: a red-over-yellow flag
        vec3 fp = hc + n * 1.3f + t * 1.25f;
        tube(metal[key], fp - vec3(0, 1.0f, 0), fp + vec3(0, 2.6f, 0), 0.025f, 0.02f, 6);
        pm.color = vec4(0.85f, 0.1f, 0.08f, 1);
        boxAt(pm, fp + vec3(0, 2.38f, 0) - t * 0.42f, t, n, {0.4f, 0.13f, 0.008f});
        pm.color = vec4(0.97f, 0.8f, 0.1f, 1);
        boxAt(pm, fp + vec3(0, 2.12f, 0) - t * 0.42f, t, n, {0.4f, 0.13f, 0.008f});
        pm.color = vec4(1, 1, 1, 1);
        // deck rail on the sea side and a ramp down to the sand at the back
        for (float a : {-1.3f, -0.45f, 0.45f, 1.3f}) boxAt(metal[key], base + vec3(0, S + 0.5f, 0) + n * 2.2f + t * a, t, n, {0.02f, 0.5f, 0.02f});
        boxAt(metal[key], base + vec3(0, S + 1.0f, 0) + n * 2.2f, t, n, {1.32f, 0.025f, 0.025f});
        vec3 r0 = base - n * 1.3f + vec3(0, S, 0), r1 = base - n * 4.6f;
        vec3 rz = normalize(r0 - r1), ry = normalize(cross(rz, t)); if (ry.y < 0) ry = -ry;
        wood[key].box((r0 + r1) * 0.5f, t * 0.45f, ry * 0.04f, rz * (length(r0 - r1) * 0.5f));
        used.push_back(p);
        towerSpots.push_back({p, n2(n)});
        towers++;
    };
    for (size_t ai = from; ai < areas.size(); ai++) {
        const CityArea& A = areas[ai];
        if (A.type != "sand" || A.pts.size() < 3) continue;
        // wet sand: a darker band along each shore edge that fades into the dry sand (same material, vertex shade)
        for (size_t i = 0; i < A.pts.size(); i++) {
            vec2 a = A.pts[i], b = A.pts[(i + 1) % A.pts.size()];
            float L = length(b - a);
            if (L < 1.0f) continue;
            vec2 dir = (b - a) / L, nrm(-dir.y, dir.x), mid = (a + b) * 0.5f, sea;
            if (isWater(mid + nrm * 5.0f) && !isWater(mid - nrm * 5.0f)) sea = nrm;
            else if (isWater(mid - nrm * 5.0f) && !isWater(mid + nrm * 5.0f)) sea = nrm * -1.0f;
            else continue;
            MeshBuilder& w = wet[chunkOf(mid)];
            const float off[3] = {-0.8f, 3.5f, 10.0f}, shade[3] = {0.48f, 0.62f, 1.0f};
            uint32_t row[3][2];
            for (int r = 0; r < 3; r++) {
                w.color = vec4(shade[r], shade[r], shade[r] * 1.02f, 1);
                row[r][0] = w.add(v3(a - sea * off[r], 0.012f), vec3(0, 1, 0), {0, 0});
                row[r][1] = w.add(v3(b - sea * off[r], 0.012f), vec3(0, 1, 0), {0, 0});
            }
            for (int r = 0; r < 2; r++) {
                w.tri(row[r][0], row[r][1], row[r + 1][1], vec3(0, 1, 0));
                w.tri(row[r][0], row[r + 1][1], row[r + 1][0], vec3(0, 1, 0));
            }
            w.color = vec4(1, 1, 1, 1);
        }
        // walk the shore: edges with open water just beyond them
        float arc = 0.0f, nextTower = 60.0f;
        for (size_t i = 0; i < A.pts.size(); i++) {
            vec2 a = A.pts[i], b = A.pts[(i + 1) % A.pts.size()];
            float L = length(b - a);
            if (L < 0.5f) continue;
            vec2 dir = (b - a) / L, nrm(-dir.y, dir.x);
            for (float s = 0.0f; s < L; s += 8.0f, arc += 8.0f) {
                vec2 m = a + dir * s, sea;
                if (isWater(m + nrm * 5.0f) && !isWater(m - nrm * 5.0f)) sea = nrm;
                else if (isWater(m - nrm * 5.0f) && !isWater(m + nrm * 5.0f)) sea = nrm * -1.0f;
                else continue;
                vec2 along(sea.y, -sea.x);
                float sect = std::fmod(arc, 150.0f);
                if (arc >= nextTower) {   // lifeguard hut every ~350 m of shore
                    vec2 p = m - sea * 24.0f;
                    if (areaAt(p) == "sand" && !onPavement(p, 4.0f) && clear(p, 9.0f)) { tower(p, along, hash(p.x, p.y)); nextTower = arc + 350.0f; }
                    else nextTower = arc + 16.0f;
                    continue;
                }
                if (sect < 40.0f || sect > 110.0f) continue;   // rental sections with open sand between them
                int scheme = int(std::floor(arc / 150.0f)) & 3;
                for (float depth : {16.0f, 23.0f}) {
                    vec2 p = m - sea * depth + along * (depth > 20.0f ? 4.0f : 0.0f);
                    if (areaAt(p) != "sand" || isWater(p) || onPavement(p, 3.0f) || !clear(p, 5.5f)) continue;
                    parasol(p, along, scheme, hash(p.x, p.y));
                    beachSpots.push_back({p, sea});
                }
            }
        }
    }
    if (!wet.empty()) { Material* sm = groundMat("sand", 0.2f); sm->roughness = 0.6f; flush(wet, sm, false); }
    if (parasols + towers == 0) return;
    Material c;
    c.tint = vec3(1, 1, 1); c.roughness = 0.85f; c.shading = Shading::Cloth; c.twoSided = true;
    Material mt; mt.tint = lin(vec3(0.82f, 0.83f, 0.85f)); mt.roughness = 0.3f; mt.metallic = 1.0f;
    Material wd; wd.tint = lin(vec3(0.62f, 0.5f, 0.38f)); wd.roughness = 0.8f;
    wd.albedo = TextureCache::load("textures/wood_light_diff.jpg", true); wd.uvScale = vec2(1.0f, 1.0f);
    Material pt; pt.tint = vec3(1, 1, 1); pt.roughness = 0.55f;
    flush(cloth, mat(c)); flush(metal, mat(mt)); flush(wood, mat(wd)); flush(paint, mat(pt));
    std::fprintf(stderr, "beach: %d parasols, %d lifeguard huts\n", parasols, towers);
}
}  // namespace nl
