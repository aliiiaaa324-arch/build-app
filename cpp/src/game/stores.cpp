#include "stores.h"
#include "../render/ui.h"
#include "../../third_party/json.hpp"
#include "../../third_party/stb_image.h"
#include <cstdio>
#include <map>

namespace nl {

using json = nlohmann::json;

// ---------------------------------------------------------------------------------------------------------------
// sign text: the UI's glyph atlas (alpha = coverage) sampled into an RGBA texture
Texture* signTexture(const std::string& key, const std::string& utf8, int w, int h, vec3 bg, vec3 fg) {
    struct Font { json d; std::vector<uint8_t> px; int aw = 0, ah = 0; bool ok = false; };
    static Font F;
    if (!F.ok) {
        F.d = json::parse(Assets::readText("ui/font.json"), nullptr, false);
        std::vector<uint8_t> bytes;
        if (!F.d.is_discarded() && Assets::read("ui/font.png", bytes)) {
            int n;
            uint8_t* p = stbi_load_from_memory(bytes.data(), int(bytes.size()), &F.aw, &F.ah, &n, 4);
            if (p) { F.px.assign(p, p + size_t(F.aw) * F.ah * 4); stbi_image_free(p); F.ok = true; }
        }
    }
    std::vector<float> cov(size_t(w) * h, 0.0f);
    if (F.ok) {
        std::vector<uint32_t> cps = UI::shape(utf8);
        const json& G = F.d["glyphs"];
        float size = h * 0.62f, total = 0;
        for (uint32_t c : cps) { auto it = G.find(std::to_string(c)); total += (it != G.end() ? float((*it)[8]) : 0.5f) * size; }
        if (total > w * 0.9f) size *= w * 0.9f / total, total = w * 0.9f;
        float pen = (w - total) * 0.5f, base = h * 0.5f + size * 0.34f;
        for (uint32_t c : cps) {
            auto it = G.find(std::to_string(c));
            if (it == G.end()) { pen += 0.5f * size; continue; }
            const json& g = *it;
            float ax = g[0], ay = g[1], aw = g[2], ah = g[3], l = g[4], t = g[5], gw = g[6], gh = g[7], adv = g[8];
            float x0 = pen + l * size, y0 = base + t * size, dw = gw * size, dh = gh * size;
            for (int y = std::max(0, int(y0)); y < std::min(h, int(y0 + dh) + 1); y++)
                for (int x = std::max(0, int(x0)); x < std::min(w, int(x0 + dw) + 1); x++) {
                    float u = (x + 0.5f - x0) / dw, v = (y + 0.5f - y0) / dh;
                    if (u < 0 || v < 0 || u > 1 || v > 1) continue;
                    float sx = ax + u * aw - 0.5f, sy = ay + v * ah - 0.5f;
                    int ix = int(std::floor(sx)), iy = int(std::floor(sy));
                    float fx = sx - ix, fy = sy - iy;
                    auto A = [&](int px, int py) { px = std::max(0, std::min(F.aw - 1, px)); py = std::max(0, std::min(F.ah - 1, py)); return F.px[(size_t(py) * F.aw + px) * 4 + 3] / 255.0f; };
                    float a = lerpf(lerpf(A(ix, iy), A(ix + 1, iy), fx), lerpf(A(ix, iy + 1), A(ix + 1, iy + 1), fx), fy);
                    float& o = cov[size_t(y) * w + x];
                    o = std::max(o, a);
                }
            pen += adv * size;
        }
    }
    std::vector<uint8_t> px(size_t(w) * h * 4);
    for (size_t i = 0; i < cov.size(); i++) {
        int y = int(i) / w;
        float edge = std::min(1.0f, std::min(float(y), float(h - 1 - y)) / (h * 0.06f));   // thin dark rim top/bottom
        vec3 c = lerp(bg * (0.55f + 0.45f * edge), fg, cov[i]);
        for (int k = 0; k < 3; k++) px[i * 4 + k] = uint8_t(clampf(std::pow(clampf(c[k], 0.0f, 1.0f), 1.0f / 2.2f), 0.0f, 1.0f) * 255.0f);
        px[i * 4 + 3] = 255;
    }
    return TextureCache::fromPixels(key, w, h, px.data(), true);
}

// ---------------------------------------------------------------------------------------------------------------
namespace {

struct Frame {
    vec2 c, al, out;
    vec3 W(float u, float y, float v) const { vec2 p = c + al * u + out * v; return vec3(p.x, y, p.y); }
    vec3 A() const { return vec3(al.x, 0, al.y); }
    vec3 O() const { return vec3(out.x, 0, out.y); }
};

struct Kit {
    std::map<Material*, MeshBuilder> b;
    const Frame* f = nullptr;
    PhysicsWorld* phys = nullptr;
    // box in lot space: centre (u, y, v), half sizes along / up / out
    void box(Material* m, float u, float y, float v, float hu, float hy, float hv, bool solid = false, vec4 col = vec4(1, 1, 1, 1)) {
        MeshBuilder& mb = b[m];
        mb.color = col;
        mb.box(f->W(u, y, v), f->A() * hu, vec3(0, hy, 0), f->O() * hv);
        mb.color = vec4(1, 1, 1, 1);
        if (solid && phys) {
            float yaw = std::atan2(-f->al.y, f->al.x);
            phys->addStaticBox(f->W(u, y, v), vec3(hu, hy, hv), quat::axisAngle(vec3(0, 1, 0), yaw));
        }
    }
    // upright panel facing the road (-out) at depth v: u0..u1, y0..y1, uv 0..1 (for signs, glass)
    void face(Material* m, float u0, float u1, float y0, float y1, float v) {
        vec3 q[4] = {f->W(u0, y0, v), f->W(u1, y0, v), f->W(u1, y1, v), f->W(u0, y1, v)};
        vec2 uv[4] = {vec2(0, 1), vec2(1, 1), vec2(1, 0), vec2(0, 0)};
        // the panel is seen from -out (the road side)
        b[m].quad(q, f->O() * -1.0f, uv);
    }
    void faceSide(Material* m, float v0, float v1, float y0, float y1, float u, float sideSign) {
        vec3 q[4] = {f->W(u, y0, v0), f->W(u, y0, v1), f->W(u, y1, v1), f->W(u, y1, v0)};
        vec2 uv[4] = {vec2(0, 1), vec2(1, 1), vec2(1, 0), vec2(0, 0)};
        b[m].quad(q, f->A() * sideSign, uv);
    }
    void cyl(Material* m, float u, float v, float y0, float y1, float r, int seg = 14) {
        MeshBuilder& mb = b[m];
        vec3 c0 = f->W(u, y0, v), c1 = f->W(u, y1, v);
        uint32_t base = uint32_t(mb.v.size());
        for (int i = 0; i <= seg; i++) {
            float a = TAU * i / seg;
            vec3 d(std::cos(a), 0, std::sin(a));
            mb.add(c0 + d * r, d, vec2(float(i) / seg, 1));
            mb.add(c1 + d * r, d, vec2(float(i) / seg, 0));
        }
        for (int i = 0; i < seg; i++) {
            uint32_t a = base + uint32_t(i * 2);
            vec3 d = mb.v[a].n;
            mb.tri(a, a + 2, a + 1, d);
            mb.tri(a + 1, a + 2, a + 3, d);
        }
    }
};

struct Brand { const char* name; const char* ar; vec3 color, accent; };

Brand brandOf(StoreKind k, bool ny) {
    switch (k) {
        case StoreKind::Fuel: return ny ? Brand{"GULFSTAR", "\xd9\x85\xd8\xad\xd8\xb7\xd8\xa9 \xd9\x88\xd9\x82\xd9\x88\xd8\xaf", {1.0f, 0.36f, 0.04f}, {0.04f, 0.12f, 0.45f}}
                                     : Brand{"NEON FUEL", "\xd9\x85\xd8\xad\xd8\xb7\xd8\xa9 \xd9\x88\xd9\x82\xd9\x88\xd8\xaf", {0.85f, 0.06f, 0.42f}, {0.02f, 0.55f, 0.6f}};
        case StoreKind::Convenience: return {"TIDEWATER 24/7", "\xd8\xa8\xd9\x82\xd8\xa7\xd9\x84\xd8\xa9 24/7", {0.05f, 0.5f, 0.22f}, {0.95f, 0.85f, 0.2f}};
        case StoreKind::Diner: return {"CORAL BURGER", "\xd9\x85\xd8\xb7\xd8\xb9\xd9\x85 \xd8\xa8\xd8\xb1\xd8\xba\xd8\xb1", {0.8f, 0.07f, 0.05f}, {1.0f, 0.75f, 0.1f}};
        case StoreKind::Clothes: return {"SUNSET THREADS", "\xd9\x85\xd8\xad\xd9\x84 \xd9\x85\xd9\x84\xd8\xa7\xd8\xa8\xd8\xb3", {0.45f, 0.12f, 0.55f}, {1.0f, 0.55f, 0.7f}};
        case StoreKind::Beauty: return {"VELVET BEAUTY", "محل مكياج", {0.92f, 0.62f, 0.7f}, {0.3f, 0.08f, 0.15f}};
        case StoreKind::Barber: return {"SHARP & CO BARBERS", "صالون حلاقة", {0.08f, 0.16f, 0.32f}, {0.85f, 0.12f, 0.12f}};
        default: return {"IRONSIDE ARMS", "\xd9\x85\xd8\xad\xd9\x84 \xd8\xa3\xd8\xb3\xd9\x84\xd8\xad\xd8\xa9", {0.12f, 0.12f, 0.13f}, {1.0f, 0.45f, 0.08f}};
    }
}

}  // namespace

Material* Stores::newMat(const Material& m) {
    mats.emplace_back(new Material(m));
    return mats.back().get();
}

void Stores::build(const City& city, PhysicsWorld& phys) {
    auto M = [&](vec3 tint, float rough, float metal = 0.0f) { Material m; m.tint = tint; m.roughness = rough; m.metallic = metal; return newMat(m); };
    Material* concrete = M({0.36f, 0.355f, 0.34f}, 0.92f);
    Material* white = M({0.78f, 0.78f, 0.76f}, 0.45f);
    Material* steel = M({0.55f, 0.56f, 0.58f}, 0.35f, 0.85f);
    Material* dark = M({0.03f, 0.032f, 0.035f}, 0.5f);
    Material* rubber = M({0.012f, 0.012f, 0.013f}, 0.9f);
    Material* curb = M({0.75f, 0.6f, 0.08f}, 0.6f);
    Material* wall = M({0.55f, 0.5f, 0.44f}, 0.85f);
    Material* goods = M({0.8f, 0.8f, 0.8f}, 0.6f);   // shelf products: vertex colours
    Material glassT;
    glassT.tint = vec3(0.02f, 0.025f, 0.03f); glassT.roughness = 0.04f; glassT.specular = 1.0f; glassT.opacity = 0.28f; glassT.twoSided = true; glassT.castShadow = false;
    Material* glass = newMat(glassT);
    Material glowT;
    glowT.tint = vec3(0.9f, 0.9f, 0.88f); glowT.emissive = TextureCache::solid(255, 246, 228); glowT.emission = 0.8f; glowT.roughness = 0.6f; glowT.castShadow = false;
    Material* glow = newMat(glowT);
    glowMats.push_back(glow);
    Rng rng(5150);
    int idx = 0, beautyLots = 0;
    for (const CityLot& lot : city.lots) {
        // keep every plot's frame the same handedness (u to the right as seen from the street), so signs read correctly
        vec2 al = lot.along;
        if (al.x * lot.out.y - al.y * lot.out.x > 0) al = al * -1.0f;
        Frame F{lot.c, al, lot.out};
        Kit k;
        k.f = &F;
        k.phys = &phys;
        StoreKind kind = StoreKind(lot.kind);
        // every other beauty plot is a barber's (haircuts for both heroes)
        if (kind == StoreKind::Beauty && (beautyLots++ & 1)) kind = StoreKind::Barber;
        Brand br = brandOf(kind, lot.ny);
        Store st;
        st.kind = kind;
        st.name = br.name;
        st.nameAr = br.ar;
        st.centre = F.W(0, 0, 0);
        st.front = F.O() * -1.0f;
        st.brand = br.color;
        Material bm; bm.tint = br.color; bm.roughness = 0.35f;
        Material* brandM = newMat(bm);
        Material am; am.tint = br.accent; am.roughness = 0.4f;
        Material* accentM = newMat(am);
        Material sm;
        sm.albedo = sm.emissive = signTexture("sign_" + std::to_string(idx), br.name, 1024, 160, br.color * 0.9f, vec3(1, 1, 1));
        sm.tint = vec3(1, 1, 1); sm.emission = 0.9f; sm.roughness = 0.4f; sm.castShadow = false;
        Material* signM = newMat(sm);
        glowMats.push_back(signM);
        float hw = lot.w * 0.5f, hd = lot.d * 0.5f;
        // the whole plot is paved (a little above the ground so it reads as a forecourt)
        k.box(concrete, 0, 0.0f, 0, hw, 0.04f, hd);
        if (kind == StoreKind::Fuel) {
            // ---- canopy over two pump islands, fascia in the brand colours, lit soffit
            float cv = -hd + 11.0f, ch = 5.2f;
            k.box(white, 0, ch, cv, 11.0f, 0.35f, 6.0f);
            k.box(brandM, 0, ch + 0.05f, cv - 6.05f, 11.1f, 0.42f, 0.06f);
            k.box(brandM, 0, ch + 0.05f, cv + 6.05f, 11.1f, 0.42f, 0.06f);
            k.box(brandM, -11.05f, ch + 0.05f, cv, 0.06f, 0.42f, 6.1f);
            k.box(brandM, 11.05f, ch + 0.05f, cv, 0.06f, 0.42f, 6.1f);
            k.box(accentM, 0, ch - 0.33f, cv - 6.1f, 11.1f, 0.05f, 0.05f);
            k.face(signM, -4.5f, 4.5f, ch - 0.3f, ch + 0.4f, cv - 6.13f);
            for (int i = 0; i < 6; i++)
                for (int j = 0; j < 2; j++) k.box(glow, -8.0f + i * 3.2f, ch - 0.37f, cv - 2.5f + j * 5.0f, 1.0f, 0.02f, 0.45f);
            for (float u : {-7.0f, 7.0f})
                for (float dv : {-2.2f, 2.2f}) { k.box(steel, u, ch * 0.5f, cv + dv, 0.22f, ch * 0.5f, 0.22f, true); k.box(brandM, u, 0.6f, cv + dv, 0.26f, 0.55f, 0.26f); }
            // ---- pump islands: raised curb, two dispensers each (display, nozzles, hoses), bollards
            for (float u : {-3.6f, 3.6f}) {
                k.box(curb, u, 0.14f, cv, 0.75f, 0.12f, 3.6f, true);
                k.box(concrete, u, 0.27f, cv, 0.65f, 0.02f, 3.5f);
                for (float dv : {-1.6f, 1.6f}) {
                    float v = cv + dv;
                    k.box(white, u, 1.1f, v, 0.42f, 0.85f, 0.32f, true);
                    k.box(brandM, u, 1.98f, v, 0.44f, 0.08f, 0.34f);
                    k.box(dark, u, 1.45f, v - 0.33f, 0.3f, 0.18f, 0.01f);
                    k.box(dark, u, 1.45f, v + 0.33f, 0.3f, 0.18f, 0.01f);
                    for (float s2 : {-0.25f, 0.0f, 0.25f}) {
                        k.box(rubber, u + s2, 1.05f, v - 0.36f, 0.04f, 0.09f, 0.04f);
                        k.box(rubber, u + s2 * 1.1f, 0.65f, v - 0.42f, 0.015f, 0.38f, 0.015f);
                    }
                    st.pumps.push_back(F.W(u + (u < 0 ? -2.4f : 2.4f), 0, v));
                }
                for (float dv : {-3.3f, 3.3f}) k.cyl(curb, u, cv + dv, 0.25f, 1.15f, 0.11f);
            }
            for (int i = 0; i < 4; i++) {
                PointLight L;
                L.pos = F.W(-6.0f + i * 4.0f, ch - 0.5f, cv);
                L.radius = 16.0f; L.color = vec3(55.0f, 55.0f, 52.0f);
                lamps.push_back(L);
            }
            // ---- kiosk at the back: block walls, glass front with the shop lit inside, sign, roof edge
            float kv = hd - 5.0f, kw = 8.0f;
            k.box(wall, 0, 2.1f, kv + 1.0f, kw, 2.1f, 3.0f, true);
            k.box(white, 0, 4.35f, kv + 0.9f, kw + 0.2f, 0.15f, 3.2f);
            k.box(brandM, 0, 3.85f, kv - 2.12f, kw + 0.2f, 0.4f, 0.12f);
            k.face(signM, -5.0f, 5.0f, 3.5f, 4.2f, kv - 2.25f);
            k.box(glow, 0, 1.9f, kv + 3.9f, kw - 0.5f, 1.7f, 0.05f);   // lit back wall behind the shelves
            for (int r = 0; r < 3; r++) {
                float sv = kv + 1.6f + r * 0.0f, su = -5.0f + r * 5.0f;
                k.box(white, su, 0.7f, sv, 1.6f, 0.7f, 0.45f);
                for (int sh = 0; sh < 3; sh++)
                    for (int p2 = 0; p2 < 6; p2++) {
                        vec3 cc = lin(vec3(rng.range(0.3f, 1.0f), rng.range(0.2f, 0.9f), rng.range(0.15f, 0.8f)));
                        k.box(goods, su - 1.35f + p2 * 0.54f, 0.35f + sh * 0.42f, sv - 0.42f, 0.22f, 0.14f, 0.06f, false, vec4(cc, 1));
                    }
            }
            k.box(dark, 4.6f, 0.55f, kv - 1.0f, 1.8f, 0.55f, 0.5f);   // counter
            k.face(glass, -kw, kw, 0.05f, 3.4f, kv - 2.0f);
            for (float u : {-kw, -2.7f, 2.7f, kw}) k.box(steel, u, 1.75f, kv - 2.0f, 0.06f, 1.7f, 0.06f);
            k.box(steel, 0, 3.45f, kv - 2.0f, kw, 0.06f, 0.06f);
            st.door = F.W(0, 0, kv - 3.2f);
            PointLight K; K.pos = F.W(0, 3.0f, kv - 3.0f); K.radius = 10.0f; K.color = vec3(60.0f, 55.0f, 48.0f);
            lamps.push_back(K);
            // ---- price pylon at the road corner: the brand sign and the price board
            float pu = hw - 2.0f, pv = -hd + 1.5f;
            k.box(dark, pu, 3.2f, pv, 0.25f, 3.2f, 0.25f, true);
            k.box(brandM, pu, 6.7f, pv, 1.6f, 0.9f, 0.22f);
            k.face(signM, pu - 1.5f, pu + 1.5f, 6.1f, 7.3f, pv - 0.23f);
            Material pm;
            pm.albedo = pm.emissive = signTexture("price_" + std::to_string(idx), lot.ny ? "REG 3.89   PREM 4.49" : "REG 3.29   PREM 3.99", 1024, 128, vec3(0.02f, 0.02f, 0.02f), vec3(1.0f, 0.55f, 0.1f));
            pm.emission = 1.2f; pm.castShadow = false;
            Material* priceM = newMat(pm);
            glowMats.push_back(priceM);
            k.box(dark, pu, 5.1f, pv, 1.6f, 0.55f, 0.2f);
            k.face(priceM, pu - 1.5f, pu + 1.5f, 4.65f, 5.55f, pv - 0.21f);
        } else {
            // ---- shop: building block, full glass storefront with the lit interior, awning, fascia sign
            float fv = -hd + 5.0f, bd = lot.d - 5.5f, bv = fv + bd * 0.5f, bh = 4.8f;
            vec3 wallC = kind == StoreKind::Guns ? vec3(0.18f, 0.17f, 0.16f) : (kind == StoreKind::Diner ? vec3(0.85f, 0.82f, 0.75f) : vec3(0.62f, 0.58f, 0.52f));
            Material wm2; wm2.tint = lin(wallC); wm2.roughness = 0.85f;
            Material* wallM = newMat(wm2);
            // back and side walls and a roof; the street side is the glass storefront (collision stays a solid block
            // set back behind the glass so the player stops at the window)
            k.box(wallM, 0, bh * 0.5f, bv + bd * 0.5f - 0.15f, hw - 1.0f, bh * 0.5f, 0.15f);
            k.box(wallM, -hw + 1.15f, bh * 0.5f, bv, 0.15f, bh * 0.5f, bd * 0.5f);
            k.box(wallM, hw - 1.15f, bh * 0.5f, bv, 0.15f, bh * 0.5f, bd * 0.5f);
            k.box(wallM, 0, bh - 0.15f, bv, hw - 1.0f, 0.15f, bd * 0.5f);
            k.box(wallM, 0, 3.9f, fv + 0.1f, hw - 1.0f, bh * 0.5f - 1.6f, 0.1f);
            k.box(concrete, 0, 0.06f, bv, hw - 1.1f, 0.02f, bd * 0.5f);
            {
                float yaw = std::atan2(-F.al.y, F.al.x);
                phys.addStaticBox(F.W(0, bh * 0.5f, bv + 0.1f), vec3(hw - 1.0f, bh * 0.5f, bd * 0.5f - 0.1f), quat::axisAngle(vec3(0, 1, 0), yaw));
            }
            k.box(dark, 0, bh + 0.1f, bv, hw - 0.9f, 0.12f, bd * 0.5f + 0.1f);
            k.box(brandM, 0, bh - 0.55f, fv - 0.12f, hw - 0.9f, 0.6f, 0.12f);
            k.face(signM, -hw + 1.5f, hw - 1.5f, bh - 1.1f, bh, fv - 0.25f);
            // awning: sloped brand-colour canopy with a scalloped edge
            {
                MeshBuilder& mb = k.b[accentM];
                vec3 q[4] = {F.W(-hw + 1.2f, 3.6f, fv - 0.2f), F.W(hw - 1.2f, 3.6f, fv - 0.2f), F.W(hw - 1.2f, 3.0f, fv - 2.0f), F.W(-hw + 1.2f, 3.0f, fv - 2.0f)};
                mb.quad(q, normalize(vec3(0, 1, 0) - F.O() * 0.3f));
                for (int i = 0; i < 12; i++) {
                    float u0 = -hw + 1.2f + (2.0f * hw - 2.4f) * i / 12.0f, u1 = -hw + 1.2f + (2.0f * hw - 2.4f) * (i + 1) / 12.0f;
                    vec3 t[4] = {F.W(u0, 3.0f, fv - 2.0f), F.W(u1, 3.0f, fv - 2.0f), F.W(u1, 2.72f, fv - 2.0f), F.W(u0, 2.72f, fv - 2.0f)};
                    mb.quad(t, F.O() * -1.0f);
                }
            }
            // lit interior: back wall, ceiling lights, fixtures by kind
            k.box(glow, 0, 1.8f, bv + bd * 0.5f - 1.2f, hw - 1.6f, 1.6f, 0.05f);
            for (int i = 0; i < 3; i++) k.box(glow, -hw * 0.5f + i * hw * 0.5f, 3.55f, fv + 2.0f, 0.8f, 0.02f, 0.3f);
            for (int r = 0; r < 3; r++) {
                float su = -hw * 0.55f + r * hw * 0.55f, sv = fv + 2.4f;
                if (kind == StoreKind::Diner) {   // booths and a counter
                    k.box(brandM, su, 0.55f, sv, 1.1f, 0.55f, 0.35f);
                    k.box(white, su, 0.75f, sv + 0.9f, 0.9f, 0.04f, 0.45f);
                } else if (kind == StoreKind::Clothes) {   // clothes rails
                    k.box(steel, su, 1.4f, sv, 1.3f, 0.02f, 0.02f);
                    for (int c2 = 0; c2 < 9; c2++) {
                        vec3 cc = lin(vec3(rng.range(0.2f, 1.0f), rng.range(0.1f, 0.8f), rng.range(0.2f, 0.9f)));
                        k.box(goods, su - 1.2f + c2 * 0.3f, 1.0f, sv, 0.04f, 0.38f, 0.22f, false, vec4(cc, 1));
                    }
                } else {   // shelving with products (guns: dark wall racks)
                    k.box(kind == StoreKind::Guns ? dark : white, su, 0.75f, sv, 1.4f, 0.75f, 0.4f);
                    for (int sh = 0; sh < 3; sh++)
                        for (int p2 = 0; p2 < 5; p2++) {
                            vec3 cc = kind == StoreKind::Guns ? vec3(0.03f, 0.03f, 0.03f) : lin(vec3(rng.range(0.3f, 1.0f), rng.range(0.2f, 0.9f), rng.range(0.15f, 0.8f)));
                            k.box(goods, su - 1.1f + p2 * 0.55f, 0.4f + sh * 0.45f, sv - 0.38f, 0.2f, 0.14f, 0.05f, false, vec4(cc, 1));
                        }
                }
            }
            k.box(dark, hw - 3.0f, 0.55f, fv + 1.2f, 1.2f, 0.55f, 0.4f);   // counter
            // storefront: glass panes in a dark frame, a door
            k.face(glass, -hw + 1.0f, hw - 1.0f, 0.05f, 3.6f, fv);
            for (float u = -hw + 1.0f; u <= hw - 0.9f; u += (2.0f * hw - 2.0f) / 4.0f) k.box(dark, u, 1.8f, fv, 0.07f, 1.8f, 0.07f);
            k.box(dark, 0, 3.62f, fv, hw - 1.0f, 0.07f, 0.07f);
            k.box(dark, 0, 0.08f, fv, hw - 1.0f, 0.08f, 0.08f);
            if (kind == StoreKind::Guns)   // security bars
                for (float u = -hw + 1.3f; u < hw - 1.0f; u += 0.28f) k.box(steel, u, 1.8f, fv - 0.12f, 0.015f, 1.75f, 0.015f);
            st.door = F.W(0, 0, fv - 1.4f);
            PointLight L; L.pos = F.W(0, 3.2f, fv - 1.8f); L.radius = 9.0f; L.color = br.color * 40.0f + vec3(30.0f, 28.0f, 25.0f);
            lamps.push_back(L);
        }
        // upload this store's parts (one per material), bounds for culling
        for (auto& [m, mb] : k.b) {
            if (mb.idx.empty()) continue;
            Part p;
            p.mesh = mb.build();
            p.mat = m;
            mb.bounds(p.bmin, p.bmax);
            parts.push_back(std::move(p));
        }
        list.push_back(st);
        idx++;
    }
    std::fprintf(stderr, "stores: %zu built (%zu parts)\n", list.size(), parts.size());
}

void Stores::submit(Renderer& r, vec3 camPos) const {
    for (const Part& p : parts) {
        vec3 c = (p.bmin + p.bmax) * 0.5f;
        if (length(c - camPos) > 600.0f) continue;
        DrawItem d;
        d.mesh = &p.mesh;
        d.sub = p.mesh.subs.empty() ? SubMesh{0, p.mesh.indexCount, 0} : p.mesh.subs[0];
        d.mat = p.mat;
        d.model = mat4();
        d.hasBounds = true;
        d.bmin = p.bmin; d.bmax = p.bmax;
        r.submit(d);
    }
}

void Stores::setNight(float n) {
    for (Material* m : glowMats) m->emission = lerpf(0.9f, 1.8f, n);
}

int Stores::nearDoor(vec3 p, float r) const {
    for (size_t i = 0; i < list.size(); i++) if (length(vec2(list[i].door.x - p.x, list[i].door.z - p.z)) < r) return int(i);
    return -1;
}

int Stores::nearPump(vec3 p, float r) const {
    for (size_t i = 0; i < list.size(); i++)
        for (auto& q : list[i].pumps) if (length(vec2(q.x - p.x, q.z - p.z)) < r) return int(i);
    return -1;
}

}  // namespace nl
