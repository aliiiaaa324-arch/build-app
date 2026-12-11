// The Statue of Liberty (public-domain 1886 monument), modelled in code from its published dimensions:
// heel to top of head 33.9 m, heel to torch 46 m, head 5.26 m chin to cranium, 3.05 m ear to ear, nose 1.48 m,
// raised right arm 12.8 m, tablet 7.19 x 4.14 x 0.61 m; granite pedestal 27 m on an 11-point star fort.
// The figure: a stola falling to the feet in deep vertical folds, the palla cloak over the left shoulder wrapped
// diagonally across the front to the right hip, the belt under the bust, the raised right arm with the sleeve
// slipping down to the shoulder, the hand closed round the torch, the left arm cradling the tablet (JULY IV
// MDCCLXXVI), the sculpted classical face, wavy hair gathered at the nape, the crown with 25 windows and seven
// rays, the gold-leaf flame over a balcony, the left foot forward and the right heel lifted mid-stride over a broken
// shackle and chain. Faces +z.
#include "liberty.h"
#include <cmath>

namespace nl {

namespace {

float g(float a, float s) { return std::exp(-(a / s) * (a / s)); }

void tube(MeshBuilder& mb, vec3 a, vec3 b, float r0, float r1, int seg = 16) {
    vec3 ax = normalize(b - a);
    vec3 t = normalize(cross(ax, std::fabs(ax.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0)));
    vec3 u = cross(ax, t);
    uint32_t base = uint32_t(mb.v.size());
    for (int i = 0; i <= seg; i++) {
        float an = TAU * i / seg;
        vec3 d = t * std::cos(an) + u * std::sin(an);
        mb.add(a + d * r0, d, vec2());
        mb.add(b + d * r1, d, vec2());
    }
    for (int i = 0; i < seg; i++) {
        uint32_t k = base + uint32_t(i) * 2;
        vec3 d = mb.v[k].n;
        mb.tri(k, k + 2, k + 1, d);
        mb.tri(k + 1, k + 2, k + 3, d);
    }
}

void ellipsoid(MeshBuilder& mb, vec3 c, vec3 r, int la = 14, int lo = 24) {
    uint32_t base = uint32_t(mb.v.size());
    for (int y = 0; y <= la; y++)
        for (int x = 0; x <= lo; x++) {
            float th = PI * y / la, ph = TAU * x / lo;
            vec3 n(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
            mb.add(c + vec3(n.x * r.x, n.y * r.y, n.z * r.z), n, vec2());
        }
    for (int y = 0; y < la; y++)
        for (int x = 0; x < lo; x++) {
            uint32_t a = base + uint32_t(y * (lo + 1) + x), b = a + 1, c2 = a + uint32_t(lo + 1), d = c2 + 1;
            vec3 n = mb.v[a].n;
            mb.tri(a, c2, b, n);
            mb.tri(b, c2, d, n);
        }
}

/// a smooth limb along a polyline (shoulder, elbow, wrist) with radii per point (Catmull-Rom spine)
void limb(MeshBuilder& mb, const std::vector<vec3>& pts, const std::vector<float>& rad, int seg = 20, int steps = 10) {
    std::vector<vec3> P;
    std::vector<float> R;
    for (size_t i = 0; i + 1 < pts.size(); i++)
        for (int s = 0; s < steps; s++) {
            float t = float(s) / steps;
            vec3 p0 = pts[i == 0 ? 0 : i - 1], p1 = pts[i], p2 = pts[i + 1], p3 = pts[std::min(i + 2, pts.size() - 1)];
            float t2 = t * t, t3 = t2 * t;
            P.push_back((p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f);
            R.push_back(lerpf(rad[i], rad[i + 1], t * t * (3 - 2 * t)));
        }
    P.push_back(pts.back());
    R.push_back(rad.back());
    uint32_t base = uint32_t(mb.v.size());
    vec3 prevT = normalize(cross(normalize(P[1] - P[0]), vec3(0, 0, 1)));
    for (size_t i = 0; i < P.size(); i++) {
        vec3 ax = normalize(P[std::min(i + 1, P.size() - 1)] - P[i > 0 ? i - 1 : 0]);
        vec3 t = normalize(prevT - ax * dot(prevT, ax));
        prevT = t;
        vec3 u = cross(ax, t);
        for (int k = 0; k <= seg; k++) {
            float an = TAU * k / seg;
            vec3 d = t * std::cos(an) + u * std::sin(an);
            mb.add(P[i] + d * R[i], d, vec2());
        }
    }
    for (size_t i = 0; i + 1 < P.size(); i++)
        for (int k = 0; k < seg; k++) {
            uint32_t a = base + uint32_t(i * (seg + 1) + k), b = a + 1, c = a + uint32_t(seg + 1), d = c + 1;
            vec3 n = mb.v[a].n;
            mb.tri(a, b, c, n);
            mb.tri(b, d, c, n);
        }
    ellipsoid(mb, P.front(), vec3(R.front(), R.front(), R.front()), 8, 12);
    ellipsoid(mb, P.back(), vec3(R.back(), R.back(), R.back()), 8, 12);
}

/// a ring (chain link, railing, band) around `axis`
void ring(MeshBuilder& mb, vec3 c, vec3 axis, float R, float r, int na = 24, int nb = 8) {
    axis = normalize(axis);
    vec3 t = normalize(cross(axis, std::fabs(axis.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0))), u = cross(axis, t);
    uint32_t base = uint32_t(mb.v.size());
    for (int i = 0; i <= na; i++)
        for (int j = 0; j <= nb; j++) {
            float a = TAU * i / na, b = TAU * j / nb;
            vec3 rr = t * std::cos(a) + u * std::sin(a);
            vec3 n = rr * std::cos(b) + axis * std::sin(b);
            mb.add(c + rr * R + n * r, n, vec2());
        }
    for (int i = 0; i < na; i++)
        for (int j = 0; j < nb; j++) {
            uint32_t a = base + uint32_t(i * (nb + 1) + j), b = a + 1, cc = a + uint32_t(nb + 1), d = cc + 1;
            vec3 n = mb.v[a].n;
            mb.tri(a, cc, b, n);
            mb.tri(b, cc, d, n);
        }
}

/// tapered four-sided spike with a raised centre ridge (crown ray)
void spike(MeshBuilder& mb, vec3 root, vec3 dir, vec3 side, float len, float w, float h) {
    dir = normalize(dir);
    side = normalize(side - dir * dot(side, dir));
    vec3 up = cross(side, dir);
    vec3 tip = root + dir * len;
    vec3 c[4] = {root + side * w, root + up * h, root - side * w, root - up * h};
    for (int i = 0; i < 4; i++) {
        vec3 a = c[i], b = c[(i + 1) % 4];
        vec3 n = normalize(cross(b - a, tip - a));
        if (dot(n, (a + b) * 0.5f - root) < 0) n = n * -1.0f;
        uint32_t i0 = mb.add(a, n, vec2()), i1 = mb.add(b, n, vec2()), i2 = mb.add(tip, n, vec2());
        mb.tri(i0, i1, i2, n);
    }
}

/// classical face on an ellipsoid head (front +z), with hair waves at the sides
void sculptHead(MeshBuilder& b, vec3 c, vec3 r) {
    const int NU = 90, NV = 120;
    uint32_t base = uint32_t(b.v.size());
    for (int i = 0; i <= NU; i++)
        for (int j = 0; j <= NV; j++) {
            float phi = PI * float(i) / NU, th = TAU * float(j) / NV;
            vec3 d(std::sin(phi) * std::sin(th), std::cos(phi), std::sin(phi) * std::cos(th));
            float x = d.x, y = d.y;
            float front = smoothstep(0.2f, 0.7f, d.z);
            float disp = 0;
            disp += 0.07f * g(y - 0.3f, 0.06f) * g(x, 0.5f);                                       // brow ridge
            disp -= 0.14f * g(y - 0.15f, 0.075f) * (g(x - 0.33f, 0.12f) + g(x + 0.33f, 0.12f));      // eye sockets
            disp += 0.06f * g(y - 0.14f, 0.04f) * (g(x - 0.33f, 0.075f) + g(x + 0.33f, 0.075f));     // eyeballs
            disp += 0.025f * g(y - 0.19f, 0.015f) * (g(x - 0.33f, 0.09f) + g(x + 0.33f, 0.09f));     // upper lids
            float nose = clampf((0.28f - y) / 0.48f, 0.0f, 1.0f);                                   // straight Greek nose
            disp += 0.27f * nose * g(x, 0.055f + 0.075f * nose) * (y > -0.21f ? 1.0f : g(y + 0.21f, 0.025f));
            disp += 0.06f * g(y + 0.19f, 0.04f) * (g(x - 0.085f, 0.05f) + g(x + 0.085f, 0.05f));     // nostril wings
            disp += 0.02f * g(y + 0.28f, 0.03f) * g(x, 0.035f);                                      // philtrum
            disp += 0.06f * g(y + 0.34f, 0.03f) * g(x, 0.19f);                                       // upper lip
            disp -= 0.045f * g(y + 0.39f, 0.012f) * g(x, 0.2f);                                      // mouth line
            disp += 0.07f * g(y + 0.44f, 0.035f) * g(x, 0.15f);                                      // lower lip
            disp -= 0.04f * g(y + 0.52f, 0.028f) * g(x, 0.2f);                                       // groove under the lip
            disp += 0.11f * g(y + 0.66f, 0.08f) * g(x, 0.22f);                                       // strong chin
            disp += 0.06f * g(y + 0.02f, 0.13f) * (g(x - 0.53f, 0.13f) + g(x + 0.53f, 0.13f));       // cheekbones
            disp -= 0.03f * g(y + 0.2f, 0.12f) * (g(x - 0.55f, 0.1f) + g(x + 0.55f, 0.1f));         // under the cheekbones
            disp *= front;
            float jaw = 1.0f - 0.26f * smoothstep(-0.25f, -0.9f, y) * smoothstep(-0.2f, 0.6f, d.z);
            // hair: waves over the sides and back, swept back from a centre parting
            float hairK = (1.0f - front) * smoothstep(-0.5f, 0.1f, y);
            float hair = hairK * (0.07f + 0.05f * std::sin(th * 16.0f + y * 10.0f) * std::sin(y * 6.0f + th * 3.0f));
            vec3 p = c + vec3(d.x * r.x * jaw, d.y * r.y, d.z * r.z) * (1.0f + disp + hair);
            b.add(p, d, vec2());
        }
    for (int i = 0; i < NU; i++)
        for (int j = 0; j < NV; j++) {
            uint32_t a = base + uint32_t(i * (NV + 1) + j), bb = a + 1, cc = a + uint32_t(NV + 1), dd = cc + 1;
            vec3 n = b.v[a].n;
            b.tri(a, cc, bb, n);
            b.tri(bb, cc, dd, n);
        }
}

/// surface of revolution around the figure's vertical axis with a radius function r(angle, height), elliptical
/// in plan (depth / width = `depth`), between heights h0(angle) and h1(angle)
template <class R, class H0, class H1>
void drape(MeshBuilder& mb, vec3 C, R radius, H0 h0, H1 h1, float depth, int rings, int seg, float forward) {
    uint32_t base = uint32_t(mb.v.size());
    for (int i = 0; i <= rings; i++)
        for (int k = 0; k <= seg; k++) {
            float an = TAU * k / seg - PI;   // 0 = front (+z), +pi/2 = her left (+x)
            float s = float(i) / rings;
            float hh = lerpf(h0(an), h1(an), s);
            float r = radius(an, hh, s);
            vec3 d(std::sin(an), 0, std::cos(an));
            vec3 p = C + vec3(d.x * r, hh, d.z * r * depth);
            if (hh < 22.0f) p.z += (1.0f - hh / 22.0f) * forward;   // the robe falls forward over the stepping leg
            mb.add(p, d, vec2());
        }
    for (int i = 0; i < rings; i++)
        for (int k = 0; k < seg; k++) {
            uint32_t a = base + uint32_t(i * (seg + 1) + k), b = a + 1, c = a + uint32_t(seg + 1), d = c + 1;
            vec3 n = mb.v[a].n;
            mb.tri(a, b, c, n);
            mb.tri(b, d, c, n);
        }
}

}  // namespace

void buildLibertyFigure(vec3 C, MeshBuilder& copper, MeshBuilder& flame, MeshBuilder& dark) {
    // ---- stola: body profile (half width, metres) from the hem to the neck
    static const float prof[][2] = {{0, 5.3f}, {1.2f, 5.0f}, {4, 4.5f}, {8, 4.1f}, {12, 4.05f}, {16, 3.75f}, {19.3f, 3.55f},
                                    {21.5f, 3.95f}, {24, 3.9f}, {25.4f, 3.3f}, {26.4f, 2.1f}, {27.2f, 1.35f}, {28.6f, 1.2f}};
    const int nP = int(sizeof prof / sizeof prof[0]);
    auto body = [&](float hh) {
        for (int i = 0; i + 1 < nP; i++)
            if (hh <= prof[i + 1][0]) { float k = (hh - prof[i][0]) / (prof[i + 1][0] - prof[i][0]); k = k * k * (3 - 2 * k); return lerpf(prof[i][1], prof[i + 1][1], k); }
        return prof[nP - 1][1];
    };
    auto pleat = [&](float an, float hh) {
        if (hh > 24.5f) return 0.0f;
        float sway = 0.5f * std::sin(hh * 0.23f) + 0.25f * std::sin(hh * 0.61f + 1.3f);
        float f = 0.34f * std::sin(an * 12.0f + sway) + 0.16f * std::sin(an * 25.0f + hh * 0.4f) + 0.08f * std::sin(an * 5.0f - hh * 0.15f);
        f = f > 0 ? f : f * 1.5f;                                  // round ridges, sharp valleys
        float lower = 1.0f - smoothstep(3.0f, 22.0f, hh) * 0.7f;
        float bust = hh > 19.0f ? 0.35f : 1.0f;                    // fine gathers above the belt
        // the left knee pushes the cloth forward (left leg steps forward)
        float knee = 0.5f * g(hh - 9.0f, 3.5f) * g(an - 0.45f, 0.5f);
        return f * lower * bust * std::min(hh, 1.0f) + knee;
    };
    drape(copper, C, [&](float an, float hh, float) { return body(hh) + pleat(an, hh); },
          [](float) { return 0.0f; }, [](float) { return 28.6f; }, 0.74f, 96, 144, 0.7f);
    // belt under the bust (visible on her right where the palla leaves the front open)
    {
        const int seg = 96;
        uint32_t base = uint32_t(copper.v.size());
        for (int i = 0; i <= 1; i++)
            for (int k = 0; k <= seg; k++) {
                float an = TAU * k / seg - PI, hh = 19.1f + 0.6f * i;
                float r = body(hh) + 0.2f;
                vec3 d(std::sin(an), 0, std::cos(an));
                copper.add(C + vec3(d.x * r, hh, d.z * r * 0.74f + (1.0f - hh / 22.0f) * 0.7f), d, vec2());
            }
        for (int k = 0; k < seg; k++) {
            uint32_t a = base + uint32_t(k), b = a + 1, c = a + uint32_t(seg + 1), d = c + 1;
            vec3 n = copper.v[a].n;
            copper.tri(a, b, c, n);
            copper.tri(b, d, c, n);
        }
    }
    // ---- palla: over the left shoulder, across the front diagonally down to the right hip, around the back,
    // hanging lower on her left; sagging swag folds across the chest, a heavy rolled edge
    auto upper = [](float an) {
        if (an > 1.3f) return 25.5f;
        if (an >= -1.3f) return lerpf(15.0f, 25.5f, (an + 1.3f) / 2.6f);
        return lerpf(15.0f, 25.2f, clampf((-1.3f - an) / 0.8f, 0.0f, 1.0f));
    };
    auto lower = [](float an) { return 10.2f - 2.6f * std::sin(an + 0.3f); };
    drape(copper, C,
          [&](float an, float hh, float s) {
              float lo = lower(an), up = upper(an);
              float swag = 0.3f * std::sin(hh * 1.1f + an * 2.2f) * (1.0f - s) + 0.14f * std::sin(an * 10.0f + hh * 0.35f) + 0.12f * std::sin(an * 17.0f - hh * 0.2f);
              float edge = 0.45f * g(hh - lo, 0.45f) + 0.55f * g(hh - up, 0.6f) * (an < 1.3f ? 1.0f : 0.0f);   // rolled edges
              return body(hh) + 0.4f + swag + edge;
          },
          lower, upper, 0.76f, 48, 144, 0.7f);
    // brooch / clasp on the left shoulder
    ellipsoid(copper, C + vec3(2.6f, 25.2f, 1.6f), vec3(0.45f, 0.45f, 0.3f), 8, 12);

    // ---- neck and head with hair and crown
    vec3 headC = C + vec3(0, 30.6f, 0.45f);
    limb(copper, {C + vec3(0, 26.0f, 0.2f), C + vec3(0, 27.6f, 0.35f), headC - vec3(0, 1.6f, 0.2f)}, {1.5f, 1.25f, 1.15f}, 24, 6);
    sculptHead(copper, headC, vec3(1.52f, 2.63f, 1.85f));
    // hair: locks from the temples down behind the ears to a gathered bun at the nape
    for (float sd : {-1.0f, 1.0f})
        for (int i = 0; i < 4; i++) {
            float o = float(i) * 0.28f;
            vec3 a = headC + vec3(sd * (1.35f - o * 0.2f), 0.9f - o, 0.4f - o), b = headC + vec3(sd * 1.5f, -0.6f - o * 0.5f, -0.7f), c = headC + vec3(sd * 0.6f, -1.3f, -1.5f);
            limb(copper, {a, b, c}, {0.32f, 0.36f, 0.3f}, 10, 6);
        }
    ellipsoid(copper, headC + vec3(0, -0.9f, -1.6f), vec3(1.15f, 0.95f, 0.85f), 12, 18);
    // crown: diadem band, 25 windows, seven tapered rays fanning up and out
    {
        vec3 cc = headC + vec3(0, 1.55f, -0.15f);
        drape(copper, cc, [](float an, float, float) { return 1.75f + 0.05f * std::cos(an); }, [](float) { return 0.0f; }, [](float) { return 0.75f; }, 1.08f, 2, 64, 0.0f);
        drape(copper, cc + vec3(0, 0.75f, 0), [](float, float hh, float) { return 1.85f - hh * 0.5f; }, [](float) { return 0.0f; }, [](float) { return 0.5f; }, 1.08f, 2, 64, 0.0f);
        for (int i = 0; i < 25; i++) {
            float an = -1.25f + 2.5f * i / 24.0f;
            vec3 d(std::sin(an), 0, std::cos(an) * 1.08f);
            vec3 p = cc + vec3(0, 0.38f, 0) + d * 1.78f;
            vec3 n = normalize(vec3(d.x, 0, d.z)), t(n.z, 0, -n.x);
            dark.box(p, t * 0.09f, vec3(0, 0.17f, 0), n * 0.05f);
        }
        for (int i = 0; i < 7; i++) {
            float an = -1.3f + 2.6f * i / 6.0f;
            vec3 out(std::sin(an), 0, std::cos(an));
            vec3 dir = normalize(out + vec3(0, 0.62f + 0.12f * (1.0f - std::fabs(an)), 0));
            vec3 root = cc + vec3(0, 1.0f, 0) + vec3(out.x * 1.6f, 0, out.z * 1.7f);
            spike(copper, root, dir, vec3(out.z, 0, -out.x), 3.0f, 0.36f, 0.22f);
        }
    }

    // ---- raised right arm (her right = -x): sleeve slipped to the shoulder, bare forearm, hand round the torch
    vec3 sh = C + vec3(-3.4f, 24.8f, 0.3f), el = C + vec3(-4.3f, 30.8f, -0.1f), wr = C + vec3(-4.9f, 36.2f, -0.2f);
    limb(copper, {sh, el, wr}, {1.45f, 1.05f, 0.72f}, 24, 10);
    // the sleeve: wide drapery bunched from the elbow down to the shoulder, folds hanging toward the ground
    {
        vec3 ax = normalize(el - sh);
        vec3 t = normalize(cross(ax, vec3(0, 0, 1))), u = cross(ax, t);
        const int rings = 18, seg = 40;
        uint32_t base = uint32_t(copper.v.size());
        for (int i = 0; i <= rings; i++) {
            float s = float(i) / rings;
            vec3 c = sh + (el - sh) * (s * 0.8f) - vec3(0, 0.4f, 0) * (1.0f - s);
            for (int k = 0; k <= seg; k++) {
                float an = TAU * k / seg;
                vec3 d = t * std::cos(an) + u * std::sin(an);
                float hang = std::max(0.0f, -dot(d, vec3(0, 1, 0)) + 0.2f);     // cloth sags below the arm
                float r = lerpf(2.1f, 1.35f, s) + 0.35f * std::sin(an * 7.0f + s * 3.0f) * (1.0f - s * 0.6f) + hang * 0.8f * (1.0f - s);
                copper.add(c + d * r, d, vec2());
            }
        }
        for (int i = 0; i < rings; i++)
            for (int k = 0; k < seg; k++) {
                uint32_t a = base + uint32_t(i * (seg + 1) + k), b = a + 1, c = a + uint32_t(seg + 1), d = c + 1;
                vec3 n = copper.v[a].n;
                copper.tri(a, b, c, n);
                copper.tri(b, d, c, n);
            }
    }
    vec3 hand = C + vec3(-5.05f, 37.3f, -0.15f);
    ellipsoid(copper, hand, vec3(0.85f, 1.15f, 0.75f), 12, 16);
    vec3 tb = hand + vec3(0, 0.2f, 0);   // torch handle axis passes through the fist
    for (int f = 0; f < 4; f++) {        // fingers wrapped round the handle
        float y = 0.85f - f * 0.42f;
        vec3 a = hand + vec3(0.55f, y, 0.25f), b = tb + vec3(0.1f, y - 0.05f, 0.75f), c = tb + vec3(-0.6f, y - 0.1f, 0.35f);
        limb(copper, {a, b, c}, {0.26f, 0.24f, 0.2f}, 8, 5);
    }
    limb(copper, {hand + vec3(-0.6f, 0.4f, 0.4f), hand + vec3(-0.7f, 1.0f, 0.75f), tb + vec3(-0.3f, 1.25f, 0.6f)}, {0.3f, 0.26f, 0.22f}, 8, 5);   // thumb
    // torch: ribbed handle, cup, balcony with railing, gold-leaf flame of twisting tongues
    tube(copper, tb - vec3(0, 1.4f, 0), tb + vec3(0, 3.4f, 0), 0.42f, 0.6f, 20);
    for (int i = 0; i < 5; i++) ring(copper, tb + vec3(0, -0.6f + i * 0.85f, 0), vec3(0, 1, 0), 0.5f + i * 0.02f, 0.09f, 20, 6);
    vec3 bal = tb + vec3(0, 3.4f, 0);
    tube(copper, bal, bal + vec3(0, 0.35f, 0), 2.0f, 2.0f, 40);                 // platform
    tube(copper, bal - vec3(0, 0.6f, 0), bal, 0.7f, 2.0f, 40);                  // underside
    ring(copper, bal + vec3(0, 1.15f, 0), vec3(0, 1, 0), 2.0f, 0.06f, 48, 6);  // railing
    for (int i = 0; i < 20; i++) {
        float an = TAU * i / 20;
        vec3 p = bal + vec3(std::cos(an) * 2.0f, 0.35f, std::sin(an) * 2.0f);
        tube(copper, p, p + vec3(0, 0.8f, 0), 0.05f, 0.05f, 6);
    }
    tube(flame, bal + vec3(0, 0.35f, 0), bal + vec3(0, 0.95f, 0), 0.9f, 1.15f, 24);   // cup
    for (int i = 0; i < 6; i++) {
        float an = TAU * i / 6;
        vec3 o(std::cos(an) * 0.55f, 0, std::sin(an) * 0.55f);
        vec3 tw(std::cos(an + 0.9f) * 0.35f, 0, std::sin(an + 0.9f) * 0.35f);
        float hgt = i % 2 ? 3.6f : 4.6f;
        limb(flame, {bal + vec3(0, 0.95f, 0) + o, bal + vec3(0, 2.2f, 0) + o * 0.9f + tw, bal + vec3(0, 0.95f + hgt, 0) + tw * 0.6f}, {0.62f, 0.5f, 0.04f}, 12, 8);
    }

    // ---- left arm cradling the tablet against her side
    vec3 shL = C + vec3(3.4f, 24.6f, 0.2f), elL = C + vec3(4.75f, 19.3f, 0.9f), hdL = C + vec3(4.1f, 16.4f, 2.9f);
    limb(copper, {shL, elL, hdL}, {1.4f, 1.0f, 0.7f}, 24, 10);
    {
        vec3 up = normalize(vec3(-0.12f, 1.0f, 0.3f)), side = normalize(vec3(0.3f, 0, -1.0f));
        vec3 out = normalize(cross(up, side));
        if (out.z < 0) out = out * -1.0f;
        side = normalize(cross(out, up));
        vec3 tc = C + vec3(5.2f, 19.4f, 2.1f);
        float hw = 4.14f * 0.5f, hh = 7.19f * 0.5f, ht = 0.61f * 0.5f;
        copper.box(tc, side * hw, up * hh, out * ht);
        // raised rim and the date in Roman numerals (three lines of relief)
        vec3 face = tc + out * (ht + 0.06f);
        copper.box(face + up * (hh - 0.15f), side * hw, up * 0.12f, out * 0.06f);
        copper.box(face - up * (hh - 0.15f), side * hw, up * 0.12f, out * 0.06f);
        copper.box(face + side * (hw - 0.12f), side * 0.1f, up * hh, out * 0.06f);
        copper.box(face - side * (hw - 0.12f), side * 0.1f, up * hh, out * 0.06f);
        const int glyphs[3] = {4, 2, 9};   // JULY / IV / MDCCLXXVI
        for (int l = 0; l < 3; l++) {
            float y = 1.2f - l * 1.1f;
            float w = 0.32f, gap = 0.14f, total = glyphs[l] * w + (glyphs[l] - 1) * gap;
            for (int k = 0; k < glyphs[l]; k++) {
                float x = -total * 0.5f + w * 0.5f + k * (w + gap);
                copper.box(face + up * y + side * x, side * (w * 0.32f), up * 0.32f, out * 0.05f);
            }
        }
        // fingers curling under the tablet's lower edge
        for (int f = 0; f < 4; f++) {
            vec3 a = hdL + side * (0.35f * (f - 1.5f)), b = a + out * 0.6f + up * 0.25f;
            limb(copper, {a, b}, {0.24f, 0.2f}, 8, 4);
        }
    }

    // ---- feet: left foot forward from under the hem (toes and sandal), right heel lifted behind; broken chain
    ellipsoid(copper, C + vec3(1.5f, 0.5f, 5.3f), vec3(0.95f, 0.55f, 1.6f), 10, 16);
    for (int t = 0; t < 5; t++) ellipsoid(copper, C + vec3(0.85f + t * 0.33f, 0.4f, 6.75f - std::fabs(t - 1.5f) * 0.12f), vec3(0.17f, 0.2f, 0.26f), 6, 8);
    tube(copper, C + vec3(0.5f, 0.75f, 5.4f), C + vec3(2.5f, 0.75f, 5.4f), 0.1f, 0.1f, 6);   // sandal strap
    {
        vec3 heel = C + vec3(-1.6f, 1.6f, -4.6f);
        limb(copper, {C + vec3(-1.5f, 3.0f, -3.2f), heel, C + vec3(-1.5f, 0.6f, -5.9f)}, {0.9f, 0.7f, 0.5f}, 12, 6);
    }
    for (int i = 0; i < 6; i++) {   // chain links trailing out from under the robe, the broken shackle at the front
        vec3 p = C + vec3(-2.4f + i * 0.55f, 0.18f, 5.8f + std::sin(i * 1.3f) * 0.3f);
        ring(copper, p, i % 2 ? vec3(0, 1, 0) : vec3(1, 0, 0.3f), 0.3f, 0.09f, 16, 6);
    }
    ring(copper, C + vec3(-3.2f, 0.25f, 5.2f), vec3(0.2f, 1, 0.1f), 0.55f, 0.15f, 20, 6);
}

float buildLibertyPedestal(vec3 C, MeshBuilder& stone, MeshBuilder& granite, MeshBuilder& dark) {
    // fort: 11-point star prism with a parapet
    const int pts = 11;
    float fh = 8.0f;
    std::vector<vec3> rr;
    for (int i = 0; i < pts * 2; i++) {
        float an = TAU * i / (pts * 2);
        float r = (i % 2 == 0) ? 44.0f : 31.0f;
        rr.push_back(C + vec3(std::cos(an) * r, 0, std::sin(an) * r));
    }
    for (size_t i = 0; i < rr.size(); i++) {
        vec3 a = rr[i], b = rr[(i + 1) % rr.size()];
        vec3 q[4] = {a, b, b + vec3(0, fh, 0), a + vec3(0, fh, 0)};
        vec3 n = normalize(cross(b - a, vec3(0, 1, 0)));
        if (dot(n, (a + b) * 0.5f - C) < 0) n = n * -1.0f;
        stone.quad(q, n);
        vec3 q2[4] = {a + vec3(0, fh, 0), b + vec3(0, fh, 0), b + vec3(0, fh + 1.1f, 0) - n * 0.0f, a + vec3(0, fh + 1.1f, 0)};
        stone.quad(q2, n);
        uint32_t c0 = stone.add(C + vec3(0, fh, 0), vec3(0, 1, 0), vec2()), c1 = stone.add(a + vec3(0, fh, 0), vec3(0, 1, 0), vec2()), c2 = stone.add(b + vec3(0, fh, 0), vec3(0, 1, 0), vec2());
        stone.tri(c0, c1, c2, vec3(0, 1, 0));
    }
    // pedestal: plinth steps, shaft with pilasters and recessed loggias (columns), shield band, cornice, parapet
    float y = 8.0f;
    auto slab = [&](float h, float half) { granite.box(C + vec3(0, y + h * 0.5f, 0), vec3(half, 0, 0), vec3(0, h * 0.5f, 0), vec3(0, 0, half)); y += h; };
    slab(1.2f, 11.0f); slab(1.4f, 10.4f); slab(1.4f, 9.8f);
    float shaft0 = y;
    slab(14.0f, 8.4f);
    for (int sd = 0; sd < 4; sd++) {
        float an = PI * 0.5f * sd;
        vec3 f(std::cos(an), 0, std::sin(an)), r(-f.z, 0, f.x);
        for (float o : {-7.0f, 7.0f}) granite.box(C + f * 8.65f + r * o + vec3(0, shaft0 + 7.0f, 0), r * 1.0f, vec3(0, 7.0f, 0), f * 0.45f);   // corner pilasters
        // loggia: dark recess with three columns and a balustrade
        dark.box(C + f * 8.45f + vec3(0, shaft0 + 10.2f, 0), r * 4.8f, vec3(0, 2.2f, 0), f * 0.1f);
        for (int c = 0; c < 4; c++) {
            vec3 p = C + f * 8.75f + r * (-3.6f + c * 2.4f) + vec3(0, shaft0 + 8.0f, 0);
            tube(granite, p, p + vec3(0, 4.4f, 0), 0.32f, 0.28f, 12);
            granite.box(p + vec3(0, 4.55f, 0), r * 0.42f, vec3(0, 0.15f, 0), f * 0.42f);
        }
        granite.box(C + f * 8.8f + vec3(0, shaft0 + 8.6f, 0), r * 4.8f, vec3(0, 0.55f, 0), f * 0.25f);     // balustrade
        granite.box(C + f * 8.75f + vec3(0, shaft0 + 12.8f, 0), r * 5.2f, vec3(0, 0.3f, 0), f * 0.35f);    // lintel
        // shield band: ten round shields per side
        for (int s = 0; s < 10; s++) tube(granite, C + f * 8.4f + r * (-6.3f + s * 1.4f) + vec3(0, shaft0 + 5.2f, 0), C + f * 8.85f + r * (-6.3f + s * 1.4f) + vec3(0, shaft0 + 5.2f, 0), 0.45f, 0.42f, 12);
        // tall arched panel below the loggia
        dark.box(C + f * 8.42f + vec3(0, shaft0 + 3.0f, 0), r * 2.2f, vec3(0, 1.8f, 0), f * 0.06f);
    }
    slab(0.6f, 9.4f); slab(0.6f, 9.0f);
    slab(4.8f, 7.6f);
    slab(0.5f, 8.4f); slab(0.6f, 7.2f); slab(0.6f, 6.4f);
    return y;
}

}  // namespace nl
