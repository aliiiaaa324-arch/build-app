// City built from assets/data/<name>.json (centimetres; data x/y map to world x/z):
// ground, beach/park/plaza areas, ocean, roads with sidewalks and paint, facade buildings with trim,
// awnings and rooftop plant, instanced palms / street trees. Geometry is batched per material and per
// spatial chunk so the renderer can frustum-cull it; buildings get static Jolt collision.
#pragma once
#include "../render/renderer.h"
#include "../physics/physics.h"
#include "geometry.h"
#include <map>
#include <memory>
#include <string>

namespace nl {

struct CityRoad {
    std::string name;
    std::vector<vec2> pts;   // metres, world x/z
    float width = 10;
    bool avenue = false;
    bool oneway = false;     // traffic only in the direction of `pts`
    int lanes = 2;
    bool highway = false;    // no sidewalks: guard rails, tall lamps
};

/// a plot kept free of buildings beside a road: fuel station or shop (game/stores.cpp builds on it)
struct CityLot {
    vec2 c;           // centre (world x/z)
    vec2 along, out;  // unit vectors: along the road, away from it (the frontage faces -out)
    float w = 30, d = 24;   // frontage width, depth
    int kind = 0;     // 0 fuel, 1 convenience, 2 diner, 3 clothes, 4 guns
    bool ny = false;
};

struct CityArea {
    std::string type;        // ocean, sand, grass, park, plaza
    std::string name;
    std::vector<vec2> pts;
};

class City {
public:
    /// the whole world: Miami, New York (north) and the interstate between them; `start` picks the spawn city
    bool load(const std::string& start, PhysicsWorld& phys);
    /// which city a point is in ("Miami", "NewYork" or "" on the interstate)
    const char* cityAt(vec2 p) const { return p.y < kNewYorkOffset.y + 400.0f ? "NewYork" : (p.y > -1400.0f ? "Miami" : ""); }
    static constexpr float kNYx = 30.0f, kNYz = -3041.4f;
    static inline const vec2 kNewYorkOffset{kNYx, kNYz};
    void submit(Renderer& r) const;
    vec3 viewPos;
    std::vector<std::pair<vec2, vec2>> hotelDoors;  // hotel buildings: entrance on the pavement, facing the street
    std::vector<std::pair<vec2, vec2>> kitFronts;   // modelled buildings: street-front centre, facing (for shots)   // camera position for the building kit's level of detail (set before submit)
    /// type of the area at a point ("sand", "ocean", ... or "" for streets)
    std::string areaAt(vec2 p) const;
    /// open water (inside an ocean area and not on land drawn over it, such as an island or a beach)
    bool isWater(vec2 p) const;
    std::vector<std::pair<vec2, vec2>> propsPlaced;
    std::vector<std::pair<vec2, vec2>> beachSpots, towerSpots;   // parasols / lifeguard huts: spot and the way to the sea (for shots)   // where each prop went and which way the road is (for shots)

    void setNight(float n);   // 0 day .. 1 night: window emission
    /// true if p lies on the asphalt of any road (except `skip`), widened by margin
    bool onRoad(vec2 p, float margin = 0.0f, int skip = -1) const;
    /// on a road or its sidewalks (no grass grows there)
    bool onPavement(vec2 p, float margin = 0.0f) const;
    /// parts [t0, t1] of a line (start p, direction dir, length l) not covered by any road except `self`
    std::vector<std::pair<float, float>> openIntervals(int self, vec2 p, vec2 dir, float l) const;

    vec3 spawn;
    vec2 libertyAt;      // Liberty Island centre (world)
    bool miami = true;
    vec2 boundsMin, boundsMax;
    vec2 edgeMin, edgeMax;   // the playable area (walls stand here)
    std::vector<CityRoad> roads;
    std::vector<CityArea> areas;
    std::vector<CityLot> lots;
    std::vector<std::vector<vec2>> footprints;   // building bases (for navigation)
    std::vector<PointLight> lights;              // street lamps (lit at night)
    size_t triangleCount = 0, batchCount = 0;

private:
    struct Batch {
        Mesh mesh;
        Material* mat;
        vec3 bmin, bmax;
    };
    std::vector<std::unique_ptr<Batch>> batches;
    // modelled Miami buildings (assets/props/miami_kit.glb): one mesh per building, placed on fitting lots
    struct KitKind { std::string name; Mesh lod0, lod1; vec3 size; size_t tris = 0; };
    struct KitInst { int kind; mat4 model; vec3 bmin, bmax, centre; };
    std::vector<std::unique_ptr<KitKind>> kitKinds;
    std::vector<Material*> kitMats, kitLit;
    std::vector<KitInst> kitInsts;
    void loadKit();
    bool placeKit(const std::vector<vec2>& pts, float h, uint64_t hash);
    PhysicsWorld* phys = nullptr;
    std::vector<std::unique_ptr<Material>> materials;
    std::vector<Material*> facadeMats;
    Material* lampMat = nullptr;
    Material* mat(const Material& m);
    Material* groundMat(const std::string& name, float scale, vec3 tint = {1, 1, 1});
    void flush(std::map<std::pair<int, int>, MeshBuilder>& chunks, Material* m, bool shadow = true);
    void buildAreas(size_t from = 0);
    void buildRoads(size_t from = 0);
    bool loadPart(const std::string& name, PhysicsWorld& phys, vec2 offset);
    void buildHighway(PhysicsWorld& phys);
    void buildEdge(PhysicsWorld& phys);   // the world's end: sea to the horizon and walls you cannot pass
    void buildHarbor(PhysicsWorld& phys);
    void buildLiberty(PhysicsWorld& phys, vec2 at);
    Material* torchMat = nullptr;
    std::map<std::string, vec3> spawns;

    void buildBuildings(const void* json, PhysicsWorld& phys);
    void planLots(size_t fromRoad);
    bool inLot(const std::vector<vec2>& poly) const;
    void buildTrees(const void* json);
    /// street furniture from photo-scanned CC0 models (Poly Haven): bins, benches, utility boxes, planters on the
    /// curb side; boxes, barrels and crates against the buildings
    struct PropSpot { vec2 p, toRoad; bool curb; };
    std::vector<PropSpot> propSpots;
    void buildProps(PhysicsWorld& phys);
    void buildBeach(size_t fromArea, PhysicsWorld& phys);
    bool clipToStreets(std::vector<vec2>& pts) const;
    size_t partR0 = 0;   // first road of the part being loaded
};

}  // namespace nl
