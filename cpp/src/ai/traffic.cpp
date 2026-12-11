#include "traffic.h"
#include <algorithm>
#include <cmath>

namespace nl {

static vec2 rightOf(vec2 d) { return vec2(-d.y, d.x); }   // x/z plane, y up: right-hand side of a heading

int TrafficSystem::nodeAt(vec2 p) {
    for (size_t i = 0; i < nodesV.size(); i++)
        if (length(nodesV[i].p - p) < 0.6f) return int(i);
    RoadNode n;
    n.p = p;
    nodesV.push_back(n);
    return int(nodesV.size() - 1);
}

void TrafficSystem::build(const City& city) {
    segs.clear();
    nodesV.clear();
    std::vector<std::vector<int>> roadsAt;
    std::vector<float> maxWidth;
    for (size_t r = 0; r < city.roads.size(); r++) {
        const CityRoad& rd = city.roads[r];
        for (size_t i = 0; i < rd.pts.size(); i++) {
            int n = nodeAt(rd.pts[i]);
            if (size_t(n) >= roadsAt.size()) { roadsAt.resize(size_t(n) + 1); maxWidth.resize(size_t(n) + 1, 0.0f); }
            if (std::find(roadsAt[size_t(n)].begin(), roadsAt[size_t(n)].end(), int(r)) == roadsAt[size_t(n)].end()) roadsAt[size_t(n)].push_back(int(r));
            maxWidth[size_t(n)] = std::max(maxWidth[size_t(n)], rd.width);
        }
    }
    for (size_t n = 0; n < nodesV.size(); n++) {
        bool junction = roadsAt[n].size() >= 2;
        nodesV[n].signal = junction;
        // the stop line sits just before the crossing road's kerb (half of the widest crossing road + crosswalk)
        float cw = 0;
        for (int r : roadsAt[n]) cw = std::max(cw, city.roads[size_t(r)].width);
        nodesV[n].stopDist = junction ? cw * 0.5f + 2.5f : 0.0f;
        nodesV[n].phaseOffset = std::fmod(nodesV[n].p.x * 0.013f + nodesV[n].p.y * 0.007f, 1.0f) * 6.0f;   // green waves
    }
    for (const CityRoad& rd : city.roads) {
        float limit = rd.highway ? 29.0f : (rd.avenue ? 13.4f : 11.2f);     // 65 / 30 / 25 mph
        for (size_t i = 0; i + 1 < rd.pts.size(); i++) {
            vec2 a = rd.pts[i], b = rd.pts[i + 1];
            if (length(b - a) < 1.0f) continue;
            int na = nodeAt(a), nb = nodeAt(b);
            for (int dirn = 0; dirn < (rd.oneway ? 1 : 2); dirn++) {
                vec2 p = dirn ? b : a, q = dirn ? a : b;
                vec2 d = normalize(q - p);
                float off = rd.oneway ? rd.width * 0.18f : rd.width * 0.25f;
                LaneSeg s;
                s.a = p + rightOf(d) * off;
                s.b = q + rightOf(d) * off;
                s.from = dirn ? nb : na;
                s.to = dirn ? na : nb;
                s.length = length(s.b - s.a);
                s.alongX = std::fabs(d.x) > std::fabs(d.y);
                s.speedLimit = limit;
                s.roadHalf = rd.width * 0.5f;
                s.laneOff = off;
                nodesV[size_t(s.from)].out.push_back(int(segs.size()));
                segs.push_back(s);
            }
        }
    }
    // signal heads and poles
    MeshBuilder pb;
    pb.box(vec3(0, 2.6f, 0), vec3(0.06f, 0, 0), vec3(0, 2.6f, 0), vec3(0, 0, 0.06f));
    pb.box(vec3(0, 4.95f, 0), vec3(0.15f, 0, 0), vec3(0, 0.5f, 0), vec3(0, 0, 0.15f));   // housing
    pole = pb.build();
    MeshBuilder lb;
    lb.box(vec3(0, 0, 0), vec3(0.03f, 0, 0), vec3(0, 0.1f, 0), vec3(0, 0, 0.1f));
    lamp = lb.build();
    poleMat.tint = vec3(0.12f, 0.12f, 0.1f);
    poleMat.roughness = 0.5f;
    poleMat.metallic = 0.6f;
    lampOff.tint = vec3(0.05f, 0.05f, 0.05f);
    lampOff.roughness = 0.3f;
    lampR = lampOff; lampR.tint = vec3(1.0f, 0.08f, 0.04f); lampR.emission = 9.0f;
    lampA = lampOff; lampA.tint = vec3(1.0f, 0.5f, 0.05f); lampA.emission = 9.0f;
    lampG = lampOff; lampG.tint = vec3(0.1f, 1.0f, 0.45f); lampG.emission = 9.0f;
    std::fprintf(stderr, "traffic: %zu lane segments, %zu nodes\n", segs.size(), nodesV.size());
}

int TrafficSystem::signalState(int node, bool alongX) const {
    const RoadNode& n = nodesV[size_t(node)];
    if (!n.signal) return 0;
    float t = std::fmod(clock + n.phaseOffset, CYCLE);
    float h = CYCLE * 0.5f;
    if (!alongX) t = std::fmod(t + h, CYCLE);
    if (t < 10.0f) return 0;
    if (t < 12.5f) return 1;
    return 2;
}

void TrafficSystem::init(PhysicsWorld& w, int count, uint64_t seed) {
    phys = &w;
    rng = Rng(seed);
    cars.resize(size_t(count));
    for (auto& c : cars) spawn(c, lastFocus, true);
    kerb.resize(size_t(std::max(8, count * 2 / 3)));
    for (auto& k : kerb) parkKerb(k, lastFocus, true);
}

void TrafficSystem::refreshNear(vec3 focus) {
    if (length(vec2(focus.x - nearAt.x, focus.z - nearAt.z)) < 40.0f && !nearSegs.empty()) return;
    nearAt = focus;
    nearSegs.clear();
    vec2 f(focus.x, focus.z);
    for (size_t i = 0; i < segs.size(); i++) {
        const LaneSeg& s = segs[i];
        vec2 d = s.b - s.a;
        float t = clampf(dot(f - s.a, d) / std::max(1e-4f, dot(d, d)), 0.0f, 1.0f);
        if (length(s.a + d * t - f) < 280.0f) nearSegs.push_back(int(i));
    }
}

int TrafficSystem::pickSeg() {
    if (!nearSegs.empty()) return nearSegs[rng.next() % nearSegs.size()];
    return int(rng.next() % segs.size());
}

void TrafficSystem::clearKerbNear(vec3 p, float radius) {
    keepClear.push_back({p, radius});
    for (auto& k : kerb)
        if (k.v && length(k.v->position() - p) < radius) parkKerb(k, lastFocus, false);
}

void TrafficSystem::parkKerb(Kerb& k, vec3 focus, bool anywhere) {
    vec2 f(focus.x, focus.z);
    k.v.reset();
    refreshNear(focus);
    for (int tries = 0; tries < 80; tries++) {
        int si = pickSeg();
        const LaneSeg& s = segs[size_t(si)];
        // only streets wide enough to keep a parking lane clear of the moving traffic, never highways
        if (s.roadHalf < 7.5f || s.speedLimit > 20.0f) continue;
        float u = rng.uniform();
        vec2 d = normalize(s.b - s.a);
        vec2 p = s.a + (s.b - s.a) * u;
        vec2 axis = p - rightOf(d) * s.laneOff;                    // back to the road's centre line
        vec2 at = axis + rightOf(d) * (s.roadHalf - 1.25f);        // against the right kerb
        float dist = length(at - f);
        if (anywhere ? dist > 200.0f : (dist < 80.0f || dist > 200.0f)) continue;
        float sAlong = u * s.length;
        if (sAlong < nodesV[size_t(s.from)].stopDist + 7.0f || sAlong > s.length - nodesV[size_t(s.to)].stopDist - 9.0f) continue;
        bool clear = true;
        for (auto& kc : keepClear) if (length(vec3(at.x, 0, at.y) - kc.first) < kc.second) clear = false;
        for (auto& o : kerb)
            if (o.v && &o != &k && length(o.v->position() - vec3(at.x, 0, at.y)) < 6.5f) { clear = false; break; }
        if (!clear) continue;
        float r = rng.uniform();
        CarType t = r < 0.6f ? CarType::Sedan : r < 0.88f ? CarType::SUV : CarType::Sports;
        Vehicle::FactoryPaint fp = Vehicle::pickFactoryPaint(uint32_t(rng.next()));
        std::string id = CarModel::pickId(t, uint32_t(rng.next()));
        k.v.reset(new Vehicle());
        k.v->paintFlake = fp.flake;
        vec3 paint = fp.color;
        k.v->create(*phys, t, vec3(at.x, 0, at.y), std::atan2(-d.y, d.x) + rng.range(-0.02f, 0.02f), paint, false, id.c_str());
        return;
    }
}

void TrafficSystem::spawn(Car& c, vec3 focus, bool anywhere) {
    vec2 f(focus.x, focus.z);
    refreshNear(focus);
    for (int tries = 0; tries < 60; tries++) {
        int si = pickSeg();
        const LaneSeg& s = segs[size_t(si)];
        float u = rng.uniform();
        vec2 p = s.a + (s.b - s.a) * u;
        float d = length(p - f);
        if (anywhere ? d > 220.0f : (d < 90.0f || d > 240.0f)) continue;
        float stop = nodesV[size_t(s.from)].stopDist, stopTo = nodesV[size_t(s.to)].stopDist;
        float sAlong = u * s.length;
        if (sAlong < stop + 2.0f || sAlong > s.length - stopTo - 6.0f) continue;
        bool clear = true;
        for (auto& o : cars)
            if (o.v && &o != &c && length(o.v->position() - vec3(p.x, 0, p.y)) < 12.0f) { clear = false; break; }
        if (!clear) continue;
        float r = rng.uniform();
        CarType t = r < 0.5f ? CarType::Sedan : r < 0.7f ? CarType::SUV : r < 0.85f ? CarType::Taxi : r < 0.95f ? CarType::Sports : CarType::Police;
        vec3 paint = t == CarType::Taxi ? lin(vec3(0.98f, 0.76f, 0.1f)) : t == CarType::Police ? lin(vec3(0.93f, 0.93f, 0.92f)) : vec3(-1);
        Vehicle::FactoryPaint fp = Vehicle::pickFactoryPaint(uint32_t(rng.next()));
        float flake = -1.0f;
        if (paint.x < 0) { paint = fp.color; flake = fp.flake; }
        vec2 dir = normalize(s.b - s.a);
        float yaw = std::atan2(-dir.y, dir.x);
        // a fresh model and paint most respawns, so the street shows a varied mix rather than the same cars looping round
        if (!c.v || c.v->type != t || rng.uniform() < 0.7f) {
            std::string id = CarModel::pickId(t, uint32_t(rng.next()));
            c.v.reset(new Vehicle());
            c.v->paintFlake = flake;
            c.v->create(*phys, t, vec3(p.x, 0, p.y), yaw, paint, false, id.c_str());
        } else {
            c.v->place(vec3(p.x, 0, p.y), yaw, 0, 0);
        }
        c.seg = si;
        c.s = sAlong;
        c.turning = false;
        c.aggressiveness = rng.range(0.8f, 1.25f);
        c.desired = s.speedLimit * c.aggressiveness;
        c.speed = c.desired * 0.6f;
        return;
    }
}

int TrafficSystem::pickNext(int si) {
    const LaneSeg& s = segs[size_t(si)];
    const RoadNode& n = nodesV[size_t(s.to)];
    vec2 d = normalize(s.b - s.a);
    std::vector<int> c;
    std::vector<float> w;
    for (int o : n.out) {
        const LaneSeg& q = segs[size_t(o)];
        vec2 e = normalize(q.b - q.a);
        float dd = dot(d, e);
        if (dd < -0.7f) continue;                 // no U-turns at junctions
        c.push_back(o);
        w.push_back(dd > 0.7f ? 3.0f : 1.0f);     // mostly straight on
    }
    if (c.empty()) {
        for (int o : n.out) c.push_back(o), w.push_back(1.0f);   // dead end: turn around
        if (c.empty()) return -1;
    }
    float tot = 0;
    for (float x : w) tot += x;
    float r = rng.uniform() * tot;
    for (size_t i = 0; i < c.size(); i++) {
        r -= w[i];
        if (r <= 0) return c[i];
    }
    return c.back();
}

vec2 TrafficSystem::carPos(const Car& c, vec2* dir) const {
    if (c.turning) {
        float t = clampf(c.turnT, 0, 1);
        vec2 p = c.t0 * ((1 - t) * (1 - t)) + c.t1 * (2 * (1 - t) * t) + c.t2 * (t * t);
        vec2 d = (c.t1 - c.t0) * (2 * (1 - t)) + (c.t2 - c.t1) * (2 * t);
        if (dir) *dir = length(d) > 1e-4f ? normalize(d) : normalize(c.t2 - c.t0);
        return p;
    }
    const LaneSeg& s = segs[size_t(c.seg)];
    vec2 d = normalize(s.b - s.a);
    if (dir) *dir = d;
    return s.a + d * c.s;
}

void TrafficSystem::update(float dt, vec3 focus, const std::vector<vec3>& obstacles) {
    clock += dt;
    lastFocus = focus;
    if (segs.empty()) return;
    // recycle one far kerb car per frame (keeps the cost of a new model upload small)
    for (auto& k : kerb)
        if (!k.v || length(k.v->position() - focus) > 240.0f) { parkKerb(k, focus, false); break; }
    // positions / headings of every car this frame (for car following)
    std::vector<vec2> P(cars.size()), D(cars.size());
    for (size_t i = 0; i < cars.size(); i++)
        if (cars[i].v) P[i] = carPos(cars[i], &D[i]);
    for (size_t i = 0; i < cars.size(); i++) {
        Car& c = cars[i];
        if (!c.v) { spawn(c, focus, false); continue; }
        vec2 p = P[i], d = D[i];
        if (length(p - vec2(focus.x, focus.z)) > 300.0f) { spawn(c, focus, false); continue; }
        // intelligent driver model: free-road acceleration, braking for the nearest gap ahead
        float gap = 1e9f, lead = 0;
        for (size_t j = 0; j < cars.size(); j++) {
            if (j == i || !cars[j].v) continue;
            vec2 r = P[j] - p;
            float along = dot(r, d), lat = std::fabs(cross2(d, r));
            if (along > 0 && along < 45.0f && lat < 1.7f && dot(D[j], d) > 0.3f) {
                float g = along - 5.0f;
                if (g < gap) { gap = g; lead = cars[j].speed; }
            }
        }
        for (const vec3& o : obstacles) {
            vec2 r = vec2(o.x, o.z) - p;
            float along = dot(r, d), lat = std::fabs(cross2(d, r));
            if (along > 0 && along < 30.0f && lat < 1.8f && along - 3.0f < gap) { gap = along - 3.0f; lead = 0; }
        }
        float desired = c.desired;
        if (!c.turning) {
            const LaneSeg& s = segs[size_t(c.seg)];
            float stopTo = nodesV[size_t(s.to)].stopDist;
            float toStop = s.length - stopTo - c.s;
            int st = signalState(s.to, s.alongX);
            if (st != 0 && toStop > -0.5f) {
                // amber: go through if stopping comfortably is no longer possible
                bool canStop = toStop > c.speed * c.speed / (2.0f * 3.5f);
                if (st == 2 || canStop) {
                    if (toStop - 1.0f < gap) { gap = toStop - 1.0f; lead = 0; }
                }
            }
        } else {
            desired = std::min(desired, 7.0f);
        }
        const float a = 2.2f, b = 3.5f, s0 = 2.5f, T = 1.3f / c.aggressiveness;
        float v = c.speed;
        float sStar = s0 + std::max(0.0f, v * T + v * (v - lead) / (2.0f * std::sqrt(a * b)));
        float acc = a * (1.0f - std::pow(v / std::max(desired, 0.1f), 4.0f)) - (gap < 1e8f ? a * (sStar / std::max(gap, 0.3f)) * (sStar / std::max(gap, 0.3f)) : 0.0f);
        acc = std::max(acc, -9.0f);
        c.speed = std::max(0.0f, v + acc * dt);
        float adv = c.speed * dt;
        if (!c.turning) {
            const LaneSeg& s = segs[size_t(c.seg)];
            c.s += adv;
            float end = s.length - nodesV[size_t(s.to)].stopDist;
            if (c.s >= end) {
                int nx = pickNext(c.seg);
                if (nx < 0) { spawn(c, focus, false); continue; }
                const LaneSeg& q = segs[size_t(nx)];
                vec2 dq = normalize(q.b - q.a);
                float startS = nodesV[size_t(q.from)].stopDist;
                c.t0 = s.a + d * end;
                c.t2 = q.a + dq * startS;
                // control point: where the two lane lines cross (straight on: the midpoint)
                float den = cross2(d, dq);
                if (std::fabs(den) < 0.2f) c.t1 = (c.t0 + c.t2) * 0.5f;
                else {
                    float tt = cross2(c.t2 - c.t0, dq) / den;
                    c.t1 = c.t0 + d * tt;
                }
                c.turnLen = std::max(0.01f, length(c.t1 - c.t0) + length(c.t2 - c.t1));
                c.next = nx;
                c.turnT = 0;
                c.turning = c.turnLen > 0.5f;
                if (!c.turning) { c.seg = nx; c.s = startS; }
                c.desired = q.speedLimit * c.aggressiveness;
            }
        } else {
            c.turnT += adv / c.turnLen;
            if (c.turnT >= 1.0f) {
                c.turning = false;
                c.seg = c.next;
                c.s = nodesV[size_t(segs[size_t(c.seg)].from)].stopDist;
            }
        }
        vec2 np, nd;
        np = carPos(c, &nd);
        c.v->place(vec3(np.x, 0, np.y), std::atan2(-nd.y, nd.x), c.speed, dt);
    }
}

int TrafficSystem::nearestCar(vec3 p, float radius) const {
    int best = -1;
    float bd = radius;
    for (size_t i = 0; i < cars.size(); i++) {
        if (!cars[i].v) continue;
        float d = length(cars[i].v->position() - p);
        if (d < bd) { bd = d; best = int(i); }
    }
    return best;
}

std::unique_ptr<Vehicle> TrafficSystem::take(int i) {
    std::unique_ptr<Vehicle> v = std::move(cars[size_t(i)].v);
    cars[size_t(i)].seg = -1;
    return v;
}

void TrafficSystem::submit(Renderer& r, const Camera& cam) {
    for (auto& c : cars)
        if (c.v && length(c.v->position() - cam.pos) < 320.0f) c.v->submit(r, cam);
    for (auto& k : kerb)
        if (k.v && length(k.v->position() - cam.pos) < 260.0f) k.v->submit(r, cam);
    // signal heads at junctions near the camera: one per approach, on the far right corner
    for (size_t n = 0; n < nodesV.size(); n++) {
        const RoadNode& nd = nodesV[n];
        if (!nd.signal || length(vec3(nd.p.x, 0, nd.p.y) - cam.pos) > 140.0f) continue;
        for (int o : nd.out) {
            const LaneSeg& s = segs[size_t(o)];
            vec2 d = normalize(s.b - s.a);          // traffic leaving here; the approach facing this head comes the other way
            vec2 at = nd.p + d * (nd.stopDist - 1.5f) + rightOf(d) * (s.roadHalf + 1.0f);
            float yaw = std::atan2(-d.y, d.x) + PI;
            mat4 m = mat4::translate(vec3(at.x, 0, at.y)) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), yaw));
            DrawItem di;
            di.mesh = &pole;
            di.sub = {0, pole.indexCount, 0};
            di.mat = &poleMat;
            di.model = m;
            r.submit(di);
            // the head shows the state for traffic approaching along this axis
            int st = signalState(int(n), s.alongX);
            Material* ms[3] = {st == 2 ? &lampR : &lampOff, st == 1 ? &lampA : &lampOff, st == 0 ? &lampG : &lampOff};
            for (int k = 0; k < 3; k++) {
                DrawItem li;
                li.mesh = &lamp;
                li.sub = {0, lamp.indexCount, 0};
                li.mat = ms[k];
                li.model = m * mat4::translate(vec3(-0.16f, 5.27f - 0.31f * float(k), 0));
                r.submit(li);
            }
        }
    }
}

}  // namespace nl
