// Physics on Jolt Physics (MIT, github.com/jrouwe/JoltPhysics): the static city, dynamic and kinematic bodies,
// queries (rays, sphere sweeps), contact reports for crash damage, and a physics-driven "active ragdoll" for
// characters: the animation is the target, the body parts are pulled toward it with a variable strength, so hits,
// falls and deaths react physically and then blend back.
#pragma once
#include "../anim/skeleton.h"
#include <memory>
#include <mutex>
#include <vector>

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>

namespace JPH {
class PhysicsSystem;
class BodyInterface;
class TempAllocatorImpl;
class JobSystem;
class Constraint;
}  // namespace JPH

namespace nl {

/// collision groups as masks (queries take a mask of these)
enum PhysGroup : short { PG_STATIC = 1, PG_RAGDOLL = 2, PG_DYNAMIC = 4 };
/// Jolt object layers
namespace Layers {
static constexpr JPH::ObjectLayer STATIC = 0, DYNAMIC = 1, RAGDOLL = 2, DEBRIS = 3, WHEEL = 4, COUNT = 5;
// DEBRIS: glass shards and bits (hit the world and cars, not each other); WHEEL: car wheel probes only (no bodies)
}

struct RayHit {
    bool hit = false;
    vec3 point, normal;
    float fraction = 1;
};

/// a touch between two bodies during the last step: point and normal (from a towards b) in world space, and how
/// fast they were closing along the normal (m/s)
struct ContactReport {
    JPH::BodyID a, b;
    vec3 point, normal;
    float speed = 0;
};

class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();
    void step(float dt);
    void addStaticBox(vec3 centre, vec3 half, quat rot = quat());
    void addGroundPlane(float y);
    /// static convex hull (e.g. a building prism) from world-space points
    void addStaticConvex(const std::vector<vec3>& pts);
    RayHit ray(vec3 from, vec3 to, short mask = PG_STATIC) const;
    /// sweep a sphere from -> to against static geometry; fraction < 1 when blocked
    RayHit sweepSphere(vec3 from, vec3 to, float radius, short mask = PG_STATIC) const;
    /// ground height below (x, z) searching down from `fromY`
    float groundHeight(float x, float z, float fromY, vec3* normal = nullptr) const;

    JPH::PhysicsSystem& system() { return *sys; }
    JPH::BodyInterface& bodies();
    /// contacts reported during the last step() (all sub-steps)
    const std::vector<ContactReport>& contacts() const { return contactsLast; }

    // body helpers (world space)
    vec3 position(JPH::BodyID id) const;
    quat rotation(JPH::BodyID id) const;
    mat4 transform(JPH::BodyID id) const;
    vec3 velocity(JPH::BodyID id) const;
    vec3 angularVelocity(JPH::BodyID id) const;
    void setVelocity(JPH::BodyID id, vec3 v);
    void setAngularVelocity(JPH::BodyID id, vec3 w);
    void impulse(JPH::BodyID id, vec3 imp);
    void impulseAt(JPH::BodyID id, vec3 imp, vec3 worldPoint);
    void angularImpulse(JPH::BodyID id, vec3 imp);
    void force(JPH::BodyID id, vec3 f);
    float mass(JPH::BodyID id) const;
    void remove(JPH::BodyID& id);     // remove and destroy (id becomes invalid)

    // used by the contact listener (any thread)
    void report(const ContactReport& c);

private:
    std::unique_ptr<JPH::TempAllocatorImpl> temp;
    std::unique_ptr<JPH::JobSystem> jobs;
    std::unique_ptr<JPH::PhysicsSystem> sys;
    struct Impl;
    std::unique_ptr<Impl> impl;
    std::vector<JPH::BodyID> statics;
    std::vector<ContactReport> contactsNow, contactsLast;
    std::mutex contactLock;
    float acc = 0;
    bool needOptimize = false;
};

class Ragdoll {
public:
    enum class Mode { Animated, Active, Limp };
    ~Ragdoll();
    /// build bodies from the skeleton in the given world pose (`rigid` = character position * yaw (no scale))
    void build(PhysicsWorld& w, const Skeleton& s, const Pose& p, const mat4& rigid, float height, float massKg);
    bool built() const { return !parts.empty(); }
    /// animated: bodies follow the animation (with velocities, so switching to physics is seamless)
    void follow(const Pose& p, const mat4& rigid, float dt);
    /// motors pull towards the animated pose with `strength` (0 = limp, 1 = stiff); hipsPin holds the pelvis
    void drive(const Pose& p, const mat4& rigid, float dt, float strength, float hipsPin);
    /// write simulated rotations back into the pose (hips position too); returns the hips world position
    vec3 readBack(Pose& p, const mat4& rigid, float blend);
    /// apply an impulse at a world point to the nearest body part
    void impulse(vec3 point, vec3 imp);
    vec3 hipsWorld() const;
    vec3 hipsVelocity() const;
    Mode mode = Mode::Animated;
private:
    struct Part {
        int bone = -1;
        JPH::BodyID body;
        mat4 offset;          // body frame relative to the bone frame (world units)
        mat4 offsetInv;
        float length = 0;
    };
    PhysicsWorld* pw = nullptr;
    const Skeleton* skel = nullptr;
    float H = 1.0f;
    std::vector<Part> parts;
    std::vector<JPH::Constraint*> joints;
    mat4 targetBody(const Part& part, const Pose& p, const mat4& rigid) const;
};

}  // namespace nl
