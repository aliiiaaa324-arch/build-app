#include "interior.h"
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>


namespace nl {

namespace {

struct Kit {
    MeshBuilder b[CarInterior::COUNT], door[CarInterior::COUNT], wheel[CarInterior::COUNT];
    MeshBuilder* out = b;
    float tiltX = 0;   // pillow recline about the kit X axis (radians, top goes back)
    CabinFit f;
    float sx, sy, sz, ymid;
    // kit space (Blender): X width (right +), Y forward, Z up -> car local: x forward, y up, z right
    vec3 P(float X, float Y, float Z) const { return vec3((f.x0 + f.x1) * 0.5f + (Y - ymid) * sx, f.floorY + (Z - 0.10f) * sy, X * sz); }
    vec3 S(float X, float Y, float Z) const { return vec3(Y * sx, Z * sy, X * sz); }   // sizes

    /// rounded box (the kit's bevelled cubes): centre / full size in kit space, corner radius = bevel
    void cube(vec3 c, vec3 dim, int m, float bevel) {
        vec3 C = P(c.x, c.y, c.z), D = S(dim.x, dim.y, dim.z) * 0.5f;
        float r = std::min(bevel * std::min(sx, std::min(sy, sz)), std::min(D.x, std::min(D.y, D.z)) * 0.95f);
        vec3 core = D - vec3(r, r, r);
        MeshBuilder& mb = out[m];
        const int NU = 8, NV = 16;
        uint32_t base = uint32_t(mb.v.size());
        for (int i = 0; i <= NU; i++)
            for (int j = 0; j <= NV; j++) {
                float phi = PI * float(i) / NU, th = TAU * float(j) / NV;
                vec3 n(std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th));
                // push the sphere's directions to the core box's corners: flat faces with rounded edges
                vec3 q(n.x > 0 ? core.x : -core.x, n.y > 0 ? core.y : -core.y, n.z > 0 ? core.z : -core.z);
                vec3 sq(std::fabs(n.x) < 0.38f ? n.x / 0.38f : (n.x > 0 ? 1.0f : -1.0f), std::fabs(n.y) < 0.38f ? n.y / 0.38f : (n.y > 0 ? 1.0f : -1.0f),
                        std::fabs(n.z) < 0.38f ? n.z / 0.38f : (n.z > 0 ? 1.0f : -1.0f));
                q = vec3(core.x * sq.x, core.y * sq.y, core.z * sq.z);
                mb.add(C + q + n * r, n, vec2(float(j) / NV, float(i) / NU));
            }
        for (int i = 0; i < NU; i++)
            for (int j = 0; j < NV; j++) {
                uint32_t a = base + uint32_t(i * (NV + 1) + j), bb = a + 1, cc = a + uint32_t(NV + 1), dd = cc + 1;
                vec3 n = mb.v[a].n + mb.v[dd].n;
                mb.tri(a, cc, bb, n);
                mb.tri(bb, cc, dd, n);
            }
    }
    /// cylinder along kit Y (forward) when `forward`, else along Z (up); radius in kit units
    void cyl(vec3 c, float radius, float depth, int m, bool forward, int seg = 24) {
        vec3 C = P(c.x, c.y, c.z);
        vec3 ax = forward ? vec3(1, 0, 0) : vec3(0, 1, 0);
        float h = (forward ? depth * sx : depth * sy) * 0.5f;
        vec3 u = forward ? vec3(0, 1, 0) : vec3(1, 0, 0), w = vec3(0, 0, 1);
        float ru = radius * (forward ? sy : sx), rw = radius * sz;
        MeshBuilder& mb = out[m];
        uint32_t base = uint32_t(mb.v.size());
        for (int k = 0; k <= seg; k++) {
            float an = TAU * k / seg;
            vec3 d = u * std::cos(an) + w * std::sin(an);
            vec3 off = u * (std::cos(an) * ru) + w * (std::sin(an) * rw);
            mb.add(C - ax * h + off, d, vec2());
            mb.add(C + ax * h + off, d, vec2());
        }
        for (int k = 0; k < seg; k++) {
            uint32_t i = base + uint32_t(k * 2);
            vec3 d = mb.v[i].n;
            mb.tri(i, i + 2, i + 1, d);
            mb.tri(i + 1, i + 2, i + 3, d);
        }
        for (float sg : {-1.0f, 1.0f}) {   // caps
            uint32_t cIdx = mb.add(C + ax * (h * sg), ax * sg, vec2());
            uint32_t r0 = uint32_t(mb.v.size());
            for (int k = 0; k <= seg; k++) {
                float an = TAU * k / seg;
                mb.add(C + ax * (h * sg) + u * (std::cos(an) * ru) + w * (std::sin(an) * rw), ax * sg, vec2());
            }
            for (int k = 0; k < seg; k++) mb.tri(cIdx, r0 + uint32_t(k), r0 + uint32_t(k + 1), ax * sg);
        }
    }
    /// torus in the plane facing forward (steering wheel rim)
    void torus(vec3 c, float major, float minor, int m) {
        vec3 C = P(c.x, c.y, c.z);
        MeshBuilder& mb = out[m];
        const int NA = 48, NB = 12;
        uint32_t base = uint32_t(mb.v.size());
        float R = major * (sy + sz) * 0.5f, r = minor * (sy + sz) * 0.5f;
        for (int i = 0; i <= NA; i++)
            for (int j = 0; j <= NB; j++) {
                float a = TAU * i / NA, bb = TAU * j / NB;
                vec3 ring(0, std::cos(a), std::sin(a));
                vec3 n = ring * std::cos(bb) + vec3(1, 0, 0) * std::sin(bb);
                mb.add(C + ring * R + n * r, n, vec2());
            }
        for (int i = 0; i < NA; i++)
            for (int j = 0; j < NB; j++) {
                uint32_t a = base + uint32_t(i * (NB + 1) + j), bb = a + 1, cc = a + uint32_t(NB + 1), dd = cc + 1;
                vec3 n = mb.v[a].n;
                mb.tri(a, cc, bb, n);
                mb.tri(bb, cc, dd, n);
            }
    }
    void sphere(vec3 c, vec3 rad, int m) {
        vec3 C = P(c.x, c.y, c.z);
        vec3 R = S(rad.x, rad.y, rad.z);
        MeshBuilder& mb = out[m];
        const int NU = 12, NV = 24;
        uint32_t base = uint32_t(mb.v.size());
        for (int i = 0; i <= NU; i++)
            for (int j = 0; j <= NV; j++) {
                float phi = PI * float(i) / NU, th = TAU * float(j) / NV;
                vec3 n(std::sin(phi) * std::cos(th), std::cos(phi), std::sin(phi) * std::sin(th));
                mb.add(C + vec3(n.x * R.x, n.y * R.y, n.z * R.z), n, vec2());
            }
        for (int i = 0; i < NU; i++)
            for (int j = 0; j < NV; j++) {
                uint32_t a = base + uint32_t(i * (NV + 1) + j), bb = a + 1, cc = a + uint32_t(NV + 1), dd = cc + 1;
                vec3 n = mb.v[a].n;
                mb.tri(a, cc, bb, n);
                mb.tri(bb, cc, dd, n);
            }
    }
    /// padded shape (superellipsoid): cushions, bolsters, headrests, armrests; `round` 0.25 boxy .. 1 ellipsoid
    void pillow(vec3 c, vec3 dim, int m, float round = 0.4f, float bulge = 0.0f) {
        vec3 C = P(c.x, c.y, c.z), D = S(dim.x, dim.y, dim.z) * 0.5f;
        MeshBuilder t;
        const int NU = 14, NV = 28;
        auto sp = [&](float x) { return (x < 0 ? -1.0f : 1.0f) * std::pow(std::fabs(x), round); };
        for (int i = 0; i <= NU; i++)
            for (int j = 0; j <= NV; j++) {
                float phi = PI * float(i) / NU, th = TAU * float(j) / NV;
                vec3 n(sp(std::sin(phi)) * sp(std::cos(th)), sp(std::cos(phi)), sp(std::sin(phi)) * sp(std::sin(th)));
                // the faces swell a little (stuffed leather), the seams stay put
                float swell = 1.0f + bulge * (1.0f - std::fabs(std::cos(phi))) * (1.0f - std::fabs(std::sin(th)));
                vec3 q(n.x * D.x * swell, n.y * D.y, n.z * D.z);
                if (tiltX != 0.0f) q = vec3(q.x * std::cos(tiltX) - q.y * std::sin(tiltX), q.x * std::sin(tiltX) + q.y * std::cos(tiltX), q.z);
                t.add(C + q, n, vec2(float(j) / NV * 4.0f, float(i) / NU * 2.0f));
            }
        for (int i = 0; i < NU; i++)
            for (int j = 0; j < NV; j++) {
                uint32_t a = uint32_t(i * (NV + 1) + j), bb = a + 1, cc = a + uint32_t(NV + 1), dd = cc + 1;
                t.idx.insert(t.idx.end(), {a, cc, bb, bb, cc, dd});
            }
        fixWinding(t, C);
        t.smoothNormals();
        out[m].append(t, mat4());
    }
    /// make every triangle face away from `centre` (closed convex-ish shapes)
    static void fixWinding(MeshBuilder& t, vec3 centre) {
        for (size_t i = 0; i + 2 < t.idx.size(); i += 3) {
            vec3 a = t.v[t.idx[i]].p, b = t.v[t.idx[i + 1]].p, c = t.v[t.idx[i + 2]].p;
            if (dot(cross(b - a, c - a), (a + b + c) * (1.0f / 3.0f) - centre) < 0) std::swap(t.idx[i + 1], t.idx[i + 2]);
        }
    }
    /// a cross-section (kit Y forward, Z up) swept across the cabin width (kit X), shaped per X by `shape`
    template <class F>
    void loft(const std::vector<vec2>& prof, float X0, float X1, int m, F shape, vec3 want, int NX = 48) {
        // Catmull-Rom subdivision of the profile
        std::vector<vec2> pr;
        for (size_t i = 0; i + 1 < prof.size(); i++) {
            vec2 p0 = prof[i ? i - 1 : 0], p1 = prof[i], p2 = prof[i + 1], p3 = prof[std::min(i + 2, prof.size() - 1)];
            for (int k = 0; k < 4; k++) {
                float t = k / 4.0f, t2 = t * t, t3 = t2 * t;
                pr.push_back((p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f);
            }
        }
        pr.push_back(prof.back());
        MeshBuilder t;
        int NP = int(pr.size());
        for (int i = 0; i <= NX; i++) {
            float X = X0 + (X1 - X0) * float(i) / NX;
            for (int j = 0; j < NP; j++) {
                vec2 q = shape(X, pr[j], float(j) / (NP - 1));
                t.add(P(X, q.x, q.y), vec3(0, 1, 0), vec2(X * 3.0f, float(j) / (NP - 1) * 3.0f));
            }
        }
        for (int i = 0; i < NX; i++)
            for (int j = 0; j + 1 < NP; j++) {
                uint32_t a = uint32_t(i * NP + j), bb = a + 1, cc = a + uint32_t(NP), dd = cc + 1;
                t.idx.insert(t.idx.end(), {a, cc, bb, bb, cc, dd});
            }
        t.smoothNormals();
        vec3 avg;
        for (auto& x : t.v) avg = avg + x.n;
        if (dot(avg, want) < 0) {   // face the cabin
            for (size_t i = 0; i + 2 < t.idx.size(); i += 3) std::swap(t.idx[i + 1], t.idx[i + 2]);
            for (auto& x : t.v) x.n = x.n * -1.0f;
        }
        out[m].append(t, mat4());
    }
    /// flat textured panel: centre, width (kit X) and height (along `up`), facing -Y (towards the driver) tilted back
    vec3 gC, gR, gU, gN; bool gSet = false;   // the cluster panel's frame (live needles)
    void panel(vec3 c, float w, float h, float tiltBack, int m) {
        vec3 C = P(c.x, c.y, c.z);
        vec3 right(0, 0, w * 0.5f * sz);
        vec3 up = vec3(std::sin(tiltBack), std::cos(tiltBack), 0) * (h * 0.5f * sy);
        vec3 n = normalize(vec3(-std::cos(tiltBack), std::sin(tiltBack), 0));
        if (m == CarInterior::Gauges) { gC = C; gR = right; gU = up; gN = n; gSet = true; }
        MeshBuilder& mb = out[m];
        uint32_t a = mb.add(C - right - up, n, vec2(0, 1)), bb = mb.add(C + right - up, n, vec2(1, 1));
        uint32_t cc = mb.add(C + right + up, n, vec2(1, 0)), dd = mb.add(C - right + up, n, vec2(0, 0));
        mb.tri(a, bb, cc, n);
        mb.tri(a, cc, dd, n);
    }
};

float sstep(float a, float b, float x) { float t = clampf((x - a) / (b - a), 0.0f, 1.0f); return t * t * (3 - 2 * t); }

/// RGBA canvas with anti-aliased primitives (signed distance + smoothstep)
struct Canvas {
    int w, h;
    float S = 1.0f;         // drawing scale: coordinates are given at 1x and drawn at S (sharper textures)
    std::vector<float> c;   // rgb in 0..1
    Canvas(int W, int H, vec3 bg) : w(W), h(H), c(size_t(W) * H * 3) { for (int i = 0; i < W * H; i++) { c[i * 3] = bg.x; c[i * 3 + 1] = bg.y; c[i * 3 + 2] = bg.z; } }
    void blend(int x, int y, vec3 col, float a) {
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        float* p = &c[(size_t(y) * w + x) * 3];
        p[0] += (col.x - p[0]) * a; p[1] += (col.y - p[1]) * a; p[2] += (col.z - p[2]) * a;
    }
    // thick line segment
    void line(vec2 a, vec2 b, float th, vec3 col, float alpha = 1.0f) {
        a = a * S; b = b * S; th *= S;
        int x0 = int(std::min(a.x, b.x) - th - 2), x1 = int(std::max(a.x, b.x) + th + 2), y0 = int(std::min(a.y, b.y) - th - 2), y1 = int(std::max(a.y, b.y) + th + 2);
        vec2 d = b - a;
        float L2 = std::max(1e-6f, dot(d, d));
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                vec2 p(x + 0.5f, y + 0.5f);
                float t = clampf(dot(p - a, d) / L2, 0.0f, 1.0f);
                float dist = length(p - (a + d * t));
                blend(x, y, col, alpha * (1.0f - sstep(th * 0.5f - 0.6f, th * 0.5f + 0.6f, dist)));
            }
    }
    void ring(vec2 c0, float r, float th, vec3 col, float a0 = 0, float a1 = TAU, float alpha = 1.0f) {
        c0 = c0 * S; r *= S; th *= S;
        for (int y = int(c0.y - r - th - 2); y <= int(c0.y + r + th + 2); y++)
            for (int x = int(c0.x - r - th - 2); x <= int(c0.x + r + th + 2); x++) {
                vec2 p(x + 0.5f - c0.x, y + 0.5f - c0.y);
                float an = std::atan2(p.y, p.x);
                if (an < 0) an += TAU;
                bool inArc = a0 <= a1 ? (an >= a0 && an <= a1) : (an >= a0 || an <= a1);
                if (!inArc) continue;
                float dist = std::fabs(length(p) - r);
                blend(x, y, col, alpha * (1.0f - sstep(th * 0.5f - 0.6f, th * 0.5f + 0.6f, dist)));
            }
    }
    void disc(vec2 c0, float r, vec3 col, float alpha = 1.0f) {
        c0 = c0 * S; r *= S;
        for (int y = int(c0.y - r - 2); y <= int(c0.y + r + 2); y++)
            for (int x = int(c0.x - r - 2); x <= int(c0.x + r + 2); x++) {
                float dist = length(vec2(x + 0.5f, y + 0.5f) - c0);
                blend(x, y, col, alpha * (1.0f - sstep(r - 0.8f, r + 0.8f, dist)));
            }
    }
    void rect(float x0, float y0, float x1, float y1, vec3 col, float alpha = 1.0f, float rad = 0) {
        x0 *= S; y0 *= S; x1 *= S; y1 *= S; rad *= S;
        for (int y = int(y0) - 1; y <= int(y1) + 1; y++)
            for (int x = int(x0) - 1; x <= int(x1) + 1; x++) {
                vec2 p(x + 0.5f, y + 0.5f), cc((x0 + x1) * 0.5f, (y0 + y1) * 0.5f), hh((x1 - x0) * 0.5f - rad, (y1 - y0) * 0.5f - rad);
                vec2 q(std::fabs(p.x - cc.x) - hh.x, std::fabs(p.y - cc.y) - hh.y);
                float dist = length(vec2(std::max(q.x, 0.0f), std::max(q.y, 0.0f))) + std::min(std::max(q.x, q.y), 0.0f) - rad;
                blend(x, y, col, alpha * (1.0f - sstep(-0.7f, 0.7f, dist)));
            }
    }
    // seven-segment digits (no font needed)
    void digit(float x, float y, float s, int d, vec3 col) {
        static const uint8_t seg[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
        uint8_t m = seg[d % 10];
        float W = s * 0.55f, H = s, t = s * 0.13f;
        vec2 A(x, y), B(x + W, y), C(x + W, y + H * 0.5f), D(x + W, y + H), E(x, y + H), F(x, y + H * 0.5f);
        if (m & 1) line(A, B, t, col);
        if (m & 2) line(B, C, t, col);
        if (m & 4) line(C, D, t, col);
        if (m & 8) line(E, D, t, col);
        if (m & 16) line(F, E, t, col);
        if (m & 32) line(A, F, t, col);
        if (m & 64) line(F, C, t, col);
    }
    // stroked proportional numerals (a clean instrument face, not seven-segment): polylines in a 0.6 x 1 box
    void glyph(float x, float y, float s, int d, vec3 col, float th) {
        auto ell = [&](vec2 c, float rx, float ry) {
            vec2 prev;
            for (int i = 0; i <= 28; i++) {
                float a = TAU * i / 28.0f;
                vec2 q(x + (c.x + std::cos(a) * rx) * s, y + (c.y + std::sin(a) * ry) * s);
                if (i) line(prev, q, th, col);
                prev = q;
            }
        };
        static const std::vector<std::vector<float>> P[10] = {
            {},
            {{0.12f, 0.22f, 0.36f, 0.0f, 0.36f, 1.0f}},
            {{0.03f, 0.24f, 0.09f, 0.09f, 0.22f, 0.01f, 0.40f, 0.01f, 0.53f, 0.09f, 0.58f, 0.24f, 0.52f, 0.42f, 0.02f, 0.99f, 0.60f, 0.99f}},
            {{0.03f, 0.12f, 0.15f, 0.02f, 0.42f, 0.02f, 0.55f, 0.12f, 0.56f, 0.30f, 0.45f, 0.44f, 0.24f, 0.48f, 0.45f, 0.52f, 0.58f, 0.64f, 0.58f, 0.85f, 0.45f, 0.97f, 0.15f, 0.98f, 0.02f, 0.88f}},
            {{0.46f, 1.0f, 0.46f, 0.0f, 0.0f, 0.70f, 0.62f, 0.70f}},
            {{0.55f, 0.01f, 0.09f, 0.01f, 0.05f, 0.45f, 0.20f, 0.38f, 0.40f, 0.38f, 0.55f, 0.48f, 0.60f, 0.68f, 0.55f, 0.88f, 0.40f, 0.98f, 0.18f, 0.98f, 0.03f, 0.89f}},
            {{0.52f, 0.06f, 0.38f, 0.01f, 0.20f, 0.03f, 0.07f, 0.18f, 0.02f, 0.45f, 0.02f, 0.70f, 0.08f, 0.90f, 0.25f, 0.99f, 0.42f, 0.97f, 0.56f, 0.85f, 0.58f, 0.68f, 0.52f, 0.52f, 0.38f, 0.44f, 0.20f, 0.45f, 0.06f, 0.55f, 0.02f, 0.66f}},
            {{0.0f, 0.01f, 0.60f, 0.01f, 0.20f, 1.0f}},
            {},
            {},
        };
        if (d == 0) { ell(vec2(0.30f, 0.50f), 0.29f, 0.49f); return; }
        if (d == 8) { ell(vec2(0.30f, 0.25f), 0.23f, 0.23f); ell(vec2(0.30f, 0.73f), 0.28f, 0.26f); return; }
        const auto& L = P[d == 9 ? 6 : d];
        for (const auto& pl : L)
            for (size_t i = 2; i + 1 < pl.size(); i += 2) {
                vec2 a(pl[i - 2], pl[i - 1]), b(pl[i], pl[i + 1]);
                if (d == 9) { a = vec2(0.6f, 1.0f) - a; b = vec2(0.6f, 1.0f) - b; }
                line(vec2(x + a.x * s, y + a.y * s), vec2(x + b.x * s, y + b.y * s), th, col);
            }
    }
    void label(float x, float y, float s, int n, vec3 col) {   // centred on (x, y)
        std::string t = std::to_string(n);
        float adv = s * 0.74f, th = s * 0.11f;
        x -= adv * t.size() * 0.5f - (adv - s * 0.6f) * 0.5f;
        for (char ch : t) { glyph(x, y - s * 0.5f, s, ch - '0', col, th); x += adv; }
    }
    void number(float x, float y, float s, int n, vec3 col) {
        std::string t = std::to_string(n);
        float adv = s * 0.8f;
        x -= adv * t.size() * 0.5f;
        for (char ch : t) { digit(x, y, s, ch - '0', col); x += adv; }
    }
    Texture* upload(const char* key) const {
        std::vector<uint8_t> px(size_t(w) * h * 4);
        for (int i = 0; i < w * h; i++) {
            for (int k = 0; k < 3; k++) px[i * 4 + k] = uint8_t(clampf(std::pow(clampf(c[i * 3 + k], 0.0f, 1.0f), 1.0f / 2.2f), 0.0f, 1.0f) * 255.0f + 0.5f);
            px[i * 4 + 3] = 255;
        }
        return TextureCache::fromPixels(key, w, h, px.data(), true);
    }
};

/// instrument cluster: speedometer and rev counter (ticks, numerals, red line, needles at idle), trip display
}  // namespace
Texture* gaugeTexture() {
    Canvas cv(2048, 800, vec3(0.004f, 0.005f, 0.007f));
    cv.S = 2.0f;   // drawn at twice the old size: crisp at the cockpit camera
    vec3 white(0.88f, 0.90f, 0.93f), dim(0.22f, 0.24f, 0.27f), red(0.95f, 0.10f, 0.06f), amber(1.0f, 0.42f, 0.08f), blue(0.2f, 0.55f, 1.0f);
    const float a0 = PI * 0.75f, sweep = PI * 1.5f;   // 7:30 to 4:30 (screen y grows down)
    auto dial = [&](vec2 c, float R, int majors, int minorsPer, int labelStep, int labelMax, float redFrom, bool kmh) {
        // face: a dark graphite disc, slightly lighter toward the middle, with a fine circular grain
        for (int r = 0; r < 40; r++) cv.ring(c, R * (r / 40.0f), R / 40.0f + 0.6f, vec3(0.020f, 0.022f, 0.026f) * (1.0f - 0.6f * r / 40.0f));
        for (int r = 0; r < 60; r++) cv.ring(c, 30 + r * 2.4f, 0.5f, vec3(0.04f, 0.045f, 0.05f), 0, TAU, 0.25f);
        cv.ring(c, R + 1, 2.0f, vec3(0.30f, 0.32f, 0.35f));            // printed chapter ring
        cv.ring(c, R - 3, 1.0f, blue, a0, a0 + sweep - TAU, 0.45f);     // thin lit arc
        int n = majors * minorsPer;
        for (int i = 0; i <= n; i++) {
            float f = float(i) / n, an = a0 + sweep * f;
            bool major = i % minorsPer == 0, half = minorsPer % 2 == 0 && i % (minorsPer / 2) == 0;
            vec3 col = f >= redFrom ? red : white;
            vec2 d(std::cos(an), std::sin(an));
            float in = major ? 24.0f : half ? 16.0f : 11.0f;
            cv.line(c + d * (R - in), c + d * (R - 6), major ? 3.4f : half ? 2.0f : 1.3f, col, major ? 1.0f : 0.85f);
            if (major) {
                int val = int(std::round(f * labelMax));
                if (val % labelStep == 0) cv.label(c.x + d.x * (R - 44), c.y + d.y * (R - 44), 21, val, f >= redFrom ? red : white);
            }
        }
        if (redFrom < 1.0f) cv.ring(c, R - 9, 6.0f, red, a0 + sweep * redFrom, a0 + sweep - TAU, 0.8f);
        // unit legend and a small digital readout under the hub
        if (kmh) { cv.rect(c.x - 40, c.y + 58, c.x + 40, c.y + 82, vec3(0.01f, 0.012f, 0.016f), 1.0f, 5); cv.number(c.x, c.y + 63, 13, 48213, dim); }
        else for (int k = 0; k < 3; k++) cv.disc(vec2(c.x - 14 + k * 14.0f, c.y + 70), 2.2f, dim);
    };
    dial(vec2(250, 225), 150, 13, 4, 20, 260, 1.01f, true);     // km/h
    dial(vec2(774, 225), 150, 8, 4, 1, 8, 0.8f, false);         // rpm x1000
    // centre: trip display, gear, fuel bars
    cv.rect(440, 110, 584, 300, vec3(0.012f, 0.02f, 0.03f), 1.0f, 10);
    cv.rect(442, 112, 582, 116, vec3(0.08f, 0.09f, 0.11f), 1.0f, 2);
    // gear: drawn live over this spot (gearTexture), so the window is left dark
    cv.line(vec2(470, 245), vec2(554, 245), 1.5f, dim);
    for (int i = 0; i < 8; i++) cv.rect(462 + i * 13.0f, 262, 471 + i * 13.0f, 282, i < 6 ? white : dim, 0.9f, 2);   // fuel
    cv.rect(462, 124, 562, 130, blue, 0.8f, 3);
    // warning lamps along the bottom
    vec3 lamps[4] = {vec3(0.1f, 0.8f, 0.2f), vec3(0.1f, 0.8f, 0.2f), blue, amber};
    for (int i = 0; i < 4; i++) cv.disc(vec2(420 + i * 62.0f, 360), 7, lamps[i], i == 3 ? 0.2f : 0.75f);
    return cv.upload("interior_gauges");
}
/// the gear letter shown in the cluster's centre window: one 128 px cell each for N, 1 .. 6, R (live, by the gearbox)
Texture* gearTexture() {
    Canvas cv(1024, 128, vec3(0.012f, 0.02f, 0.03f));
    vec3 white(0.88f, 0.90f, 0.93f), red(0.95f, 0.30f, 0.15f);
    float s = 84.0f, th = s * 0.11f;
    for (int k = 0; k < 8; k++) {
        float x = 64.0f + 128.0f * k - s * 0.3f, y = 64.0f - s * 0.5f;
        auto L = [&](float ax, float ay, float bx, float by, vec3 c) { cv.line(vec2(x + ax * s, y + ay * s), vec2(x + bx * s, y + by * s), th, c); };
        if (k == 0) { L(0.05f, 1, 0.05f, 0, white); L(0.05f, 0, 0.55f, 1, white); L(0.55f, 1, 0.55f, 0, white); }        // N
        else if (k == 7) {                                                                                               // R
            L(0.05f, 1, 0.05f, 0, red); L(0.05f, 0, 0.40f, 0, red); L(0.40f, 0, 0.55f, 0.12f, red); L(0.55f, 0.12f, 0.55f, 0.36f, red);
            L(0.55f, 0.36f, 0.40f, 0.48f, red); L(0.40f, 0.48f, 0.05f, 0.48f, red); L(0.30f, 0.48f, 0.58f, 1, red);
        } else cv.glyph(x, y, s, k, white, th);
    }
    return cv.upload("interior_gear");
}
namespace {

/// centre screen: navigation map (blocks, roads, route, position arrow), status bar, media and climate tiles
Texture* displayTexture() {
    Canvas cv(1024, 576, vec3(0.03f, 0.035f, 0.045f));
    // map
    cv.rect(0, 40, 700, 576, vec3(0.07f, 0.08f, 0.095f));
    Rng rng(7);
    for (int i = 0; i < 26; i++) {   // blocks
        float x = rng.range(0.0f, 660.0f), y = rng.range(50.0f, 540.0f);
        cv.rect(x, y, x + rng.range(40.0f, 110.0f), y + rng.range(30.0f, 90.0f), vec3(0.10f, 0.11f, 0.13f), 1.0f, 4);
    }
    cv.rect(500, 380, 700, 576, vec3(0.04f, 0.09f, 0.16f));   // water
    for (int i = 0; i < 9; i++) cv.line(vec2(i * 85.0f - 30, 40), vec2(i * 85.0f + 60, 576), i % 3 ? 5.0f : 10.0f, vec3(0.22f, 0.23f, 0.26f));
    for (int i = 0; i < 7; i++) cv.line(vec2(0, 60 + i * 80.0f), vec2(700, 90 + i * 80.0f), i % 2 ? 5.0f : 9.0f, vec3(0.22f, 0.23f, 0.26f));
    vec2 route[5] = {vec2(330, 470), vec2(330, 330), vec2(470, 330), vec2(500, 180), vec2(600, 160)};
    for (int i = 0; i < 4; i++) cv.line(route[i], route[i + 1], 12, vec3(0.15f, 0.55f, 1.0f));
    cv.disc(route[4], 12, vec3(0.9f, 0.15f, 0.2f));
    cv.line(vec2(330, 450), vec2(316, 490), 6, vec3(0.95f, 0.95f, 0.95f));
    cv.line(vec2(330, 450), vec2(344, 490), 6, vec3(0.95f, 0.95f, 0.95f));
    // status bar: clock, signal
    cv.rect(0, 0, 1024, 40, vec3(0.015f, 0.017f, 0.02f));
    cv.number(60, 10, 20, 15, vec3(0.9f, 0.9f, 0.9f));
    cv.number(100, 10, 20, 30, vec3(0.9f, 0.9f, 0.9f));
    for (int i = 0; i < 4; i++) cv.rect(940 + i * 14.0f, 30 - i * 5.0f, 950 + i * 14.0f, 32, vec3(0.9f, 0.9f, 0.9f));
    // right column: media tile with progress bar, climate tile with temperatures
    cv.rect(716, 56, 1010, 300, vec3(0.06f, 0.065f, 0.08f), 1.0f, 14);
    cv.rect(736, 76, 856, 196, vec3(0.55f, 0.25f, 0.45f), 1.0f, 10);
    cv.rect(870, 90, 990, 104, vec3(0.7f, 0.7f, 0.72f), 1.0f, 4);
    cv.rect(870, 120, 960, 132, vec3(0.4f, 0.4f, 0.42f), 1.0f, 4);
    cv.rect(736, 236, 990, 244, vec3(0.2f, 0.2f, 0.22f), 1.0f, 4);
    cv.rect(736, 236, 850, 244, vec3(0.15f, 0.55f, 1.0f), 1.0f, 4);
    cv.rect(716, 316, 1010, 560, vec3(0.06f, 0.065f, 0.08f), 1.0f, 14);
    cv.number(800, 400, 50, 21, vec3(0.95f, 0.6f, 0.25f));
    cv.number(930, 400, 50, 22, vec3(0.3f, 0.65f, 1.0f));
    for (int i = 0; i < 5; i++) cv.rect(746 + i * 52.0f, 500, 786 + i * 52.0f, 540, vec3(0.12f, 0.13f, 0.16f), 1.0f, 8);
    return cv.upload("interior_display");
}

/// tiling leather grain normal map: Voronoi cells (pebbled hide) with soft creases
Texture* leatherGrain() {
    const int N = 256, G = 24;
    std::vector<vec2> pts(size_t(G) * G);
    Rng rng(91);
    for (auto& p : pts) p = vec2(rng.range(0.1f, 0.9f), rng.range(0.1f, 0.9f));
    std::vector<float> hgt(size_t(N) * N);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            vec2 p(x * float(G) / N, y * float(G) / N);
            int cx = int(p.x), cy = int(p.y);
            float d1 = 9, d2 = 9;
            for (int j = -1; j <= 1; j++)
                for (int i = -1; i <= 1; i++) {
                    int gx = (cx + i + G) % G, gy = (cy + j + G) % G;
                    vec2 q = vec2(float(cx + i), float(cy + j)) + pts[size_t(gy) * G + gx];
                    float d = length(p - q);
                    if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
                }
            hgt[size_t(y) * N + x] = sstep(0.0f, 0.25f, d2 - d1);   // pebbles with grooves between them
        }
    std::vector<uint8_t> px(size_t(N) * N * 4);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float hx = hgt[size_t(y) * N + (x + 1) % N] - hgt[size_t(y) * N + (x + N - 1) % N];
            float hy = hgt[size_t((y + 1) % N) * N + x] - hgt[size_t((y + N - 1) % N) * N + x];
            vec3 n = normalize(vec3(-hx * 1.5f, -hy * 1.5f, 1.0f));
            uint8_t* o = &px[(size_t(y) * N + x) * 4];
            o[0] = uint8_t((n.x * 0.5f + 0.5f) * 255); o[1] = uint8_t((n.y * 0.5f + 0.5f) * 255); o[2] = uint8_t((n.z * 0.5f + 0.5f) * 255); o[3] = 255;
        }
    return TextureCache::fromPixels("interior_leather_n", N, N, px.data(), false);
}

}  // namespace

void CarInterior::build(const CabinFit& fit) {
    generated = true;
    Kit k;
    k.f = fit;
    // the kit's cabin spans X +-1.02, Y -1.13 .. 1.33, Z 0.10 .. 1.96: scale it into this car's cabin
    // front cabin only (dash to the front seat backs, at most 2 m); a longer car gets a rear bench behind it
    float kitLen = std::min(fit.x1 - fit.x0, 2.0f);
    k.f.x0 = fit.x1 - kitLen;
    k.ymid = 0.1f;
    k.sx = kitLen / 2.46f;
    k.sy = (fit.roofY - fit.floorY) / 1.86f;
    k.sz = fit.halfW / 1.02f;
    using v = vec3;
    auto lf = [&](float X) { return std::pow(std::fabs(X) / 1.02f, 6.0f); };   // the dash wraps forward into the doors
    auto win = [](float x, float c, float hw) { float d = std::fabs(x - c) / hw; return d >= 1 ? 0.0f : 0.5f + 0.5f * std::cos(d * PI); };
    // ---- floor, sills, footwells, tunnel
    k.cube(v(0, 0.05f, 0.16f), v(2.04f, 2.6f, 0.08f), Carpet, 0.04f);
    for (float sd : {-1.0f, 1.0f}) k.pillow(v(sd * 0.98f, -0.05f, 0.30f), v(0.12f, 2.3f, 0.26f), Plastic, 0.3f);
    k.cube(v(0, 1.30f, 0.50f), v(2.0f, 0.12f, 0.70f), Carpet, 0.06f);   // firewall
    k.pillow(v(0, 0.25f, 0.34f), v(0.40f, 2.0f, 0.36f), Carpet, 0.4f);   // transmission tunnel
    // ---- dashboard: soft-touch top pad swept across the cabin, lower fascia with the centre stack pushed out
    k.loft({{1.40f, 1.47f}, {1.22f, 1.60f}, {1.02f, 1.64f}, {0.86f, 1.60f}, {0.76f, 1.50f}, {0.74f, 1.44f}}, -1.02f, 1.02f, Plastic,
           [&](float X, vec2 q, float t) { (void)t; return vec2(q.x + 0.18f * lf(X), q.y - 0.05f * lf(X)); }, vec3(-0.3f, 1, 0));
    k.loft({{0.74f, 1.44f}, {0.73f, 1.30f}, {0.77f, 1.12f}, {0.88f, 0.94f}, {1.04f, 0.76f}, {1.22f, 0.56f}, {1.32f, 0.36f}}, -1.02f, 1.02f, SoftPanel,
           [&](float X, vec2 q, float t) {
               float stack = win(X, 0.0f, 0.42f) * std::sin(PI * clampf((t - 0.05f) / 0.9f, 0.0f, 1.0f));
               float knee = win(X, -0.58f, 0.35f) * std::sin(PI * clampf((t - 0.3f) / 0.7f, 0.0f, 1.0f));
               return vec2(q.x - 0.13f * stack + 0.07f * knee + 0.18f * lf(X), q.y);
           }, vec3(-1, 0.2f, 0));
    // brushed trim strip across the dash and the passenger side
    k.loft({{0.735f, 1.29f}, {0.73f, 1.255f}}, 0.30f, 1.0f, Metal, [&](float X, vec2 q, float) { return vec2(q.x - 0.012f + 0.18f * lf(X), q.y); }, vec3(-1, 0, 0), 24);
    // ---- instrument pod: hood over a textured cluster (dials, needles, trip display)
    k.pillow(v(-0.58f, 0.80f, 1.665f), v(0.70f, 0.30f, 0.08f), Plastic, 0.3f);
    k.pillow(v(-0.58f, 0.765f, 1.49f), v(0.62f, 0.05f, 0.27f), Plastic, 0.25f);
    k.panel(v(-0.58f, 0.735f, 1.49f), 0.54f, 0.21f, 0.18f, Gauges);
    // ---- infotainment: glossy bezel and a map / media screen
    k.pillow(v(0.0f, 0.62f, 1.36f), v(0.50f, 0.05f, 0.30f), Glass, 0.2f);
    k.panel(v(0.0f, 0.593f, 1.36f), 0.44f, 0.245f, 0.12f, Display);
    // ---- air vents: bezel, dark throat, slats
    for (float x : {-0.86f, -0.31f, 0.31f, 0.86f}) {
        float y = (std::fabs(x) < 0.5f ? 0.64f : 0.72f) + 0.18f * lf(x);
        k.pillow(v(x, y, 1.20f), v(0.20f, 0.05f, 0.10f), Metal, 0.3f);
        k.pillow(v(x, y - 0.012f, 1.20f), v(0.17f, 0.04f, 0.075f), Rubber, 0.3f);
        for (int j = 0; j < 4; j++) k.cube(v(x, y - 0.03f, 1.172f + j * 0.019f), v(0.16f, 0.012f, 0.006f), Plastic, 0.003f);
    }
    // ---- climate panel and switches on the centre stack
    k.pillow(v(0, 0.625f, 1.07f), v(0.44f, 0.03f, 0.13f), Glass, 0.25f);
    for (float x : {-0.15f, 0.15f}) {
        k.cyl(v(x, 0.60f, 1.07f), 0.042f, 0.035f, Chrome, true);
        k.cyl(v(x, 0.578f, 1.07f), 0.034f, 0.01f, Plastic, true);
    }
    for (int i = 0; i < 4; i++) k.cube(v(-0.06f + i * 0.04f, 0.607f, 1.07f), v(0.03f, 0.012f, 0.02f), i == 1 ? Screen : Metal, 0.004f);
    k.cube(v(0.0f, 0.62f, 0.98f), v(0.05f, 0.03f, 0.03f), Red, 0.01f);   // hazard switch
    // ---- steering column (static) and the wheel (its own mesh: it turns with the steering)
    k.cyl(v(-0.60f, 0.45f, 1.30f), 0.075f, 0.40f, Plastic, true);
    k.pillow(v(-0.60f, 0.58f, 1.24f), v(0.20f, 0.24f, 0.20f), Plastic, 0.35f);
    for (float sd : {-1.0f, 1.0f}) k.cube(v(-0.60f + sd * 0.15f, 0.42f, 1.30f), v(0.12f, 0.03f, 0.025f), Plastic, 0.01f);   // stalks
    k.out = k.wheel;
    k.torus(v(-0.60f, 0.25f, 1.37f), 0.27f, 0.045f, Rubber);   // black hide rim, whatever the seats
    k.pillow(v(-0.60f, 0.235f, 1.37f), v(0.22f, 0.10f, 0.18f), Plastic, 0.55f);   // airbag pad
    k.pillow(v(-0.60f, 0.21f, 1.37f), v(0.07f, 0.02f, 0.035f), Chrome, 0.4f);     // badge plate (no brand)
    for (float sd : {-1.0f, 1.0f}) {
        k.pillow(v(-0.60f + sd * 0.17f, 0.25f, 1.35f), v(0.16f, 0.045f, 0.075f), Plastic, 0.45f);
        for (float z : {1.335f, 1.37f}) k.cube(v(-0.60f + sd * 0.17f, 0.226f, z), v(0.04f, 0.012f, 0.022f), Metal, 0.006f);
    }
    k.pillow(v(-0.60f, 0.25f, 1.21f), v(0.07f, 0.045f, 0.18f), Plastic, 0.45f);
    k.out = k.b;
    // ---- centre console with armrest, gear selector, cup holders, charging pad
    k.pillow(v(0, 0.02f, 0.62f), v(0.42f, 1.10f, 0.30f), SoftPanel, 0.3f);
    k.pillow(v(0, -0.38f, 0.80f), v(0.36f, 0.46f, 0.08f), Leather, 0.4f, 0.08f);
    k.pillow(v(0, 0.32f, 0.78f), v(0.26f, 0.30f, 0.025f), Glass, 0.25f);
    k.cube(v(0, 0.33f, 0.80f), v(0.05f, 0.14f, 0.02f), Chrome, 0.01f);
    k.cyl(v(0, 0.33f, 0.86f), 0.02f, 0.10f, Chrome, false);
    k.pillow(v(0, 0.33f, 0.93f), v(0.08f, 0.10f, 0.08f), Leather, 0.6f);
    for (float x : {-0.09f, 0.09f}) {
        k.cyl(v(x, 0.05f, 0.775f), 0.065f, 0.02f, Metal, false);
        k.cyl(v(x, 0.05f, 0.78f), 0.052f, 0.012f, Rubber, false);
    }
    k.pillow(v(0, 0.56f, 0.775f), v(0.28f, 0.18f, 0.02f), Rubber, 0.3f);
    // ---- bucket seats: padded cushion and backrest (reclined), side bolsters, perforated inserts, headrest on posts
    for (float sd : {-1.0f, 1.0f}) {
        float x = sd * 0.53f;
        const float rk = 0.24f;
        k.pillow(v(x, -0.70f, 0.50f), v(0.60f, 0.80f, 0.20f), Leather, 0.35f, 0.05f);
        k.pillow(v(x, -0.68f, 0.605f), v(0.34f, 0.62f, 0.05f), SoftPanel, 0.35f);
        for (float dx : {-0.27f, 0.27f}) k.pillow(v(x + dx, -0.72f, 0.62f), v(0.13f, 0.74f, 0.15f), Leather, 0.55f);
        k.tiltX = rk;
        k.pillow(v(x, -1.08f, 1.04f), v(0.60f, 0.18f, 0.86f), Leather, 0.35f, 0.05f);
        k.pillow(v(x, -0.995f, 1.02f), v(0.34f, 0.05f, 0.62f), SoftPanel, 0.35f);
        for (float dx : {-0.27f, 0.27f}) k.pillow(v(x + dx, -1.0f, 0.98f), v(0.14f, 0.20f, 0.74f), Leather, 0.55f);
        k.tiltX = 0.12f;
        k.pillow(v(x, -1.19f, 1.66f), v(0.36f, 0.13f, 0.24f), Leather, 0.5f, 0.06f);
        k.tiltX = 0;
        for (float dx : {-0.09f, 0.09f}) k.cyl(v(x + dx, -1.17f, 1.52f), 0.012f, 0.10f, Chrome, false, 10);
        k.pillow(v(x - sd * 0.33f, -0.62f, 0.52f), v(0.05f, 0.10f, 0.07f), Plastic, 0.4f);   // seat-belt buckle
    }
    // ---- door cards: the driver's goes on the door (it swings with it), the passenger's stays in the cabin
    for (float sd : {-1.0f, 1.0f}) {
        if (sd < 0) k.out = k.door;
        float x = sd * 1.0f;
        k.pillow(v(x, -0.40f, 0.95f), v(0.12f, 1.75f, 0.70f), SoftPanel, 0.3f);
        k.pillow(v(x - sd * 0.04f, -0.40f, 1.22f), v(0.08f, 1.70f, 0.14f), Leather, 0.4f, 0.05f);
        k.pillow(v(x - sd * 0.07f, -0.52f, 0.92f), v(0.12f, 0.70f, 0.08f), Leather, 0.45f, 0.05f);
        k.pillow(v(x - sd * 0.05f, 0.10f, 0.72f), v(0.04f, 0.42f, 0.22f), Rubber, 0.5f);   // speaker grille
        k.cube(v(x - sd * 0.075f, 0.08f, 1.12f), v(0.035f, 0.18f, 0.05f), Chrome, 0.015f);   // handle
        k.cube(v(x - sd * 0.06f, -0.38f, 1.11f), v(0.02f, 0.9f, 0.025f), Metal, 0.008f);
        for (int i = 0; i < 4; i++) k.cube(v(x - sd * 0.11f, -0.70f + i * 0.08f, 0.965f), v(0.035f, 0.05f, 0.016f), Plastic, 0.006f);
        k.out = k.b;
    }
    // ---- pedals
    for (float x : {-0.80f, -0.58f, -0.40f}) {
        bool acc = x > -0.45f;
        k.cyl(v(x, 0.98f, 0.70f), 0.012f, 0.26f, Metal, false, 8);
        k.pillow(v(x, 0.92f, 0.48f), v(acc ? 0.08f : 0.12f, 0.03f, acc ? 0.24f : 0.10f), Rubber, 0.35f);
    }
    // ---- mirror, overhead console, headliner, sun visors
    k.cube(v(0, 1.30f, 1.86f), v(0.03f, 0.10f, 0.03f), Plastic, 0.01f);
    k.pillow(v(0, 1.22f, 1.80f), v(0.40f, 0.05f, 0.10f), Plastic, 0.4f);
    k.panel(v(0, 1.20f, 1.80f), 0.36f, 0.075f, 0.0f, Glass);
    k.pillow(v(0, 0.85f, 1.92f), v(0.36f, 0.34f, 0.07f), SoftPanel, 0.35f);
    for (float x : {-0.08f, 0.08f}) k.pillow(v(x, 0.82f, 1.885f), v(0.07f, 0.08f, 0.012f), Screen, 0.4f);
    for (float sd : {-1.0f, 1.0f}) k.pillow(v(sd * 0.52f, 1.08f, 1.90f), v(0.62f, 0.26f, 0.03f), Liner, 0.35f);
    k.pillow(v(0, -0.1f, 1.985f), v(1.95f, 2.4f, 0.04f), Liner, 0.3f);

    if (fit.x1 - fit.x0 > kitLen + 0.55f) {
        // rear bench (padded cushion and reclined backrest across the car) and its footwell
        auto kY = [&](float x) { return (x - (k.f.x0 + k.f.x1) * 0.5f) / k.sx + k.ymid; };
        auto kZ = [&](float y) { return (y - k.f.floorY) / k.sy + 0.10f; };
        float rx = k.f.x0 - 0.2f, w = 2.0f * fit.halfW * 0.9f / k.sz;
        float cy = fit.floorY + 0.36f * (fit.roofY - fit.floorY);
        float bx = std::max(fit.x0 + 0.1f, rx - 0.42f);
        k.pillow(v(0, kY(rx - 0.05f), kZ(cy)), v(w, 0.55f / k.sx, 0.16f / k.sy), Leather, 0.35f, 0.04f);
        for (float sd : {-0.5f, 0.5f}) k.pillow(v(sd * w * 0.5f, kY(rx - 0.05f), kZ(cy) + 0.05f), v(w * 0.46f, 0.50f / k.sx, 0.05f / k.sy), SoftPanel, 0.35f);
        k.tiltX = 0.3f;
        k.pillow(v(0, kY(bx), kZ(cy + 0.32f)), v(w, 0.14f / k.sx, 0.62f / k.sy), Leather, 0.35f, 0.04f);
        k.tiltX = 0;
        k.cube(v(0, kY((fit.x0 + k.f.x0) * 0.5f), 0.16f), v(2.04f, (k.f.x0 - fit.x0) / k.sx, 0.08f), Carpet, 0.04f);
    }
    // materials: dark leather with grain, soft-touch plastics, brushed metal, satin chrome, gloss black, carpet
    auto setM = [&](Mat m, vec3 c, float metal, float rough) { mats[m] = Material(); mats[m].tint = c; mats[m].metallic = metal; mats[m].roughness = rough; mats[m].twoSided = true; };
    // each car its own trim: seat hide, inserts, trim inlay, stitching and headliner (by the car's style index)
    struct Trim { vec3 leather, soft, plastic, metal; float metalM, metalR; vec3 stitch, liner, carpet; };
    static const Trim trims[6] = {
        {{0.030f, 0.026f, 0.024f}, {0.045f, 0.043f, 0.042f}, {0.020f, 0.021f, 0.023f}, {0.30f, 0.30f, 0.31f}, 0.85f, 0.38f, {0.35f, 0.33f, 0.30f}, {0.20f, 0.19f, 0.175f}, {0.022f, 0.022f, 0.024f}},   // black, aluminium
        {{0.24f, 0.11f, 0.045f}, {0.30f, 0.17f, 0.08f}, {0.030f, 0.022f, 0.018f}, {0.16f, 0.075f, 0.03f}, 0.0f, 0.30f, {0.60f, 0.52f, 0.40f}, {0.42f, 0.38f, 0.32f}, {0.05f, 0.035f, 0.025f}},   // cognac, walnut
        {{0.085f, 0.085f, 0.088f}, {0.11f, 0.11f, 0.115f}, {0.035f, 0.036f, 0.038f}, {0.07f, 0.07f, 0.075f}, 0.0f, 0.55f, {0.12f, 0.12f, 0.12f}, {0.30f, 0.30f, 0.29f}, {0.04f, 0.04f, 0.042f}},    // grey cloth, plain
        {{0.30f, 0.025f, 0.02f}, {0.022f, 0.020f, 0.020f}, {0.014f, 0.014f, 0.015f}, {0.035f, 0.035f, 0.038f}, 0.2f, 0.25f, {0.55f, 0.05f, 0.04f}, {0.03f, 0.03f, 0.032f}, {0.015f, 0.015f, 0.016f}}, // red sport, carbon
        {{0.62f, 0.57f, 0.48f}, {0.50f, 0.46f, 0.40f}, {0.012f, 0.012f, 0.013f}, {0.55f, 0.56f, 0.58f}, 1.0f, 0.12f, {0.30f, 0.27f, 0.22f}, {0.55f, 0.52f, 0.47f}, {0.10f, 0.09f, 0.08f}},    // cream, piano black + chrome
        {{0.025f, 0.04f, 0.10f}, {0.06f, 0.065f, 0.08f}, {0.020f, 0.022f, 0.028f}, {0.40f, 0.41f, 0.43f}, 0.9f, 0.30f, {0.45f, 0.47f, 0.52f}, {0.24f, 0.24f, 0.25f}, {0.02f, 0.025f, 0.04f}},     // navy, brushed steel
    };
    const Trim& T = trims[((fit.style % 6) + 6) % 6];
    setM(Leather, T.leather, 0.0f, fit.style % 6 == 2 ? 0.9f : 0.55f);
    setM(SoftPanel, T.soft, 0.0f, 0.78f);
    setM(Plastic, T.plastic, 0.0f, fit.style % 6 == 4 ? 0.12f : 0.66f);
    setM(Metal, T.metal, T.metalM, T.metalR);
    setM(Chrome, {0.55f, 0.56f, 0.58f}, 1.0f, 0.16f);
    setM(Glass, {0.004f, 0.005f, 0.006f}, 0.0f, 0.06f);
    mats[Glass].specular = 0.9f;
    setM(Screen, {0.02f, 0.10f, 0.14f}, 0.0f, 0.2f);
    mats[Screen].emissive = TextureCache::solid(70, 150, 200);
    mats[Screen].emission = 0.5f;
    setM(Red, {0.45f, 0.02f, 0.02f}, 0.0f, 0.35f);
    setM(Rubber, {0.012f, 0.012f, 0.013f}, 0.0f, 0.62f);   // wheel rim hide and pedal pads
    setM(Stitch, T.stitch, 0.0f, 0.7f);
    setM(Liner, T.liner, 0.0f, 0.95f);
    setM(Carpet, T.carpet, 0.0f, 1.0f);
    setM(Gauges, {0.01f, 0.01f, 0.01f}, 0.0f, 0.15f);
    setM(Display, {0.01f, 0.01f, 0.01f}, 0.0f, 0.12f);
    Texture* grain = leatherGrain();
    for (Mat m : {Leather, SoftPanel, Carpet, Liner, Rubber}) { mats[m].normal = grain; mats[m].normalScale = m == Leather ? 0.3f : 0.18f; mats[m].uvScale = vec2(m == Carpet ? 8.0f : 5.0f, m == Carpet ? 8.0f : 5.0f); }
    dials.clear();
    if (k.gSet) {
        // texture point (u, v) on the panel: u from -right to +right, v from +up to -up; dials at u 250/1024 and 774/1024
        float rn = length(k.gR), un = length(k.gU);
        for (int d = 0; d < 2; d++) {
            float u = (d ? 774.0f : 250.0f) / 1024.0f;
            Dial dl;
            dl.c = k.gC + k.gR * (2.0f * u - 1.0f) - k.gU * 0.125f + k.gN * 0.004f;
            dl.right = k.gR * (1.0f / rn);
            dl.up = k.gU * (1.0f / un);
            dl.n = k.gN;
            dl.r = 150.0f / 1024.0f * 2.0f * rn;
            dl.kind = d;
            dl.maxV = d ? 8000.0f : 260.0f;
            dials.push_back(dl);
        }
    }
    mats[Gauges].albedo = mats[Gauges].emissive = gaugeTexture();
    mats[Gauges].tint = vec3(0.08f, 0.08f, 0.08f);
    mats[Gauges].emission = 1.1f;
    mats[Display].albedo = mats[Display].emissive = displayTexture();
    mats[Display].tint = vec3(0.06f, 0.06f, 0.06f);
    mats[Display].emission = 0.9f;

    auto upload = [&](MeshBuilder* src, Mesh& dst) {
        std::vector<Vertex> vv;
        std::vector<uint32_t> ii;
        for (int m = 0; m < COUNT; m++) {
            MeshBuilder& mb = src[m];
            if (mb.idx.empty()) continue;
            uint32_t off = uint32_t(vv.size()), start = uint32_t(ii.size());
            vv.insert(vv.end(), mb.v.begin(), mb.v.end());
            for (uint32_t x : mb.idx) ii.push_back(off + x);
            dst.subs.push_back({start, uint32_t(mb.idx.size()), m});
        }
        auto subs = dst.subs;
        dst.upload(vv, ii);
        dst.subs = subs;
    };
    upload(k.b, mesh);
    upload(k.door, doorMesh);
    upload(k.wheel, wheelMesh);
    driverHip = k.P(-0.53f, -0.62f, 0.64f);   // a driver sits close enough to hold the wheel with bent arms
    eye = k.P(-0.55f, -0.62f, 1.82f);   // eyes over the rim: the road shows above the wheel
    wheelCentre = k.P(-0.60f, 0.25f, 1.37f);
    roofLine = fit.roofY + 0.05f;
    wheelRadius = 0.27f * (k.sy + k.sz) * 0.5f;
    built = true;
}

}  // namespace nl
