#include "timeofday.h"
#include "city.h"
#include <cmath>

namespace nl {

namespace {
float smooth(float a, float b, float x) {
    float t = std::min(1.0f, std::max(0.0f, (x - a) / (b - a)));
    return t * t * (3 - 2 * t);
}
vec3 mix3(vec3 a, vec3 b, float t) { return a + (b - a) * t; }
const float kMaxElevation = 68.0f;   // Miami-like latitude
}  // namespace

float TimeOfDay::sunElevation() const {
    // sunrise 6:00, solar noon 12:00, sunset 18:00 (simple symmetric day)
    float f = (hour - 6.0f) / 12.0f;
    return std::sin(f * PI) * kMaxElevation;
}

float TimeOfDay::nightFactor() const { return smooth(4.0f, -6.0f, sunElevation()); }

const char* TimeOfDay::skyTexture() const {
    float e = sunElevation();
    return e > 20.0f ? "sky/sky_day.jpg" : e > 6.0f ? "sky/sky_golden.jpg" : e > -3.0f ? "sky/sky_sunset.jpg" : "sky/sky_night.jpg";
}

void TimeOfDay::apply(Environment& env, City* city) const {
    lighting(env);
    env.sky = TextureCache::load(skyTexture(), true, false);
    if (city) {
        city->setNight(env.lightScale);
        env.lights = &city->lights;
    }
}

void TimeOfDay::lighting(Environment& env) const {
    float e = sunElevation();
    float f = (hour - 6.0f) / 12.0f;
    // the sun rises over the ocean (+x, east), passes the south (+z), sets in the west (-x)
    float az = f * PI;
    float er = std::max(e, -10.0f) * PI / 180.0f;
    vec3 hor = normalize(vec3(std::cos(az), 0.0f, 0.45f + 0.55f * std::sin(std::max(0.0f, std::min(1.0f, f)) * PI)));
    vec3 sun = normalize(hor * std::cos(er) + vec3(0, std::sin(er), 0));
    float night = nightFactor();

    if (e > -2.0f) {
        // sunlight: deep orange near the horizon, white-warm high in the sky
        float t = smooth(0.0f, 40.0f, e);
        vec3 c = mix3(vec3(3.1f, 1.45f, 0.62f), vec3(3.3f, 3.0f, 2.65f), t);
        env.sunColor = c * smooth(-2.0f, 5.0f, e);
        env.sunDir = normalize(vec3(sun.x, std::max(sun.y, 0.03f), sun.z));
    } else {
        // moonlight from the opposite side of the sky
        env.sunDir = normalize(vec3(-hor.x * 0.6f, 0.65f, -hor.z * 0.6f + 0.3f));
        env.sunColor = vec3(0.13f, 0.17f, 0.26f) * smooth(-2.0f, -10.0f, e);
    }
    float dusk = 1.0f - smooth(-4.0f, 10.0f, e);       // 0 day .. 1 after dusk
    env.ambient = 1.0f - 0.55f * dusk;
    env.skyIntensity = 1.0f - 0.7f * dusk;
    // clear tropical air: a thin blue haze by day (not grey), warm at the horizon at sunrise / sunset
    env.fogColor = mix3(mix3(vec3(0.56f, 0.70f, 0.88f), vec3(0.95f, 0.62f, 0.42f), smooth(25.0f, 2.0f, e)), vec3(0.035f, 0.045f, 0.07f), night);
    env.fogDensity = 0.00045f + 0.0009f * night;
    // the eye adapts: brighter exposure at night, slightly darker at noon
    env.exposure = 1.0f + 1.6f * night - 0.12f * smooth(30.0f, 60.0f, e);
    env.lift = mix3(vec3(0.012f, 0.02f, 0.03f), vec3(0.004f, 0.008f, 0.02f), night);
    env.gain = mix3(vec3(1.04f, 1.01f, 0.97f), vec3(0.95f, 0.98f, 1.06f), night);
    env.lightScale = night;
}

}  // namespace nl
