#include "geometry.h"
#include <cmath>

namespace nl {

float polygonArea(const std::vector<vec2>& p) {
    float a = 0;
    for (size_t i = 0, n = p.size(); i < n; i++) a += cross2(p[i], p[(i + 1) % n]);
    return a * 0.5f;
}

bool pointInPolygon(vec2 q, const std::vector<vec2>& p) {
    bool in = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        if ((p[i].y > q.y) != (p[j].y > q.y) && q.x < (p[j].x - p[i].x) * (q.y - p[i].y) / (p[j].y - p[i].y) + p[i].x) in = !in;
    }
    return in;
}

static bool inTri(vec2 p, vec2 a, vec2 b, vec2 c) {
    float d1 = cross2(b - a, p - a), d2 = cross2(c - b, p - b), d3 = cross2(a - c, p - c);
    bool neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
    return !(neg && pos);
}

std::vector<uint32_t> triangulate(const std::vector<vec2>& p) {
    std::vector<uint32_t> out;
    size_t n = p.size();
    if (n < 3) return out;
    std::vector<uint32_t> V(n);
    bool ccw = polygonArea(p) > 0;
    for (size_t i = 0; i < n; i++) V[i] = uint32_t(ccw ? i : n - 1 - i);
    size_t guard = 0;
    while (V.size() > 3 && guard++ < n * n) {
        bool clipped = false;
        for (size_t i = 0; i < V.size(); i++) {
            uint32_t a = V[(i + V.size() - 1) % V.size()], b = V[i], c = V[(i + 1) % V.size()];
            if (cross2(p[b] - p[a], p[c] - p[b]) <= 1e-9f) continue;   // reflex or degenerate
            bool ear = true;
            for (uint32_t k : V) {
                if (k == a || k == b || k == c) continue;
                if (inTri(p[k], p[a], p[b], p[c])) { ear = false; break; }
            }
            if (!ear) continue;
            out.insert(out.end(), {a, b, c});
            V.erase(V.begin() + long(i));
            clipped = true;
            break;
        }
        if (!clipped) {   // numerically awkward polygon: fan the rest
            for (size_t i = 1; i + 1 < V.size(); i++) out.insert(out.end(), {V[0], V[i], V[i + 1]});
            return out;
        }
    }
    if (V.size() == 3) out.insert(out.end(), {V[0], V[1], V[2]});
    return out;
}

void MeshBuilder::tri(uint32_t a, uint32_t b, uint32_t c, vec3 facing) {
    vec3 fn = cross(v[b].p - v[a].p, v[c].p - v[a].p);
    if (dot(fn, facing) >= 0) idx.insert(idx.end(), {a, b, c});
    else idx.insert(idx.end(), {a, c, b});
}

void MeshBuilder::quad(const vec3 q[4], vec3 n, const vec2 uv[4]) {
    uint32_t b = add(q[0], n, uv[0]);
    add(q[1], n, uv[1]);
    add(q[2], n, uv[2]);
    add(q[3], n, uv[3]);
    tri(b, b + 1, b + 2, n);
    tri(b, b + 2, b + 3, n);
}

void MeshBuilder::quad(const vec3 q[4], vec3 n) {
    const vec2 uv[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    quad(q, n, uv);
}

void MeshBuilder::box(vec3 c, vec3 ex, vec3 ey, vec3 ez) {
    const vec3 axes[3][3] = {{ex, ey, ez}, {ey, ez, ex}, {ez, ex, ey}};
    for (auto& ax : axes) {
        vec3 a = ax[0], b = ax[1], d = ax[2];
        for (float sg : {-1.0f, 1.0f}) {
            vec3 f = c + d * sg;
            vec3 q[4] = {f - a - b, f + a - b, f + a + b, f - a + b};
            quad(q, normalize(d * sg));
        }
    }
}

void MeshBuilder::smoothNormals() {
    for (auto& x : v) x.n = vec3();
    for (size_t i = 0; i + 2 < idx.size(); i += 3) {
        vec3 fn = cross(v[idx[i + 1]].p - v[idx[i]].p, v[idx[i + 2]].p - v[idx[i]].p);
        for (int k = 0; k < 3; k++) v[idx[i + size_t(k)]].n = v[idx[i + size_t(k)]].n + fn;
    }
    for (auto& x : v) x.n = normalize(x.n);
}

void MeshBuilder::append(const MeshBuilder& o, const mat4& xf) {
    uint32_t base = uint32_t(v.size());
    for (auto x : o.v) {
        x.p = xf.point(x.p);
        x.n = normalize(xf.dir(x.n));
        v.push_back(x);
    }
    for (uint32_t i : o.idx) idx.push_back(base + i);
}

Mesh MeshBuilder::build() const {
    Mesh m;
    m.upload(v, idx);   // upload() adds the single sub-mesh
    return m;
}

void MeshBuilder::bounds(vec3& mn, vec3& mx) const {
    mn = vec3(1e9f, 1e9f, 1e9f);
    mx = vec3(-1e9f, -1e9f, -1e9f);
    for (auto& x : v) {
        mn = vec3(std::min(mn.x, x.p.x), std::min(mn.y, x.p.y), std::min(mn.z, x.p.z));
        mx = vec3(std::max(mx.x, x.p.x), std::max(mx.y, x.p.y), std::max(mx.z, x.p.z));
    }
}

}  // namespace nl
