#include "grass.h"
#include "city.h"
#include <cmath>

namespace nl {

namespace {

/// Mesh being assembled for one species.
struct Clump {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;

    /// Tapered, arching blade of `segs` segments. uv.y = 0 root .. 1 tip; uv.x random per blade.
    /// Returns the tip position.
    vec3 blade(Rng& r, vec3 root, float h, float width, int segs, float leanK, float uvY = -1.0f) {
        float face = r.range(0, 2 * PI);
        vec3 side(std::cos(face), 0, std::sin(face));
        vec3 out(-side.z, 0, side.x);
        float lean = r.range(leanK * 0.3f, leanK) * h;
        float w = width * r.range(0.75f, 1.25f);
        float rnd = r.uniform();
        uint32_t base = uint32_t(v.size());
        vec3 tip;
        for (int s = 0; s <= segs; s++) {
            float t = float(s) / float(segs);
            vec3 c = root + vec3(0, h * t * (1.0f - 0.2f * t * t), 0) + out * (lean * t * t);
            vec3 tangent = normalize(vec3(0, h * (1.0f - 0.6f * t * t), 0) + out * (2.0f * lean * t));
            vec3 n = normalize(cross(side, tangent));
            // soften: bend normals toward up so a field reads as a volume, not as individual cards
            n = normalize(n * 0.4f + vec3(0, 1, 0) * 0.6f);
            float hw = w * (1.0f - t * 0.9f) * 0.5f;
            float ao = 0.5f + 0.5f * std::pow(t, 0.6f);
            Vertex a;
            a.n = n;
            a.uv = vec2(rnd, uvY >= 0 ? uvY : t);
            a.c = vec4(ao, ao, ao, 1.0f);
            if (s == segs) { a.p = c; v.push_back(a); tip = c; break; }
            Vertex b = a;
            a.p = c - side * hw;
            b.p = c + side * hw;
            v.push_back(a);
            v.push_back(b);
        }
        for (int s = 0; s < segs; s++) {
            uint32_t i0 = base + uint32_t(s * 2);
            if (s == segs - 1) idx.insert(idx.end(), {i0, i0 + 1, i0 + 2});
            else idx.insert(idx.end(), {i0, i0 + 1, i0 + 3, i0, i0 + 3, i0 + 2});
        }
        return tip;
    }

    /// Small flat quad (two triangles) with a fixed uv.y code (seed heads, petals).
    void quad(vec3 a, vec3 b, vec3 c, vec3 d, vec3 n, float uvx, float uvy, float ao = 1.0f) {
        uint32_t base = uint32_t(v.size());
        for (vec3 p : {a, b, c, d}) {
            Vertex q;
            q.p = p;
            q.n = n;
            q.uv = vec2(uvx, uvy);
            q.c = vec4(ao, ao, ao, 1);
            v.push_back(q);
        }
        idx.insert(idx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }

    vec3 diskPoint(Rng& r, float radius) {
        float a = r.range(0, 2 * PI), d = std::sqrt(r.uniform()) * radius;
        return vec3(std::cos(a) * d, 0, std::sin(a) * d);
    }
};

// uv.y codes understood by the grass shader: 0..1 blade height, 1.2 seed head, 2+k petal colour k, 3.5 flower centre
void buildCover(Mesh& m) {
    Clump c;
    Rng r(11);
    for (int b = 0; b < 30; b++) c.blade(r, c.diskPoint(r, 0.22f), r.range(0.1f, 0.27f), 0.014f, 3, 0.6f);
    m.upload(c.v, c.idx);
}

void buildTall(Mesh& m) {
    Clump c;
    Rng r(23);
    for (int b = 0; b < 26; b++) c.blade(r, c.diskPoint(r, 0.15f), r.range(0.38f, 0.85f), 0.014f, 5, 0.55f);
    for (int b = 0; b < 8; b++) c.blade(r, c.diskPoint(r, 0.18f), r.range(0.12f, 0.3f), 0.01f, 3, 0.7f);
    m.upload(c.v, c.idx);
}

void buildBroad(Mesh& m) {
    Clump c;
    Rng r(37);
    for (int b = 0; b < 9; b++) c.blade(r, c.diskPoint(r, 0.1f), r.range(0.2f, 0.48f), 0.032f, 4, 0.75f);
    m.upload(c.v, c.idx);
}

void buildSeed(Mesh& m) {
    Clump c;
    Rng r(41);
    for (int b = 0; b < 10; b++) c.blade(r, c.diskPoint(r, 0.12f), r.range(0.2f, 0.45f), 0.011f, 4, 0.6f);
    for (int s = 0; s < 6; s++) {
        vec3 tip = c.blade(r, c.diskPoint(r, 0.08f), r.range(0.6f, 1.0f), 0.005f, 5, 0.25f);
        // spindle-shaped seed head: two crossed diamonds along the top of the stalk
        float L = r.range(0.07f, 0.12f), W = r.range(0.012f, 0.018f);
        vec3 up(0, 1, 0), base = tip - vec3(0, L * 0.25f, 0);
        float a = r.range(0, PI);
        for (int k = 0; k < 2; k++) {
            vec3 sd(std::cos(a + k * PI * 0.5f) * W, 0, std::sin(a + k * PI * 0.5f) * W);
            vec3 n = normalize(cross(sd, up) + up * 0.6f);
            c.quad(base, base + sd + up * (L * 0.45f), base + up * L, base - sd + up * (L * 0.45f), n, r.uniform(), 1.2f);
        }
    }
    m.upload(c.v, c.idx);
}

void buildFlower(Mesh& m) {
    Clump c;
    Rng r(53);
    for (int b = 0; b < 8; b++) c.blade(r, c.diskPoint(r, 0.12f), r.range(0.1f, 0.26f), 0.012f, 3, 0.7f);
    for (int f = 0; f < 4; f++) {
        vec3 tip = c.blade(r, c.diskPoint(r, 0.1f), r.range(0.2f, 0.42f), 0.004f, 4, 0.2f);
        float colour = float(r.below(3));
        float R = r.range(0.018f, 0.03f);
        float tilt = r.range(0.2f, 0.5f);
        float a0 = r.range(0, 2 * PI);
        for (int p = 0; p < 6; p++) {
            float a = a0 + float(p) * PI / 3.0f;
            vec3 d(std::cos(a), tilt, std::sin(a)), s(-std::sin(a), 0, std::cos(a));
            vec3 n = normalize(vec3(0, 1, 0) * 0.8f + d * 0.2f);
            c.quad(tip, tip + (d * 0.55f + s * 0.3f) * R, tip + d * R, tip + (d * 0.55f - s * 0.3f) * R, n, r.uniform(), 2.0f + colour);
        }
        float k = R * 0.25f;
        c.quad(tip + vec3(-k, 0.004f, -k), tip + vec3(k, 0.004f, -k), tip + vec3(k, 0.004f, k), tip + vec3(-k, 0.004f, k),
               vec3(0, 1, 0), 0.5f, 3.5f);
    }
    m.upload(c.v, c.idx);
}

void buildFarCard(Mesh& m) {
    Clump c;
    Rng r(67);
    for (int b = 0; b < 8; b++) c.blade(r, c.diskPoint(r, 0.35f), r.range(0.3f, 0.7f), 0.05f, 2, 0.5f);
    m.upload(c.v, c.idx);
}

int64_t key(int x, int z) { return (int64_t(x) << 32) ^ int64_t(uint32_t(z)); }

float hashf(float x, float z) {
    float h = std::sin(x * 127.1f + z * 311.7f) * 43758.5453f;
    return h - std::floor(h);
}
float vnoise(float x, float z) {
    float ix = std::floor(x), iz = std::floor(z), fx = x - ix, fz = z - iz;
    fx = fx * fx * (3 - 2 * fx);
    fz = fz * fz * (3 - 2 * fz);
    float a = hashf(ix, iz), b = hashf(ix + 1, iz), c = hashf(ix, iz + 1), d = hashf(ix + 1, iz + 1);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fz;
}

}  // namespace

float GrassField::meadow(float x, float z) {
    float n = vnoise(x * 0.035f, z * 0.035f) * 0.6f + vnoise(x * 0.11f + 5.3f, z * 0.11f) * 0.4f;
    return std::min(1.0f, std::max(0.0f, (n - 0.3f) / 0.35f));
}

void GrassField::init(const City& c) {
    city = &c;
    buildCover(meshes[Cover]);
    buildTall(meshes[Tall]);
    buildBroad(meshes[Broad]);
    buildSeed(meshes[Seed]);
    buildFlower(meshes[Flower]);
    buildFarCard(meshes[FarCard]);
    mat.shading = Shading::Foliage;
    mat.uvMode = 2;
    mat.tint = vec3(0.21f, 0.29f, 0.1f);        // living grass (St. Augustine lawn: a muted, slightly blue green)
    mat.tintB = vec3(0.56f, 0.46f, 0.2f);       // dry, sun-bleached grass
    mat.patch = 0.6f;
    mat.roughness = 0.55f;
    mat.specular = 0.35f;
    mat.twoSided = true;
    mat.castShadow = false;                     // receives cascaded shadows; self-shadow via root occlusion
    mat.wind = vec2(0.32f, 0.0f);
}

int GrassField::instances() const {
    int n = 0;
    for (auto& v : inst) n += int(v.size());
    return n;
}

const GrassField::Tile& GrassField::tile(int tx, int tz) {
    auto it = tiles.find(key(tx, tz));
    if (it != tiles.end()) return it->second;
    if (tiles.size() > 4000) tiles.clear();     // keep the cache bounded
    Tile t;
    Rng r(uint64_t(int64_t(tx) * 73856093) ^ uint64_t(int64_t(tz) * 19349663) ^ 0x51ED27ull);
    float x0 = float(tx) * TILE, z0 = float(tz) * TILE;
    int inside = 0;
    for (int k = 0; k < 5; k++) {
        vec2 p = k == 4 ? vec2(x0 + TILE * 0.5f, z0 + TILE * 0.5f) : vec2(x0 + TILE * float(k & 1), z0 + TILE * float(k >> 1));
        std::string a = city->areaAt(p);
        inside += (a == "grass" || a == "park") ? 1 : 0;
    }
    if (inside > 0) {
        bool all = inside == 5;
        int g = int(std::ceil(std::sqrt(TILE * TILE * density)));
        t.spots.reserve(size_t(g * g));
        for (int i = 0; i < g; i++)
            for (int j = 0; j < g; j++) {
                vec2 p(x0 + (float(i) + r.uniform()) * TILE / float(g), z0 + (float(j) + r.uniform()) * TILE / float(g));
                if (!all) {
                    std::string a = city->areaAt(p);
                    if (a != "grass" && a != "park") continue;
                }
                if (city->onPavement(p, 0.25f)) continue;
                float m = meadow(p.x, p.y);
                float flowers = vnoise(p.x * 0.09f + 17.0f, p.y * 0.09f);
                float u = r.uniform();
                Spot s;
                s.p = vec3(p.x, 0.07f, p.y);
                s.rnd = r.uniform();
                s.height = 0.45f + 0.75f * m;
                // city lawns beside streets and walks are kept mown: short dense cover, the odd broad leaf
                // (most of a city's grass is lawn; only the odd unmown corner grows wild)
                if (m < 0.85f || city->onPavement(p, 7.0f)) {
                    s.species = u < 0.015f ? Broad : Cover;
                    s.height = 0.5f + 0.15f * s.rnd + 0.25f * m;
                    if (s.species == Broad) s.height *= 0.45f;      // a clover / plantain rosette, cut with the lawn
                    t.spots.push_back(s);
                    continue;
                }
                // species mix depends on the meadow field: tall wild grass in the meadows, cover elsewhere
                float pTall = 0.15f + 0.6f * m, pBroad = 0.1f, pSeed = 0.03f + 0.1f * m;
                float pFlower = flowers > 0.62f ? 0.12f : 0.015f;
                if (u < pTall) s.species = Tall;
                else if ((u -= pTall) < pBroad) s.species = Broad;
                else if ((u -= pBroad) < pSeed) s.species = Seed;
                else if ((u -= pSeed) < pFlower) s.species = Flower;
                else s.species = Cover;
                if (s.species == Cover || s.species == Flower) s.height = 1.0f;
                t.spots.push_back(s);
            }
        t.any = !t.spots.empty();
    }
    return tiles.emplace(key(tx, tz), std::move(t)).first->second;
}

void GrassField::update(const Camera& cam, float aspect) {
    for (auto& v : inst) v.clear();
    if (!city) return;
    Frustum fr;
    fr.fromMatrix(mat4::perspective(cam.fov, aspect, cam.nearZ, cam.farZ) * cam.view());
    vec3 c = cam.pos;
    float camH = std::max(0.0f, c.y - 0.07f);
    if (camH > farRadius) return;
    float reachFar = std::sqrt(std::max(farRadius * farRadius - camH * camH, 0.0f));
    float reachNear = std::sqrt(std::max(nearRadius * nearRadius - camH * camH, 0.0f));
    int t0x = int(std::floor((c.x - reachFar) / TILE)), t1x = int(std::floor((c.x + reachFar) / TILE));
    int t0z = int(std::floor((c.z - reachFar) / TILE)), t1z = int(std::floor((c.z + reachFar) / TILE));
    boundsMin = vec3(1e9f);
    boundsMax = vec3(-1e9f);
    for (int tx = t0x; tx <= t1x; tx++)
        for (int tz = t0z; tz <= t1z; tz++) {
            vec3 mn(float(tx) * TILE - 0.5f, 0.0f, float(tz) * TILE - 0.5f), mx = mn + vec3(TILE + 1.0f, 1.3f, TILE + 1.0f);
            float dx = std::max({mn.x - c.x, 0.0f, c.x - mx.x}), dz = std::max({mn.z - c.z, 0.0f, c.z - mx.z});
            if (dx * dx + dz * dz > reachFar * reachFar) continue;
            if (!fr.visible(mn, mx)) continue;
            const Tile& t = tile(tx, tz);
            if (!t.any) continue;
            boundsMin = vec3(std::min(boundsMin.x, mn.x), 0.0f, std::min(boundsMin.z, mn.z));
            boundsMax = vec3(std::max(boundsMax.x, mx.x), 1.3f, std::max(boundsMax.z, mx.z));
            float tileD = std::sqrt(dx * dx + dz * dz);
            for (size_t i = 0; i < t.spots.size(); i++) {
                const Spot& s = t.spots[i];
                float d = tileD;
                if (tileD < reachNear + TILE * 1.5f) {
                    float ddx = s.p.x - c.x, ddz = s.p.z - c.z;
                    d = std::sqrt(ddx * ddx + ddz * ddz);
                }
                float yaw = s.rnd * 2.0f * PI;
                float sc = 0.8f + 0.4f * std::fmod(s.rnd * 7.31f, 1.0f);
                float hs = s.species == Flower ? 1.0f : s.height;
                if (d < reachNear) {
                    float f = std::min(1.0f, (reachNear - d) / 3.0f);   // fade into the far LOD
                    inst[s.species].push_back(mat4::translate(s.p) * mat4::rotateY(yaw) *
                                              mat4::scale(vec3(sc, sc * hs * (0.3f + 0.7f * f), sc)));
                }
                if (d > reachNear - 3.0f && (i % 3) == 0) {
                    float in = std::min(1.0f, (d - (reachNear - 3.0f)) / 3.0f);
                    float out = std::min(1.0f, (reachFar - d) / 10.0f);
                    float f = std::max(0.0f, std::min(in, out));
                    if (f <= 0.02f) continue;
                    inst[FarCard].push_back(mat4::translate(s.p) * mat4::rotateY(yaw) *
                                            mat4::scale(vec3(sc * 1.4f, sc * s.height * f, sc * 1.4f)));
                }
            }
        }
    for (int k = 0; k < COUNT; k++)
        if (!inst[k].empty()) meshes[k].setInstances(inst[k]);
}

void GrassField::submit(Renderer& r) {
    for (int k = 0; k < COUNT; k++) {
        if (inst[k].empty()) continue;
        DrawItem d;
        d.mesh = &meshes[k];
        d.sub = meshes[k].subs[0];
        d.mat = &mat;
        d.model = mat4::identity();
        d.hasBounds = true;
        d.bmin = boundsMin;
        d.bmax = boundsMax;
        r.submit(d);
    }
}

}  // namespace nl
