#include "weather.h"
#include <cmath>

namespace nl {

namespace {
struct Targets { float cloud, rain, wind; };
const Targets kTargets[4] = {{0.1f, 0.0f, 1.0f}, {0.7f, 0.0f, 1.4f}, {0.9f, 0.7f, 1.8f}, {1.0f, 1.0f, 3.0f}};
vec3 mix3(vec3 a, vec3 b, float t) { return a + (b - a) * t; }
}  // namespace

void Weather::approach(float& v, float target, float rate, float dt) {
    float d = target - v, step = rate * dt;
    v = std::fabs(d) <= step ? target : v + (d > 0 ? step : -step);
}

void Weather::set(Kind k, bool instant) {
    goal = k;
    if (instant) {
        cloud = kTargets[k].cloud;
        rain = kTargets[k].rain;
        wind = kTargets[k].wind;
        wetness = rain > 0 ? 1.0f : 0.0f;
        puddles = rain > 0 ? 1.0f : 0.0f;
    }
}

void Weather::update(float dt) {
    if (automatic) {
        changeTimer -= dt;
        if (changeTimer <= 0) {
            // Miami: mostly clear, afternoon showers, the odd storm
            float u = rng.uniform();
            set(u < 0.45f ? Clear : u < 0.7f ? Cloudy : u < 0.92f ? Rain : Storm);
            changeTimer = rng.range(150.0f, 420.0f);
        }
    }
    const Targets& t = kTargets[goal];
    approach(cloud, t.cloud, 0.03f, dt);
    // rain only starts once the sky is heavy, and stops before it clears
    approach(rain, cloud > 0.75f ? t.rain : 0.0f, 0.06f, dt);
    approach(wind, t.wind, 0.15f, dt);
    // surfaces soak quickly in rain and dry slowly (faster under a clear sky); puddles lag behind
    if (rain > 0.02f) wetness = std::min(1.0f, wetness + rain * 0.05f * dt);
    else wetness = std::max(0.0f, wetness - (0.004f + 0.01f * (1.0f - cloud)) * dt);
    float puddleGoal = wetness > 0.5f && rain > 0.2f ? (wetness - 0.5f) * 2.0f : std::min(puddles, wetness);
    approach(puddles, puddleGoal, rain > 0.2f ? 0.02f : 0.006f, dt);
    // lightning in storms: a bright flash that decays in a fraction of a second
    lightning = std::max(0.0f, lightning - dt * 6.0f);
    if (goal == Storm && rain > 0.6f) {
        flashTimer -= dt;
        if (flashTimer <= 0) {
            lightning = 1.0f;
            flashTimer = rng.range(5.0f, 16.0f);
        }
    }
}

void Weather::apply(Environment& env) const {
    float c = cloud;
    // overcast: the sun is dimmed (and its shadows with it), the sky light turns grey and flat
    env.sunColor = env.sunColor * (1.0f - 0.88f * c * c);
    env.ambient *= 1.0f - 0.2f * c;
    env.skyIntensity *= 1.0f - 0.35f * c;
    float lum = (env.fogColor.x + env.fogColor.y + env.fogColor.z) / 3.0f;
    env.fogColor = mix3(env.fogColor, vec3(lum * 0.85f, lum * 0.88f, lum * 0.95f), c);
    env.fogDensity += 0.0035f * rain;
    env.exposure *= 1.0f + 0.25f * c;
    env.shafts *= 1.0f - c;
    env.wetness = wetness;
    env.puddles = puddles;
    env.rain = rain;
    env.windScale = wind;
    if (lightning > 0.0f) {
        env.sunColor = env.sunColor + vec3(6.0f, 6.5f, 8.0f) * lightning;
        env.skyIntensity += 2.5f * lightning;
        env.ambient += 1.5f * lightning;
    }
}

const char* Weather::skyOverride(float sunElevation) const {
    if (cloud > 0.6f && sunElevation > -3.0f) return "sky/sky_storm.jpg";
    return nullptr;
}

}  // namespace nl
