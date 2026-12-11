// Procedural geometry helpers: mesh builder, polygon triangulation (ear clipping), boxes and quads.
#pragma once
#include "../render/gpu.h"
#include <vector>

namespace nl {

/// Signed area of a 2D polygon (positive = counter-clockwise in the x/y plane).
float polygonArea(const std::vector<vec2>& p);
bool pointInPolygon(vec2 q, const std::vector<vec2>& p);
/// Ear-clipping triangulation of a simple polygon (either winding); returns index triples into p.
std::vector<uint32_t> triangulate(const std::vector<vec2>& p);

struct MeshBuilder {
    std::vector<Vertex> v;
    std::vector<uint32_t> idx;
    vec4 color{1, 1, 1, 1};
    void clear() { v.clear(); idx.clear(); }
    bool empty() const { return idx.empty(); }
    uint32_t add(vec3 p, vec3 n, vec2 uv) {
        Vertex x;
        x.p = p; x.n = n; x.uv = uv; x.c = color;
        v.push_back(x);
        return uint32_t(v.size() - 1);
    }
    /// triangle wound so its face normal agrees with `facing`
    void tri(uint32_t a, uint32_t b, uint32_t c, vec3 facing);
    /// quad q0..q3 (in order around the edge) with one normal, wound to face `n`
    void quad(const vec3 q[4], vec3 n, const vec2 uv[4]);
    void quad(const vec3 q[4], vec3 n);
    /// box centred at c with half-axes ex, ey, ez
    void box(vec3 c, vec3 ex, vec3 ey, vec3 ez);
    /// recompute smooth vertex normals from faces (for organic shapes)
    void smoothNormals();
    void append(const MeshBuilder& o, const mat4& xf);
    Mesh build() const;
    void bounds(vec3& mn, vec3& mx) const;
};

}  // namespace nl
