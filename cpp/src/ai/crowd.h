// Pedestrian population around the player: agents spawn on the navigation graph out of sight, walk A* routes
// on sidewalks / beach / parks, idle and sunbathe, keep their distance from each other and the player, glance
// at the player, and panic (flee) from danger. Outfits match the place (swimwear on the beach). Distance LOD.
#pragma once
#include "navgraph.h"
#include "../game/human.h"
#include <memory>

namespace nl {

class Crowd {
public:
    void init(const City& city, const NavGraph& nav, PhysicsWorld& phys, int count, uint64_t seed = 1);
    void update(float dt, vec3 playerPos, const Camera& cam);
    void submit(Renderer& r, vec3 camPos) const;
    /// danger at p (gunshot, crash): everyone within radius runs away
    void alarm(vec3 p, float radius);
    /// closest agent hit by a ray (for shooting); returns index or -1
    int raycast(vec3 origin, vec3 dir, float maxDist, vec3* hitPoint) const;
    Human* agentHuman(int i) { return agents[size_t(i)].h.get(); }
    size_t activeCount() const;
    size_t size() const { return agents.size(); }
    /// a named character who lives in the world (the hero you are not playing): never recycled, strolls the
    /// sidewalks at a relaxed pace, stops to look around; returns the agent index
    int addResident(std::unique_ptr<Human> h);
    /// take a resident back out of the crowd (e.g. to play them)
    std::unique_ptr<Human> removeResident(int index);

private:
    enum class State { Walk, Idle, Flee };
    struct Agent {
        std::unique_ptr<Human> h;
        std::vector<int> path;
        size_t wp = 0;
        State state = State::Idle;
        float timer = 0, speed = 1.3f, lane = 0;
        vec2 vel;
        Zone zone = Zone::Sidewalk;
        bool active = false;
        float groundY = 0;
        int groundTick = 0;
        bool resident = false;
    };
    const City* city = nullptr;
    const NavGraph* nav = nullptr;
    PhysicsWorld* phys = nullptr;
    Rng rng{1};
    std::vector<Agent> agents;
    void spawn(Agent& a, vec3 playerPos, const Camera& cam, bool initial);
    void chooseGoal(Agent& a, int fromNode, vec2 awayFrom = vec2(), bool flee = false);
};

}  // namespace nl
