// Car interiors: a detailed cabin generated in code and fitted to each car (C++ port of the owner's
// "Neon Legacy car interior kit" layout, originally a Blender script): dashboard with upper pad and lower fascia,
// instrument binnacle with a digital cluster, centre infotainment screen, four air vents with slats, climate dials
// and switches, steering column and leather wheel with spokes and multifunction buttons, centre console with gear
// selector, cup holders and charging pad, two bucket seats (cushion, backrest, insert, bolsters, headrest, contrast
// stitching), door cards with armrests, trim, handles and window switches, pedals with grips, rear-view mirror,
// overhead console with reading lights, seat-belt buckles, rear bench. Every part is a rounded box / cylinder /
// torus with smooth normals (the kit's bevel modifiers).
#pragma once
#include "../render/renderer.h"
#include "../world/geometry.h"

namespace nl {

/// the instrument cluster face (speedometer and rev counter, no needles: those are live geometry)
Texture* gaugeTexture();
Texture* gearTexture();

struct CabinFit {
    float x0, x1;        // rear and front of the cabin (local x, forward +)
    float floorY, roofY; // floor and headliner heights
    float halfW;         // half the inner width (local z, right +)
    int style = 0;       // trim scheme: 0 black/aluminium, 1 cognac/walnut, 2 grey cloth, 3 red/carbon, 4 cream/piano black, 5 navy/steel
};

struct CarInterior {
    enum Mat { Leather, SoftPanel, Plastic, Metal, Chrome, Glass, Screen, Red, Rubber, Stitch, Liner, Carpet, Gauges, Display, COUNT };
    Mesh mesh;                       // one sub-mesh per material
    Mesh doorMesh;                   // driver's door card (drawn with the door)
    Mesh wheelMesh;                  // steering wheel (drawn turned by the steering)
    Material mats[COUNT];
    vec3 driverHip;                  // driver's hip point (local)
    vec3 eye;                        // driver's eye point (local): cockpit camera
    vec3 wheelCentre;
    float roofLine = 1.2f;           // top of the side windows (local y)
    float wheelRadius = 0.18f;       // steering wheel rim radius (m)
    /// live dials: a needle drawn over the cluster turns with the speed or the revs
    struct Dial { vec3 c, right, up, n; float r; int kind; float maxV; };   // kind 0 speed (km/h), 1 rpm
    std::vector<Dial> dials;
    Mesh clusterMesh;                // a sharp cluster drawn over a model's own (soft) printed one
    bool hasCluster = false;
    Mesh bezelMesh, wellMesh, lensMesh;   // chrome rims, recessed dial wells and the cover glass over a drawn cluster
    uint32_t bezelN = 0, wellN = 0, lensN = 0;
    bool built = false;
    bool generated = false;          // the kit cabin (not the model's own)
    void build(const CabinFit& f);
};

}  // namespace nl
