#include "gltf.h"
#include "../../third_party/json.hpp"
#include "../../third_party/stb_image.h"
#include <cstring>
#include <cctype>
#include <functional>
#include <algorithm>
#include <cstdio>

namespace nl {
using json = nlohmann::json;

static mat4 nodeMatrix(const json& n) {
    if (n.contains("matrix")) {
        mat4 m;
        for (int i = 0; i < 16; i++) m.m[i] = n["matrix"][i].get<float>();
        return m;
    }
    mat4 t, r, s;
    if (n.contains("translation")) t = mat4::translate(vec3(n["translation"][0], n["translation"][1], n["translation"][2]));
    if (n.contains("rotation")) {
        quat q; q.x = n["rotation"][0]; q.y = n["rotation"][1]; q.z = n["rotation"][2]; q.w = n["rotation"][3];
        r = mat4::rotate(q);
    }
    if (n.contains("scale")) s = mat4::scale(vec3(n["scale"][0], n["scale"][1], n["scale"][2]));
    return t * r * s;
}

GltfModel GltfModel::load(const std::string& rel, int sceneIndex) {
    GltfModel M;
    std::vector<uint8_t> f;
    if (!Assets::read(rel, f) || f.size() < 20 || std::memcmp(f.data(), "glTF", 4) != 0) {
        std::fprintf(stderr, "glb missing or invalid: %s\n", rel.c_str());
        return M;
    }
    uint32_t jlen; std::memcpy(&jlen, &f[12], 4);
    json J = json::parse(f.begin() + 20, f.begin() + 20 + jlen);
    size_t binOff = 20 + jlen + 8;
    const uint8_t* bin = binOff <= f.size() ? f.data() + binOff : nullptr;
    auto view = [&](int bv, size_t& len) -> const uint8_t* {
        const json& v = J["bufferViews"][bv];
        len = v.value("byteLength", 0);
        return bin + v.value("byteOffset", 0);
    };
    // textures: decode each (image, channel, srgb) once
    auto tex = [&](int ti, bool srgb, int channel) -> Texture* {
        if (ti < 0 || !J.contains("textures")) return nullptr;
        int img = J["textures"][ti].value("source", -1);
        if (img < 0) return nullptr;
        const json& im = J["images"][img];
        if (!im.contains("bufferView")) return nullptr;
        size_t len; const uint8_t* p = view(im["bufferView"], len);
        char key[64]; std::snprintf(key, sizeof(key), "#%d%c%d", img, srgb ? 's' : 'l', channel);
        return TextureCache::fromMemory(rel + key, p, len, srgb, channel);
    };
    if (J.contains("materials"))
        for (const json& m : J["materials"]) {
            GltfMaterial g;
            g.name = m.value("name", "");
            const json pbr = m.value("pbrMetallicRoughness", json::object());
            if (pbr.contains("baseColorFactor")) g.baseColor = vec4(pbr["baseColorFactor"][0], pbr["baseColorFactor"][1], pbr["baseColorFactor"][2], pbr["baseColorFactor"][3]);
            g.roughness = pbr.value("roughnessFactor", 1.0f);
            g.metallic = pbr.value("metallicFactor", 1.0f);
            if (pbr.contains("baseColorTexture")) g.albedo = tex(pbr["baseColorTexture"]["index"], true, -1);
            if (pbr.contains("metallicRoughnessTexture")) {
                int ti = pbr["metallicRoughnessTexture"]["index"];
                g.rough = tex(ti, false, 1);
                g.metal = tex(ti, false, 2);
            }
            if (m.contains("normalTexture")) g.normal = tex(m["normalTexture"]["index"], false, -1);
            if (m.contains("emissiveTexture")) g.emissive = tex(m["emissiveTexture"]["index"], true, -1);
            if (m.contains("emissiveFactor")) g.emissiveFactor = vec3(m["emissiveFactor"][0], m["emissiveFactor"][1], m["emissiveFactor"][2]);
            if (m.contains("extensions") && m["extensions"].contains("KHR_materials_emissive_strength"))
                g.emissiveFactor = g.emissiveFactor * float(m["extensions"]["KHR_materials_emissive_strength"].value("emissiveStrength", 1.0));
            std::string am = m.value("alphaMode", "OPAQUE");
            g.blend = am == "BLEND"; g.mask = am == "MASK";
            g.doubleSided = m.value("doubleSided", false);
            {
                // bare metals (alloy rims, chrome trim) exported with a tinted, non-metallic factor read as gold
                // plastic: make them neutral metal, as real aluminium and chrome are
                std::string ln = g.name;
                for (char& c : ln) c = char(std::tolower((unsigned char)c));
                if (ln.find("aluminum") != std::string::npos || ln.find("aluminium") != std::string::npos ||
                    ln.find("chrome") != std::string::npos) {
                    float l = std::clamp(0.2126f * g.baseColor.x + 0.7152f * g.baseColor.y + 0.0722f * g.baseColor.z, 0.55f, 0.9f);
                    g.baseColor = vec4(l, l, l * 1.01f, g.baseColor.w);
                    g.metallic = 1.0f;
                    g.roughness = std::clamp(g.roughness, 0.18f, 0.4f);
                }
            }
            M.materials.push_back(g);
        }
    // the first material's albedo pixels (vehicle atlases: used to find the dark window glass)
    if (J.contains("materials") && !J["materials"].empty()) {
        const json pbr = J["materials"][0].value("pbrMetallicRoughness", json::object());
        if (pbr.contains("baseColorTexture")) {
            int img = J["textures"][int(pbr["baseColorTexture"]["index"])].value("source", -1);
            if (img >= 0 && J["images"][img].contains("bufferView")) {
                size_t len; const uint8_t* p = view(J["images"][img]["bufferView"], len);
                int w, h, k;
                uint8_t* px = stbi_load_from_memory(p, int(len), &w, &h, &k, 4);
                if (px) { M.albedoPixels.assign(px, px + size_t(w) * h * 4); M.albedoW = w; M.albedoH = h; stbi_image_free(px); }
            }
        }
    }
    auto accessor = [&](int ai, int& count, int& comps, int& ctype, int& stride, bool& norm) -> const uint8_t* {
        const json& a = J["accessors"][ai];
        count = a["count"]; ctype = a["componentType"]; norm = a.value("normalized", false);
        std::string t = a["type"];
        comps = t == "SCALAR" ? 1 : t == "VEC2" ? 2 : t == "VEC3" ? 3 : t == "VEC4" ? 4 : 16;
        const json& v = J["bufferViews"][int(a["bufferView"])];
        int csz = (ctype == 5126 || ctype == 5125) ? 4 : (ctype == 5123 || ctype == 5122) ? 2 : 1;
        stride = v.value("byteStride", 0); if (!stride) stride = csz * comps;
        return bin + v.value("byteOffset", 0) + a.value("byteOffset", 0);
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
    std::function<void(int, mat4)> visit = [&](int ni, mat4 parent) {
        const json& n = J["nodes"][ni];
        mat4 w = parent * nodeMatrix(n);
        mat4 nm = w.inverse().transposed();
        if (n.contains("mesh")) {
            for (const json& pr : J["meshes"][int(n["mesh"])]["primitives"]) {
                if (pr.value("mode", 4) != 4) continue;
                GltfPart part; part.node = n.value("name", ""); part.material = pr.value("material", -1);
                const json& at = pr["attributes"];
                int cnt, comps, ct, st; bool no;
                const uint8_t* P = accessor(at["POSITION"], cnt, comps, ct, st, no);
                part.verts.resize(cnt);
                for (int i = 0; i < cnt; i++) {
                    const uint8_t* q = P + size_t(i) * st;
                    vec3 v(readF(q, ct, no, 0), readF(q, ct, no, 1), readF(q, ct, no, 2));
                    part.verts[i].p = w.point(v);
                    M.bmin = min(M.bmin, part.verts[i].p); M.bmax = max(M.bmax, part.verts[i].p);
                }
                if (at.contains("NORMAL")) {
                    const uint8_t* N = accessor(at["NORMAL"], cnt, comps, ct, st, no);
                    for (int i = 0; i < cnt; i++) { const uint8_t* q = N + size_t(i) * st; part.verts[i].n = normalize(nm.dir(vec3(readF(q, ct, no, 0), readF(q, ct, no, 1), readF(q, ct, no, 2)))); }
                }
                if (at.contains("TEXCOORD_0")) {
                    const uint8_t* T = accessor(at["TEXCOORD_0"], cnt, comps, ct, st, no);
                    for (int i = 0; i < cnt; i++) { const uint8_t* q = T + size_t(i) * st; part.verts[i].uv = vec2(readF(q, ct, no, 0), readF(q, ct, no, 1)); }
                }
                if (pr.contains("indices")) {
                    int ic; const uint8_t* I = accessor(pr["indices"], ic, comps, ct, st, no);
                    part.idx.resize(ic);
                    for (int i = 0; i < ic; i++) {
                        if (ct == 5125) std::memcpy(&part.idx[i], I + size_t(i) * 4, 4);
                        else part.idx[i] = uint32_t(readF(I, ct, false, i));
                    }
                } else {
                    part.idx.resize(cnt);
                    for (int i = 0; i < cnt; i++) part.idx[i] = i;
                }
                // flat normals when the file has none
                if (!at.contains("NORMAL"))
                    for (size_t t = 0; t + 2 < part.idx.size(); t += 3) {
                        Vertex &a = part.verts[part.idx[t]], &b = part.verts[part.idx[t + 1]], &c = part.verts[part.idx[t + 2]];
                        vec3 fn = normalize(cross(b.p - a.p, c.p - a.p));
                        a.n = b.n = c.n = fn;
                    }
                M.parts.push_back(std::move(part));
            }
        }
        if (n.contains("children")) for (int c : n["children"]) visit(c, w);
    };
    int scene = sceneIndex >= 0 ? sceneIndex : J.value("scene", 0);
    if (J.contains("scenes")) for (int ni : J["scenes"][scene]["nodes"]) visit(ni, mat4());
    M.ok = !M.parts.empty();
    return M;
}

}  // namespace nl
