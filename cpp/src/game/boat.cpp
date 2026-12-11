#include "boat.h"
#include <cmath>

namespace nl {

namespace {

/// V hull lofted along x (stern -L/2 .. bow +L/2): keel, chine and gunwale lines per station; the bow narrows to a
/// point and the keel rises (rocker). Bottom and topsides are separate strips so the chine stays a crisp edge.
void hullLoft(MeshBuilder& b, float L, float W, float H, float deadrise, vec4 bottom, vec4 top, vec4 stripe) {
    const int N = 22;
    auto station = [&](int i, vec3 out[3]) {   // keel, chine, gunwale (starboard side, z > 0)
        float t = float(i) / N;                // 0 stern .. 1 bow
        float x = -L * 0.5f + L * t;
        float bowK = t > 0.55f ? (t - 0.55f) / 0.45f : 0.0f;
        float half = W * 0.5f * std::sqrt(std::max(0.0f, 1.0f - bowK * bowK * bowK)) * (1.0f - 0.04f * (1.0f - t));
        float keel = bowK * bowK * H * 0.75f;  // rocker toward the bow
        float sheer = H + bowK * H * 0.18f;    // the gunwale rises a little to the bow
        out[0] = vec3(x, keel, 0);
        out[1] = vec3(x, keel + deadrise * half * (1.0f + bowK) + 0.02f, half * 0.86f);
        out[2] = vec3(x, sheer, half);
    };
    for (int strip = 0; strip < 2; strip++)
        for (int side = -1; side <= 1; side += 2) {
            uint32_t base = uint32_t(b.v.size());
            for (int i = 0; i <= N; i++) {
                vec3 s[3];
                station(i, s);
                for (int k = 0; k < 3; k++) s[k].z *= float(side);
                vec3 a = s[strip], c = s[strip + 1];
                // topsides: hull colour with a stripe band just below the gunwale
                b.color = strip == 0 ? bottom : top;
                b.add(a, vec3(0, -1, 0), vec2(0, 0));
                if (strip == 1) {
                    vec3 m = lerp(a, c, 0.62f), m2 = lerp(a, c, 0.78f);
                    b.add(m, vec3(0, 0, 1), vec2(0, 0));
                    b.color = stripe;
                    b.add(m, vec3(0, 0, 1), vec2(0, 0));
                    b.add(m2, vec3(0, 0, 1), vec2(0, 0));
                    b.color = top;
                    b.add(m2, vec3(0, 0, 1), vec2(0, 0));
                }
                b.add(c, vec3(0, 0, 1), vec2(0, 0));
            }
            int per = strip == 0 ? 2 : 6;
            vec3 out(0, strip == 0 ? -1.0f : 0.0f, float(side));
            for (int i = 0; i < N; i++)
                for (int k = 0; k + 1 < per; k++) {
                    if (strip == 1 && (k == 1 || k == 3)) continue;   // colour seams (duplicated points)
                    uint32_t a = base + uint32_t(i * per + k), c = a + 1, d = a + uint32_t(per), e = d + 1;
                    b.tri(a, d, c, out);
                    b.tri(c, d, e, out);
                }
        }
    // transom (flat stern): keel, chines and gunwales of the last station
    {
        vec3 s[3];
        station(0, s);
        b.color = top;
        vec3 n(-1, 0, 0);
        vec3 P[5] = {s[0], s[1], s[2], vec3(s[2].x, s[2].y, -s[2].z), vec3(s[1].x, s[1].y, -s[1].z)};
        uint32_t id[5];
        for (int k = 0; k < 5; k++) id[k] = b.add(P[k], n, vec2());
        b.tri(id[0], id[1], id[2], n);
        b.tri(id[0], id[2], id[3], n);
        b.tri(id[0], id[3], id[4], n);
    }
}

/// deck surface between the gunwales from x0 to x1 (follows the same plan shape as the hull)
void deck(MeshBuilder& b, float L, float W, float H, float x0, float x1, float y, vec4 col) {
    b.color = col;
    const int N = 14;
    uint32_t base = uint32_t(b.v.size());
    for (int i = 0; i <= N; i++) {
        float x = lerpf(x0, x1, float(i) / N);
        float t = (x + L * 0.5f) / L;
        float bowK = t > 0.55f ? (t - 0.55f) / 0.45f : 0.0f;
        float half = W * 0.5f * std::sqrt(std::max(0.0f, 1.0f - bowK * bowK * bowK)) * 0.97f;
        float yy = y + bowK * H * 0.18f;
        b.add(vec3(x, yy, -half), vec3(0, 1, 0), vec2());
        b.add(vec3(x, yy + 0.04f, 0), vec3(0, 1, 0), vec2());
        b.add(vec3(x, yy, half), vec3(0, 1, 0), vec2());
    }
    for (int i = 0; i < N; i++)
        for (int k = 0; k < 2; k++) {
            uint32_t a = base + uint32_t(i * 3 + k), c = a + 1, d = a + 3, e = d + 1;
            b.tri(a, d, c, vec3(0, 1, 0));
            b.tri(c, d, e, vec3(0, 1, 0));
        }
}

void cyl(MeshBuilder& b, vec3 a, vec3 c, float r0, float r1, int seg = 10) {
    vec3 ax = normalize(c - a);
    vec3 t = std::fabs(ax.y) < 0.9f ? normalize(cross(ax, vec3(0, 1, 0))) : vec3(1, 0, 0);
    vec3 bt = cross(ax, t);
    uint32_t base = uint32_t(b.v.size());
    for (int k = 0; k <= seg; k++) {
        float an = TAU * k / seg;
        vec3 d = t * std::cos(an) + bt * std::sin(an);
        b.add(a + d * r0, d, vec2());
        b.add(c + d * r1, d, vec2());
    }
    for (int k = 0; k < seg; k++) {
        uint32_t i = base + uint32_t(k * 2);
        vec3 d = b.v[i].n;
        b.tri(i, i + 2, i + 1, d);
        b.tri(i + 1, i + 2, i + 3, d);
    }
}

}  // namespace

void Boat::buildSpeedboat(vec3 color) {
    size = 6.6f;
    float L = size, W = 2.35f, H = 0.95f;
    vec4 white(0.92f, 0.92f, 0.9f, 1), anti(0.12f, 0.14f, 0.2f, 1), stripe(color.x, color.y, color.z, 1);
    hullLoft(hullB, L, W, H, 0.38f, anti, white, stripe);
    // fore deck, cockpit sole, aft bench deck, gunwale caps
    deck(hullB, L, W, H, 0.9f, L * 0.5f - 0.05f, H, white);
    deck(softB, L, W, H, -L * 0.5f + 0.1f, 0.9f, H * 0.45f, vec4(0.78f, 0.74f, 0.66f, 1));   // non-slip sole
    // centre console with a curved windscreen, wheel and throttle
    hullB.color = white;
    hullB.box(vec3(0.35f, H * 0.45f + 0.5f, 0), vec3(0.42f, 0, 0), vec3(0, 0.5f, 0), vec3(0, 0, 0.42f));
    metalB.color = vec4(0.1f, 0.1f, 0.11f, 1);
    cyl(metalB, vec3(0.0f, H * 0.45f + 1.05f, 0), vec3(-0.08f, H * 0.45f + 1.12f, 0), 0.18f, 0.18f, 14);   // wheel
    {
        vec3 q[4] = {vec3(0.72f, H * 0.45f + 1.0f, -0.45f), vec3(0.72f, H * 0.45f + 1.0f, 0.45f), vec3(0.5f, H * 0.45f + 1.42f, 0.4f), vec3(0.5f, H * 0.45f + 1.42f, -0.4f)};
        glassB.quad(q, normalize(vec3(1, 0.5f, 0)));
    }
    // seats: helm bench and the stern lounge
    softB.color = vec4(0.94f, 0.92f, 0.88f, 1);
    softB.box(vec3(-0.55f, H * 0.45f + 0.38f, 0), vec3(0.3f, 0, 0), vec3(0, 0.12f, 0), vec3(0, 0, 0.55f));
    softB.box(vec3(-0.8f, H * 0.45f + 0.62f, 0), vec3(0.06f, 0, 0), vec3(0, 0.3f, 0), vec3(0, 0, 0.55f));
    softB.box(vec3(-2.6f, H * 0.45f + 0.3f, 0), vec3(0.4f, 0, 0), vec3(0, 0.14f, 0), vec3(0, 0, 0.95f));
    // grab rails along the fore deck
    metalB.color = vec4(0.85f, 0.86f, 0.88f, 1);
    for (float sd : {-1.0f, 1.0f}) {
        cyl(metalB, vec3(1.0f, H + 0.25f, sd * 0.95f), vec3(2.5f, H + 0.32f, sd * 0.72f), 0.02f, 0.02f, 6);
        cyl(metalB, vec3(1.0f, H, sd * 0.95f), vec3(1.0f, H + 0.25f, sd * 0.95f), 0.02f, 0.02f, 6);
        cyl(metalB, vec3(2.5f, H + 0.05f, sd * 0.72f), vec3(2.5f, H + 0.32f, sd * 0.72f), 0.02f, 0.02f, 6);
    }
    // outboard motor on the transom
    metalB.color = vec4(0.05f, 0.05f, 0.055f, 1);
    float tx = -L * 0.5f;
    metalB.box(vec3(tx - 0.32f, H + 0.35f, 0), vec3(0.32f, 0, 0), vec3(0, 0.38f, 0), vec3(0, 0, 0.26f));   // cowling
    metalB.box(vec3(tx - 0.22f, H - 0.35f, 0), vec3(0.12f, 0, 0), vec3(0, 0.55f, 0), vec3(0, 0, 0.07f));   // leg
    metalB.box(vec3(tx - 0.2f, -0.2f, 0), vec3(0.25f, 0, 0), vec3(0, 0.07f, 0), vec3(0, 0, 0.09f));         // skeg / prop housing
    topSpeed = 22.0f; thrust = 4.2f; turn = 0.75f;
}

void Boat::buildJetSki(vec3 color) {
    size = 3.2f;
    float L = size, W = 1.2f, H = 0.62f;
    vec4 body(color.x, color.y, color.z, 1), dark(0.06f, 0.06f, 0.07f, 1), white(0.9f, 0.9f, 0.9f, 1);
    hullLoft(hullB, L, W, H, 0.32f, white, body, dark);
    deck(hullB, L, W, H, -L * 0.5f + 0.05f, L * 0.5f - 0.05f, H, body);
    // raised nose cowl, seat, handlebar on its steering column, footwells (dark mats)
    hullB.color = body;
    hullB.box(vec3(0.75f, H + 0.18f, 0), vec3(0.45f, 0, 0), vec3(0, 0.18f, 0), vec3(0, 0, 0.34f));
    softB.color = vec4(0.06f, 0.06f, 0.07f, 1);
    softB.box(vec3(-0.45f, H + 0.2f, 0), vec3(0.62f, 0, 0), vec3(0, 0.12f, 0), vec3(0, 0, 0.2f));
    softB.box(vec3(-0.35f, H + 0.01f, 0.42f), vec3(0.7f, 0, 0), vec3(0, 0.02f, 0), vec3(0, 0, 0.1f));
    softB.box(vec3(-0.35f, H + 0.01f, -0.42f), vec3(0.7f, 0, 0), vec3(0, 0.02f, 0), vec3(0, 0, 0.1f));
    metalB.color = vec4(0.08f, 0.08f, 0.09f, 1);
    cyl(metalB, vec3(0.45f, H + 0.3f, 0), vec3(0.3f, H + 0.62f, 0), 0.05f, 0.05f, 8);
    cyl(metalB, vec3(0.3f, H + 0.64f, -0.36f), vec3(0.3f, H + 0.64f, 0.36f), 0.025f, 0.025f, 8);
    {
        vec3 q[4] = {vec3(0.62f, H + 0.36f, -0.2f), vec3(0.62f, H + 0.36f, 0.2f), vec3(0.5f, H + 0.52f, 0.17f), vec3(0.5f, H + 0.52f, -0.17f)};
        glassB.quad(q, normalize(vec3(1, 0.8f, 0)));
    }
    metalB.box(vec3(-L * 0.5f - 0.05f, H * 0.3f, 0), vec3(0.08f, 0, 0), vec3(0, 0.1f, 0), vec3(0, 0, 0.1f));   // jet nozzle
    topSpeed = 20.0f; thrust = 6.5f; turn = 1.6f;
}

void Boat::create(BoatType t, vec3 at, float yaw_, vec3 color) {
    type = t;
    pos = vec3(at.x, 0, at.z);
    yaw = yaw_;
    if (t == BoatType::Speedboat) buildSpeedboat(color); else buildJetSki(color);
    hullB.smoothNormals();   // the chine and the stripe are split vertices: they stay crisp
    hull = hullB.build(); soft = softB.build(); glass = glassB.build(); metal = metalB.build();
    hullM.roughness = 0.18f; hullM.specular = 0.7f; hullM.shading = Shading::CarPaint;   // gel coat with a clear finish
    softM.roughness = 0.85f;
    glassM.tint = vec3(0.02f, 0.025f, 0.03f); glassM.roughness = 0.05f; glassM.specular = 1.0f; glassM.shading = Shading::CarPaint; glassM.twoSided = true;
    metalM.roughness = 0.3f; metalM.metallic = 0.8f;
    foamM.tint = vec3(0.85f, 0.9f, 0.92f); foamM.roughness = 0.85f; foamM.opacity = 0.55f; foamM.castShadow = false; foamM.twoSided = true;
    xf = mat4::translate(pos) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), yaw));
}

vec3 Boat::seat() const {
    return xf.point(type == BoatType::JetSki ? vec3(-0.35f, 0.62f + 0.32f, 0) : vec3(-0.55f, 0.95f * 0.45f + 0.5f, 0));
}

void Boat::update(float dt, float time, const std::function<bool(float, float)>& water) {
    if (ai && !occupied) {
        // cruise: hold a circle around the centre at a relaxed speed
        vec2 p(pos.x, pos.z), r = p - aiCentre;
        vec2 tangent = normalize(vec2(-r.y, r.x));
        float want = std::atan2(-tangent.y, tangent.x) + (length(r) - aiR) * 0.01f;
        str = clampf(wrapAngle(yaw - want) * 1.5f, -1, 1);
        thr = 0.45f;
    }
    if (!occupied && !ai) { thr = 0; str = 0; }
    // thrust, quadratic drag (planing hull) and reverse at a crawl
    float target = thr >= 0 ? thr * topSpeed : thr * 3.0f;
    float acc = (target - v) * (target > v ? thrust / topSpeed * 1.6f : 0.6f);
    v += acc * dt;
    v -= v * std::fabs(v) * 0.0012f * dt;
    // steering: a jet ski needs thrust to turn; a boat's rudder bites with speed
    float authority = type == BoatType::JetSki ? clampf(0.25f + std::fabs(thr), 0, 1) : clampf(std::fabs(v) / 6.0f, 0.15f, 1.0f);
    float wantRate = -str * turn * authority * (v >= 0 ? 1.0f : -1.0f);
    yawRate += (wantRate - yawRate) * damp(3.0f, dt);
    yaw += yawRate * dt;
    // slip: the stern skids out in hard turns at speed, then the hull bites again
    slip += (yawRate * v * 0.06f - slip) * damp(2.0f, dt);
    vec3 f = forward(), side(-f.z, 0, f.x);
    vec3 step = (f * v + side * slip) * dt;
    // shore: test the bow (or the stern in reverse) one hull length ahead; land stops the boat with a bump
    vec3 probe = pos + step + f * (v >= 0 ? size * 0.5f : -size * 0.5f);
    if (water && !water(probe.x, probe.z)) { v *= -0.25f; slip = 0; }
    else pos = pos + step;
    // ride: bow lift getting on the plane, lean into turns, swell
    float sp = std::fabs(v);
    float plane = sp < 9.0f ? sp / 9.0f * 0.11f : lerpf(0.11f, 0.035f, clampf((sp - 9.0f) / 8.0f, 0, 1));
    float swell = std::sin(pos.x * 0.21f + time * 1.3f) * 0.5f + std::sin(pos.z * 0.17f - time * 1.1f) * 0.5f;
    float swell2 = std::cos(pos.x * 0.21f + time * 1.3f) * 0.5f;
    float wantPitch = plane + swell2 * 0.035f * (type == BoatType::JetSki ? 1.4f : 1.0f) + acc * 0.006f;
    float wantRoll = -yawRate * sp * (type == BoatType::JetSki ? 0.035f : 0.015f) + std::sin(time * 0.9f + pos.z * 0.1f) * 0.02f;
    pitch += (wantPitch - pitch) * damp(4.0f, dt);
    roll += (clampf(wantRoll, -0.45f, 0.45f) - roll) * damp(3.0f, dt);
    float wantHeave = -0.2f + swell * 0.12f + std::min(sp, 12.0f) * 0.012f;   // sits lower at rest, rides up at speed
    heave += (wantHeave - heave) * damp(3.0f, dt);
    pos.y = heave;
    // wake points from the stern while under way
    for (auto& w : wake) w.age += dt;
    while (!wake.empty() && wake.front().age > 5.0f) wake.erase(wake.begin());
    wakeAcc += dt;
    if (sp > 1.5f && wakeAcc > 0.08f) {
        wakeAcc = 0;
        vec3 stern = vec3(pos.x, 0.02f, pos.z) - f * (size * 0.5f);
        wake.push_back({stern, side, 0.0f});
    } else if (sp <= 1.5f && !wake.empty()) {
        // drifting: the wake keeps fading out
    }
    xf = mat4::translate(pos) * mat4::rotate(quat::axisAngle(vec3(0, 1, 0), yaw)) * mat4::rotate(quat::axisAngle(vec3(1, 0, 0), roll))
         * mat4::rotate(quat::axisAngle(vec3(0, 0, 1), pitch));
}

void Boat::submit(Renderer& r) const {
    auto put = [&](const Mesh& m, const MeshBuilder& b, const Material& mt) {
        if (b.idx.empty()) return;
        DrawItem d;
        d.mesh = &m;
        d.sub = {0, uint32_t(b.idx.size()), 0};
        d.mat = const_cast<Material*>(&mt);
        d.model = xf;
        d.hasBounds = true;
        d.bmin = pos - vec3(size, 2, size);
        d.bmax = pos + vec3(size, 3, size);
        r.submit(d);
    };
    // foam band: starts at the hull's beam, spreads and thins out with age
    if (wake.size() >= 2) {
        MeshBuilder wb;
        float beam = type == BoatType::JetSki ? 0.6f : 1.1f;
        std::vector<vec3> pts;
        for (size_t i = 0; i < wake.size(); i++) {
            const WakePt& w = wake[i];
            float k = clampf(w.age / 5.0f, 0.0f, 1.0f);
            float half = (beam * 0.5f + w.age * 1.1f) * (1.0f - k * k);
            wb.color = vec4(1, 1, 1, 1);
            wb.add(w.p - w.side * half, vec3(0, 1, 0), vec2(0, 0));
            wb.add(w.p + w.side * half, vec3(0, 1, 0), vec2(1, 0));
        }
        // join the newest point to the stern
        vec3 f = forward(), sd(-f.z, 0, f.x), stern = vec3(pos.x, 0.02f, pos.z) - f * (size * 0.5f);
        wb.add(stern - sd * beam * 0.5f, vec3(0, 1, 0), vec2());
        wb.add(stern + sd * beam * 0.5f, vec3(0, 1, 0), vec2());
        for (uint32_t i = 0; i + 1 < uint32_t(wake.size() + 1); i++) {
            uint32_t a = i * 2;
            wb.tri(a, a + 1, a + 2, vec3(0, 1, 0));
            wb.tri(a + 1, a + 3, a + 2, vec3(0, 1, 0));
        }
        wakeMesh.upload(wb.v, wb.idx);
        wakeCount = uint32_t(wb.idx.size());
        DrawItem d;
        d.mesh = &wakeMesh;
        d.sub = {0, wakeCount, 0};
        d.mat = const_cast<Material*>(&foamM);
        d.model = mat4();
        r.submit(d);
    }
    put(hull, hullB, hullM);
    put(soft, softB, softM);
    put(glass, glassB, glassM);
    put(metal, metalB, metalM);
}

}  // namespace nl
