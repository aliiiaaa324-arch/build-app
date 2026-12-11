// Wild animals around the player: flocks of seagulls on the beaches and pigeons on the streets and plazas. Birds peck
// at the ground, take off when you come close, run or shoot, circle as a flock (separation / alignment / cohesion) and
// land again once it is quiet. Procedural bodies with flapping wings, rebuilt into one dynamic mesh each frame.
#pragma once
#include "../render/renderer.h"
#include "city.h"
#include <functional>

namespace nl {

class Wildlife {
public:
    void init(const City& city, uint64_t seed);
    /// threat: where the player is and how scary (0 calm .. 1 running / shooting)
    void update(float dt, vec3 player, float threat, const std::function<float(float, float)>& groundY);
    /// a loud event (gunshot, crash): every bird within radius takes off
    void scare(vec3 p, float radius);
    void submit(Renderer& r, vec3 camPos);
    size_t count() const { return birds.size(); }
    /// where a flock is (for test shots); false if none
    bool flockAt(int i, vec3& out) const { if (i >= int(flocks.size())) return false; out = flocks[size_t(i)].home; return true; }

private:
    struct Bird {
        vec3 p, v;
        int flock = 0;
        bool flying = false;
        float flap = 0, timer = 0, yaw = 0, peck = 0;
        bool gull = false;
    };
    struct Flock { vec3 home; float radius = 8; bool gull = false; float calm = 0; };
    std::vector<Bird> birds;
    std::vector<Flock> flocks;
    const City* city = nullptr;
    Rng rng{3};
    Mesh mesh;
    Material gullMat, pigeonMat;
    std::vector<Vertex> scratchV;
    void placeFlocks(vec3 around);
    vec3 lastCentre{1e9f, 0, 0};
};

}  // namespace nl
