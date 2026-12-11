// Fuel stations and shops on the plots the city keeps free beside its streets (City::lots). All original designs and
// names (no real brands): canopy on columns with lit soffit panels, pump islands, a kiosk with a glass front and a lit
// sign, a price pylon; shops with glass storefronts, awnings, lit fascia signs and a glowing interior with shelves.
// The signs are real text, rasterised from the game's font atlas into textures. Stores are places the player uses:
// the fuel pumps fill the car, the counters open a shop menu (game.cpp).
#pragma once
#include "../render/renderer.h"
#include "../world/city.h"
#include "../physics/physics.h"
#include <string>
#include <vector>

namespace nl {

enum class StoreKind { Fuel = 0, Convenience, Diner, Clothes, Guns, Beauty, Barber };

struct Store {
    StoreKind kind;
    std::string name;      // sign text
    std::string nameAr;    // Arabic name for the HUD
    vec3 door;             // where the player stands to buy (world)
    std::vector<vec3> pumps;   // fuel stations: where a car stops to fill up
    vec3 centre;
    vec3 front;            // unit vector from the plot toward its street
    vec3 brand;            // brand colour (linear)
};

class Stores {
public:
    void build(const City& city, PhysicsWorld& phys);
    void submit(Renderer& r, vec3 camPos) const;
    /// lights for the night: canopy soffits, shop windows
    const std::vector<PointLight>& lights() const { return lamps; }
    /// index of the store whose door is within `r` of p (on foot), or -1
    int nearDoor(vec3 p, float r) const;
    /// index of the fuel station with a pump within `r` of p (in a car), or -1
    int nearPump(vec3 p, float r) const;
    void setNight(float n);
    std::vector<Store> list;

private:
    struct Part { Mesh mesh; Material* mat; vec3 bmin, bmax; };
    std::vector<Part> parts;
    std::vector<std::unique_ptr<Material>> mats;
    std::vector<PointLight> lamps;
    Material* signMats[16] = {};
    std::vector<Material*> glowMats;
    Material* newMat(const Material& m);
};

/// text rendered into a texture with the UI font (white glyphs with an outline-free soft edge over `bg`)
Texture* signTexture(const std::string& key, const std::string& utf8, int w, int h, vec3 bg, vec3 fg);

}  // namespace nl
