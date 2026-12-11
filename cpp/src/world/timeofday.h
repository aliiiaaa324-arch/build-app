// Day / night cycle: sun path, sky panorama, sun / moon colour, ambient, fog, exposure (eye adaptation),
// window and street-lamp lighting, all driven by a single clock.
#pragma once
#include "../render/renderer.h"

namespace nl {

class City;

struct TimeOfDay {
    float hour = 8.4f;          // 0..24 local time
    float speed = 0.0f;         // game hours per real second (0 = frozen)

    void advance(float dt) {
        hour += speed * dt;
        while (hour >= 24.0f) hour -= 24.0f;
        while (hour < 0.0f) hour += 24.0f;
    }
    /// sun elevation in degrees at the current hour (negative below the horizon)
    float sunElevation() const;
    /// 0 full day .. 1 full night
    float nightFactor() const;
    /// sky panorama for the current hour (relative asset path)
    const char* skyTexture() const;
    /// pure lighting for the current hour (sun, colours, fog, exposure, light scale); no GPU access
    void lighting(Environment& env) const;
    /// lighting + sky texture + the city's emissive materials / lamps
    void apply(Environment& env, City* city) const;
};

}  // namespace nl
