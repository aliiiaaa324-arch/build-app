// Unit test for the C++ vehicle core (run in CI before the iOS build).
#include "VehicleCore.h"
#include <cmath>
#include <cstdio>

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s\n", msg); ++fails; } else std::printf("ok:   %s\n", msg); } while (0)

static float run(NLCarParams p, float seconds, int *gearOut, float *t100) {
    NLDrivetrain d{850, 1, 0, 0};
    float v = 0, dt = 1.f / 60.f;
    *t100 = -1;
    for (int i = 0; i < int(seconds * 60); ++i) {
        v += nl_drive_accel(&d, &p, v, 1.f, dt) * dt;
        if (*t100 < 0 && v * 3.6f >= 100.f) *t100 = i * dt;
    }
    *gearOut = d.gear;
    return v;
}

int main() {
    int gear; float t100;
    NLCarParams sports{1450, 10.5f, 85, 0.35f, 4.55f, 1.98f, 0.46f, 1.25f};
    float v = run(sports, 25, &gear, &t100);
    std::printf("sports: %.0f km/h after 25 s, gear %d, 0-100 in %.1f s\n", v * 3.6f, gear, t100);
    CHECK(t100 > 2.0f && t100 < 6.0f, "sports car 0-100 km/h between 2 and 6 s");
    CHECK(gear >= 4, "sports car shifts up to at least 4th");
    CHECK(v * 3.6f > 180 && v * 3.6f < 320, "sports car top speed plausible");

    NLCarParams bus{12000, 2.2f, 26, 0.5f, 12, 2.55f, 1.2f, 0.6f};
    v = run(bus, 30, &gear, &t100);
    std::printf("bus: %.0f km/h after 30 s\n", v * 3.6f);
    CHECK(v * 3.6f > 40 && v * 3.6f < 100, "bus speed plausible");

    NLSuspension s{};
    for (int i = 0; i < 120; ++i) nl_suspension_step(&s, &sports, 0, 9.0f, 20, 1.f / 60.f);
    CHECK(s.roll < -0.01f, "body rolls out of a right-hand corner");
    CHECK(std::fabs(s.roll) <= 0.11f, "roll stays within limits");
    for (int i = 0; i < 120; ++i) nl_suspension_step(&s, &sports, -9.0f, 0, 20, 1.f / 60.f);
    CHECK(s.pitch < 0, "nose dives under braking");
    float lim = nl_yaw_limit(&sports, &s, 20, 0), limHB = nl_yaw_limit(&sports, &s, 20, 1);
    CHECK(limHB > lim, "handbrake allows more rotation");
    return fails ? 1 : 0;
}
