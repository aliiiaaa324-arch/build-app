// Pedestrian navigation graph built from the city: sidewalk lanes on both sides of every road (split at
// intersections), crosswalk links between them, and walkable grids over the beach and parks. A* pathfinding.
#pragma once
#include "../world/city.h"
#include <unordered_map>

namespace nl {

enum class Zone : uint8_t { Sidewalk, Beach, Park };

struct NavNode {
    vec2 p;
    Zone zone;
    std::vector<int> nb;
};

class NavGraph {
public:
    void build(const City& city);
    int nearest(vec2 p, float maxDist = 40.0f) const;
    /// A* shortest path; returns node ids from start to goal (empty if unreachable)
    std::vector<int> path(int from, int to) const;
    /// random node within [rmin, rmax] of p, optionally restricted to a zone
    int randomNear(Rng& rng, vec2 p, float rmin, float rmax, int zone = -1) const;
    const NavNode& node(int i) const { return nodes[size_t(i)]; }
    size_t size() const { return nodes.size(); }
    size_t edgeCount() const;
    /// manual construction (custom areas, tests): add a node / connect two nodes both ways
    int add(vec2 p, Zone z);
    void link(int a, int b);
private:
    std::vector<NavNode> nodes;
    std::unordered_map<int64_t, std::vector<int>> grid;
    static constexpr float CELL = 16.0f;
    static int64_t key(int x, int y) { return (int64_t(x) << 32) ^ (int64_t(uint32_t(y))); }
    template <class F> void forNear(vec2 p, float r, F f) const;
};

}  // namespace nl
