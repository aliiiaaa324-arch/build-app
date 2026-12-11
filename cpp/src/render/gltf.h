// Minimal binary glTF (.glb) loader: triangle meshes with POSITION / NORMAL / TEXCOORD_0, node hierarchy
// (TRS or matrix), metallic-roughness materials with embedded textures. Enough for the CC0 vehicle and prop
// models; no skinning or animation (humans use their own format).
#pragma once
#include "renderer.h"
#include <string>
#include <vector>

namespace nl {

struct GltfPart {
    std::string node;               // name of the node that owns the mesh (e.g. "body", "wheel_FL")
    std::vector<Vertex> verts;      // in model space (node transforms applied)
    std::vector<uint32_t> idx;
    int material = -1;
};

struct GltfMaterial {
    std::string name;
    Texture* albedo = nullptr;
    Texture* normal = nullptr;
    Texture* rough = nullptr;       // roughness broadcast from the green channel of the packed map
    Texture* metal = nullptr;       // metalness broadcast from the blue channel
    Texture* emissive = nullptr;
    vec4 baseColor{1, 1, 1, 1};
    float roughness = 1, metallic = 1;
    vec3 emissiveFactor{0, 0, 0};
    bool blend = false, mask = false, doubleSided = false;
};

struct GltfModel {
    std::vector<GltfPart> parts;
    std::vector<GltfMaterial> materials;
    vec3 bmin{1e9f}, bmax{-1e9f};
    bool ok = false;
    /// load from the asset roots; textures are cached under the file name
    static GltfModel load(const std::string& rel, int scene = -1);   // scene -1: the file's default scene
    /// raw albedo image of the first material (rgba8), for glass detection by colour
    std::vector<uint8_t> albedoPixels;
    int albedoW = 0, albedoH = 0;
};

}  // namespace nl
