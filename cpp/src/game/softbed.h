// Soft furnishings built from curved surfaces instead of boxes: a bed with a rounded mattress, a duvet that drapes
// over the edges with folds, a folded-back top edge, plump pillows pinched in the middle, a tufted upholstered
// headboard with buttons, a throw across the foot and turned legs. Used by the hotel rooms and the apartment.
#pragma once
#include "../world/geometry.h"
#include "../render/renderer.h"
#include <string>
#include <cmath>

namespace nl {
namespace soft {

/// superellipsoid (rounded box): half sizes h, edge rounding e (0.1 sharp .. 1 ellipsoid), pinch narrows the middle
/// of the y extent toward the z ends (pillows); appended with smooth normals
inline void blob(MeshBuilder& out, const mat4& xf, vec3 h, float e, float pinch = 0.0f, int nu = 20, int nv = 28, float eh = -1.0f) {
    if (eh < 0) eh = e;
    MeshBuilder t;
    auto sp = [](float c, float ex) { float a = std::fabs(c); return (c < 0 ? -1.0f : 1.0f) * std::pow(a, ex); };
    std::vector<uint32_t> id;
    for (int i = 0; i <= nu; i++) {
        float th = -PI * 0.5f + PI * float(i) / float(nu);
        for (int j = 0; j < nv; j++) {
            float ph = -PI + TAU * float(j) / float(nv);
            float ct = sp(std::cos(th), e), st = sp(std::sin(th), e);
            vec3 p(h.x * ct * sp(std::cos(ph), eh), h.y * st, h.z * ct * sp(std::sin(ph), eh));
            if (pinch > 0) { float zz = p.z / h.z; p.y *= 1.0f - pinch * zz * zz; p.x *= 1.0f - 0.25f * pinch * zz * zz; }
            id.push_back(t.add(p, vec3(0, 1, 0), vec2(float(j) / nv * PI * (h.x + h.z), float(i) / nu * PI * h.y * 1.5f)));   // ~metres
        }
    }
    for (int i = 0; i < nu; i++)
        for (int j = 0; j < nv; j++) {
            uint32_t a = id[size_t(i * nv + j)], b = id[size_t(i * nv + (j + 1) % nv)];
            uint32_t c = id[size_t((i + 1) * nv + (j + 1) % nv)], d = id[size_t((i + 1) * nv + j)];
            t.idx.insert(t.idx.end(), {a, c, b, a, d, c});
        }
    t.smoothNormals();
    // outward normals (the winding above may face either way for this parameterisation)
    size_t probe = size_t((nu / 2) * nv);
    if (dot(t.v[probe].n, t.v[probe].p) < 0) { for (auto& x : t.v) x.n = x.n * -1.0f; for (size_t k = 0; k + 2 < t.idx.size(); k += 3) std::swap(t.idx[k + 1], t.idx[k + 2]); }
    out.append(t, xf);
}

/// cloth laid over a box top (x0..x1 along, -w..w across, at height top) hanging `hang` metres over the sides and
/// the foot (x1), with soft rolled edges, folds in the hanging part and a gentle puff on top
inline void drape(MeshBuilder& out, const mat4& xf, float x0, float x1, float w, float top, float hang, float puff, float seed, bool overFoot = true, float outset = 0.0f) {
    MeshBuilder t;
    const int NX = 44, NZ = 40;
    const float r = 0.07f, arc = r * PI * 0.5f;
    float xe = overFoot ? x1 + hang + arc : x1;
    float ze = w + hang + arc;
    std::vector<uint32_t> id;
    for (int i = 0; i <= NX; i++) {
        float X = x0 + (xe - x0) * float(i) / NX;
        for (int j = 0; j <= NZ; j++) {
            float Z = -ze + 2.0f * ze * float(j) / NZ;
            // nearest point on the top rectangle and how far past its edge this point is (measured along the cloth)
            float cx = std::min(X, x1), cz = std::max(-w, std::min(w, Z));
            vec2 off(X - cx, Z - cz);
            float d = length(off);
            vec2 dir = d > 1e-5f ? off * (1.0f / d) : vec2(0, 0);
            float k = std::max(0.0f, 1.0f - (std::fabs(Z) / w) * (std::fabs(Z) / w));
            float y = top + puff * (0.55f + 0.45f * k) * (X < x1 ? 1.0f : 0.6f)
                      + 0.008f * std::sin(X * 9.0f + seed) * std::sin(Z * 7.0f + seed * 1.7f);   // soft wrinkles
            vec2 h(cx, cz);
            if (d > 0) {
                float out_, down;
                if (d < arc) { float a = d / r; out_ = r * std::sin(a); down = r * (1.0f - std::cos(a)); }
                else { out_ = r; down = r + (d - arc); }
                // folds: the hanging cloth waves in and out along the edge, more toward the hem
                float along = std::fabs(dir.y) > std::fabs(dir.x) ? X : Z;
                float fold = 0.028f * std::min(1.0f, (d - 0.02f) / 0.25f) * std::sin(along * 11.0f + seed) * (0.6f + 0.4f * std::sin(along * 3.1f + seed * 2.0f));
                h = h + dir * (out_ + std::max(0.0f, fold) + 0.012f + outset * std::min(1.0f, d / arc));
                y = top + puff * 0.35f - down;
            }
            id.push_back(t.add(vec3(h.x, y, h.y), vec3(0, 1, 0), vec2(X, Z)));
        }
    }
    for (int i = 0; i < NX; i++)
        for (int j = 0; j < NZ; j++) {
            uint32_t a = id[size_t(i * (NZ + 1) + j)], b = id[size_t(i * (NZ + 1) + j + 1)];
            uint32_t c = id[size_t((i + 1) * (NZ + 1) + j + 1)], d = id[size_t((i + 1) * (NZ + 1) + j)];
            t.idx.insert(t.idx.end(), {a, b, c, a, c, d});
        }
    t.smoothNormals();
    size_t mid = size_t((NX / 4) * (NZ + 1) + NZ / 2);
    if (t.v[mid].n.y < 0) { for (auto& x : t.v) x.n = x.n * -1.0f; for (size_t k = 0; k + 2 < t.idx.size(); k += 3) std::swap(t.idx[k + 1], t.idx[k + 2]); }
    out.append(t, xf);
}

/// box UVs in metres (MeshBuilder::box maps 0..1 on every face): the last `n` vertices, four per face
inline void metricUV(MeshBuilder& mb, size_t from) {
    for (size_t k = from; k + 3 < mb.v.size(); k += 4) {
        float a = length(mb.v[k + 1].p - mb.v[k].p), b = length(mb.v[k + 3].p - mb.v[k].p);
        for (int e = 0; e < 4; e++) { mb.v[k + e].uv.x *= a; mb.v[k + e].uv.y *= b; }
    }
}

/// a realistic textured surface (ambientCG CC0 scans in assets/textures): fabric shades as cloth (soft sheen, no gloss)
inline void texture(Material* m, const char* name, float tileMetres, bool fabric) {
    std::string n(name);
    m->albedo = TextureCache::load("textures/" + n + "_diff.jpg", true);
    m->normal = TextureCache::load("textures/" + n + "_nrm.jpg", false);
    m->rough = TextureCache::load("textures/" + n + "_rough.jpg", false);
    m->uvScale = vec2(1.0f / tileMetres, 1.0f / tileMetres);
    m->roughness = 1.0f;
    m->normalScale = fabric ? 1.2f : 1.0f;
    if (fabric) { m->shading = Shading::Cloth; m->specular = 0.25f; }
}

/// a round, flat-ended solid (lamp shades, stems, plates): radius r, half height hh
inline void cylinder(MeshBuilder& out, const mat4& xf, float r, float hh, int seg = 28) {
    blob(out, xf, vec3(r, hh, r), 0.08f, 0.0f, 14, seg, 1.0f);
}

/// a hanging curtain: width w (local x), drop h (down from y = 0), gathered in soft vertical folds (depth along z)
inline void curtain(MeshBuilder& out, const mat4& xf, float w, float h, float folds, float depth, float seed) {
    MeshBuilder t;
    const int NX = int(folds * 10.0f) + 8, NY = 24;
    std::vector<uint32_t> id;
    for (int i = 0; i <= NY; i++) {
        float y = -h * float(i) / NY;
        float hem = 1.0f + 0.25f * float(i) / NY;   // folds open out toward the hem
        for (int j = 0; j <= NX; j++) {
            float u = float(j) / NX;
            float z = depth * hem * 0.5f * std::sin(u * folds * TAU + seed) + 0.01f * std::sin(u * 31.0f + y * 3.0f);
            id.push_back(t.add(vec3(u * w, y, z), vec3(0, 0, 1), vec2(u * w, -y)));
        }
    }
    for (int i = 0; i < NY; i++)
        for (int j = 0; j < NX; j++) {
            uint32_t a = id[size_t(i * (NX + 1) + j)], b = id[size_t(i * (NX + 1) + j + 1)];
            uint32_t c = id[size_t((i + 1) * (NX + 1) + j + 1)], d = id[size_t((i + 1) * (NX + 1) + j)];
            t.idx.insert(t.idx.end(), {a, b, c, a, c, d});
        }
    t.smoothNormals();
    out.append(t, xf);
}

struct BedMats { MeshBuilder *frame, *mattress, *sheet, *duvet, *pillow, *throwB, *headboard, *button, *legs; };

/// a bed: head end at the origin of `xf`, lying along +x (length 2*halfLen), across z (width 2*halfW), floor y = 0
inline void bed(const BedMats& m, const mat4& xf, float halfLen, float halfW, float seed) {
    float L = halfLen * 2.0f, W = halfW;
    auto at = [&](vec3 p) { return xf * mat4::translate(p); };
    // upholstered base on short legs
    blob(*m.frame, at({halfLen + 0.04f, 0.24f, 0}), {halfLen + 0.02f, 0.13f, W + 0.04f}, 0.18f);
    for (float x : {0.12f, L - 0.06f}) for (float z : {-W + 0.06f, W - 0.06f}) blob(*m.legs, at({x, 0.06f, z}), {0.035f, 0.06f, 0.035f}, 0.6f, 0, 8, 12);
    // mattress with rounded edges and a fitted sheet look
    blob(*m.mattress, at({halfLen + 0.04f, 0.47f, 0}), {halfLen - 0.02f, 0.11f, W - 0.02f}, 0.16f);
    // duvet from a third of the way down, draped over the sides and the foot; the top edge folded back
    float top = 0.585f;
    drape(*m.duvet, xf, L * 0.3f, L + 0.02f, W - 0.01f, top, 0.3f, 0.05f, seed);
    blob(*m.sheet, at({L * 0.3f + 0.02f, top + 0.06f, 0}), {0.09f, 0.04f, W + 0.02f}, 0.45f, 0, 12, 24);   // turned-down sheet
    // throw across the foot
    drape(*m.throwB, xf, L - 0.5f, L + 0.02f, W - 0.01f, top + 0.032f, 0.22f, 0.05f, seed, true, 0.035f);   // over the duvet, same folds
    // pillows: two leaning on the headboard, two plump ones in front
    for (float s : {-1.0f, 1.0f}) {
        float pz = s * W * 0.48f;
        blob(*m.pillow, at({0.2f, 0.74f, pz}) * mat4::rotate(quat::axisAngle({0, 0, 1}, -0.55f)), {0.07f, 0.24f, W * 0.46f}, 0.55f, 0.0f);
        blob(*m.pillow, at({0.42f, 0.66f, pz}) * mat4::rotate(quat::axisAngle({0, 0, 1}, -0.2f)), {0.2f, 0.075f, W * 0.43f}, 0.5f, 0.35f);
    }
    // tufted headboard: a padded panel with a grid of buttons, on a slim plinth
    blob(*m.headboard, at({-0.05f, 0.95f, 0}), {0.06f, 0.48f, W + 0.12f}, 0.2f, 0, 16, 32);
    for (int r = 0; r < 3; r++)
        for (int c = -3; c <= 3; c++) {
            if ((r + c) % 2) continue;
            blob(*m.button, at({0.012f, 0.72f + r * 0.2f, c * (W + 0.05f) / 3.5f}), {0.015f, 0.018f, 0.018f}, 0.7f, 0, 6, 8);
        }
}

}  // namespace soft
}  // namespace nl
