// Vehicles: procedural car bodies (lofted sections: hood, cabin, trunk; glass greenhouse; wheels with tyres and rims;
// head / tail lights), two drive modes sharing one model:
//  - physical: Jolt wheeled vehicle (spring / damper suspension per wheel, tyre friction curves, anti-roll bars,
//    engine torque curve, 5-speed automatic gearbox, rear differential), brakes / handbrake, fuel use, collision
//    damage that dents the body mesh, cracks and shatters the windows (shards are Jolt bodies) and can kill the engine;
//  - kinematic: AI traffic moves the car along its lane path; it still pushes / blocks physical bodies.
#pragma once
#include "../render/renderer.h"
#include "../physics/physics.h"
#include "../platform/app.h"
#include "../world/geometry.h"
#include "interior.h"
#include <memory>

namespace JPH { class VehicleConstraint; class VehicleCollisionTester; class WheeledVehicleController; }

namespace nl {

enum class CarType { Sedan, SUV, Taxi, Police, Sports };

struct CarModel {
    CarType type = CarType::Sedan;
    float length = 4.6f, width = 1.84f, height = 1.45f, wheelR = 0.33f, wheelbase = 2.75f, track = 1.56f;
    float mass = 1350.0f, maxForce = 7200.0f, topSpeed = 52.0f;
    std::vector<Vertex> bodyVerts;   // paint (local space: x forward, y up, z right)
    std::vector<uint32_t> bodyIdx, glassIdx, trimIdx, lightIdx, tailIdx;
    std::vector<Vertex> glassVerts, trimVerts, lightVerts, tailVerts;
    Mesh wheel;                      // tyre + rim, rotates about z
    SubMesh tyreSub, rimSub;
    static CarModel* get(CarType t);
    // a real model (CC0 .glb from assets/vehicles) instead of the lofted body
    bool glb = false;
    bool noCockpit = false;          // cabin too sparse in the source for a driver's view
    Mesh glbBody;                    // one sub-mesh per material; glass split out to its own sub
    std::vector<Material> glbMats;
    Material wheelMat;
    float noseX = 2.3f, tailX = -2.3f;   // front / rear of the body (local x)               // tyres / rims: unpainted atlas, standard shading
    Mesh glbWheel[4];                // FL, FR, RL, RR: centred on the hub, axle along z
    vec3 wheelAt[4];
    bool paintable = false;          // body colour can be changed (no livery)
    // cabin seen through the glass: floor, door cards, dashboard, seats, wheel, headliner (built from the glass bounds)
    bool glassClear = false;         // windows can be see-through (reliable glass split)
    float glassUvPerM = 0.1f;        // uv units per metre on the windows
    std::vector<Vertex> glbV;        // body vertices / indices kept for per-car dents
    std::vector<uint32_t> glbI;
    // bonnet (front) and boot lid (rear): the top panels split from the body, hinged at the windscreen / at the tail;
    // an engine bay and a boot floor fill the holes when they are open
    Mesh glbHood, glbBoot, bayMesh, engineMesh;
    // the engine under the bonnet (a real model, by car): one sub-mesh per material and part; engStage says which
    // upgrade a sub belongs to (0 the engine itself, 1 cold-air intake, 2 intercooler and its pipes)
    std::vector<Material> engMats;
    std::vector<int> engStage;
    std::string engineName;
    std::vector<int> lidMatIds;      // materials other than the paint that went onto a lid
    // exhaust: muffler, pipe along the floor, tail pipe(s) with chrome tips under the rear bumper (sub 0 chrome, 1 steel)
    Mesh exhMesh;
    vec3 exhTip[2];
    int exhTips = 0;
    vec3 hoodHinge, bootHinge;
    bool hasHood = false, hasBoot = false;
    Mesh glbDoor;                    // driver's door, split from the body (same materials), hinged at doorHinge
    vec3 doorHinge;
    bool hasDoor = false;
    // side mirrors (0 left -z, 1 right +z): split from the body, centred on their own pivot, so a side swipe can tear
    // them off as loose bodies
    Mesh glbMirror[2];
    vec3 mirrorAt[2], mirrorHalf[2];
    bool hasMirror[2] = {false, false};
    CarInterior interior;            // detailed cabin (dash, cluster, screens, wheel, seats, door cards, pedals ...)
    int glassSub = -1, lightSub = -1, tailSub = -1;   // material ids of the split-out glass / head / tail lights
    bool clean = false;              // fitted model (tools/sf_cars.py): materials by role, no atlas guesswork
    Mesh steerMesh;                  // clean models: their own steering wheel (model space), turned about steerAxis
    vec3 steerAxis{-0.9f, 0.43f, 0};
    static CarModel* getGlb(const std::string& id, CarType t);
    /// the glb id used for a type (variety picked by `seed`)
    static std::string pickId(CarType t, uint32_t seed);
};

class Vehicle {
public:
    ~Vehicle();
    void create(PhysicsWorld& w, CarType t, vec3 pos, float yaw, vec3 paint, bool physical, const char* modelId = nullptr);
    /// physical car: throttle -1..1 (negative = brake / reverse), steer -1..1 (right +), handbrake
    void drive(float throttle, float steer, bool handbrake);
    void update(float dt);
    /// kinematic placement (AI traffic)
    void place(vec3 pos, float yaw, float speed, float dt);
    void makePhysical();
    /// workshop: paint colour (linear rgb), finish 0 gloss, 1 metallic, 2 pearl, 3 matte; window tint 0 clear .. 3 limo
    void respray(vec3 color, int finish);
    /// a factory paint as real cars wear it (weighted like the colours on real roads): linear colour, metal-flake
    /// amount (0 solid, ~0.35 pearl, ~0.65 metallic)
    struct FactoryPaint { vec3 color; float flake; };
    static FactoryPaint pickFactoryPaint(uint32_t random);
    float paintFlake = -1.0f;   // set before create() to choose the flake; < 0 picks it from the colour
    void setTint(int level);
    vec3 paintColor() const { return paintRGB; }
    int finish = 0, tintLevel = 0;
    /// where the driver sits (world), when the model has a cabin
    bool hasCabin() const;             // the driver is visible through the windows
    vec3 driverSeatWorld() const;
    /// first-person view from the driver's seat (the windows turn clear from inside)
    bool cockpit = false;
    /// driver's door: 0 shut .. 1 open (eased towards the target)
    float doorOpen = 0, doorTarget = 0;
    float hoodOpen = 0, hoodTarget = 0, bootOpen = 0, bootTarget = 0;   // 0 shut .. 1 up on its stay
    /// engine upgrades: 0 stock, 1 cold-air intake, 2 + intercooler, 3 + stage-3 tune (more torque each, parts on show)
    int engineStage = 0;
    void setEngineStage(int s);
    static float stageTorque(int s) { static const float f[4] = {1.0f, 1.08f, 1.2f, 1.38f}; return f[s < 0 ? 0 : s > 3 ? 3 : s]; }
    /// a person at the car: open / shut the bonnet or the boot, whichever end they stand at (false: not at an end)
    bool toggleLid(vec3 worldPos);
    /// a punch: dents the panel at the fist, cracks or breaks a window; `power` 0..1 from the hero's strength
    bool punch(vec3 worldFrom, vec3 worldDir, float power);
    float doorAngle() const { float e = doorOpen * doorOpen * (3.0f - 2.0f * doorOpen); return e * 1.05f; }
    /// where someone stands to open the driver's door (world), and the seat's local frame
    vec3 doorStandWorld() const;
    vec3 localToWorld(vec3 p) const { return xf.point(p) - vec3(0, sink, 0); }
    bool cockpitAvailable() const;
    const CarModel* carModel() const { return model; }
    float steerAngle() const { return steerV; }   // current steering (-1..1 scaled to the wheel lock)
    vec3 eyeWorld() const;
    mat4 bodyTransform() const { return xf; }                 // AI car taken over (carjack): becomes a raycast vehicle with its velocity
    void submit(Renderer& r, const Camera& cam);

    vec3 position() const { return pos; }
    vec3 velocity() const { return phys && !chassis.IsInvalid() ? phys->velocity(chassis) : vec3(); }
    vec3 forward() const;
    float yaw() const;
    float speed() const { return spd; }  // m/s along forward
    int gear() const { return gearNo; }
    float rpm() const { return rpmV; }
    bool physical() const { return veh != nullptr; }
    JPH::BodyID body() const { return chassis; }
    /// slow the body down (flooding, scripted stops): velocities scaled by these factors
    void dampen(float lin, float ang);
    /// set the body moving (scripted scenes)
    void launch(vec3 v);

    float health = 100.0f;     // engine dies at 0
    float fuel = 50.0f;        // litres
    bool lightsOn = false;
    // theft: locked doors (break a window), an alarm (lights flash, people notice), a tracker (police know where it is)
    bool locked = false, alarm = false, tracker = false, stolen = false, owned = false, rolled = false, police = false;
    float alarmT = 0;
    /// headlight beams (spot lights on the road ahead) and tail-light glow, appended for the renderer at night
    void addLights(std::vector<PointLight>& out) const;
    bool occupied = false;
    float tyreWear = 0.0f;
    float sink = 0.0f;         // metres below the surface (a car driven into the water floods and goes down)     // 0 new .. 1 bald: less grip
    CarType type = CarType::Sedan;

private:
    CarModel* model = nullptr;
    PhysicsWorld* phys = nullptr;
    JPH::BodyID chassis;
    JPH::VehicleConstraint* veh = nullptr;          // owned (reference counted)
    JPH::VehicleCollisionTester* tester = nullptr;  // owned (reference counted)
    JPH::WheeledVehicleController* ctrl = nullptr;
    float baseTorque = 0;
    // instrument needles: a damped spring toward the reading (they have weight), and the start-up sweep
    float needleF[2] = {0, 0}, needleV[2] = {0, 0}, sweepT = -1;
    bool wasOccupied = false;              // the stock engine's peak torque (Nm), before upgrades
    float attachY = 0.5f;              // suspension attachment height (local)
    void destroyPhysics();
    Mesh bodyMesh, glassMesh, trimMesh, lightMesh, tailMesh;
    std::vector<Vertex> dented;        // this car's body (dents applied)
    bool brakeLit = false;
    bool ownBody = false;              // glb car crumpled: its own copy of the body mesh
    std::vector<Vertex> ownV;
    Mesh ownMesh;
    // windows: cracks (crazed, milky glass) build up with hits; a hard hit shatters them into falling shards
    struct Shard { JPH::BodyID id; vec3 half; float life; bool sliver; };
    std::vector<Shard> shards;
    // torn-off side mirrors (Jolt debris bodies)
    bool mirrorOff[2] = {false, false};
    JPH::BodyID mirrorBody[2];
    float mirrorLife[2] = {0, 0};
public:
    void tearMirror(int side, vec3 kick);
    /// a side mirror still on the car: its world position (false when torn off or the model has none)
    bool mirrorWorld(int side, vec3& out) const;
    /// is a world point inside this car's body box (with a margin)?
    bool contains(vec3 p, float margin = 0.0f) const;
private:
    mutable Mesh shardMesh;
    Material shardMat;
    Material bayPaint;                 // engine bay / boot well: body colour, duller
    void crackGlass(float dv, vec3 lp, vec3 ld);
    void updateShards(float dt);
    void drawShards(Renderer& r);
public:
    /// a hit at a local point with this much velocity change (tests, scripted crashes): dents and glass damage
    void smash(float dv, vec3 lp, vec3 ldir) { dent(lp, ldir, (dv - 3.5f) * 0.035f); crackGlass(dv, lp, ldir); }
    float glassCrack = 0;              // 0 clear .. 1 crazed
    /// the last hit (world point, velocity change), read and cleared by the game for sparks / debris
    vec3 hitAt, hitNormal;
    float hitDv = 0;
    bool wreck = false;                // knocked out of traffic in a crash (removed when far away)
    float fireT = 0;                   // seconds burning (engine dead): explodes after a while
    bool burnt = false;
    bool glassBroken = false;
private:
    Material bodyPaint;                // this car's copy of the body material (its own paint colour)
    Material glbGlass, cabinMat, cockpitGlass;       // this car's window glass (its own tint) and the interior
    Material paintMat, glassMat, trimMat, lightMat, tailMat, tyreMat, rimMat;
    vec3 tailTint0{1, 1, 1};
    Material exhChrome, exhSteel;
public:
    /// the exhaust tips (world), 0..2; the game puffs exhaust fumes from them
    int exhaustTips(vec3 out[2]) const { for (int i = 0; i < model->exhTips; i++) out[i] = localToWorld(model->exhTip[i]); return model ? model->exhTips : 0; }
    float throttleNow() const { return throttleIn; }
private:
    Material lidPaint;         // the paint, two-sided: an open bonnet / boot lid shows its underside   // the tail lens' own colour (unlit it reads as deep red glass)
    mat4 xf;                           // body transform
    vec3 paintRGB;
    vec3 pos, lastVel;
    float yawK = 0, spd = 0, rpmV = 900, steerV = 0, wheelSpin = 0, shiftT = 0, kinSteer = 0;
    int gearNo = 1;
    float throttleIn = 0, steerIn = 0;
    bool handIn = false;
    void buildPhysics(vec3 at, quat rot, bool physical, vec3 vel);
    void dent(vec3 localPoint, vec3 localDir, float amount);
};

}  // namespace nl
