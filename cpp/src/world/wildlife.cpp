#include "wildlife.h"
#include "geometry.h"
#include <algorithm>
#include <cmath>

namespace nl {

void Wildlife::init(const City& c, uint64_t seed) {
    city = &c;
    rng = Rng(seed);
    gullMat.tint = vec3(1, 1, 1);
    gullMat.roughness = 0.85f;
    gullMat.twoSided = true;
    pigeonMat = gullMat;
}

void Wildlife::placeFlocks(vec3 around) {
    // re-seed flocks when the player has moved far: gulls where there is sand nearby, pigeons on the streets
    flocks.clear();
    birds.clear();
    std::vector<vec2> spots;
    for (const auto& rd : city->roads) {
        if (rd.highway) continue;
        for (vec2 p : rd.pts) {
            float d = length(p - vec2(around.x, around.z));
            if (d > 40.0f && d < 220.0f) spots.push_back(p + vec2(rd.width * 0.5f + 2.0f, 0));
        }
    }
    int nf = 0;
    for (int tries = 0; tries < 60 && nf < 6 && !spots.empty(); tries++) {
        vec2 p = spots[size_t(rng.below(int(spots.size())))];
        if (city->isWater(p)) continue;
        bool beach = city->areaAt(p) == "sand";
        // look a little further for sand: gulls on the beach
        for (int k = 0; k < 6 && !beach; k++) {
            vec2 q = p + vec2(rng.range(-60, 60), rng.range(-60, 60));
            if (city->areaAt(q) == "sand" && !city->isWater(q)) { p = q; beach = true; }
        }
        Flock f;
        f.home = vec3(p.x, 0, p.y);
        f.gull = beach;
        f.radius = beach ? 10.0f : 5.0f;
        flocks.push_back(f);
        int n = beach ? 7 + rng.below(6) : 6 + rng.below(8);
        for (int i = 0; i < n; i++) {
            Bird b;
            b.flock = nf;
            b.gull = beach;
            float a = rng.range(0, TAU), r = rng.range(0, f.radius);
            b.p = f.home + vec3(std::cos(a) * r, 0, std::sin(a) * r);
            b.yaw = rng.range(0, TAU);
            b.timer = rng.range(0, 3);
            birds.push_back(b);
        }
        nf++;
    }
    lastCentre = around;
}

void Wildlife::scare(vec3 p, float radius) {
    for (auto& b : birds)
        if (!b.flying && length(b.p - p) < radius) {
            b.flying = true;
            vec3 away = b.p - p;
            away.y = 0;
            away = length(away) > 0.01f ? normalize(away) : vec3(1, 0, 0);
            b.v = away * rng.range(3.0f, 6.0f) + vec3(0, rng.range(4.0f, 6.0f), 0);
            b.timer = rng.range(8.0f, 16.0f);
            flocks[size_t(b.flock)].calm = 0;
        }
}

void Wildlife::update(float dt, vec3 player, float threat, const std::function<float(float, float)>& groundY) {
    if (!city) return;
    if (length(vec2(player.x - lastCentre.x, player.z - lastCentre.z)) > 260.0f) placeFlocks(player);
    // you walk up to them: they hop away; you run at them: the whole flock takes off
    for (auto& b : birds) {
        float d = length(vec2(b.p.x - player.x, b.p.z - player.z));
        if (!b.flying && d < 2.5f + threat * 7.0f) scare(player, 3.5f + threat * 9.0f);
    }
    for (auto& f : flocks) f.calm += dt;
    for (size_t i = 0; i < birds.size(); i++) {
        Bird& b = birds[i];
        Flock& f = flocks[size_t(b.flock)];
        if (b.flying) {
            // boids: stay with the flock, keep apart, circle the home spot at roof height, then come back down
            vec3 coh, ali, sep;
            int n = 0;
            for (size_t j = 0; j < birds.size(); j++) {
                if (j == i || birds[j].flock != b.flock || !birds[j].flying) continue;
                vec3 d = birds[j].p - b.p;
                float l = length(d);
                if (l > 12.0f) continue;
                coh += birds[j].p; ali += birds[j].v; n++;
                if (l < 1.2f) sep = sep - d * (1.2f - l) * 3.0f;
            }
            vec3 acc = sep;
            if (n) { acc += (coh / float(n) - b.p) * 0.4f + (ali / float(n) - b.v) * 0.6f; }
            float alt = b.gull ? 9.0f : 6.0f;
            b.timer -= dt;
            vec3 toHome = f.home - b.p;
            toHome.y = 0;
            vec3 tang(-toHome.z, 0, toHome.x);
            if (b.timer > 0) {
                acc += (length(toHome) > f.radius * 2.5f ? normalize(toHome) * 2.5f : normalize(tang + vec3(1e-3f, 0, 0)) * 1.5f);
                acc.y += (alt - b.p.y) * 0.8f;
            } else {   // land near home
                acc += toHome * 0.5f;
                acc.y += (groundY(b.p.x, b.p.z) - b.p.y) * 0.9f - b.v.y * 0.8f;
            }
            b.v += acc * dt;
            float sp = length(b.v), maxS = b.gull ? 9.0f : 7.0f;
            if (sp > maxS) b.v = b.v * (maxS / sp);
            b.p += b.v * dt;
            b.yaw = std::atan2(b.v.x, b.v.z);
            b.flap += dt * (b.gull ? 9.0f : 14.0f) * (b.v.y > 0.3f || b.timer > 0 ? 1.0f : 0.4f);
            float gy = groundY(b.p.x, b.p.z);
            if (b.timer <= 0 && b.p.y < gy + 0.15f && length(vec2(b.v.x, b.v.z)) < 3.5f) {
                b.flying = false; b.p.y = gy + 0.12f; b.v = vec3(); b.timer = rng.range(1, 4);
            }
            if (b.p.y < gy) { b.p.y = gy; b.v.y = std::max(b.v.y, 0.0f); }
        } else {
            // on the ground: peck, hop a step, turn
            b.timer -= dt;
            b.peck = std::max(0.0f, b.peck - dt * 3.0f);
            if (b.timer <= 0) {
                b.timer = rng.range(0.6f, 2.5f);
                if (rng.chance(0.5f)) b.peck = 1.0f;
                else {
                    b.yaw += rng.range(-1.2f, 1.2f);
                    vec3 step(std::sin(b.yaw), 0, std::cos(b.yaw));
                    vec3 np = b.p + step * rng.range(0.15f, 0.5f);
                    if (length(np - f.home) < f.radius) b.p = np;
                }
            }
            b.p.y = groundY(b.p.x, b.p.z) + 0.02f;   // just above the surface
            b.flap = 0;
        }
    }
}

void Wildlife::submit(Renderer& r, vec3 camPos) {
    MeshBuilder mb;
    for (const auto& b : birds) {
        if (length(b.p - camPos) > 160.0f) continue;
        float s = b.gull ? 1.1f : 0.85f;
        vec3 f(std::sin(b.yaw), 0, std::cos(b.yaw)), rt(f.z, 0, -f.x), up(0, 1, 0);
        if (b.flying) {   // pitch with the climb
            float pitch = clampf(b.v.y * 0.08f, -0.5f, 0.5f);
            f = normalize(f + up * pitch);
        }
        float peck = b.flying ? 0.0f : b.peck;
        vec3 c = b.p + up * (b.flying ? 0.0f : 0.17f * s);
        vec4 body = b.gull ? vec4(0.92f, 0.92f, 0.9f, 1) : vec4(0.42f, 0.45f, 0.52f, 1);
        vec4 wing = b.gull ? vec4(0.62f, 0.64f, 0.68f, 1) : vec4(0.36f, 0.38f, 0.44f, 1);
        auto L4 = [](vec4 c) { vec3 l = lin(vec3(c.x, c.y, c.z)); return vec4(l.x, l.y, l.z, 1); };
        body = L4(body); wing = L4(wing);
        vec4 tip = vec4(0.006f, 0.006f, 0.007f, 1), beak = b.gull ? vec4(0.95f, 0.75f, 0.15f, 1) : vec4(0.2f, 0.18f, 0.18f, 1);
        // body: a lofted ellipsoid (rounded breast, tapering tail) and a round head on a short neck
        auto loft = [&](vec3 from, vec3 axis, float len, const float* rad, int nr, float sq, vec4 col) {
            const int seg = 8;
            vec3 ax = normalize(axis), u1 = normalize(cross(ax, std::fabs(ax.y) > 0.9f ? rt : up)), u2 = cross(u1, ax);
            uint32_t base = uint32_t(mb.v.size());
            mb.color = col;
            for (int i = 0; i < nr; i++) {
                vec3 cc = from + ax * (len * float(i) / float(nr - 1));
                for (int k = 0; k < seg; k++) {
                    float a = TAU * k / seg;
                    vec3 n = normalize(u1 * std::cos(a) + u2 * std::sin(a) * sq);
                    mb.add(cc + (u1 * std::cos(a) + u2 * std::sin(a) * sq) * rad[i], n, vec2());
                }
            }
            for (int i = 0; i + 1 < nr; i++)
                for (int k = 0; k < seg; k++) {
                    uint32_t a0 = base + uint32_t(i * seg + k), a1 = base + uint32_t(i * seg + (k + 1) % seg);
                    uint32_t b0 = a0 + seg, b1 = a1 + seg;
                    vec3 out = mb.v[a0].n;
                    mb.tri(a0, a1, b1, out);
                    mb.tri(a0, b1, b0, out);
                }
        };
        static const float bodyR[6] = {0.012f, 0.05f, 0.075f, 0.078f, 0.06f, 0.02f};
        float rs[6];
        for (int i = 0; i < 6; i++) rs[i] = bodyR[i] * s;
        vec3 tail = c - f * 0.2f * s + up * 0.035f * s;
        loft(tail, f, 0.34f * s, rs, 6, 0.9f, body);
        vec3 neck = c + f * 0.13f * s + up * (0.06f - 0.1f * peck) * s;
        static const float headR[4] = {0.01f, 0.042f, 0.04f, 0.008f};
        float hr[4];
        for (int i = 0; i < 4; i++) hr[i] = headR[i] * s;
        vec3 hf = normalize(f + up * (0.15f - 0.9f * peck));
        loft(neck, hf, 0.1f * s, hr, 4, 1.0f, b.gull ? vec4(0.97f, 0.97f, 0.96f, 1) : vec4(0.32f, 0.36f, 0.42f, 1));
        mb.color = beak;
        {
            vec3 base0 = neck + hf * 0.085f * s, bt = base0 + hf * (b.gull ? 0.06f : 0.035f) * s - up * 0.008f * s;
            uint32_t i0 = mb.add(bt, up, vec2()), i1 = mb.add(base0 + rt * 0.012f * s, up, vec2()), i2 = mb.add(base0 - rt * 0.012f * s, up, vec2());
            uint32_t i3 = mb.add(base0 - up * 0.012f * s, -up, vec2());
            mb.tri(i0, i1, i2, up);
            mb.tri(i0, i3, i1, rt);
            mb.tri(i0, i2, i3, -rt);
        }
        // wings: flapping in flight (two segments, black tips on gulls); on the ground folded along the back
        float span = (b.gull ? 0.62f : 0.36f) * s;
        for (float side : {-1.0f, 1.0f}) {
            if (b.flying) {
                float ang = std::sin(b.flap) * 0.9f;
                float ang2 = ang * 0.6f + 0.15f;
                vec3 dir1 = normalize(rt * side * std::cos(ang) + up * std::sin(ang));
                vec3 root0 = c + f * 0.08f * s + up * 0.04f * s, root1 = c - f * 0.1f * s + up * 0.04f * s;
                vec3 mid0 = root0 + dir1 * span * 0.55f, mid1 = root1 + dir1 * span * 0.5f;
                vec3 dir2 = normalize(rt * side * std::cos(ang + ang2) + up * std::sin(ang + ang2));
                vec3 tipP = mid0 + dir2 * span * 0.5f - f * 0.08f * s;
                vec3 n = normalize(cross(mid0 - root0, root1 - root0));
                mb.color = wing;
                vec3 q[4] = {root0, mid0, mid1, root1};
                mb.quad(q, n);
                mb.color = b.gull ? tip : wing;
                uint32_t i0 = mb.add(mid0, n, vec2()), i1 = mb.add(tipP, n, vec2()), i2 = mb.add(mid1, n, vec2());
                mb.tri(i0, i1, i2, n);
            } else {
                vec3 sh = c + f * 0.07f * s + up * 0.05f * s + rt * side * 0.07f * s;
                vec3 lo = c - f * 0.02f * s - up * 0.02f * s + rt * side * 0.075f * s;
                vec3 tp = c - f * 0.3f * s + up * 0.04f * s + rt * side * 0.03f * s;
                vec3 n = normalize(rt * side + up * 0.4f);
                mb.color = wing;
                uint32_t i0 = mb.add(sh, n, vec2()), i1 = mb.add(lo, n, vec2()), i2 = mb.add(tp, n, vec2());
                mb.tri(i0, i1, i2, n);
                if (b.gull) {
                    vec3 t2 = tp - f * 0.07f * s;
                    mb.color = tip;
                    uint32_t j0 = mb.add(tp + up * 0.01f * s, n, vec2()), j1 = mb.add(tp - up * 0.02f * s + f * 0.05f * s, n, vec2()), j2 = mb.add(t2, n, vec2());
                    mb.tri(j0, j1, j2, n);
                }
            }
        }
        // legs when standing
        if (!b.flying) {
            mb.color = b.gull ? vec4(0.85f, 0.6f, 0.3f, 1) : vec4(0.7f, 0.3f, 0.3f, 1);
            for (float side : {-1.0f, 1.0f}) {
                vec3 top = c - up * 0.05f * s + rt * side * 0.025f * s, bot = b.p + rt * side * 0.03f * s;
                vec3 q[4] = {top - f * 0.01f, top + f * 0.01f, bot + f * 0.01f, bot - f * 0.01f};
                mb.quad(q, rt);
            }
        }
    }
    if (mb.idx.empty()) return;
    mesh.upload(mb.v, mb.idx);
    DrawItem d;
    d.mesh = &mesh;
    d.sub = {0, uint32_t(mb.idx.size()), 0};
    d.mat = &gullMat;
    d.model = mat4();
    r.submit(d);
}

}  // namespace nl
