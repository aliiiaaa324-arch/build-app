#include "../../third_party/stb_image.h"
#include <functional>
#include "rigged.h"
#include "../../third_party/json.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

namespace nl {
using json = nlohmann::json;

static std::string lower(std::string s) { for (auto& c : s) c = char(std::tolower((unsigned char)c)); return s; }

/// facial hair cards: the exported 64 px strand texture reads as a solid felt blob up close. This one has hundreds of
/// fine strands (roots along the bottom edge, tips toward the top as in the original), each tapering to a soft point,
/// of mixed length and shade, with gaps between them so skin shows through as in a real moustache or beard
static Texture* facialHairTexture() {
    static Texture* t = nullptr;
    if (t) return t;
    const int N = 256;
    std::vector<float> cov(size_t(N) * N, 0.0f), shade(size_t(N) * N, 0.0f);
    uint32_t st = 0x9e3779b9u;
    auto rnd = [&]() { st ^= st << 13; st ^= st >> 17; st ^= st << 5; return float(st & 0xffffff) / float(0x1000000); };
    for (int k = 0; k < 300; k++) {
        float x0 = rnd() * N, len = N * (0.3f + 0.7f * rnd()), w = 0.6f + 0.6f * rnd();
        float lean = (rnd() - 0.5f) * 0.35f, curl = (rnd() - 0.5f) * 0.0009f;
        float tone = 0.72f + 0.28f * rnd() + (rnd() < 0.1f ? 0.3f : 0.0f);   // the hair's own brown, the odd lighter hair
        for (int y = N - 1; y > N - 1 - int(len); y--) {
            float s = float(N - 1 - y) / len;                       // 0 root .. 1 tip
            float cx = x0 + lean * (N - 1 - y) + curl * float((N - 1 - y) * (N - 1 - y));
            float hw = w * (1.0f - 0.85f * s * s);                  // tapers to a point
            float a = 0.9f - 0.6f * s * s;                     // tips thin out
            for (int x = int(std::floor(cx - hw - 1)); x <= int(std::ceil(cx + hw + 1)); x++) {
                int xx = ((x % N) + N) % N;
                float d = std::fabs(float(x) + 0.5f - cx);
                float c = std::clamp(hw + 0.5f - d, 0.0f, 1.0f) * a;
                size_t i = size_t(y) * N + xx;
                if (c > cov[i]) { cov[i] = c; shade[i] = tone * (0.85f + 0.15f * (1.0f - s)); }
            }
        }
    }
    std::vector<uint8_t> px(size_t(N) * N * 4);
    for (size_t i = 0; i < cov.size(); i++) {
        uint8_t g = uint8_t(std::clamp(shade[i], 0.0f, 1.0f) * 255.0f);
        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = cov[i] > 0 ? g : 160;
        px[i * 4 + 3] = uint8_t(std::clamp(cov[i], 0.0f, 1.0f) * 255.0f);
    }
    t = TextureCache::fromPixels("#facial_hair_strands", N, N, px.data(), true);
    return t;
}
/// scalp hair texture made natural (not a wig): the exported shell has a hard cut-out edge, a blunt fringe and a green
/// cast on the crown. The colour is pulled to an even brown (texture detail kept), bled out past the edge so a softer
/// edge does not show the black background, and the edge itself is widened and broken up with fine strand noise:
/// the alpha test keeps the dense hair, the soft-edge pass blends the thinning hairline over the skin
static Texture* naturalHairTexture(const std::string& key, const uint8_t* data, size_t len) {
    int w = 0, h = 0, c = 0;
    uint8_t* src = stbi_load_from_memory(data, int(len), &w, &h, &c, 4);
    if (!src) return nullptr;
    const size_t N = size_t(w) * h;
    std::vector<uint8_t> px(src, src + N * 4);
    stbi_image_free(src);
    // colour: keep each texel's brightness, give it the hair's brown chroma (kills the green tint on the crown)
    for (size_t i = 0; i < N; i++) {
        float r = px[i * 4], g = px[i * 4 + 1], b = px[i * 4 + 2];
        float L = 0.3f * r + 0.59f * g + 0.11f * b;
        float k = L / (0.3f * 1.0f + 0.59f * 0.8f + 0.11f * 0.64f);
        float mixc = 0.65f;
        px[i * 4] = uint8_t(std::clamp(r + (k * 1.0f - r) * mixc, 0.0f, 255.0f));
        px[i * 4 + 1] = uint8_t(std::clamp(g + (k * 0.8f - g) * mixc, 0.0f, 255.0f));
        px[i * 4 + 2] = uint8_t(std::clamp(b + (k * 0.64f - b) * mixc, 0.0f, 255.0f));
    }
    // bleed the hair colour 24 px out into the empty background
    std::vector<uint8_t> have(N);
    for (size_t i = 0; i < N; i++) have[i] = px[i * 4 + 3] > 100;
    for (int pass = 0; pass < 24; pass++) {
        std::vector<uint8_t> nh = have;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                size_t i = size_t(y) * w + x;
                if (have[i]) continue;
                int sr = 0, sg = 0, sb = 0, n = 0;
                const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; k++) {
                    int xx = x + dx[k], yy = y + dy[k];
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    size_t j = size_t(yy) * w + xx;
                    if (!have[j]) continue;
                    sr += px[j * 4]; sg += px[j * 4 + 1]; sb += px[j * 4 + 2]; n++;
                }
                if (n) { px[i * 4] = uint8_t(sr / n); px[i * 4 + 1] = uint8_t(sg / n); px[i * 4 + 2] = uint8_t(sb / n); nh[i] = 1; }
            }
        have.swap(nh);
    }
    // alpha: blur (wider edge), then fine strand noise breaks the outline into wisps
    std::vector<float> a(N), t(N);
    for (size_t i = 0; i < N; i++) a[i] = px[i * 4 + 3] / 255.0f;
    const int R = std::max(2, w / 160);
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float sum = 0; int n = 0;
                for (int k = -R; k <= R; k++) { int xx = x + k; if (xx >= 0 && xx < w) { sum += a[size_t(y) * w + xx]; n++; } }
                t[size_t(y) * w + x] = sum / float(n);
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float sum = 0; int n = 0;
                for (int k = -R; k <= R; k++) { int yy = y + k; if (yy >= 0 && yy < h) { sum += t[size_t(yy) * w + x]; n++; } }
                a[size_t(y) * w + x] = sum / float(n);
            }
    }
    auto hash = [](int x, int y) { uint32_t v = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u; v = (v ^ (v >> 13)) * 1274126177u; return float((v ^ (v >> 16)) & 0xffff) / 65535.0f; };
    auto vnoise = [&](float x, float y) {
        int xi = int(std::floor(x)), yi = int(std::floor(y)); float fx = x - xi, fy = y - yi;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        float a0 = hash(xi, yi) + (hash(xi + 1, yi) - hash(xi, yi)) * fx, a1 = hash(xi, yi + 1) + (hash(xi + 1, yi + 1) - hash(xi, yi + 1)) * fx;
        return a0 + (a1 - a0) * fy;
    };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t i = size_t(y) * w + x;
            float n = 0.55f * vnoise(x / 2.5f, y / 2.5f) + 0.3f * vnoise(x / 7.0f, y / 7.0f) + 0.15f * hash(x, y);
            float v = std::clamp((a[i] - 0.5f + 0.42f * (n - 0.5f)) * 1.7f + 0.5f, 0.0f, 1.0f);
            if (a[i] > 0.97f) v = 1.0f;   // the dense hair stays solid
            px[i * 4 + 3] = uint8_t(v * 255.0f);
        }
    return TextureCache::fromPixels(key, w, h, px.data(), true);
}

/// long hair strand texture with depth: the exported map is near white with faint grey strands, so under any tint it
/// reads as one flat sheet. Contrast is raised (the grey between strands darkens) and fine strands are drawn along the
/// texture's v direction (the way this hair falls), each a little lighter or darker, so single hairs and gaps show
static Texture* strandHairTexture(const std::string& key, const uint8_t* data, size_t len) {
    int w = 0, h = 0, c = 0;
    uint8_t* src = stbi_load_from_memory(data, int(len), &w, &h, &c, 4);
    if (!src) return nullptr;
    std::vector<uint8_t> px(src, src + size_t(w) * h * 4);
    stbi_image_free(src);
    auto hash = [](uint32_t v) { v = (v ^ 61u) ^ (v >> 16); v *= 9u; v ^= v >> 4; v *= 0x27d4eb2du; v ^= v >> 15; return float(v & 0xffff) / 65535.0f; };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t* q = &px[(size_t(y) * w + x) * 4];
            if (q[3] < 140) q[0] = q[1] = q[2] = 200;   // the see-through tips: hair colour, not the dark background (no black outline)
            float L = (0.3f * q[0] + 0.59f * q[1] + 0.11f * q[2]) / 255.0f;
            float v = std::pow(std::clamp(L, 0.0f, 1.0f), 1.8f);
            // a strand every column, its shade drifting slowly down its length; a darker gap now and then
            float s0 = hash(uint32_t(x)), s1 = hash(uint32_t(x) * 7919u + uint32_t(y / 97));
            float strand = 0.8f + 0.2f * (0.6f * s0 + 0.4f * s1);
            if (hash(uint32_t(x) * 31u + 17u) < 0.08f) strand *= 0.82f;
            float o = std::clamp(v * strand, 0.0f, 1.0f) * 255.0f;
            q[0] = q[1] = q[2] = uint8_t(o);
        }
    return TextureCache::fromPixels(key, w, h, px.data(), true);
}

/// brows recoloured: the exported brow map is black hairs, which no tint can lighten. Its hairs become white (the tint
/// then gives the colour) and a little sheerer, so a brow reads as groomed hairs rather than a painted bar
static Texture* softBrowTexture(const std::string& key, const uint8_t* data, size_t len) {
    int w = 0, h = 0, c = 0;
    uint8_t* src = stbi_load_from_memory(data, int(len), &w, &h, &c, 4);
    if (!src) return nullptr;
    std::vector<uint8_t> px(src, src + size_t(w) * h * 4);
    stbi_image_free(src);
    for (size_t i = 0; i < size_t(w) * h; i++) {
        float L = (0.3f * px[i * 4] + 0.59f * px[i * 4 + 1] + 0.11f * px[i * 4 + 2]) / 255.0f;
        uint8_t v = uint8_t(std::clamp(0.75f + 0.25f * L, 0.0f, 1.0f) * 255.0f);
        px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = v;
        px[i * 4 + 3] = uint8_t(px[i * 4 + 3] * 0.85f);
    }
    return TextureCache::fromPixels(key, w, h, px.data(), true);
}

/// pulls facial hair card vertices toward the nearest skin vertex (within 3 cm) to ~15% of their height and gives
/// them the skin's normal, so a moustache lies on the lip and shades with the face instead of standing off like felt
static int layHair(std::vector<Vertex>& verts, const std::vector<uint32_t>& hairV, const std::vector<vec3>& skinP,
                   const std::vector<vec3>& skinN) {
    vec3 lo(1e9f), hi(-1e9f);
    for (uint32_t h : hairV) { lo = min(lo, verts[h].p); hi = max(hi, verts[h].p); }
    lo = lo - vec3(0.04f); hi = hi + vec3(0.04f);
    std::vector<uint32_t> near;
    for (uint32_t k = 0; k < skinP.size(); k++) {
        vec3 q = skinP[k];
        if (q.x > lo.x && q.y > lo.y && q.z > lo.z && q.x < hi.x && q.y < hi.y && q.z < hi.z) near.push_back(k);
    }
    int moved = 0;
    for (uint32_t h : hairV) {
        float best = 1e9f; uint32_t bk = 0;
        for (uint32_t k : near) { vec3 d = skinP[k] - verts[h].p; float dd = dot(d, d); if (dd < best) { best = dd; bk = k; } }
        if (best > 0.03f * 0.03f || near.empty()) continue;
        vec3 sn = skinN[bk];
        float out = dot(verts[h].p - skinP[bk], sn);
        if (out > 0.0f) verts[h].p = verts[h].p - sn * (out * 0.85f);
        verts[h].n = sn;
        moved++;
    }
    return moved;
}

void RigModel::layFacialHairOn(const RigModel& body) {
    if (laidOn == &body || hairVerts.empty() || body.skinP.empty()) return;
    laidOn = &body;
    std::vector<Vertex> v = hairVerts;
    int moved = layHair(v, facialV, body.skinP, body.skinN);
    if (moved) { mesh.upload(v, hairIdx); std::fprintf(stderr, "grafted facial hair laid on the skin (%d vertices)\n", moved); }
}

static std::string boneName(std::string s) {
    size_t c = s.rfind(':');
    return c == std::string::npos ? s : s.substr(c + 1);   // "mixamorig:Hips" -> "Hips"
}

// rotation part of a matrix (columns may carry scale) as a quaternion
static quat matToQuat(const mat4& m, vec3 sc) {
    float r[3][3];
    for (int c = 0; c < 3; c++) {
        float s = c == 0 ? sc.x : (c == 1 ? sc.y : sc.z);
        for (int rr = 0; rr < 3; rr++) r[rr][c] = m(rr, c) / (s > 1e-8f ? s : 1.0f);
    }
    quat q;
    float tr = r[0][0] + r[1][1] + r[2][2];
    if (tr > 0) {
        float s = std::sqrt(tr + 1.0f) * 2.0f;
        q.w = 0.25f * s; q.x = (r[2][1] - r[1][2]) / s; q.y = (r[0][2] - r[2][0]) / s; q.z = (r[1][0] - r[0][1]) / s;
    } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
        float s = std::sqrt(1.0f + r[0][0] - r[1][1] - r[2][2]) * 2.0f;
        q.w = (r[2][1] - r[1][2]) / s; q.x = 0.25f * s; q.y = (r[0][1] + r[1][0]) / s; q.z = (r[0][2] + r[2][0]) / s;
    } else if (r[1][1] > r[2][2]) {
        float s = std::sqrt(1.0f + r[1][1] - r[0][0] - r[2][2]) * 2.0f;
        q.w = (r[0][2] - r[2][0]) / s; q.x = (r[0][1] + r[1][0]) / s; q.y = 0.25f * s; q.z = (r[1][2] + r[2][1]) / s;
    } else {
        float s = std::sqrt(1.0f + r[2][2] - r[0][0] - r[1][1]) * 2.0f;
        q.w = (r[1][0] - r[0][1]) / s; q.x = (r[0][2] + r[2][0]) / s; q.y = (r[1][2] + r[2][1]) / s; q.z = 0.25f * s;
    }
    float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    q.x /= l; q.y /= l; q.z /= l; q.w /= l;
    return q;
}

static quat qnorm(quat q) {
    float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l < 1e-12f) return quat();
    q.x /= l; q.y /= l; q.z /= l; q.w /= l;
    return q;
}

RigModel* RigModel::get(const std::string& rel) {
    static std::map<std::string, std::unique_ptr<RigModel>> cache;
    auto it = cache.find(rel);
    if (it != cache.end()) return it->second && it->second->ok ? it->second.get() : nullptr;
    auto m = std::make_unique<RigModel>();
    bool ok = m->load(rel);
    if (ok && m->clips.empty()) {
        // borrow the clips of a model with the same rig (bones matched by name)
        if (RigModel* src = get("characters/police_officer.glb")) {
            m->clips = src->clips;
            m->resolveClips();
            std::fprintf(stderr, "rig %s: borrowed %zu clips\n", rel.c_str(), m->clips.size());
        }
    }
    RigModel* p = ok ? m.get() : nullptr;
    cache[rel] = std::move(m);
    return p;
}

int RigModel::clip(const char* name) const {
    for (size_t i = 0; i < clips.size(); i++) if (lower(clips[i].name) == lower(name)) return int(i);
    return -1;
}

void RigModel::resolveClips() {
    channelNode.assign(clips.size(), {});
    std::map<std::string, int> byName;
    for (size_t i = 0; i < nodes.size(); i++) byName[boneName(nodes[i].name)] = int(i);
    for (size_t c = 0; c < clips.size(); c++)
        for (auto& ch : clips[c].channels) {
            auto it = byName.find(boneName(ch.node));
            channelNode[c].push_back(it == byName.end() ? -1 : it->second);
        }
}

bool RigModel::load(const std::string& rel) {
    std::vector<uint8_t> f;
    if (!Assets::read(rel, f) || f.size() < 20 || std::memcmp(f.data(), "glTF", 4) != 0) {
        std::fprintf(stderr, "rig: missing or invalid %s\n", rel.c_str());
        return false;
    }
    uint32_t jlen; std::memcpy(&jlen, &f[12], 4);
    json J = json::parse(f.begin() + 20, f.begin() + 20 + jlen, nullptr, false);
    if (J.is_discarded()) return false;
    size_t binOff = 20 + jlen + 8;
    if (binOff > f.size()) return false;
    const uint8_t* bin = f.data() + binOff;
    size_t binLen = f.size() - binOff;
    auto accessor = [&](int ai, int& count, int& comps, int& ctype, int& stride, bool& norm) -> const uint8_t* {
        const json& a = J["accessors"][ai];
        count = a["count"]; ctype = a["componentType"]; norm = a.value("normalized", false);
        std::string t = a["type"];
        comps = t == "SCALAR" ? 1 : t == "VEC2" ? 2 : t == "VEC3" ? 3 : t == "VEC4" ? 4 : 16;
        const json& v = J["bufferViews"][int(a["bufferView"])];
        int csz = (ctype == 5126 || ctype == 5125) ? 4 : (ctype == 5123 || ctype == 5122) ? 2 : 1;
        stride = v.value("byteStride", 0); if (!stride) stride = csz * comps;
        size_t off = size_t(v.value("byteOffset", 0)) + size_t(a.value("byteOffset", 0));
        if (off + size_t(stride) * size_t(std::max(count - 1, 0)) + size_t(csz * comps) > binLen) { count = 0; return bin; }
        return bin + off;
    };
    auto readF = [](const uint8_t* p, int ctype, bool norm, int i) -> float {
        switch (ctype) {
            case 5126: { float v; std::memcpy(&v, p + i * 4, 4); return v; }
            case 5125: { uint32_t v; std::memcpy(&v, p + i * 4, 4); return float(v); }
            case 5123: { uint16_t v; std::memcpy(&v, p + i * 2, 2); return norm ? v / 65535.0f : v; }
            case 5121: return norm ? p[i] / 255.0f : p[i];
            case 5122: { int16_t v; std::memcpy(&v, p + i * 2, 2); return norm ? std::max(-1.0f, v / 32767.0f) : v; }
            case 5120: return norm ? std::max(-1.0f, int8_t(p[i]) / 127.0f) : int8_t(p[i]);
        }
        return 0;
    };
    auto readU = [](const uint8_t* p, int ctype, int i) -> uint32_t {
        switch (ctype) {
            case 5125: { uint32_t v; std::memcpy(&v, p + i * 4, 4); return v; }
            case 5123: { uint16_t v; std::memcpy(&v, p + i * 2, 2); return v; }
            case 5121: return p[i];
        }
        return 0;
    };
    // ---- nodes
    const json& JN = J["nodes"];
    nodes.resize(JN.size());
    for (size_t i = 0; i < JN.size(); i++) {
        const json& n = JN[i];
        RigNode& r = nodes[i];
        r.name = n.value("name", "");
        if (n.contains("matrix")) {
            mat4 m;
            for (int k = 0; k < 16; k++) m.m[k] = n["matrix"][k].get<float>();
            r.t = vec3(m(0, 3), m(1, 3), m(2, 3));
            r.s = vec3(length(vec3(m(0, 0), m(1, 0), m(2, 0))), length(vec3(m(0, 1), m(1, 1), m(2, 1))), length(vec3(m(0, 2), m(1, 2), m(2, 2))));
            r.r = matToQuat(m, r.s);
        } else {
            if (n.contains("translation")) r.t = vec3(n["translation"][0], n["translation"][1], n["translation"][2]);
            if (n.contains("rotation")) { r.r.x = n["rotation"][0]; r.r.y = n["rotation"][1]; r.r.z = n["rotation"][2]; r.r.w = n["rotation"][3]; }
            if (n.contains("scale")) r.s = vec3(n["scale"][0], n["scale"][1], n["scale"][2]);
        }
        if (n.contains("children")) for (int c : n["children"]) if (c >= 0 && size_t(c) < JN.size()) nodes[size_t(c)].parent = int(i);
        if (boneName(r.name) == "Hips" && hips < 0) hips = int(i);
    }
    // parents before children
    {
        std::vector<int> depth(nodes.size(), 0);
        for (size_t i = 0; i < nodes.size(); i++) { int d = 0; for (int p = nodes[i].parent; p >= 0 && d < 256; p = nodes[size_t(p)].parent) d++; depth[i] = d; }
        order.resize(nodes.size());
        for (size_t i = 0; i < nodes.size(); i++) order[i] = int(i);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return depth[size_t(a)] < depth[size_t(b)]; });
    }
    // ---- the skinned mesh node
    int meshNode = -1;
    for (size_t i = 0; i < JN.size(); i++) if (JN[i].contains("mesh") && JN[i].contains("skin")) { meshNode = int(i); break; }
    if (meshNode < 0) { std::fprintf(stderr, "rig %s: no skinned mesh\n", rel.c_str()); return false; }
    const json& skinJ = J["skins"][int(JN[size_t(meshNode)]["skin"])];
    std::vector<int> skinJoints;
    for (int j : skinJ["joints"]) skinJoints.push_back(j);
    std::vector<mat4> ibm(skinJoints.size());
    if (skinJ.contains("inverseBindMatrices")) {
        int cnt, comps, ct, st; bool no;
        const uint8_t* P = accessor(skinJ["inverseBindMatrices"], cnt, comps, ct, st, no);
        for (int i = 0; i < cnt && size_t(i) < ibm.size(); i++)
            for (int k = 0; k < 16; k++) ibm[size_t(i)].m[k] = readF(P + size_t(i) * st, ct, no, k);
    }
    // body bones kept; every other joint folds into its nearest kept ancestor
    static const std::set<std::string> keep = {"Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "Jaw", "LeftEye", "RightEye",
        "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand", "RightShoulder", "RightArm", "RightForeArm", "RightHand",
        "LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot",
        // a grip: the four fingers share the middle finger's knuckle and middle joints, the thumb has two
        "LeftHandMiddle1", "LeftHandMiddle2", "LeftHandThumb1", "LeftHandThumb2",
        "RightHandMiddle1", "RightHandMiddle2", "RightHandThumb1", "RightHandThumb2"};
    // fingers fold onto the kept finger joints at the same depth (index/ring/pinky ride the middle finger)
    auto fingerAlias = [](const std::string& n) -> std::string {
        for (const char* side : {"LeftHand", "RightHand"}) {
            std::string s = side;
            if (n.compare(0, s.size(), s) != 0) continue;
            std::string rest = n.substr(s.size());
            for (const char* f : {"Index", "Middle", "Ring", "Pinky"})
                if (rest.compare(0, std::strlen(f), f) == 0 && rest.size() > std::strlen(f)) {
                    int k = rest[std::strlen(f)] - '0';
                    return s + "Middle" + std::to_string(std::min(std::max(k, 1), 2));
                }
            if (rest.compare(0, 5, "Thumb") == 0 && rest.size() > 5) return s + "Thumb" + std::to_string(std::min(std::max(rest[5] - '0', 1), 2));
        }
        return "";
    };
    std::map<int, int> keptOfNode;   // node -> kept index
    for (size_t j = 0; j < skinJoints.size() && joints.size() < 32; j++)
        if (keep.count(boneName(nodes[size_t(skinJoints[j])].name))) {
            keptOfNode[skinJoints[j]] = int(joints.size());
            joints.push_back(skinJoints[j]);
            invBind.push_back(ibm[j]);
        }
    if (joints.empty()) { std::fprintf(stderr, "rig %s: no body bones\n", rel.c_str()); return false; }
    std::vector<int> jointMap(skinJoints.size(), 0);
    for (size_t j = 0; j < skinJoints.size(); j++) {
        int n = skinJoints[j];
        std::string al = fingerAlias(boneName(nodes[size_t(n)].name));
        if (!al.empty() && !keptOfNode.count(n)) {
            int found = -1;
            for (auto& [kn, ki] : keptOfNode) if (boneName(nodes[size_t(kn)].name) == al) { found = ki; break; }
            if (found >= 0) { jointMap[j] = found; continue; }
        }
        while (n >= 0 && !keptOfNode.count(n)) n = nodes[size_t(n)].parent;
        jointMap[j] = n >= 0 ? keptOfNode[n] : 0;
    }
    // ---- materials
    auto tex = [&](int ti, bool srgb, int channel) -> Texture* {
        if (ti < 0 || !J.contains("textures")) return nullptr;
        int img = J["textures"][ti].value("source", -1);
        if (img < 0) return nullptr;
        const json& im = J["images"][img];
        if (!im.contains("bufferView")) return nullptr;
        const json& v = J["bufferViews"][int(im["bufferView"])];
        size_t off = v.value("byteOffset", 0), len = v.value("byteLength", 0);
        if (off + len > binLen) return nullptr;
        char key[64]; std::snprintf(key, sizeof(key), "#%d%c%d", img, srgb ? 's' : 'l', channel);
        return TextureCache::fromMemory(rel + key, bin + off, len, srgb, channel);
    };
    std::vector<bool> skipMat;
    if (J.contains("materials"))
        for (const json& m : J["materials"]) {
            Material mt;
            std::string nm = lower(m.value("name", ""));
            const json pbr = m.value("pbrMetallicRoughness", json::object());
            vec4 base(1, 1, 1, 1);
            if (pbr.contains("baseColorFactor")) base = vec4(pbr["baseColorFactor"][0], pbr["baseColorFactor"][1], pbr["baseColorFactor"][2], pbr["baseColorFactor"][3]);
            mt.tint = vec3(base.x, base.y, base.z);
            if (pbr.contains("baseColorTexture")) mt.albedo = tex(pbr["baseColorTexture"]["index"], true, -1);
            mt.roughness = pbr.value("roughnessFactor", 1.0f);
            mt.metallic = pbr.value("metallicFactor", 0.0f);
            if (pbr.contains("metallicRoughnessTexture")) mt.rough = tex(pbr["metallicRoughnessTexture"]["index"], false, 1);
            if (m.contains("normalTexture")) mt.normal = tex(m["normalTexture"]["index"], false, -1);
            std::string am = m.value("alphaMode", "OPAQUE");
            mt.twoSided = m.value("doubleSided", false);
            bool hairy = nm.find("eyebrow") != std::string::npos || nm.find("eyelash") != std::string::npos || nm.find("hair") != std::string::npos ||
                         nm.find("beard") != std::string::npos || nm.find("buzz") != std::string::npos || nm.find("stubble") != std::string::npos;
            bool skip = false;
            // Ethan's skin texture already carries a painted moustache (fine hairs, soft edges); the exported
            // moustache cards on top read as a dark felt block, so they are left out
            if (nm == "beard" && rel == "characters/ethan_suit.glb") skip = true;
            // Character Creator models (Std_* materials): skin, eyes and hair by their own names. The see-through
            // overlays (eye occlusion, tear lines) and the glass cornea over each iris are left out: drawn opaque they
            // would cover the eyes with grey shells
            bool ccSkin = nm.rfind("std_skin", 0) == 0;
            if (nm.find("eye_occlusion") != std::string::npos || nm.find("tearline") != std::string::npos || nm.find("cornea") != std::string::npos) skip = true;
            if (nm.find("transparency") != std::string::npos && nm.find("hair") == std::string::npos) {   // brows and scalp fuzz
                hairy = true; mt.tint = vec3(0.62f, 0.55f, 0.52f); mt.metallic = 0.0f;   // soft brown brows like the source photo
            }
            if (nm.rfind("std_", 0) == 0 || nm.find("transparency") != std::string::npos) { mt.metallic = 0.0f; mt.metalMap = nullptr; }
            if (nm.rfind("std_eye_", 0) == 0) { mt.roughness = 0.08f; mt.specular = 0.6f; mt.castShadow = false; }
            else if (ccSkin) {
                mt.shading = Shading::Skin; mt.specular = 0.4f; mt.roughness = 0.5f; mt.rough = nullptr;   // skin is never metal
                mt.tint = vec3(1.0f, 0.99f, 0.94f); mt.normalScale = 0.6f;   // light natural tan as in the source photo (less orange, smoother)
                mt.metallic = 0.0f; mt.metalMap = nullptr;
                // Ethan's scanned skin: matte, natural pores (a man's skin, no glossy film)
                if (rel == "characters/hero.glb") { mt.specular = 0.28f; mt.roughness = 0.6f; mt.normalScale = 0.6f; mt.tint = vec3(1.0f, 0.98f, 0.97f); }
            } else
            if (nm == "skin" || nm.rfind("skin", 0) == 0 && nm.find("detail") == std::string::npos) {
                mt.shading = Shading::Skin; mt.specular = 0.36f; mt.roughness = std::clamp(mt.roughness, 0.47f, 0.58f);   // dry skin: soft sheen, no wet gloss
                // Sofia: an even, smooth complexion with a soft healthy glow (the scan's blotches and pores toned down)
                if (rel.rfind("characters/sofia", 0) == 0) { mt.normalScale = 0.55f; mt.specular = 0.44f; mt.roughness = 0.44f; }
            } else if (nm.find("detail") != std::string::npos) {
                skip = true;    // soft blended skin overlay (freckles / make-up decal): needs blending we don't have for opaque meshes
            } else if (nm.find("eyes") != std::string::npos) {
                mt.roughness = 0.08f; mt.specular = 0.6f; mt.castShadow = false;
            } else if (hairy) {
                if (nm.find("beard") != std::string::npos || nm.find("moustache") != std::string::npos || nm.find("mustache") != std::string::npos)
                {
                    mt.albedo = facialHairTexture(); mt.roughness = 0.6f;
                    // the exported factor was tuned for a light felt texture: lift it to the brown of real hair in sun
                    float mx = std::max(mt.tint.x, std::max(mt.tint.y, mt.tint.z));
                    if (mx > 1e-4f) mt.tint = mt.tint * (0.21f / mx);
                }
                mt.alphaTest = true; mt.softEdge = true; mt.twoSided = true; mt.roughness = std::min(mt.roughness, 0.55f); mt.specular = 0.4f;
                // the scalp hair itself: strand shading (a soft sheen that runs along the hair, not a plastic white streak)
                if (nm == "hair" || nm == "hair_transparency" || nm.find("short") != std::string::npos || nm.find("buzz") != std::string::npos) mt.shading = Shading::Hair;
                if (nm == "hair_transparency") mt.tint = vec3(0.48f, 0.45f, 0.45f);   // dark ash brown like the source photo
                // Sofia's long hair: its strand texture is near white, and the exported near-black tint flattens it into
                // a dark sheet. A deep brown keeps it dark but lets the strands, their tips and the sheen show
                if (nm == "hair" && rel.rfind("characters/sofia", 0) == 0 && pbr.contains("baseColorTexture") && J.contains("textures")) {
                    mt.tint = vec3(0.105f, 0.066f, 0.044f);
                    int img = J["textures"][int(pbr["baseColorTexture"]["index"])].value("source", -1);
                    if (img >= 0 && J["images"][img].contains("bufferView")) {
                        const json& v = J["bufferViews"][int(J["images"][img]["bufferView"])];
                        size_t off = v.value("byteOffset", 0), len = v.value("byteLength", 0);
                        if (off + len <= binLen)
                            if (Texture* nt = strandHairTexture(rel + "#strandhair", bin + off, len)) mt.albedo = nt;
                    }
                }
                if (nm == "hair" && rel.rfind("characters/ethan", 0) == 0 && pbr.contains("baseColorTexture") && J.contains("textures")) {
                    int img = J["textures"][int(pbr["baseColorTexture"]["index"])].value("source", -1);
                    if (img >= 0 && J["images"][img].contains("bufferView")) {
                        const json& v = J["bufferViews"][int(J["images"][img]["bufferView"])];
                        size_t off = v.value("byteOffset", 0), len = v.value("byteLength", 0);
                        if (off + len <= binLen)
                            if (Texture* nt = naturalHairTexture(rel + "#naturalhair", bin + off, len)) mt.albedo = nt;
                    }
                }
                if (nm.find("eyebrow") != std::string::npos || nm.find("eyelash") != std::string::npos) mt.castShadow = false;
                // Sofia's brows: groomed and soft, a warm brown a shade lighter than her hair instead of a heavy black bar
                if (nm.find("eyebrow") != std::string::npos && rel.rfind("characters/sofia", 0) == 0 && pbr.contains("baseColorTexture") && J.contains("textures")) {
                    mt.tint = vec3(0.085f, 0.055f, 0.037f);
                    int img = J["textures"][int(pbr["baseColorTexture"]["index"])].value("source", -1);
                    if (img >= 0 && J["images"][img].contains("bufferView")) {
                        const json& v = J["bufferViews"][int(J["images"][img]["bufferView"])];
                        size_t off = v.value("byteOffset", 0), len = v.value("byteLength", 0);
                        if (off + len <= binLen)
                            if (Texture* nt = softBrowTexture(rel + "#softbrow", bin + off, len)) mt.albedo = nt;
                    }
                }
            } else if (nm.find("lens") != std::string::npos || (am == "BLEND" && !mt.albedo)) {
                mt.opacity = std::clamp(base.w, 0.25f, 0.9f); mt.roughness = 0.05f; mt.specular = 1.0f; mt.twoSided = true;
            } else if (am == "MASK" || am == "BLEND") {
                mt.alphaTest = true; mt.twoSided = true;
            } else if (nm.find("teeth") != std::string::npos || nm.find("tongue") != std::string::npos || nm.find("mouth") != std::string::npos) {
                mt.castShadow = false; mt.specular = 0.4f;
            } else if (mt.metallic < 0.5f) {
                mt.shading = Shading::Cloth; mt.specular = 0.35f;
            }
            mats.push_back(mt);
            matNames.push_back(nm);
            skipMat.push_back(skip);
        }
    if (mats.empty()) { mats.push_back(Material()); matNames.push_back(""); skipMat.push_back(false); }
    // ---- geometry (primitives may share one vertex buffer)
    std::vector<Vertex> verts;
    std::vector<vec4> vb, vw;
    std::vector<uint32_t> idx;
    std::map<int, uint32_t> baseOf;   // POSITION accessor -> first vertex
    {
        const json& me = J["meshes"][int(JN[size_t(meshNode)]["mesh"])];
        if (me.contains("extras") && me["extras"].contains("targetNames"))
            for (const json& tn : me["extras"]["targetNames"]) morphNames.push_back(tn.get<std::string>());
        // only the story's people talk on screen: crowd files skip their blend shapes (megabytes each on a phone)
        if (rel.rfind("characters/ara/", 0) == 0) morphNames.clear();
        morphs.resize(morphNames.size());
    }
    // a morph target's positions: dense (bufferView) or sparse (indices + values), visited as (vertex, delta)
    auto readTarget = [&](int ai, const std::function<void(uint32_t, vec3)>& put) {
        const json& a = J["accessors"][ai];
        if (a.value("type", "") != "VEC3" || a.value("componentType", 0) != 5126) return;
        int count = a.value("count", 0);
        auto viewAt = [&](const json& bv, size_t extra, size_t need) -> const uint8_t* {
            const json& v = J["bufferViews"][int(bv)];
            size_t off = size_t(v.value("byteOffset", 0)) + extra;
            return off + need <= binLen ? bin + off : nullptr;
        };
        if (a.contains("bufferView")) {
            const uint8_t* P = viewAt(a["bufferView"], a.value("byteOffset", 0), size_t(count) * 12);
            if (!P) return;
            for (int i = 0; i < count; i++) { vec3 d; std::memcpy(&d, P + size_t(i) * 12, 12); if (dot(d, d) > 1e-12f) put(uint32_t(i), d); }
        }
        if (a.contains("sparse")) {
            const json& sp = a["sparse"];
            int n = sp.value("count", 0), ict = sp["indices"].value("componentType", 5125);
            int isz = ict == 5125 ? 4 : ict == 5123 ? 2 : 1;
            const uint8_t* I = viewAt(sp["indices"]["bufferView"], sp["indices"].value("byteOffset", 0), size_t(n) * isz);
            const uint8_t* V = viewAt(sp["values"]["bufferView"], sp["values"].value("byteOffset", 0), size_t(n) * 12);
            if (!I || !V) return;
            for (int i = 0; i < n; i++) {
                uint32_t vi = readU(I, ict, i);
                if (int(vi) >= count) continue;
                vec3 d; std::memcpy(&d, V + size_t(i) * 12, 12);
                if (dot(d, d) > 1e-12f) put(vi, d);
            }
        }
    };
    for (const json& pr : J["meshes"][int(JN[size_t(meshNode)]["mesh"])]["primitives"]) {
        if (pr.value("mode", 4) != 4) continue;
        int mat = pr.value("material", 0);
        if (mat < 0 || size_t(mat) >= mats.size()) mat = 0;
        if (skipMat[size_t(mat)]) continue;
        const json& at = pr["attributes"];
        if (!at.contains("POSITION") || !at.contains("JOINTS_0") || !at.contains("WEIGHTS_0")) continue;
        int pa = at["POSITION"];
        uint32_t base;
        auto bit = baseOf.find(pa);
        if (bit != baseOf.end()) base = bit->second;
        else {
            base = uint32_t(verts.size());
            baseOf[pa] = base;
            int cnt, comps, ct, st; bool no;
            const uint8_t* P = accessor(pa, cnt, comps, ct, st, no);
            verts.resize(base + size_t(cnt));
            vb.resize(verts.size()); vw.resize(verts.size());
            for (int i = 0; i < cnt; i++) {
                const uint8_t* q = P + size_t(i) * st;
                vec3 p(readF(q, ct, no, 0), readF(q, ct, no, 1), readF(q, ct, no, 2));
                verts[base + i].p = p;
                bmin = min(bmin, p); bmax = max(bmax, p);
            }
            if (at.contains("NORMAL")) {
                int nc; const uint8_t* N = accessor(at["NORMAL"], nc, comps, ct, st, no);
                for (int i = 0; i < nc && i < cnt; i++) { const uint8_t* q = N + size_t(i) * st; verts[base + i].n = normalize(vec3(readF(q, ct, no, 0), readF(q, ct, no, 1), readF(q, ct, no, 2)) + vec3(0, 1e-9f, 0)); }
            }
            if (at.contains("TEXCOORD_0")) {
                int tc; const uint8_t* T = accessor(at["TEXCOORD_0"], tc, comps, ct, st, no);
                for (int i = 0; i < tc && i < cnt; i++) { const uint8_t* q = T + size_t(i) * st; verts[base + i].uv = vec2(readF(q, ct, no, 0), readF(q, ct, no, 1)); }
            }
            int jc, wc, jct, wct, jst, wst; bool jno, wno;
            const uint8_t* JB = accessor(at["JOINTS_0"], jc, comps, jct, jst, jno);
            const uint8_t* WB = accessor(at["WEIGHTS_0"], wc, comps, wct, wst, wno);
            for (int i = 0; i < cnt && i < jc && i < wc; i++) {
                // fold the four influences onto kept joints, merge duplicates, renormalise
                int kb[4]; float kw[4]; int n = 0;
                for (int k = 0; k < 4; k++) {
                    uint32_t sj = readU(JB + size_t(i) * jst, jct, k);
                    float w = readF(WB + size_t(i) * wst, wct, wno, k);
                    if (w <= 0 || sj >= jointMap.size()) continue;
                    int kj = jointMap[sj];
                    int e = -1;
                    for (int m2 = 0; m2 < n; m2++) if (kb[m2] == kj) e = m2;
                    if (e >= 0) kw[e] += w; else { kb[n] = kj; kw[n] = w; n++; }
                }
                float sum = 0; for (int k = 0; k < n; k++) sum += kw[k];
                vec4 B(0, 0, 0, 0), W(1, 0, 0, 0);
                if (n > 0 && sum > 0) {
                    float bb[4] = {0, 0, 0, 0}, ww[4] = {0, 0, 0, 0};
                    for (int k = 0; k < n; k++) { bb[k] = float(kb[k]); ww[k] = kw[k] / sum; }
                    B = vec4(bb[0], bb[1], bb[2], bb[3]); W = vec4(ww[0], ww[1], ww[2], ww[3]);
                }
                vb[base + i] = B; vw[base + i] = W;
            }
            if (pr.contains("targets"))
                for (size_t k = 0; k < pr["targets"].size() && k < morphs.size(); k++) {
                    const json& tg = pr["targets"][k];
                    if (!tg.contains("POSITION")) continue;
                    Morph& mo = morphs[k];
                    readTarget(tg["POSITION"], [&](uint32_t vi, vec3 d) { if (int(vi) < cnt) { mo.v.push_back(base + vi); mo.d.push_back(d); } });
                }
        }
        SubMesh sm;
        sm.first = uint32_t(idx.size());
        sm.material = mat;
        if (pr.contains("indices")) {
            int ic, comps, ct, st; bool no;
            const uint8_t* I = accessor(pr["indices"], ic, comps, ct, st, no);
            for (int i = 0; i < ic; i++) idx.push_back(base + readU(I, ct, i));
        }
        sm.count = uint32_t(idx.size()) - sm.first;
        if (sm.count) subs.push_back(sm);
    }
    if (idx.empty()) { std::fprintf(stderr, "rig %s: no triangles\n", rel.c_str()); return false; }
    for (auto& i : idx) if (i >= verts.size()) i = 0;
    {
        // facial hair cards stand off the face like a felt block: pull them in toward the skin under them (to ~40% of
        // the height) and light them with the skin's normal, so the moustache lies on the lip and shades with the face
        auto isFacial = [&](int m) {
            const std::string& n = matNames[size_t(m)];
            return n.find("beard") != std::string::npos || n.find("moustache") != std::string::npos || n.find("mustache") != std::string::npos;
        };
        std::set<uint32_t> hairV, skinV;
        for (const SubMesh& sm : subs) {
            bool hair = isFacial(sm.material), skin = matNames[size_t(sm.material)].rfind("skin", 0) == 0 && mats[size_t(sm.material)].shading == Shading::Skin;
            if (!hair && !skin) continue;
            for (uint32_t k = sm.first; k < sm.first + sm.count; k++) (hair ? hairV : skinV).insert(idx[k]);
        }
        for (uint32_t h : hairV) skinV.erase(h);
        for (uint32_t k : skinV) { skinP.push_back(verts[k].p); skinN.push_back(verts[k].n); }
        facialV.assign(hairV.begin(), hairV.end());
        if (!hairV.empty() && !skinV.empty()) {
            int moved = layHair(verts, facialV, skinP, skinN);
            if (moved) std::fprintf(stderr, "rig %s: facial hair laid on the skin (%d vertices)\n", rel.c_str(), moved);
        } else if (!hairV.empty()) { hairVerts = verts; hairIdx = idx; }   // a grafted beard: laid on the body when worn
        // scalp hair: the exported shell stands puffed off the head like a wig. Press it toward the scalp under it
        // (keeping at least 1 cm of hair, and 55 % of the rest), so it sits on the head as cut hair does
        if (rel.rfind("characters/ethan", 0) == 0 && !skinP.empty()) {
            std::set<uint32_t> scalpV;
            for (const SubMesh& sm : subs)
                if (matNames[size_t(sm.material)] == "hair")
                    for (uint32_t k = sm.first; k < sm.first + sm.count; k++) scalpV.insert(idx[k]);
            if (!scalpV.empty()) {
                vec3 lo(1e9f), hi(-1e9f);
                for (uint32_t h : scalpV) { lo = min(lo, verts[h].p); hi = max(hi, verts[h].p); }
                lo = lo - vec3(0.07f); hi = hi + vec3(0.07f);
                std::vector<uint32_t> near;
                for (uint32_t k = 0; k < skinP.size(); k++) {
                    vec3 q = skinP[k];
                    if (q.x > lo.x && q.y > lo.y && q.z > lo.z && q.x < hi.x && q.y < hi.y && q.z < hi.z) near.push_back(k);
                }
                int moved = 0;
                for (uint32_t h : scalpV) {
                    float best = 1e9f; uint32_t bk = 0;
                    for (uint32_t k : near) { vec3 d = skinP[k] - verts[h].p; float dd = dot(d, d); if (dd < best) { best = dd; bk = k; } }
                    if (near.empty() || best > 0.07f * 0.07f) continue;
                    vec3 sn = skinN[bk];
                    float out = dot(verts[h].p - skinP[bk], sn);
                    if (out > 0.01f) { verts[h].p = verts[h].p - sn * ((out - 0.01f) * 0.45f); moved++; }
                }
                std::fprintf(stderr, "rig %s: scalp hair pressed toward the head (%d vertices)\n", rel.c_str(), moved);
            }
        }
    }
    // Sofia's face: bigger eyes, narrower but fuller lips. A smooth local warp around each eye and the mouth (the
    // eyeballs, lids and lashes scale up about the eye centre; the lips draw in at the corners and swell up, down and
    // forward). Blend-shape deltas under the warp are scaled the same way so blinks and visemes still close and meet
    if (rel.rfind("characters/sofia", 0) == 0) {
        std::vector<char> isEye(verts.size(), 0), isMouth(verts.size(), 0), isHairV(verts.size(), 0);
        for (const SubMesh& sm : subs) {
            const std::string& n = matNames[size_t(sm.material)];
            for (uint32_t k = sm.first; k < sm.first + sm.count; k++) {
                if (n == "eyes") isEye[idx[k]] = 1;
                if (n == "mouth") isMouth[idx[k]] = 1;
                if (n == "hair") isHairV[idx[k]] = 1;
            }
        }
        vec3 eS[2] = {vec3(0), vec3(0)}; int eN[2] = {0, 0};
        vec3 mLo(1e9f), mHi(-1e9f); int mN = 0;
        for (size_t i = 0; i < verts.size(); i++) {
            if (isEye[i]) { int sd = verts[i].p.x > 0 ? 1 : 0; eS[sd] = eS[sd] + verts[i].p; eN[sd]++; }
            if (isMouth[i]) { mLo = min(mLo, verts[i].p); mHi = max(mHi, verts[i].p); mN++; }
        }
        if (eN[0] && eN[1] && mN) {
            vec3 ec[2] = {eS[0] * (1.0f / eN[0]), eS[1] * (1.0f / eN[1])};
            float er = 0;
            for (size_t i = 0; i < verts.size(); i++) if (isEye[i]) er = std::max(er, length(verts[i].p - ec[verts[i].p.x > 0 ? 1 : 0]));
            er = std::clamp(er, 0.009f, 0.016f);
            float fwd = ((ec[0].z + ec[1].z) * 0.5f > 0.0f) ? 1.0f : -1.0f;   // the face looks along +z or -z
            vec3 mc = (mLo + mHi) * 0.5f;
            float lipZ = fwd > 0 ? mHi.z : mLo.z;   // the lips sit in front of the mouth's inside
            const float eyeGrow = 0.2f, lipNarrow = 0.1f, lipFull = 0.2f;
            std::vector<vec3> sc(verts.size(), vec3(1));   // per-vertex scale (for the deltas)
            int nE = 0, nL = 0;
            for (size_t i = 0; i < verts.size(); i++) {
                if (isHairV[i]) continue;
                vec3 p = verts[i].p;
                // eyes
                for (int sd = 0; sd < 2; sd++) {
                    vec3 d = p - ec[sd];
                    if (d.z * fwd < -er * 1.6f) continue;   // only the front of the face
                    float dist = length(d);
                    float r0 = er * 1.05f, r1 = er * 2.7f;
                    if (dist >= r1) continue;
                    float w = dist <= r0 ? 1.0f : 1.0f - smoothstep(r0, r1, dist);
                    float g = 1.0f + eyeGrow * w;
                    p = ec[sd] + d * g;
                    sc[i] = sc[i] * g; nE++;
                }
                // lips: an ellipsoid around the lip line, in front of the mouth
                vec3 lc(mc.x, mc.y, lipZ - fwd * 0.004f);
                vec3 q = p - lc;
                float e = (q.x * q.x) / (0.036f * 0.036f) + (q.y * q.y) / (0.022f * 0.022f) + (q.z * q.z) / (0.022f * 0.022f);
                if (e < 1.0f && q.z * fwd > -0.012f) {
                    float w = 1.0f - smoothstep(0.25f, 1.0f, e);
                    float sx = 1.0f - lipNarrow * w, sy = 1.0f + lipFull * w;
                    p.x = lc.x + q.x * sx;
                    p.y = lc.y + q.y * sy;
                    p.z += fwd * 0.0022f * w * (1.0f - std::min(1.0f, std::fabs(q.x) / 0.03f));   // plumper in the middle
                    sc[i] = vec3(sc[i].x * sx, sc[i].y * sy, sc[i].z); nL++;
                }
                verts[i].p = p;
            }
            for (auto& mo : morphs)
                for (size_t k = 0; k < mo.v.size(); k++) { vec3 f = sc[mo.v[k]]; mo.d[k] = vec3(mo.d[k].x * f.x, mo.d[k].y * f.y, mo.d[k].z * f.z); }
            // almond eyes: the lids and lashes (not the eyeballs) lift and draw out toward the temples
            float midX = (ec[0].x + ec[1].x) * 0.5f;
            for (size_t i = 0; i < verts.size(); i++) {
                if (isHairV[i] || isEye[i]) continue;
                for (int sd = 0; sd < 2; sd++) {
                    vec3 d = verts[i].p - ec[sd];
                    if (d.z * fwd < -er * 1.6f) continue;
                    float dist = length(d), r1 = er * 3.0f;
                    if (dist >= r1) continue;
                    float w = 1.0f - smoothstep(er * 1.2f, r1, dist);
                    float out = ec[sd].x > midX ? 1.0f : -1.0f;
                    float t = std::clamp(d.x * out / (er * 1.6f), -1.0f, 1.0f);
                    verts[i].p.y += w * (0.0016f * std::max(t, 0.0f) - 0.0005f * std::max(-t, 0.0f));
                    verts[i].p.x += out * w * 0.0009f * std::max(t, 0.0f);
                }
            }
            // a smaller nose: the tip and wings draw in toward the nose's root
            {
                vec3 tip(0); float best = -1e9f;
                float yEye = (ec[0].y + ec[1].y) * 0.5f;
                for (size_t i = 0; i < verts.size(); i++) {
                    if (isHairV[i] || isEye[i] || isMouth[i]) continue;
                    const vec3& q = verts[i].p;
                    if (std::fabs(q.x - midX) > 0.012f || q.y > yEye - 0.01f || q.y < mc.y + 0.008f) continue;
                    if (q.z * fwd > best) { best = q.z * fwd; tip = q; }
                }
                if (best > -1e8f) {
                    vec3 root(midX, tip.y + 0.008f, tip.z - fwd * 0.022f);
                    int nN = 0;
                    for (size_t i = 0; i < verts.size(); i++) {
                        if (isHairV[i] || isEye[i]) continue;
                        vec3 q = verts[i].p - root;
                        float e = (q.x * q.x) / (0.026f * 0.026f) + (q.y * q.y) / (0.032f * 0.032f) + (q.z * q.z) / (0.03f * 0.03f);
                        if (e >= 1.0f || q.z * fwd < -0.004f) continue;
                        float w = 1.0f - smoothstep(0.3f, 1.0f, e);
                        verts[i].p = root + q * (1.0f - 0.15f * w);
                        nN++;
                    }
                    std::fprintf(stderr, "rig %s: nose refined (%d vertices)\n", rel.c_str(), nN);
                }
            }
            // softer eye area: the dark ring painted into the skin map around each eye is lifted toward the cheek's tone
            for (size_t mi = 0; mi < matNames.size(); mi++) {
                if (matNames[mi] != "skin" || !J.contains("materials")) continue;
                const json& pm = J["materials"][int(mi)]["pbrMetallicRoughness"];
                if (!pm.contains("baseColorTexture")) continue;
                int img = J["textures"][int(pm["baseColorTexture"]["index"])].value("source", -1);
                if (img < 0 || !J["images"][img].contains("bufferView")) continue;
                const json& bvj = J["bufferViews"][int(J["images"][img]["bufferView"])];
                size_t off = bvj.value("byteOffset", 0), len = bvj.value("byteLength", 0);
                if (off + len > binLen) continue;
                int W = 0, H = 0, C = 0;
                uint8_t* src = stbi_load_from_memory(bin + off, int(len), &W, &H, &C, 4);
                if (!src) continue;
                std::vector<uint8_t> px(src, src + size_t(W) * H * 4);
                stbi_image_free(src);
                std::vector<float> wm(size_t(W) * H, 0.0f);
                std::vector<char> ring(size_t(W) * H, 0);
                for (const SubMesh& sm : subs) {
                    if (size_t(sm.material) != mi) continue;
                    for (uint32_t k = sm.first; k + 2 < sm.first + sm.count; k += 3) {
                        const Vertex *A = &verts[idx[k]], *B = &verts[idx[k + 1]], *Cc = &verts[idx[k + 2]];
                        vec3 cen = (A->p + B->p + Cc->p) * (1.0f / 3.0f);
                        float dist = std::min(length(cen - ec[0]), length(cen - ec[1]));
                        if (dist > er * 4.6f) continue;
                        if ((cen.z - (ec[0].z + ec[1].z) * 0.5f) * fwd < -er * 1.8f) continue;
                        float w = 1.0f - smoothstep(er * 1.3f, er * 3.3f, dist);
                        bool isRing = dist > er * 3.4f && cen.y < (ec[0].y + ec[1].y) * 0.5f;   // cheek just under the eyes
                        // rasterise the triangle in texture space
                        vec2 ua = A->uv, ub = B->uv, uc = Cc->uv;
                        auto tx = [&](vec2 u) { return vec2((u.x - std::floor(u.x)) * W, (u.y - std::floor(u.y)) * H); };
                        vec2 pa = tx(ua), pb = tx(ub), pc = tx(uc);
                        int x0 = std::max(0, int(std::min({pa.x, pb.x, pc.x}))), x1 = std::min(W - 1, int(std::max({pa.x, pb.x, pc.x})) + 1);
                        int y0 = std::max(0, int(std::min({pa.y, pb.y, pc.y}))), y1 = std::min(H - 1, int(std::max({pa.y, pb.y, pc.y})) + 1);
                        if (x1 - x0 > W / 4 || y1 - y0 > H / 4) continue;   // a UV seam wrap
                        float den = (pb.y - pc.y) * (pa.x - pc.x) + (pc.x - pb.x) * (pa.y - pc.y);
                        if (std::fabs(den) < 1e-6f) continue;
                        for (int y = y0; y <= y1; y++)
                            for (int x = x0; x <= x1; x++) {
                                float l1 = ((pb.y - pc.y) * (x + 0.5f - pc.x) + (pc.x - pb.x) * (y + 0.5f - pc.y)) / den;
                                float l2 = ((pc.y - pa.y) * (x + 0.5f - pc.x) + (pa.x - pc.x) * (y + 0.5f - pc.y)) / den;
                                if (l1 < -0.02f || l2 < -0.02f || l1 + l2 > 1.02f) continue;
                                size_t ti = size_t(y) * W + x;
                                wm[ti] = std::max(wm[ti], w);
                                if (isRing) ring[ti] = 1;
                            }
                    }
                }
                double rr = 0, rg = 0, rb = 0; int rn = 0;
                for (size_t i = 0; i < wm.size(); i++) if (ring[i] && wm[i] == 0.0f) { rr += px[i * 4]; rg += px[i * 4 + 1]; rb += px[i * 4 + 2]; rn++; }
                if (rn < 50) break;
                float R0 = float(rr / rn), G0 = float(rg / rn), B0 = float(rb / rn), L0 = 0.3f * R0 + 0.59f * G0 + 0.11f * B0;
                int lifted = 0;
                for (size_t i = 0; i < wm.size(); i++) {
                    if (wm[i] <= 0.0f) continue;
                    float r = px[i * 4], g = px[i * 4 + 1], b = px[i * 4 + 2], L = 0.3f * r + 0.59f * g + 0.11f * b;
                    if (L >= L0) continue;
                    float k = wm[i] * 0.72f * std::clamp((L0 - L) / (L0 * 0.45f), 0.0f, 1.0f);
                    px[i * 4] = uint8_t(r + (R0 - r) * k); px[i * 4 + 1] = uint8_t(g + (G0 - g) * k); px[i * 4 + 2] = uint8_t(b + (B0 - b) * k);
                    lifted++;
                }
                mats[mi].albedo = TextureCache::fromPixels(rel + "#softeyes", W, H, px.data(), true);
                std::fprintf(stderr, "rig %s: eye shadows softened (%d texels)\n", rel.c_str(), lifted);
                break;
            }
            std::fprintf(stderr, "rig %s: face sculpt (eyes %d, lips %d vertices)\n", rel.c_str(), nE, nL);
        }
    }
    mesh.upload(verts, idx);
    mesh.setSkin(vb, vw);
    {
        size_t nd = 0;
        for (auto& mo : morphs) nd += mo.v.size();
        if (nd) {
            restVerts = verts; restIdx = idx; restBones = vb; restWeights = vw;
            std::fprintf(stderr, "rig %s: %zu blend shapes (%zu deltas)\n", rel.c_str(), morphs.size(), nd);
        } else { morphs.clear(); morphNames.clear(); }
    }
    // ---- clips
    if (J.contains("animations"))
        for (const json& a : J["animations"]) {
            RigClip c;
            c.name = a.value("name", "clip");
            c.hipsRestY = hips >= 0 ? nodes[size_t(hips)].t.y : 1.0f;
            for (const json& ch : a["channels"]) {
                const json& tg = ch["target"];
                if (!tg.contains("node")) continue;
                std::string path = tg.value("path", "");
                int pth = path == "translation" ? 0 : path == "rotation" ? 1 : path == "scale" ? 2 : -1;
                if (pth < 0) continue;
                const json& smp = a["samplers"][int(ch["sampler"])];
                RigClip::Channel C;
                C.node = nodes[size_t(int(tg["node"]))].name;
                C.path = pth;
                std::string ip = smp.value("interpolation", "LINEAR");
                C.step = ip == "STEP";
                int tc, comps, ct, st; bool no;
                const uint8_t* T = accessor(smp["input"], tc, comps, ct, st, no);
                for (int i = 0; i < tc; i++) C.times.push_back(readF(T + size_t(i) * st, ct, no, 0));
                int vc; const uint8_t* V = accessor(smp["output"], vc, comps, ct, st, no);
                bool cubic = ip == "CUBICSPLINE";
                for (int i = 0; i < tc; i++) {
                    int vi = cubic ? i * 3 + 1 : i;
                    if (vi >= vc) break;
                    const uint8_t* q = V + size_t(vi) * st;
                    vec4 v(readF(q, ct, no, 0), readF(q, ct, no, 1), readF(q, ct, no, 2), comps > 3 ? readF(q, ct, no, 3) : 0.0f);
                    C.values.push_back(v);
                }
                if (C.values.size() != C.times.size() || C.times.empty()) continue;
                c.duration = std::max(c.duration, C.times.back());
                c.channels.push_back(std::move(C));
            }
            if (!c.channels.empty() && c.duration > 0) clips.push_back(std::move(c));
        }
    resolveClips();
    ok = true;
    std::fprintf(stderr, "rig %s: %zu verts, %zu tris, %zu bones kept of %zu, %zu materials, %zu clips, height %.2f\n", rel.c_str(),
                 verts.size(), idx.size() / 3, joints.size(), skinJoints.size(), mats.size(), clips.size(), bmax.y - bmin.y);
    return true;
}

int RigModel::node(const char* name) const {
    std::string want = boneName(name);
    for (size_t i = 0; i < nodes.size(); i++) if (boneName(nodes[i].name) == want) return int(i);
    return -1;
}

void RigModel::evaluate(const int* clipIdx, const float* times, const float* weights, int n, std::vector<mat4>& global,
                        const std::vector<std::pair<int, quat>>* extra) const {
    size_t N = nodes.size();
    std::vector<vec3> T(N), S(N);
    std::vector<quat> Q(N);
    std::vector<float> wsum(N, 0);
    std::vector<vec3> t1(N), s1(N);
    std::vector<quat> q1(N);
    float totalW = 0;
    for (int k = 0; k < n; k++) {
        int ci = clipIdx[k];
        float w = weights[k];
        if (ci < 0 || size_t(ci) >= clips.size() || w <= 1e-4f) continue;
        const RigClip& c = clips[size_t(ci)];
        float t = std::fmod(std::max(times[k], 0.0f), c.duration);
        for (size_t i = 0; i < N; i++) { t1[i] = nodes[i].t; q1[i] = nodes[i].r; s1[i] = nodes[i].s; }
        float unit = hips >= 0 && std::fabs(c.hipsRestY) > 1e-6f ? nodes[size_t(hips)].t.y / c.hipsRestY : 1.0f;
        for (size_t h = 0; h < c.channels.size(); h++) {
            int nd = h < channelNode[size_t(ci)].size() ? channelNode[size_t(ci)][h] : -1;
            if (nd < 0) continue;
            const auto& ch = c.channels[h];
            // the translation of bones other than the hips is the bone length: keep this model's own
            if (ch.path == 0 && nd != hips) continue;
            size_t a = 0;
            while (a + 1 < ch.times.size() && ch.times[a + 1] <= t) a++;
            size_t b = std::min(a + 1, ch.times.size() - 1);
            float f = (b == a || ch.step) ? 0.0f : clampf((t - ch.times[a]) / std::max(ch.times[b] - ch.times[a], 1e-6f), 0.0f, 1.0f);
            vec4 va = ch.values[a], vb = ch.values[b];
            if (ch.path == 1) {
                quat qa{va.x, va.y, va.z, va.w}, qb{vb.x, vb.y, vb.z, vb.w};
                q1[size_t(nd)] = quat::nlerp(qa, qb, f);
            } else {
                vec3 v = lerp(vec3(va.x, va.y, va.z), vec3(vb.x, vb.y, vb.z), f);
                if (ch.path == 0) {
                    // hips: scale between units, and remove forward drift (play in place)
                    vec3 s0(ch.values.front().x, ch.values.front().y, ch.values.front().z), s1v(ch.values.back().x, ch.values.back().y, ch.values.back().z);
                    vec3 drift = (s1v - s0) * (t / c.duration);
                    v = v - vec3(drift.x, 0, drift.z);
                    v = v * unit;
                    v.x = v.x - s0.x * unit + nodes[size_t(nd)].t.x;
                    v.z = v.z - s0.z * unit + nodes[size_t(nd)].t.z;
                    t1[size_t(nd)] = v;
                } else s1[size_t(nd)] = v;
            }
        }
        for (size_t i = 0; i < N; i++) {
            T[i] = T[i] + t1[i] * w;
            S[i] = S[i] + s1[i] * w;
            quat q = q1[i];
            if (wsum[i] > 0 && (Q[i].x * q.x + Q[i].y * q.y + Q[i].z * q.z + Q[i].w * q.w) < 0) { q.x = -q.x; q.y = -q.y; q.z = -q.z; q.w = -q.w; }
            if (wsum[i] == 0) { Q[i] = quat{q.x * w, q.y * w, q.z * w, q.w * w}; }
            else { Q[i].x += q.x * w; Q[i].y += q.y * w; Q[i].z += q.z * w; Q[i].w += q.w * w; }
            wsum[i] += w;
        }
        totalW += w;
    }
    global.resize(N);
    for (int i : order) {
        vec3 t = nodes[size_t(i)].t, s = nodes[size_t(i)].s;
        quat q = nodes[size_t(i)].r;
        if (totalW > 0) { t = T[size_t(i)] / totalW; s = S[size_t(i)] / totalW; q = qnorm(Q[size_t(i)]); }
        if (extra) for (const auto& e : *extra) if (e.first == i) q = qnorm(q * e.second);
        mat4 local = mat4::trs(t, q, s);
        int p = nodes[size_t(i)].parent;
        global[size_t(i)] = p >= 0 ? global[size_t(p)] * local : local;
    }
}

void RigModel::skin(const std::vector<mat4>& global, mat4* out) const {
    for (size_t k = 0; k < joints.size(); k++) out[k] = global[size_t(joints[k])] * invBind[k];
}

}  // namespace nl
