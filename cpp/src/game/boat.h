// Watercraft: a speedboat (centre console, outboard) and a jet ski, both modelled in code (lofted V hulls).
// Arcade planing physics on the water surface: thrust and quadratic drag, speed-dependent steering (a jet ski only
// turns under thrust), slip, bow lift while getting on the plane, lean into turns, heave / pitch / roll on the swell.
// Boats cannot cross onto land: the hull stops (and bounces) at the shore.
#pragma once
#include "../render/renderer.h"
#include "../world/geometry.h"
#include <functional>
#include <vector>

namespace nl {

enum class BoatType { Speedboat, JetSki };

class Boat {
public:
    void create(BoatType t, vec3 at, float yaw, vec3 color);
    /// throttle -1..1 (negative = reverse), steer -1..1 (right +)
    void drive(float throttle, float steer) { thr = clampf(throttle, -1, 1); str = clampf(steer, -1, 1); }
    void update(float dt, float time, const std::function<bool(float, float)>& water);
    void submit(Renderer& r) const;
    /// simple AI: cruise a circle around `centre` (radius from the start point)
    void cruise(vec2 centre) { ai = true; aiCentre = centre; aiR = length(vec2(pos.x, pos.z) - centre); }

    vec3 position() const { return pos; }
    vec3 forward() const { return vec3(std::cos(yaw), 0, -std::sin(yaw)); }
    float heading() const { return yaw; }
    float speed() const { return v; }
    /// where the driver sits (world) and the matching pose: seated (jet ski astride, boat at the console)
    vec3 seat() const;
    mat4 transform() const { return xf; }
    BoatType type = BoatType::Speedboat;
    bool occupied = false;
    float size = 6.4f;   // hull length (m)

private:
    MeshBuilder hullB, softB, glassB, metalB;
    Mesh hull, soft, glass, metal;
    Material hullM, softM, glassM, metalM;
    vec3 pos;
    float yaw = 0, v = 0, slip = 0, yawRate = 0, pitch = 0, roll = 0, heave = 0, thr = 0, str = 0;
    bool ai = false;
    vec2 aiCentre;
    float aiR = 0;
    mat4 xf;
    // wake: stern positions over the last seconds, drawn as a widening band of foam
    struct WakePt { vec3 p; vec3 side; float age; };
    std::vector<WakePt> wake;
    float wakeAcc = 0;
    mutable Mesh wakeMesh;
    mutable uint32_t wakeCount = 0;
    Material foamM;
    float topSpeed = 21.0f, thrust = 5.5f, turn = 0.9f;
    void buildSpeedboat(vec3 color);
    void buildJetSki(vec3 color);
};

}  // namespace nl
