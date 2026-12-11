// Road traffic: a directed lane graph built from the city's road polylines (right-hand traffic, one-way streets
// respected), traffic signals at every junction (two phases with amber and all-red), and AI drivers that follow
// lanes, choose turns at junctions, keep a gap to the car ahead (intelligent-driver-model acceleration), stop at
// red lights and for pedestrians / the player in front, and are recycled around the player.
#pragma once
#include "../game/vehicle.h"
#include "../world/city.h"
#include <functional>
#include <map>
#include <memory>

namespace nl {

struct LaneSeg {
    vec2 a, b;           // lane centre line (offset to the right of the road axis)
    int from, to;        // junction / end nodes
    float length;
    bool alongX;         // axis of the road (for the signal phase)
    float speedLimit;    // m/s
    float roadHalf;      // half width of the road
    float laneOff = 0;   // offset of the lane from the road axis
};

struct RoadNode {
    vec2 p;
    std::vector<int> out;    // lane segments leaving this node
    bool signal = false;     // junction with traffic lights
    float stopDist = 8.0f;   // stop line distance from the node centre
    float phaseOffset = 0;
};

class TrafficSystem {
public:
    void build(const City& city);
    void init(PhysicsWorld& w, int cars, uint64_t seed);
    /// obstacles (pedestrians, the player) the drivers must not run into
    void update(float dt, vec3 focus, const std::vector<vec3>& obstacles);
    void submit(Renderer& r, const Camera& cam);
    /// signal state for a road axis at a node: 0 green, 1 amber, 2 red
    int signalState(int node, bool alongX) const;
    /// nearest AI car within `radius` (index) or -1; take() hands it over (carjacking) and frees the slot
    int nearestCar(vec3 p, float radius) const;
    /// move any kerb-parked car away from p (a car of the player's was put there)
    void clearKerbNear(vec3 p, float radius);   // also keeps that spot free of parked cars afterwards
    std::unique_ptr<Vehicle> take(int i);
    Vehicle* car(int i) { return cars[size_t(i)].v.get(); }
    size_t size() const { return cars.size(); }
    const std::vector<LaneSeg>& lanes() const { return segs; }
    const std::vector<RoadNode>& nodes() const { return nodesV; }
    float clock = 0;
    static constexpr float CYCLE = 26.0f;   // green 10 s, amber 2.5 s, all red 0.5 s, per axis

private:
    struct Car {
        std::unique_ptr<Vehicle> v;
        int seg = -1, next = -1;
        float s = 0;            // distance along the segment
        float speed = 0, desired = 12;
        bool turning = false;   // on the curve through the junction
        float turnT = 0, turnLen = 1;
        vec2 t0, t1, t2;        // quadratic Bezier through the junction
        float aggressiveness = 1;
    };
    std::vector<LaneSeg> segs;
    std::vector<int> nearSegs;       // lanes within reach of the focus (recomputed as it moves): spawns pick from these
    vec3 nearAt{1e9f, 0, 1e9f};
    std::vector<std::pair<vec3, float>> keepClear;   // spots no parked car may take
    void refreshNear(vec3 focus);
    int pickSeg();
    std::vector<RoadNode> nodesV;
    std::vector<Car> cars;
    // cars parked along the kerb of wide streets near the player (varied models and colours; recycled as the player moves)
    struct Kerb { std::unique_ptr<Vehicle> v; };
    std::vector<Kerb> kerb;
    void parkKerb(Kerb& k, vec3 focus, bool anywhere);
    PhysicsWorld* phys = nullptr;
    Rng rng{7};
    vec3 lastFocus;
    std::vector<std::unique_ptr<Mesh>> signalMeshes;
    Material poleMat, lampOff, lampR, lampA, lampG;
    Mesh pole, lamp;
    int nodeAt(vec2 p);
    void spawn(Car& c, vec3 focus, bool anywhere);
    int pickNext(int seg);
    vec2 carPos(const Car& c, vec2* dir) const;
};

}  // namespace nl
