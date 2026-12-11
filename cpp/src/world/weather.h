// Weather: clear / cloudy / rain / storm with smooth transitions. Clouds dim and soften the sun, rain wets
// surfaces gradually (and puddles form later, and dry out slowly once the sun returns), wind bends vegetation
// and slants the rain, storms add lightning. Writes into the renderer's Environment after TimeOfDay.
#pragma once
#include "../render/renderer.h"

namespace nl {

class Weather {
public:
    enum Kind { Clear = 0, Cloudy, Rain, Storm };

    /// change the target weather; `instant` jumps there (including fully wet ground for rain / storm)
    void set(Kind k, bool instant = false);
    /// random weather changes every few minutes
    void setAutomatic(bool on, uint64_t seed = 1) { automatic = on; rng = Rng(seed); }
    void update(float dt);
    void apply(Environment& env) const;
    /// sky panorama to use instead of the time-of-day one (nullptr = keep)
    const char* skyOverride(float sunElevation) const;

    Kind target() const { return goal; }
    float cloud = 0.1f, rain = 0.0f, wind = 1.0f, wetness = 0.0f, puddles = 0.0f, lightning = 0.0f;

private:
    Kind goal = Clear;
    bool automatic = false;
    float changeTimer = 240.0f, flashTimer = 8.0f;
    Rng rng{1};
    static void approach(float& v, float target, float rate, float dt);
};

}  // namespace nl
