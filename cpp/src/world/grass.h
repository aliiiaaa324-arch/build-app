// Wild-meadow grass (open-world style): instanced clumps of several plant species on grass / park areas.
//  - species: dense ground cover, tall wild grass, broad blades, seed-head stalks, wildflowers;
//    a low-frequency "meadow" noise field decides where grass grows tall vs. short
//  - two levels of detail (full blades near the camera, wide clump cards further out, then the ground
//    texture), each with a scale fade at its boundary so nothing pops
//  - placement is generated per 4 m tile from a hash of the tile, cached, and evicted when far away
//  - tiles are frustum-culled on the CPU; one instanced draw per species
//  - shading (uvMode 2): foliage translucency, per-blade colour variation, dry patches, seed heads and
//    petals; the vertex shader bends blades with gusts that roll across the field as waves
#pragma once
#include "../render/renderer.h"
#include <unordered_map>

namespace nl {

class City;

class GrassField {
public:
    enum Species { Cover = 0, Tall, Broad, Seed, Flower, FarCard, COUNT };

    void init(const City& city);
    /// rebuild the visible instance lists for this camera (aspect = viewport width / height)
    void update(const Camera& cam, float aspect);
    void submit(Renderer& r);
    int instances() const;
    /// meadow factor 0 (short grass) .. 1 (tall wild grass) at a point
    static float meadow(float x, float z);

    float nearRadius = 20.0f, farRadius = 55.0f;
    float density = 7.0f;         // clumps per square metre (near LOD); lower on weaker GPUs

private:
    struct Spot {
        vec3 p;
        float rnd;
        uint8_t species;
        float height;             // meadow height multiplier
    };
    struct Tile {
        std::vector<Spot> spots;
        bool any = false;
    };
    static constexpr float TILE = 4.0f;
    const City* city = nullptr;
    Mesh meshes[COUNT];
    std::vector<mat4> inst[COUNT];
    Material mat;
    std::unordered_map<int64_t, Tile> tiles;
    vec3 boundsMin, boundsMax;
    const Tile& tile(int tx, int tz);
};

}  // namespace nl
