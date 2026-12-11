// NEON LEGACY — vehicle core implementation (C++17).
#include "VehicleCore.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr std::array<float, 6> kRatios = {3.55f, 2.28f, 1.62f, 1.24f, 1.0f, 0.82f};
constexpr float kIdle = 850.f;
constexpr float kRedline = 6900.f;
constexpr float kUpshift = 6300.f;
constexpr float kDownshift = 2400.f;
constexpr float kShiftTime = 0.16f;
constexpr float kPi = 3.14159265f;

/// Final drive so that 6th gear reaches top speed slightly below the redline.
float finalDrive(const NLCarParams &p) {
    const float wheelRps = p.topSpeed / (2.f * kPi * std::max(0.2f, p.wheelRadius));
    return (kRedline * 0.93f / 60.f) / (wheelRps * kRatios.back());
}

float rpmFor(const NLCarParams &p, float vf, int gear) {
    const float wheelRps = std::fabs(vf) / (2.f * kPi * std::max(0.2f, p.wheelRadius));
    return wheelRps * kRatios[gear - 1] * finalDrive(p) * 60.f;
}

/// Normalised torque curve: builds from idle, peaks ~4600 rpm, falls towards the redline.
float torqueCurve(float rpm) {
    const float x = std::clamp((rpm - kIdle) / (kRedline - kIdle), 0.f, 1.f);
    return 0.62f + 0.48f * std::sin(x * kPi * 0.92f) - 0.18f * x * x;
}

template <typename T> T approach(T v, T target, T rate) { return v + (target - v) * rate; }

} // namespace

extern "C" {

float nl_drive_accel(NLDrivetrain *d, const NLCarParams *p, float vf, float throttle, float dt) {
    if (d->gear < 1 || d->gear > 6) d->gear = 1;
    throttle = std::clamp(throttle, 0.f, 1.f);
    // gear selection
    if (d->shiftTimer > 0.f) {
        d->shiftTimer -= dt;
    } else {
        const float r = rpmFor(*p, vf, d->gear);
        if (r > kUpshift && d->gear < 6 && throttle > 0.05f) { d->gear++; d->shiftTimer = kShiftTime; }
        else if (r < kDownshift && d->gear > 1) { d->gear--; d->shiftTimer = kShiftTime * 0.6f; }
    }
    // engine speed: wheels drive the engine once the clutch is engaged; launch slip in 1st
    const float wheelRpm = rpmFor(*p, vf, d->gear);
    const float launch = d->gear == 1 ? kIdle + 2600.f * throttle : kIdle;
    const float target = std::clamp(std::max(wheelRpm, launch), kIdle, kRedline);
    d->rpm = approach(d->rpm, target, std::min(1.f, dt * (d->shiftTimer > 0.f ? 8.f : 14.f)));
    d->boost = approach(d->boost, throttle > 0.6f && d->rpm > 2800.f ? 1.f : 0.f, std::min(1.f, dt * 2.5f));

    if (d->shiftTimer > 0.f) return 0.f;   // torque cut during the shift
    // wheel force from torque × gearing, normalised so the car keeps its tuned feel
    const float gearMul = kRatios[d->gear - 1] / kRatios[1];
    const float torque = torqueCurve(d->rpm) * (0.92f + 0.12f * d->boost);
    float a = p->accelRef * throttle * torque * std::sqrt(gearMul) * 1.08f;
    // aerodynamic drag + rolling resistance shape the top end
    const float v = std::max(0.f, vf);
    const float drag = p->accelRef * 1.05f * (v / p->topSpeed) * (v / p->topSpeed);
    a -= drag * throttle;
    // traction limit (≈ 1.0 g scaled by grip)
    const float traction = 9.81f * (0.75f + 0.3f * p->grip);
    if (d->rpm >= kRedline - 1.f) a = std::min(a, 0.f);   // limiter
    return std::clamp(a, -2.f, traction);
}

void nl_drive_coast(NLDrivetrain *d, const NLCarParams *p, float vf, float dt) {
    if (d->gear < 1 || d->gear > 6) d->gear = 1;
    if (d->shiftTimer > 0.f) d->shiftTimer -= dt;
    while (d->gear > 1 && rpmFor(*p, vf, d->gear) < kDownshift - 300.f) d->gear--;
    const float target = std::clamp(rpmFor(*p, vf, d->gear), kIdle, kRedline);
    d->rpm = approach(d->rpm, target, std::min(1.f, dt * 6.f));
    d->boost = approach(d->boost, 0.f, std::min(1.f, dt * 3.f));
}

void nl_suspension_step(NLSuspension *s, const NLCarParams *p, float longAcc, float latAcc, float speed, float dt) {
    dt = std::min(dt, 1.f / 30.f);
    // spring/damper tuned by mass: heavier = softer, slower body motion
    const float massK = std::clamp(1500.f / std::max(600.f, p->mass), 0.35f, 1.4f);
    const float kRoll = 70.f * massK, cRoll = 11.f * std::sqrt(massK);
    const float kPitch = 85.f * massK, cPitch = 12.f * std::sqrt(massK);
    const float kHeave = 260.f * massK, cHeave = 22.f * std::sqrt(massK);
    // load transfer targets (rad): lean outward in corners, squat/dive on throttle/brake
    const float rollTarget = std::clamp(-latAcc * 0.0105f * p->cgHeight / 0.55f, -0.085f, 0.085f);
    const float pitchTarget = std::clamp(longAcc * 0.0065f * p->cgHeight / 0.55f, -0.06f, 0.05f);
    // road texture: two incommensurate sines + a little roughness, scaled with speed
    s->noisePhase += std::fabs(speed) * dt * 1.9f;
    const float sp = std::min(1.f, std::fabs(speed) / 22.f);
    const float road = (std::sin(s->noisePhase) * 0.6f + std::sin(s->noisePhase * 2.37f + 1.3f) * 0.4f) * 0.011f * sp;

    s->rollVel += ((rollTarget - s->roll) * kRoll - s->rollVel * cRoll) * dt;
    s->roll += s->rollVel * dt;
    s->pitchVel += ((pitchTarget - s->pitch) * kPitch - s->pitchVel * cPitch) * dt;
    s->pitch += s->pitchVel * dt;
    s->heaveVel += ((road - s->heave) * kHeave - s->heaveVel * cHeave) * dt;
    s->heave += s->heaveVel * dt;
    s->roll = std::clamp(s->roll, -0.11f, 0.11f);
    s->pitch = std::clamp(s->pitch, -0.08f, 0.07f);
    s->heave = std::clamp(s->heave, -0.05f, 0.05f);
    // per-wheel compression from the body pose (positive = compressed)
    const float hw = p->width * 0.5f, hl = p->length * 0.32f;
    const float side[4] = {-1.f, 1.f, -1.f, 1.f};
    const float fore[4] = {1.f, 1.f, -1.f, -1.f};
    for (int i = 0; i < 4; ++i) {
        s->comp[i] = -s->heave + side[i] * s->roll * hw - fore[i] * s->pitch * hl;
    }
}

float nl_yaw_limit(const NLCarParams *p, const NLSuspension *s, float speed, int handbrake) {
    // weight transfer slightly reduces total grip at high roll angles
    const float rollLoss = 1.f - std::min(0.15f, std::fabs(s->roll) * 1.2f);
    const float g = p->grip * 9.81f * rollLoss;
    return g / std::max(std::fabs(speed), 1.f) * (handbrake ? 1.8f : 1.f);
}

} // extern "C"
