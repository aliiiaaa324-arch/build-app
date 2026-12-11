#include "player.h"
#include <cmath>

namespace nl {

void Player::spawn(PhysicsWorld& w, vec3 at, const Look& look) {
    phys = &w;
    body.setLook(look, true);
    body.pos = at;
    body.pos.y = w.groundHeight(at.x, at.z, at.y + 3.0f);
    body.attachPhysics(&w, [&w](float x, float z, vec3* n) { return w.groundHeight(x, z, 5.0f, n); });
}

/// move a sphere at `height` above the feet, sliding along walls (up to 3 contacts)
vec3 Player::slide(vec3 from, vec3 delta, float height) {
    vec3 p = from + vec3(0, height, 0);
    for (int it = 0; it < 3 && length(delta) > 1e-5f; it++) {
        RayHit h = phys->sweepSphere(p, p + delta, radius);
        if (!h.hit) { p = p + delta; break; }
        float f = std::max(0.0f, h.fraction - 0.01f);
        p = p + delta * f;
        vec3 rest = delta * (1.0f - f);
        vec3 n = h.normal;
        n.y = 0;                       // walls only; slopes are handled by the ground probe
        n = normalize(n);
        if (length(n) < 0.5f) break;
        delta = rest - n * dot(rest, n);
    }
    return p - vec3(0, height, 0);
}

void Player::update(float dt, const Input& in, float camYaw) {
    if (!phys) return;
    vec2 m = in.move;
    float mag = std::min(1.0f, length(m));
    // camera-relative direction: forward is where the camera looks
    vec3 fwd(std::sin(camYaw), 0, std::cos(camYaw)), right(-std::cos(camYaw), 0, std::sin(camYaw));
    vec3 wish = (fwd * m.y + right * m.x);
    if (length(wish) > 1e-4f) wish = normalize(wish);
    float target = mag < 0.05f ? 0.0f : (in.sprint ? sprintSpeed : (mag > 0.7f ? runSpeed : walkSpeed * (0.5f + mag)));
    swimming = water && !body.dead && water(body.pos.x, body.pos.z);
    if (swimming) target = mag < 0.05f ? 0.0f : (in.sprint ? swimSprint : swimSpeed * (0.4f + 0.6f * mag));
    vec3 hv(vel.x, 0, vel.z);
    vec3 want = wish * target;
    float accel = swimming ? (target > length(hv) ? 1.6f : 1.0f) : (grounded ? (target > length(hv) ? 9.0f : 12.0f) : 1.5f);
    hv = lerp(hv, want, damp(accel, dt));
    vel.x = hv.x;
    vel.z = hv.z;
    // turn the body toward the movement direction
    if (length(hv) > 0.2f) {
        float yawWant = std::atan2(hv.x, hv.z);
        body.yaw += wrapAngle(yawWant - body.yaw) * damp(10.0f, dt);
    }
    if (body.dead) { body.update(dt); return; }
    // horizontal move at knee height (so curbs/steps below are stepped over) and at chest height
    vec3 p = body.pos;
    vec3 step = vec3(vel.x, 0, vel.z) * dt;
    vec3 base = p;
    if (base.y < 0.0f) base.y = 0.0f;   // in the water: sweep at the surface (the seabed is not a wall)
    vec3 a = slide(base, step, 0.45f);
    vec3 b = slide(base, a - base, 1.3f);
    p = vec3(b.x, p.y, b.z);
    body.swim += ((swimming ? 1.0f : 0.0f) - body.swim) * damp(4.0f, dt);
    if (swimming) {
        // float with the head out of the water (surface at y = 0), gently bobbing; no jumping
        float H = body.look.height;
        float mv = clampf(length(hv) / 1.0f, 0.0f, 1.0f);
        float want = -lerpf(0.86f, 0.8f, mv) * H + 0.04f * std::sin(body.phase + 0.0f) + 0.03f * std::sin(t_ * 1.7f);
        t_ += dt;
        p.y += (want - p.y) * damp(2.5f, dt);
        vel.y = 0;
        grounded = false;
        body.pos = p;
        body.speed = length(hv);
        body.update(dt);
        return;
    }
    if (p.y < -0.05f) {   // climbing out onto the shore
        p.y += std::min(-p.y, dt * 1.8f);
        body.pos = p;
        body.speed = length(hv);
        body.update(dt);
        return;
    }
    // vertical: gravity, jump and ground snap with step-up up to 0.4 m
    if (grounded && in.jump) { vel.y = 4.6f; grounded = false; }
    vel.y -= 9.81f * dt;
    p.y += vel.y * dt;
    vec3 gn;
    float g = phys->groundHeight(p.x, p.z, p.y + 0.45f, &gn);
    if (p.y <= g + 0.02f || (grounded && p.y - g < 0.25f && vel.y <= 0)) {
        p.y = g;
        vel.y = 0;
        grounded = true;
    } else {
        grounded = false;
    }
    body.pos = p;
    body.speed = length(vec3(vel.x, 0, vel.z));
    body.update(dt);
}

void CameraRig::update(float dt, const Input& in, const Player& p, PhysicsWorld& w, Camera& cam) {
    yaw -= in.look.x * lookSensitivity;
    pitch = clampf(pitch + in.look.y * lookSensitivity, -0.35f, 1.1f);
    vec3 want = p.position() + vec3(0, 1.55f, 0);
    if (!init) { focus = want; init = true; }
    focus = lerp(focus, want, damp(14.0f, dt));
    // orbit behind, slightly over the right shoulder
    vec3 back(-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch));
    vec3 right(-std::cos(yaw), 0, std::sin(yaw));
    vec3 pivot = focus + right * 0.45f;
    float d = distance + p.body.speed * 0.12f;
    RayHit h = w.sweepSphere(pivot, pivot + back * d, 0.22f);
    float allowed = h.hit ? std::max(0.4f, d * h.fraction - 0.05f) : d;
    curDist = allowed < curDist ? allowed : curDist + (allowed - curDist) * damp(3.0f, dt);
    cam.pos = pivot + back * curDist;
    cam.target = pivot + vec3(0, -0.15f, 0) - back * 2.0f;
    cam.fov = 0.95f + clampf((p.body.speed - 4.0f) * 0.03f, 0.0f, 0.1f);
}

}  // namespace nl
