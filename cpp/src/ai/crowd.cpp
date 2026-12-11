#include "crowd.h"
#include "../game/rigged.h"
#include <cstdio>
#include <cmath>
#include <cstdio>

namespace nl {

void Crowd::init(const City& c, const NavGraph& n, PhysicsWorld& p, int count, uint64_t seed) {
    city = &c;
    nav = &n;
    phys = &p;
    rng = Rng(seed);
    agents.resize(size_t(count));
}

size_t Crowd::activeCount() const {
    size_t k = 0;
    for (auto& a : agents) k += a.active ? 1 : 0;
    return k;
}

void Crowd::chooseGoal(Agent& a, int from, vec2 away, bool flee) {
    if (from < 0) return;
    vec2 p = nav->node(from).p;
    int goal;
    if (flee) {
        vec2 dir = normalize(p - away);
        if (length(dir) < 0.1f) dir = vec2(1, 0);
        goal = nav->randomNear(rng, p + dir * 70.0f, 0.0f, 35.0f);
    } else {
        // mostly stay in the same kind of place (beach people stay on the beach)
        int zone = rng.uniform() < 0.8f ? int(a.zone) : -1;
        goal = a.resident ? nav->randomNear(rng, p, 15.0f, 60.0f, zone) : nav->randomNear(rng, p, 25.0f, 110.0f, zone);
    }
    a.path = nav->path(from, goal);
    a.wp = a.path.size() > 1 ? 1 : 0;
    a.state = a.path.size() > 1 ? (flee ? State::Flee : State::Walk) : State::Idle;
    if (a.state == State::Idle) a.timer = rng.range(2.0f, 6.0f);
}

void Crowd::spawn(Agent& a, vec3 playerPos, const Camera& cam, bool initial) {
    vec2 pp(playerPos.x, playerPos.z);
    vec3 fwd = normalize(cam.target - cam.pos);
    int node = -1;
    for (int tries = 0; tries < 12 && node < 0; tries++) {
        int c = nav->randomNear(rng, pp, initial ? 6.0f : 45.0f, initial ? 90.0f : 110.0f);
        if (c < 0) continue;
        vec2 d = nav->node(c).p - pp;
        // pop in only where the camera is not looking (except when filling the world at start)
        if (!initial && dot(normalize(vec3(d.x, 0, d.y)), vec3(fwd.x, 0, fwd.z)) > 0.25f) continue;
        node = c;
    }
    if (node < 0) return;
    const NavNode& nn = nav->node(node);
    a.zone = nn.zone;
    float swimP = a.zone == Zone::Beach ? 0.92f : (a.zone == Zone::Park ? 0.35f : 0.06f);
    bool female = rng.uniform() < 0.5f;
    Outfit o = rng.uniform() < swimP ? Outfit::Swim : Outfit::Street;
    a.h = std::make_unique<Human>();
    Look look = Look::random(rng, female, o);
    look.rig.clear();
    {
        // generated people (characters/ara/pNN.glb, odd numbers men): chosen by the place they suit - everyday clothes on
        // the streets and in parks, suits mostly downtown sidewalks, swimwear on the beach - and never two of the same
        // person in view at once (the least-used one wins; when all are out, a morphable person instead)
        int lo = 1, hi = 14;                                         // casual
        if (a.zone == Zone::Beach) { lo = 23; hi = 30; }
        else if (a.zone == Zone::Sidewalk && rng.uniform() < 0.3f) { lo = 15; hi = 22; }   // business
        if (rng.uniform() < 0.8f) {
            int best = -1, bestUse = 1 << 30;
            int start = int(rng.next() % unsigned(hi - lo + 1));
            for (int k = 0; k <= hi - lo; k++) {
                int i = lo + (start + k) % (hi - lo + 1);
                char path[48]; std::snprintf(path, sizeof(path), "characters/ara/p%02d.glb", i);
                int use = 0;
                for (const Agent& b : agents) if (b.active && b.h && b.h->look.rig == path) use++;
                if (use < bestUse) { bestUse = use; best = i; }
            }
            if (best > 0 && bestUse == 0) {
                char path[48]; std::snprintf(path, sizeof(path), "characters/ara/p%02d.glb", best);
                if (RigModel* rm = RigModel::get(path)) {
                    look.rig = path;
                    look.female = best % 2 == 0;
                    look.height = rm->naturalHeight();
                }
            }
        }
    }
    a.h->setLook(look, false);
    a.h->pos = vec3(nn.p.x + rng.range(-1, 1), 0, nn.p.y + rng.range(-1, 1));
    a.groundY = phys->groundHeight(a.h->pos.x, a.h->pos.z, 3.0f);
    a.h->pos.y = a.groundY;
    a.h->yaw = rng.uniform() * TAU;
    PhysicsWorld* pw = phys;
    a.h->attachPhysics(pw, [pw](float x, float z, vec3* n) { return pw->groundHeight(x, z, 3.0f, n); });
    a.speed = rng.range(1.05f, 1.5f);
    a.lane = rng.range(-0.9f, 0.9f);
    a.vel = vec2();
    a.active = true;
    a.groundTick = int(rng.next() % 8);
    // beachgoers often just stand / sunbathe for a while
    if (a.zone == Zone::Beach && rng.uniform() < 0.5f) { a.state = State::Idle; a.timer = rng.range(8.0f, 40.0f); a.path.clear(); }
    else chooseGoal(a, node);
}

int Crowd::addResident(std::unique_ptr<Human> h) {
    Agent a;
    a.h = std::move(h);
    a.resident = true;
    a.active = true;
    vec2 p(a.h->pos.x, a.h->pos.z);
    a.groundY = phys->groundHeight(p.x, p.y, a.h->pos.y + 3.0f);
    a.h->pos.y = a.groundY;
    PhysicsWorld* pw = phys;
    a.h->attachPhysics(pw, [pw](float x, float z, vec3* n) { return pw->groundHeight(x, z, 3.0f, n); });
    a.speed = 1.25f;
    a.lane = 0.4f;
    int node = nav->nearest(p);
    a.zone = nav->node(node).zone;
    a.state = State::Idle;
    a.timer = 2.0f;
    agents.push_back(std::move(a));
    return int(agents.size()) - 1;
}

std::unique_ptr<Human> Crowd::removeResident(int index) {
    if (index < 0 || size_t(index) >= agents.size() || !agents[size_t(index)].resident) return nullptr;
    std::unique_ptr<Human> h = std::move(agents[size_t(index)].h);
    agents.erase(agents.begin() + index);
    return h;
}

void Crowd::alarm(vec3 p, float radius) {
    vec2 c(p.x, p.z);
    for (auto& a : agents) {
        if (!a.active || a.h->dead) continue;
        vec2 ap(a.h->pos.x, a.h->pos.z);
        if (length(ap - c) > radius) continue;
        chooseGoal(a, nav->nearest(ap), c, true);
        a.timer = rng.range(8.0f, 14.0f);
        a.speed = rng.range(4.2f, 5.6f);
    }
}

void Crowd::update(float dt, vec3 playerPos, const Camera& cam) {
    vec2 pp(playerPos.x, playerPos.z);
    // keep the population topped up around the player
    bool initial = activeCount() == 0;
    for (auto& a : agents) {
        if (a.active) {
            float d = length(vec2(a.h->pos.x, a.h->pos.z) - pp);
            if (d > 150.0f && !a.resident) a.active = false;   // recycle
        }
        if (!a.active && !a.resident) spawn(a, playerPos, cam, initial);
    }
    for (size_t i = 0; i < agents.size(); i++) {
        Agent& a = agents[i];
        if (!a.active) continue;
        Human& h = *a.h;
        vec2 p(h.pos.x, h.pos.z);
        float camDist = length(h.pos - cam.pos);
        h.lod = camDist < 25.0f ? 0 : (camDist < 70.0f ? 1 : 2);
        if (h.dead) { h.update(dt); continue; }
        vec2 desired;
        if (a.state == State::Idle) {
            a.timer -= dt;
            if (a.timer <= 0) chooseGoal(a, nav->nearest(p));
        } else if (a.wp < a.path.size()) {
            // follow the route with a personal lane offset (people don't walk single-file)
            vec2 cur = nav->node(a.path[a.wp]).p;
            vec2 prev = nav->node(a.path[a.wp > 0 ? a.wp - 1 : 0]).p;
            vec2 seg = normalize(cur - prev);
            vec2 side(-seg.y, seg.x);
            vec2 target = cur + side * (a.state == State::Flee ? 0.0f : a.lane);
            vec2 to = target - p;
            float dist = length(to);
            if (dist < 1.6f) {
                a.wp++;
                if (a.wp >= a.path.size()) {
                    if (a.state == State::Flee) { a.speed = rng.range(1.05f, 1.5f); }
                    a.state = State::Idle;
                    a.timer = a.zone == Zone::Beach ? rng.range(6.0f, 30.0f) : rng.range(1.0f, 8.0f);
                }
            }
            desired = dist > 1e-3f ? to / dist * a.speed : vec2();
            if (a.state == State::Flee) {
                a.timer -= dt;
                if (a.timer < 0) a.speed = std::max(1.3f, a.speed - dt * 1.5f);
            }
        }
        // separation from neighbours and the player
        vec2 push;
        for (size_t j = 0; j < agents.size(); j++) {
            if (j == i || !agents[j].active) continue;
            vec2 o(agents[j].h->pos.x, agents[j].h->pos.z);
            vec2 d = p - o;
            float l = length(d);
            if (l < 1.1f && l > 1e-4f) push = push + d / l * ((1.1f - l) * 2.5f);
        }
        vec2 dp = p - pp;
        float dpl = length(dp);
        if (dpl < 1.6f && dpl > 1e-4f) push = push + dp / dpl * ((1.6f - dpl) * 3.0f);
        vec2 want = desired + push;
        a.vel = a.vel + (want - a.vel) * damp(6.0f, dt);
        float spd = length(a.vel);
        if (spd > 0.05f) {
            vec2 np = p + a.vel * dt;
            // never step onto the asphalt unless crossing at a crosswalk node
            h.pos.x = np.x;
            h.pos.z = np.y;
            float yawWant = std::atan2(a.vel.x, a.vel.y);
            h.yaw += wrapAngle(yawWant - h.yaw) * damp(7.0f, dt);
        }
        if (++a.groundTick % 4 == 0) a.groundY = phys->groundHeight(h.pos.x, h.pos.z, h.pos.y + 0.6f);
        h.pos.y += (a.groundY - h.pos.y) * damp(12.0f, dt);
        h.speed = spd;
        // glance at the player when close (people notice you)
        vec3 head = playerPos + vec3(0, 1.6f, 0);
        if (dpl < 5.0f && h.lod == 0 && a.state != State::Flee) h.lookAt(&head);
        else h.lookAt(nullptr);
        h.update(dt);
    }
}

void Crowd::submit(Renderer& r, vec3 camPos) const {
    for (auto& a : agents)
        if (a.active && length(a.h->pos - camPos) < 160.0f) a.h->submit(r);
}

int Crowd::raycast(vec3 o, vec3 dir, float maxDist, vec3* hitPoint) const {
    int best = -1;
    float bt = maxDist;
    for (size_t i = 0; i < agents.size(); i++) {
        auto& a = agents[i];
        if (!a.active || a.h->dead) continue;
        // body as a vertical capsule (radius 0.3 m, feet to head)
        vec3 base = a.h->pos;
        for (float y = 0.3f; y <= a.h->look.height - 0.1f; y += 0.35f) {
            vec3 c = base + vec3(0, y, 0);
            vec3 oc = o - c;
            float b = dot(oc, dir), cc = dot(oc, oc) - 0.09f;
            float disc = b * b - cc;
            if (disc < 0) continue;
            float t = -b - std::sqrt(disc);
            if (t > 0 && t < bt) { bt = t; best = int(i); if (hitPoint) *hitPoint = o + dir * t; }
        }
    }
    return best;
}

}  // namespace nl
