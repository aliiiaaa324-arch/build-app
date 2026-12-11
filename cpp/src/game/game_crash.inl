// Crashes: the player's car knocks AI traffic out of its lane (the struck car turns into a physical, dented body that
// is shoved by the hit), every hard hit throws sparks, glass dust and bits of plastic, a damaged engine smokes (grey,
// then black), a dead one catches fire and, after a while, explodes: a fireball, a shock wave that throws people
// and nearby cars, and a burnt-out shell left on the road. Particles are camera-facing quads in the blended pass.
// (included inside class Game)

struct Puff {
    vec3 p, v;
    float life, max, size, grow, spin;
    vec3 col;
    float alpha;       // lit part (smoke); 0 = pure glow
    int kind;          // 0 smoke / dust / debris (lit), 1 glow (sparks, flames)
    float drag, grav;
};
std::vector<Puff> puffs;
Mesh puffMesh;
Material puffSmoke, puffGlow;
bool puffReady = false;
Rng crashRng{4242};

void crashInit() {
    // a soft round puff with a little cloudy noise in its alpha
    const int N = 64;
    std::vector<uint8_t> px(N * N * 4);
    Rng r(9);
    std::vector<float> noise(N * N);
    for (auto& n : noise) n = r.uniform();
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float dx = (x + 0.5f) / N * 2 - 1, dy = (y + 0.5f) / N * 2 - 1;
            float d = std::sqrt(dx * dx + dy * dy);
            float nn = 0;
            for (int k = -2; k <= 2; k++) nn += noise[size_t(((y + k + N) % N) * N + (x + k * 3 + N) % N)];
            nn /= 5.0f;
            float a = clampf(1.0f - d, 0.0f, 1.0f);
            a = a * a * (3 - 2 * a) * (0.7f + 0.6f * nn);
            uint8_t* p = &px[size_t(y * N + x) * 4];
            p[0] = p[1] = p[2] = 255;
            p[3] = uint8_t(clampf(a, 0, 1) * 255);
        }
    Texture* tex = TextureCache::fromPixels("crash_puff", N, N, px.data(), true);
    for (Material* m : {&puffSmoke, &puffGlow}) {
        m->albedo = tex;
        m->shading = Shading::Particle;
        m->opacity = 0.99f;
        m->twoSided = true;
        m->castShadow = false;
        m->roughness = 1.0f;
        m->specular = 0.0f;
    }
    puffGlow.emissive = TextureCache::white();
    puffGlow.emission = 7.0f;
    puffGlow.tint = vec3(0.0f);
    puffReady = true;
}

void puff(vec3 p, vec3 v, float life, float size, float grow, vec3 col, float alpha, int kind, float drag = 1.0f, float grav = 0.0f) {
    if (puffs.size() > 1400) return;
    puffs.push_back({p, v, life, life, size, grow, crashRng.uniform() * 6.28f, col, alpha, kind, drag, grav});
}

vec3 rndDir() {
    vec3 d(crashRng.uniform() * 2 - 1, crashRng.uniform() * 2 - 1, crashRng.uniform() * 2 - 1);
    return length(d) > 1e-3f ? normalize(d) : vec3(0, 1, 0);
}

/// a hard knock at a point: sparks scraping off, a puff of dust and paint, small bits of plastic and glass
void crashBurst(vec3 at, vec3 n, float dv) {
    float k = clampf((dv - 3.0f) / 10.0f, 0.15f, 1.5f);
    int sparks = int(14 + 40 * k);
    for (int i = 0; i < sparks; i++) {
        vec3 d = normalize(n * 0.8f + rndDir() + vec3(0, 0.5f, 0));
        float s = 3.0f + crashRng.uniform() * 9.0f * k;
        puff(at, d * s, 0.25f + crashRng.uniform() * 0.45f, 0.035f, -0.03f, vec3(1.0f, 0.55f + 0.3f * crashRng.uniform(), 0.18f), 0.0f, 1, 0.6f, 9.81f);
    }
    for (int i = 0; i < int(4 + 6 * k); i++)
        puff(at + rndDir() * 0.2f, rndDir() * 1.2f + vec3(0, 0.6f, 0), 1.2f + crashRng.uniform(), 0.35f, 0.9f, vec3(0.55f, 0.53f, 0.5f), 0.45f, 0, 1.6f, -0.2f);
    for (int i = 0; i < int(6 + 14 * k); i++) {   // bits of trim and glass skittering on the road
        vec3 d = normalize(n + rndDir() * 0.9f + vec3(0, 0.7f, 0));
        bool glass = crashRng.uniform() < 0.4f;
        puff(at, d * (2.0f + crashRng.uniform() * 5.0f * k), 1.6f + crashRng.uniform() * 1.5f, glass ? 0.03f : 0.05f, 0.0f,
             glass ? vec3(0.75f, 0.85f, 0.9f) : vec3(0.05f), 1.0f, 0, 0.3f, 9.81f);
    }
}

/// the engine bay of a car (world): smoke and fire come from under the bonnet
vec3 engineBay(Vehicle* c) {
    const CarModel* m = c->carModel();
    float nx = m ? m->noseX - 0.7f : 1.6f;
    float h = m ? m->height * 0.62f : 0.9f;
    return c->localToWorld(vec3(nx, h, 0));
}

void explodeCar(Vehicle* c) {
    vec3 at = c->position() + vec3(0, 0.8f, 0);
    for (int i = 0; i < 70; i++) {
        vec3 d = rndDir();
        d.y = std::fabs(d.y) * 0.8f + 0.2f;
        puff(at + d * 0.5f, d * (3.0f + crashRng.uniform() * 5.0f), 0.5f + crashRng.uniform() * 0.6f, 0.7f, 1.8f,
             vec3(1.0f, 0.45f + 0.25f * crashRng.uniform(), 0.12f) * 0.22f, 0.35f, 1, 2.5f, -1.5f);
    }
    for (int i = 0; i < 45; i++) {
        vec3 d = rndDir();
        d.y = std::fabs(d.y);
        puff(at + d, d * (2.0f + crashRng.uniform() * 4.0f) + vec3(0, 2.0f, 0), 4.0f + crashRng.uniform() * 3.0f, 1.2f, 1.8f,
             vec3(0.07f, 0.065f, 0.06f), 0.85f, 0, 0.9f, -0.6f);
    }
    crashBurst(at, vec3(0, 1, 0), 16.0f);
    // the blast lifts the car and shoves everything around it
    if (c->physical()) {
        JPH::BodyID id = c->body();
        float m = phys.mass(id);
        phys.impulse(id, vec3(0, m * 6.5f, 0));
        phys.angularImpulse(id, vec3(crashRng.uniform() - 0.5f, 0, crashRng.uniform() - 0.5f) * (m * 2.0f));
    }
    for (auto& o : parked) {
        if (o.get() == c || !o->physical()) continue;
        vec3 d = o->position() - c->position();
        float dist = length(d);
        if (dist > 9.0f) continue;
        float f = (1.0f - dist / 9.0f);
        phys.impulse(o->body(), normalize(d + vec3(0, 0.6f, 0)) * (phys.mass(o->body()) * 7.0f * f));
        o->health = std::max(0.0f, o->health - 70.0f * f);
    }
    for (size_t i = 0; i < crowd.size(); i++) {
        Human* h = crowd.agentHuman(int(i));
        if (!h || h->dead) continue;
        vec3 d = h->pos - c->position();
        float dist = length(d);
        if (dist > 10.0f) continue;
        float f = 1.0f - dist / 10.0f;
        h->hit(h->pos + vec3(0, 1.0f, 0), normalize(d + vec3(0, 1.2f, 0)) * (900.0f * f), dist < 6.0f);
    }
    crowd.alarm(c->position(), 60.0f);
    // nothing left but a burnt-out shell
    c->burnt = true;
    c->health = 0;
    c->respray(vec3(0.018f, 0.016f, 0.015f), 3);
    c->smash(14.0f, vec3(0, c->carModel() ? c->carModel()->height : 1.4f, 0), vec3(0, -1, 0));
    if (c == myCar) toggleCar(true);
    if (length(c->position() - player.position()) < 7.0f)
        notify(L("You were caught in the blast", "انصبت بالانفجار"), 3.0f);
}

/// player's car against AI traffic: the struck car leaves its lane and becomes a physical body
void crashTraffic() {
    if (!myCar || !myCar->physical()) return;
    JPH::BodyID me = myCar->body();
    for (const ContactReport& ct : phys.contacts()) {
        JPH::BodyID other = ct.a == me ? ct.b : ct.b == me ? ct.a : JPH::BodyID();
        if (other.IsInvalid()) continue;
        for (size_t i = 0; i < traffic.size(); i++) {
            Vehicle* v = traffic.car(int(i));
            if (!v || v->body() != other) continue;
            vec3 rel = phys.velocity(me) - v->forward() * v->speed();
            float hit = length(rel);
            if (hit < 2.5f) break;
            vec3 at = ct.point;
            std::unique_ptr<Vehicle> car = traffic.take(int(i));
            car->makePhysical();
            car->wreck = true;
            car->drive(0, 0, false);
            Vehicle* c = car.get();
            parked.push_back(std::move(car));
            // momentum shared by the two cars (similar masses): the struck car is shoved along the hit, spun by its offset
            float m = phys.mass(me);
            phys.impulseAt(c->body(), rel * (m * 0.55f), at);
            phys.impulse(me, rel * (-m * 0.25f));
            mat4 inv = c->bodyTransform().inverse();
            vec3 lp = inv.point(at), ld = normalize(inv.point(at + normalize(rel)) - lp);
            c->smash(3.5f + hit * 0.9f, lp, ld);
            c->health = std::max(0.0f, c->health - hit * 6.0f);
            crashBurst(at, normalize(vec3(-rel.x, 0.3f, -rel.z)), hit);
            crowd.alarm(at, 30.0f);
            break;
        }
    }
}

// side mirrors: the body boxes of two passing cars can miss while their mirrors still clip each other or the other
// car's flank; at speed that snaps the mirror off its arm
void mirrorClips() {
    if (!myCar) return;
    std::vector<Vehicle*> others;
    for (auto& c : parked) if (c.get() != myCar) others.push_back(c.get());
    for (size_t i = 0; i < traffic.size(); i++) if (Vehicle* v = traffic.car(int(i))) others.push_back(v);
    vec3 mp = myCar->position(), mv = myCar->velocity();
    for (Vehicle* o : others) {
        if (length(o->position() - mp) > 7.0f) continue;
        vec3 rel = mv - o->velocity();
        if (length(rel) < 3.0f) continue;
        for (int a = 0; a < 2; a++) {
            vec3 pa;
            bool hitA = myCar->mirrorWorld(a, pa) && o->contains(pa, 0.04f);
            for (int b = 0; b < 2; b++) {
                vec3 pb;
                if (!o->mirrorWorld(b, pb)) continue;
                if (myCar->contains(pb, 0.04f) || (myCar->mirrorWorld(a, pa) && length(pa - pb) < 0.42f)) {
                    o->tearMirror(b, rel * 0.35f);
                    if (myCar->mirrorWorld(a, pa) && length(pa - pb) < 0.42f) hitA = true;
                }
            }
            if (hitA) myCar->tearMirror(a, rel * -0.35f);
        }
    }
}

/// exhaust: a faint warm haze from the tips of running cars near the camera; a puff of darker smoke when the
/// throttle goes down, white vapour on cool nights and in the rain
void exhaustFumes(float dt) {
    auto fume = [&](Vehicle* v, bool running) {
        if (!v || !running || v->health <= 0) return;
        if (length(v->position() - cam.pos) > 30.0f) return;
        vec3 tips[2];
        int n = v->exhaustTips(tips);
        float thr = std::max(0.0f, v->throttleNow());
        bool cool = env.lightScale > 0.2f || weather.skyOverride(tod.sunElevation()) != nullptr;
        float rate = 5.0f + thr * 22.0f + (cool ? 6.0f : 0.0f);
        vec3 back = v->forward() * -1.0f;
        for (int i = 0; i < n; i++)
            if (crashRng.uniform() < dt * rate) {
                vec3 vel = back * (0.9f + thr * 2.2f) + v->forward() * (v->speed() * 0.85f) + vec3(0, 0.12f, 0) + rndDir() * 0.12f;
                float g = cool ? 0.85f : (thr > 0.6f ? 0.32f : 0.6f);
                puff(tips[i], vel, 0.9f + crashRng.uniform() * 0.6f, 0.05f, 0.55f, vec3(g), cool ? 0.2f : (0.06f + thr * 0.1f), 0, 1.4f, -0.15f);
            }
    };
    if (myCar) fume(myCar, true);
    for (size_t i = 0; i < traffic.size(); i++) fume(traffic.car(int(i)), true);
}

void crashUpdate(float dt) {
    mirrorClips();
    exhaustFumes(dt);
    if (!puffReady) crashInit();
    crashTraffic();
    if (shotName == "carcrash" && parked.size() > 2 && shotFrame % 9 == 0) {
        Vehicle* c = parked[2].get();
        crashBurst(c->localToWorld(vec3(2.3f, 0.5f, 0.4f)), c->forward(), 11.0f);
    }
    for (auto& c : parked) {
        Vehicle* v = c.get();
        if (v->hitDv > 0) {   // a hit this frame (detected by the car's own contact check)
            if (v->hitDv > 4.0f) crashBurst(v->hitAt, v->hitNormal, v->hitDv);
            v->hitDv = 0;
        }
        if (!v->physical() || v->sink > 0.3f) continue;
        float hp = v->health;
        vec3 bay = engineBay(v);
        if (v->burnt) {      // a smouldering shell
            if (crashRng.uniform() < dt * 3.0f) puff(bay, vec3(0, 1.2f, 0) + rndDir() * 0.3f, 4.0f, 0.5f, 1.0f, vec3(0.12f), 0.35f, 0, 0.5f, -0.3f);
            continue;
        }
        if (hp < 45.0f) {    // smoking engine: grey, darker as it gets worse
            float rate = hp < 15.0f ? 22.0f : 9.0f;
            float g = hp < 15.0f ? 0.08f : 0.42f;
            if (crashRng.uniform() < dt * rate)
                puff(bay + rndDir() * 0.2f, vec3(0, 1.4f, 0) + rndDir() * 0.4f + v->forward() * (-0.3f * v->speed()), 2.8f, 0.35f, 1.6f, vec3(g), 0.75f, 0, 0.8f, -0.4f);
        }
        if (hp <= 0.0f) {    // on fire, then it goes up
            v->fireT += dt;
            if (crashRng.uniform() < dt * 40.0f)
                puff(bay + rndDir() * 0.35f, vec3(0, 2.2f, 0) + rndDir() * 0.4f, 0.55f + crashRng.uniform() * 0.4f, 0.32f, 0.5f,
                     vec3(1.0f, 0.42f + 0.3f * crashRng.uniform(), 0.1f) * 0.8f, 0.2f, 1, 0.5f, -1.5f);
            if (crashRng.uniform() < dt * 14.0f)
                puff(bay + vec3(0, 0.4f, 0), vec3(0, 2.0f, 0) + rndDir() * 0.3f, 3.5f, 0.45f, 1.6f, vec3(0.05f), 0.7f, 0, 0.6f, -0.5f);
            if (v == myCar && v->fireT < dt * 1.5f) notify(L("The car is on fire - get out!", "السيارة تحترق - انزل بسرعة!"), 4.0f);
            if (v->fireT > 9.0f) explodeCar(v);
        }
    }
    // wrecks left far behind are towed away
    for (auto& c : parked)
        if (c && c->wreck && c.get() != myCar && c.get() != tr.car && length(c->position() - player.position()) > 220.0f) c.reset();
    parked.erase(std::remove(parked.begin(), parked.end(), nullptr), parked.end());
    // particles
    for (auto& p : puffs) {
        p.life -= dt;
        p.v.y -= p.grav * dt;
        p.v = p.v * std::max(0.0f, 1.0f - p.drag * dt);
        p.p = p.p + p.v * dt;
        p.size = std::max(0.005f, p.size + p.grow * dt);
        if (p.grav > 5.0f) {  // sparks and bits bounce off the road
            float gy = phys.groundHeight(p.p.x, p.p.z, p.p.y + 0.5f);
            if (p.p.y < gy + 0.01f) { p.p.y = gy + 0.01f; p.v.y = std::fabs(p.v.y) * 0.3f; p.v.x *= 0.6f; p.v.z *= 0.6f; }
        }
    }
    puffs.erase(std::remove_if(puffs.begin(), puffs.end(), [](const Puff& p) { return p.life <= 0; }), puffs.end());
}

void crashSubmit() {
    if (puffs.empty() || !puffReady) return;
    vec3 f = normalize(cam.target - cam.pos);
    vec3 right = normalize(cross(f, vec3(0, 1, 0)));
    vec3 up = cross(right, f);
    MeshBuilder b[2];
    for (const Puff& p : puffs) {
        if (length(p.p - cam.pos) > 160.0f) continue;
        float age = 1.0f - p.life / p.max;
        float fadeIn = clampf(age * 8.0f, 0.0f, 1.0f), fadeOut = clampf(p.life / (p.max * 0.5f), 0.0f, 1.0f);
        float a = fadeIn * fadeOut;
        MeshBuilder& m = b[p.kind];
        // sparks stretch along their motion
        vec3 ax = right, ay = up;
        float sx = p.size, sy = p.size;
        if (p.kind == 1 && p.grow <= 0.0f && length(p.v) > 1.0f) {
            vec3 d = normalize(p.v);
            ax = d;
            ay = normalize(cross(d, f));
            sx = p.size + length(p.v) * 0.02f;
        } else {
            float c = std::cos(p.spin), s = std::sin(p.spin);
            ax = right * c + up * s;
            ay = up * c - right * s;
        }
        vec3 col = p.kind == 1 ? p.col * (0.3f + 0.7f * fadeOut) : p.col;
        m.color = vec4(col.x, col.y, col.z, p.kind == 1 ? p.alpha * a : p.alpha * a);
        if (p.kind == 1) m.color = vec4(col.x * a, col.y * a, col.z * a, p.alpha * a);
        vec3 q[4] = {p.p - ax * sx - ay * sy, p.p + ax * sx - ay * sy, p.p + ax * sx + ay * sy, p.p - ax * sx + ay * sy};
        vec2 uv[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        m.quad(q, f * -1.0f, uv);
    }
    std::vector<Vertex> v = b[0].v;
    std::vector<uint32_t> idx = b[0].idx;
    uint32_t base = uint32_t(v.size()), n0 = uint32_t(idx.size());
    v.insert(v.end(), b[1].v.begin(), b[1].v.end());
    for (uint32_t i : b[1].idx) idx.push_back(i + base);
    if (idx.empty()) return;
    puffMesh.upload(v, idx);
    for (int k = 0; k < 2; k++) {
        DrawItem d;
        d.mesh = &puffMesh;
        d.sub = k == 0 ? SubMesh{0, n0, 0} : SubMesh{n0, uint32_t(idx.size()) - n0, 0};
        if (d.sub.count == 0) continue;
        d.mat = k == 0 ? &puffSmoke : &puffGlow;
        d.model = mat4::translate(cam.pos + f * 2.0f);   // sorted with the glass by this point
        d.model = mat4();
        R.submit(d);
    }
}

/// fires light up the street at night
void crashLights(std::vector<PointLight>& out) {
    for (auto& c : parked)
        if (c->physical() && c->health <= 0 && !c->burnt && c->sink < 0.3f) {
            PointLight l;
            l.pos = engineBay(c.get()) + vec3(0, 0.6f, 0);
            l.color = vec3(1.0f, 0.45f, 0.12f) * (5.0f + 2.0f * std::sin(t * 23.0f) + 1.5f * std::sin(t * 37.0f));
            l.radius = 9.0f;
            l.downward = 0.0f;
            out.push_back(l);
        }
}
