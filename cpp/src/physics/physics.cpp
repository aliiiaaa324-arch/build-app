#include "physics.h"
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/PlaneShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>

namespace nl {

using namespace JPH;

static Vec3 jv(vec3 v) { return Vec3(v.x, v.y, v.z); }
static vec3 nv(Vec3Arg v) { return vec3(v.GetX(), v.GetY(), v.GetZ()); }
static Quat jq(quat q) { return Quat(q.x, q.y, q.z, q.w); }
static quat nq(QuatArg q) { return quat(q.GetX(), q.GetY(), q.GetZ(), q.GetW()); }
static quat rotOf(const mat4& m) { return quatFromMat(m); }
static vec3 posOf(const mat4& m) { return vec3(m(0, 3), m(1, 3), m(2, 3)); }

// ------------------------------------------------------------------ layers

namespace {
namespace BP {
static constexpr BroadPhaseLayer NON_MOVING(0), MOVING(1);
static constexpr JPH::uint COUNT = 2;
}
bool layersCollide(ObjectLayer a, ObjectLayer b) {
    auto one = [](ObjectLayer x, ObjectLayer y) {
        switch (x) {
            case Layers::STATIC: return y != Layers::STATIC;
            case Layers::DYNAMIC: return y != Layers::DEBRIS;
            case Layers::RAGDOLL: return y == Layers::STATIC || y == Layers::DYNAMIC;
            case Layers::DEBRIS: return y == Layers::STATIC;   // shards start inside the car: they only meet the road and walls
            case Layers::WHEEL: return y == Layers::STATIC || y == Layers::DYNAMIC;
            default: return false;
        }
    };
    return one(a, b) && one(b, a);
}
class BPInterface final : public BroadPhaseLayerInterface {
public:
    JPH::uint GetNumBroadPhaseLayers() const override { return BP::COUNT; }
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer l) const override { return l == Layers::STATIC ? BP::NON_MOVING : BP::MOVING; }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer l) const override { return l == BP::NON_MOVING ? "static" : "moving"; }
#endif
};
class ObjVsBP final : public ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(ObjectLayer l, BroadPhaseLayer bp) const override {
        if (l == Layers::STATIC) return bp == BP::MOVING;
        return true;
    }
};
class ObjPair final : public ObjectLayerPairFilter {
public:
    bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override { return layersCollide(a, b); }
};
/// queries: a mask of PhysGroup bits
class MaskFilter final : public ObjectLayerFilter {
public:
    explicit MaskFilter(short m) : mask(m) {}
    bool ShouldCollide(ObjectLayer l) const override {
        short bit = l == Layers::STATIC ? PG_STATIC : l == Layers::DYNAMIC ? PG_DYNAMIC : l == Layers::RAGDOLL ? PG_RAGDOLL : 0;
        return (bit & mask) != 0;
    }
    short mask;
};
class Listener final : public ContactListener {
public:
    PhysicsWorld* w = nullptr;
    void touch(const Body& b1, const Body& b2, const ContactManifold& m) {
        // only moving things matter for damage (cars, people)
        if (b1.GetObjectLayer() != Layers::DYNAMIC && b2.GetObjectLayer() != Layers::DYNAMIC) return;
        if (m.mRelativeContactPointsOn2.empty()) return;
        RVec3 p = m.GetWorldSpaceContactPointOn2(0);
        Vec3 n = m.mWorldSpaceNormal;          // from body 1 towards body 2
        float speed = (b1.GetPointVelocity(p) - b2.GetPointVelocity(p)).Dot(n);
        if (speed < 0.5f) return;
        ContactReport c;
        c.a = b1.GetID();
        c.b = b2.GetID();
        c.point = nv(Vec3(p));
        c.normal = nv(n);
        c.speed = speed;
        w->report(c);
    }
    void OnContactAdded(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings&) override { touch(b1, b2, m); }
    void OnContactPersisted(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings&) override { touch(b1, b2, m); }
};
void joltOnce() {
    static bool done = false;
    if (done) return;
    done = true;
    RegisterDefaultAllocator();
    Factory::sInstance = new Factory();
    RegisterTypes();
}
}  // namespace

struct PhysicsWorld::Impl {
    BPInterface bp;
    ObjVsBP ovb;
    ObjPair pair;
    Listener listener;
};

// ------------------------------------------------------------------ world

PhysicsWorld::PhysicsWorld() {
    joltOnce();
    impl.reset(new Impl());
    impl->listener.w = this;
    temp.reset(new TempAllocatorImpl(24 * 1024 * 1024));
    int threads = std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 4);
    jobs.reset(new JobSystemThreadPool(cMaxPhysicsJobs, cMaxPhysicsBarriers, threads));
    sys.reset(new PhysicsSystem());
    sys->Init(65536, 0, 65536, 16384, impl->bp, impl->ovb, impl->pair);
    sys->SetGravity(Vec3(0, -9.81f, 0));
    sys->SetContactListener(&impl->listener);
    PhysicsSettings ps = sys->GetPhysicsSettings();
    ps.mNumVelocitySteps = 12;
    sys->SetPhysicsSettings(ps);
}

PhysicsWorld::~PhysicsWorld() {
    BodyInterface& bi = sys->GetBodyInterface();
    for (BodyID id : statics) { bi.RemoveBody(id); bi.DestroyBody(id); }
}

BodyInterface& PhysicsWorld::bodies() { return sys->GetBodyInterface(); }

void PhysicsWorld::step(float dt) {
    if (needOptimize) { sys->OptimizeBroadPhase(); needOptimize = false; }
    const float h = 1.0f / 60.0f;
    acc = std::min(acc + dt, h * 4.0f);
    {
        std::lock_guard<std::mutex> g(contactLock);
        contactsNow.clear();
    }
    while (acc >= h) {
        sys->Update(h, 2, temp.get(), jobs.get());
        acc -= h;
    }
    std::lock_guard<std::mutex> g(contactLock);
    contactsLast.swap(contactsNow);
}

void PhysicsWorld::report(const ContactReport& c) {
    std::lock_guard<std::mutex> g(contactLock);
    if (contactsNow.size() < 4096) contactsNow.push_back(c);
}

static BodyID addStatic(PhysicsSystem& sys, const JPH::Shape* sh, vec3 at, quat rot, float friction) {
    BodyCreationSettings bs(sh, RVec3(jv(at)), jq(rot), EMotionType::Static, Layers::STATIC);
    bs.mFriction = friction;
    return sys.GetBodyInterface().CreateAndAddBody(bs, EActivation::DontActivate);
}

void PhysicsWorld::addStaticBox(vec3 c, vec3 half, quat rot) {
    vec3 hh(std::max(half.x, 0.06f), std::max(half.y, 0.06f), std::max(half.z, 0.06f));
    statics.push_back(addStatic(*sys, new BoxShape(jv(hh), 0.05f), c, rot, 0.9f));
    needOptimize = true;
}

void PhysicsWorld::addStaticConvex(const std::vector<vec3>& pts) {
    if (pts.size() < 4) return;
    vec3 c;
    for (auto& p : pts) c = c + p;
    c = c / float(pts.size());
    Array<Vec3> local;
    for (auto& p : pts) local.push_back(jv(p - c));
    ConvexHullShapeSettings hs(local, 0.02f);
    auto r = hs.Create();
    if (r.HasError()) return;
    statics.push_back(addStatic(*sys, r.Get(), c, quat(), 0.8f));
    needOptimize = true;
}

void PhysicsWorld::addGroundPlane(float y) {
    PlaneShapeSettings ps(Plane::sFromPointAndNormal(Vec3(0, y, 0), Vec3(0, 1, 0)), nullptr, 20000.0f);
    auto r = ps.Create();
    if (r.HasError()) return;
    statics.push_back(addStatic(*sys, r.Get(), vec3(), quat(), 0.9f));
    needOptimize = true;
}

RayHit PhysicsWorld::ray(vec3 from, vec3 to, short mask) const {
    RayHit h;
    RRayCast rc(RVec3(jv(from)), jv(to - from));
    RayCastResult res;
    MaskFilter mf(mask);
    if (sys->GetNarrowPhaseQuery().CastRay(rc, res, {}, mf)) {
        h.hit = true;
        h.fraction = res.mFraction;
        h.point = nv(Vec3(rc.GetPointOnRay(res.mFraction)));
        BodyLockRead lock(sys->GetBodyLockInterface(), res.mBodyID);
        if (lock.Succeeded()) h.normal = normalize(nv(lock.GetBody().GetWorldSpaceSurfaceNormal(res.mSubShapeID2, RVec3(jv(h.point)))));
        else h.normal = vec3(0, 1, 0);
    }
    return h;
}

RayHit PhysicsWorld::sweepSphere(vec3 from, vec3 to, float radius, short mask) const {
    RayHit h;
    if (length(to - from) < 1e-5f) return h;
    SphereShape sphere(radius);
    sphere.SetEmbedded();
    RShapeCast sc(&sphere, Vec3::sReplicate(1.0f), RMat44::sTranslation(RVec3(jv(from))), jv(to - from));
    ShapeCastSettings ss;
    ss.mBackFaceModeTriangles = EBackFaceMode::IgnoreBackFaces;
    ss.mBackFaceModeConvex = EBackFaceMode::IgnoreBackFaces;
    ClosestHitCollisionCollector<CastShapeCollector> col;
    MaskFilter mf(mask);
    sys->GetNarrowPhaseQuery().CastShape(sc, ss, RVec3::sZero(), col, {}, mf);
    if (col.HadHit()) {
        h.hit = true;
        h.fraction = col.mHit.mFraction;
        h.point = nv(col.mHit.mContactPointOn2);
        Vec3 ax = col.mHit.mPenetrationAxis;
        h.normal = ax.LengthSq() > 1e-10f ? normalize(nv(-ax)) : vec3(0, 1, 0);
    }
    return h;
}

float PhysicsWorld::groundHeight(float x, float z, float fromY, vec3* normal) const {
    RayHit h = ray(vec3(x, fromY, z), vec3(x, fromY - 50.0f, z));
    if (normal) *normal = h.hit ? h.normal : vec3(0, 1, 0);
    return h.hit ? h.point.y : 0.0f;
}

vec3 PhysicsWorld::position(BodyID id) const { return nv(Vec3(sys->GetBodyInterface().GetPosition(id))); }
quat PhysicsWorld::rotation(BodyID id) const { return nq(sys->GetBodyInterface().GetRotation(id)); }
mat4 PhysicsWorld::transform(BodyID id) const { return mat4::translate(position(id)) * mat4::rotate(rotation(id)); }
vec3 PhysicsWorld::velocity(BodyID id) const { return nv(sys->GetBodyInterface().GetLinearVelocity(id)); }
vec3 PhysicsWorld::angularVelocity(BodyID id) const { return nv(sys->GetBodyInterface().GetAngularVelocity(id)); }
void PhysicsWorld::setVelocity(BodyID id, vec3 v) { sys->GetBodyInterface().SetLinearVelocity(id, jv(v)); }
void PhysicsWorld::setAngularVelocity(BodyID id, vec3 w) { sys->GetBodyInterface().SetAngularVelocity(id, jv(w)); }
void PhysicsWorld::impulse(BodyID id, vec3 imp) { sys->GetBodyInterface().AddImpulse(id, jv(imp)); }
void PhysicsWorld::impulseAt(BodyID id, vec3 imp, vec3 p) { sys->GetBodyInterface().AddImpulse(id, jv(imp), RVec3(jv(p))); }
void PhysicsWorld::angularImpulse(BodyID id, vec3 imp) { sys->GetBodyInterface().AddAngularImpulse(id, jv(imp)); }
void PhysicsWorld::force(BodyID id, vec3 f) { sys->GetBodyInterface().AddForce(id, jv(f)); }
float PhysicsWorld::mass(BodyID id) const {
    BodyLockRead lock(sys->GetBodyLockInterface(), id);
    if (!lock.Succeeded() || lock.GetBody().IsStatic()) return 0.0f;
    float inv = lock.GetBody().GetMotionProperties()->GetInverseMass();
    return inv > 0 ? 1.0f / inv : 0.0f;
}
void PhysicsWorld::remove(BodyID& id) {
    if (id.IsInvalid()) return;
    BodyInterface& bi = sys->GetBodyInterface();
    if (bi.IsAdded(id)) bi.RemoveBody(id);
    bi.DestroyBody(id);
    id = BodyID();
}

// ------------------------------------------------------------------ ragdoll

namespace {
enum class PartShape { Capsule, Box, Sphere };
struct PartDef {
    const char* bone;
    const char* to;       // bone whose pivot ends this part (nullptr: use `tip`)
    PartShape shape;
    float radius;         // mesh units
    float mass;           // fraction of body mass
    vec3 tip;             // extra end offset (mesh units, model space) when `to` is null
};
const PartDef kParts[] = {
    {"hips", "spine", PartShape::Box, 0.085f, 0.15f, {}},
    {"spine", "chest", PartShape::Capsule, 0.075f, 0.12f, {}},
    {"chest", "neck", PartShape::Box, 0.09f, 0.20f, {}},
    {"head", nullptr, PartShape::Sphere, 0.062f, 0.08f, {0.015f, 0.07f, 0.0f}},
    {"armL", "forearmL", PartShape::Capsule, 0.032f, 0.03f, {}},
    {"forearmL", "fingersL", PartShape::Capsule, 0.027f, 0.025f, {}},
    {"armR", "forearmR", PartShape::Capsule, 0.032f, 0.03f, {}},
    {"forearmR", "fingersR", PartShape::Capsule, 0.027f, 0.025f, {}},
    {"thighL", "shinL", PartShape::Capsule, 0.055f, 0.10f, {}},
    {"shinL", "footL", PartShape::Capsule, 0.04f, 0.045f, {}},
    {"footL", "toeL", PartShape::Box, 0.028f, 0.015f, {}},
    {"thighR", "shinR", PartShape::Capsule, 0.055f, 0.10f, {}},
    {"shinR", "footR", PartShape::Capsule, 0.04f, 0.045f, {}},
    {"footR", "toeR", PartShape::Box, 0.028f, 0.015f, {}},
};
enum class JType { Cone, Hinge };
struct JointDef {
    const char* parent;
    const char* child;
    JType type;
    float a, b, c;        // cone: swing1, swing2, twist; hinge: low, high
};
const JointDef kJoints[] = {
    {"hips", "spine", JType::Cone, 0.45f, 0.45f, 0.35f},
    {"spine", "chest", JType::Cone, 0.4f, 0.4f, 0.3f},
    {"chest", "head", JType::Cone, 0.7f, 0.7f, 0.9f},
    {"chest", "armL", JType::Cone, 1.5f, 1.5f, 0.9f},
    {"armL", "forearmL", JType::Hinge, -0.05f, 2.4f, 0},
    {"chest", "armR", JType::Cone, 1.5f, 1.5f, 0.9f},
    {"armR", "forearmR", JType::Hinge, -0.05f, 2.4f, 0},
    {"hips", "thighL", JType::Cone, 1.1f, 1.1f, 0.4f},
    {"thighL", "shinL", JType::Hinge, -2.4f, 0.05f, 0},
    {"shinL", "footL", JType::Cone, 0.5f, 0.5f, 0.2f},
    {"hips", "thighR", JType::Cone, 1.1f, 1.1f, 0.4f},
    {"thighR", "shinR", JType::Hinge, -2.4f, 0.05f, 0},
    {"shinR", "footR", JType::Cone, 0.5f, 0.5f, 0.2f},
};
}  // namespace

static mat4 boneWorld(const Pose& p, int b, const mat4& rigid, float H) {
    return rigid * mat4::translate(p.gp[b] * H) * mat4::rotate(p.gq[b]);
}

Ragdoll::~Ragdoll() {
    if (!pw) return;
    for (auto* j : joints) { pw->system().RemoveConstraint(j); j->Release(); }
    for (auto& p : parts) pw->remove(p.body);
}

void Ragdoll::build(PhysicsWorld& w, const Skeleton& s, const Pose& p, const mat4& rigid, float height, float massKg) {
    pw = &w;
    skel = &s;
    H = height;
    BodyInterface& bi = w.bodies();
    for (auto& d : kParts) {
        int b = s.find(d.bone);
        if (b < 0) continue;
        vec3 a = p.gp[b];
        vec3 e = d.to ? p.gp[s.find(d.to)] : a + d.tip;
        vec3 dirM = e - a;
        float len = length(dirM) * H;
        // body frame in bone-local coordinates: centred on the segment, Y along it
        vec3 localDir = p.gq[b].inverse().rotate(normalize(dirM));
        vec3 localCentre = p.gq[b].inverse().rotate(dirM * 0.5f) * H;
        mat4 off = mat4::translate(localCentre) * mat4::rotate(quat::fromTo(vec3(0, 1, 0), localDir));
        float r = d.radius * H;
        Ref<JPH::Shape> sh;
        if (d.shape == PartShape::Capsule) sh = new CapsuleShape(std::max(0.005f, (len - 2 * r) * 0.5f), r);
        else if (d.shape == PartShape::Sphere) sh = new SphereShape(r);
        else if (std::string(d.bone) == "hips") sh = new BoxShape(Vec3(r * 0.9f, std::max(len * 0.5f, r * 0.6f), r * 1.6f), std::min(0.02f, r * 0.5f));
        else if (std::string(d.bone) == "chest") sh = new BoxShape(Vec3(r * 0.95f, len * 0.5f, r * 1.45f), std::min(0.02f, r * 0.5f));
        else sh = new BoxShape(Vec3(r, std::max(len * 0.5f, 0.012f), r * 1.4f), std::min(0.01f, r * 0.4f));
        Part part;
        part.bone = b;
        part.offset = off;
        part.offsetInv = off.inverse();
        part.length = len;
        mat4 bw = boneWorld(p, b, rigid, H) * off;
        BodyCreationSettings bs(sh, RVec3(jv(posOf(bw))), jq(rotOf(bw).normalized()), EMotionType::Dynamic, Layers::RAGDOLL);
        bs.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
        bs.mMassPropertiesOverride.mMass = std::max(0.3f, d.mass * massKg);
        bs.mFriction = 0.8f;
        bs.mLinearDamping = 0.05f;
        bs.mAngularDamping = 0.6f;
        bs.mAllowSleeping = false;
        bs.mMotionQuality = EMotionQuality::LinearCast;
        part.body = bi.CreateAndAddBody(bs, EActivation::Activate);
        parts.push_back(part);
    }
    auto partOf = [&](const char* bone) -> Part* {
        int b = s.find(bone);
        for (auto& q : parts) if (q.bone == b) return &q;
        return nullptr;
    };
    quat rr = rotOf(rigid);
    for (auto& j : kJoints) {
        Part* pa = partOf(j.parent);
        Part* pb = partOf(j.child);
        if (!pa || !pb) continue;
        int cb = pb->bone;
        // the joint sits at the child's pivot; X along the child segment, Z = the character's lateral axis
        mat4 cw = boneWorld(p, cb, rigid, H);
        vec3 pivotW = posOf(cw);
        vec3 dirW = normalize(posOf(cw * pb->offset) - pivotW);
        vec3 zW = rr.rotate(vec3(0, 0, 1));
        zW = normalize(zW - dirW * dot(zW, dirW));
        TwoBodyConstraintSettings* cs;
        if (j.type == JType::Hinge) {
            auto* h = new HingeConstraintSettings();
            h->mSpace = EConstraintSpace::WorldSpace;
            h->mPoint1 = h->mPoint2 = RVec3(jv(pivotW));
            h->mHingeAxis1 = h->mHingeAxis2 = jv(zW);
            h->mNormalAxis1 = h->mNormalAxis2 = jv(dirW);
            h->mLimitsMin = j.a;
            h->mLimitsMax = j.b;
            h->mMaxFrictionTorque = 2.0f;
            cs = h;
        } else {
            auto* ct = new SwingTwistConstraintSettings();
            ct->mSpace = EConstraintSpace::WorldSpace;
            ct->mPosition1 = ct->mPosition2 = RVec3(jv(pivotW));
            ct->mTwistAxis1 = ct->mTwistAxis2 = jv(dirW);
            ct->mPlaneAxis1 = ct->mPlaneAxis2 = jv(zW);
            ct->mPlaneHalfConeAngle = j.a;
            ct->mNormalHalfConeAngle = j.b;
            ct->mTwistMinAngle = -j.c;
            ct->mTwistMaxAngle = j.c;
            ct->mMaxFrictionTorque = 2.0f;
            cs = ct;
        }
        Ref<ConstraintSettings> keep(cs);
        BodyID ids[2] = {pa->body, pb->body};
        BodyLockMultiWrite lock(w.system().GetBodyLockInterface(), ids, 2);
        Body* b1 = lock.GetBody(0);
        Body* b2 = lock.GetBody(1);
        if (!b1 || !b2) continue;
        Constraint* c = cs->Create(*b1, *b2);
        c->AddRef();
        w.system().AddConstraint(c);
        joints.push_back(c);
    }
}

mat4 Ragdoll::targetBody(const Part& part, const Pose& p, const mat4& rigid) const {
    return boneWorld(p, part.bone, rigid, H) * part.offset;
}

void Ragdoll::follow(const Pose& p, const mat4& rigid, float dt) {
    BodyInterface& bi = pw->bodies();
    for (auto& part : parts) {
        mat4 t = targetBody(part, p, rigid);
        vec3 tp = posOf(t);
        quat tq = rotOf(t).normalized();
        vec3 lin, ang;
        if (dt > 0) {
            lin = (tp - pw->position(part.body)) / dt;
            quat dq = (tq * pw->rotation(part.body).inverse()).normalized();
            ang = dq.toRotVec() / dt;
        }
        bi.SetPositionRotationAndVelocity(part.body, RVec3(jv(tp)), jq(tq), jv(lin), jv(ang));
    }
}

void Ragdoll::drive(const Pose& p, const mat4& rigid, float dt, float strength, float hipsPin) {
    if (dt <= 0) return;
    for (size_t i = 0; i < parts.size(); i++) {
        auto& part = parts[i];
        mat4 t = targetBody(part, p, rigid);
        quat dq = (rotOf(t).normalized() * pw->rotation(part.body).inverse()).normalized();
        vec3 wantAng = dq.toRotVec() * (0.6f / dt);
        vec3 ang = pw->angularVelocity(part.body);
        // legs are stronger than arms: they carry the body
        float k = strength * (i == 0 ? 1.0f : 0.9f);
        pw->setAngularVelocity(part.body, lerp(ang, wantAng, clampf(k, 0, 1)));
        if (i == 0 && hipsPin > 0) {
            vec3 wantLin = (posOf(t) - pw->position(part.body)) * (0.5f / dt);
            vec3 lin = pw->velocity(part.body);
            pw->setVelocity(part.body, lerp(lin, wantLin, clampf(hipsPin, 0, 1)));
        }
    }
}

vec3 Ragdoll::readBack(Pose& p, const mat4& rigid, float blend) {
    if (parts.empty()) return vec3();
    quat rInv = rotOf(rigid).inverse();
    mat4 rigidInv = rigid.inverse();
    for (size_t i = 0; i < parts.size(); i++) {
        auto& part = parts[i];
        mat4 bw = pw->transform(part.body) * part.offsetInv;
        quat modelRot = (rInv * rotOf(bw)).normalized();
        if (i == 0) {
            vec3 mp = rigidInv.point(posOf(bw)) / H;
            p.root = lerp(p.root, mp - skel->pivot[part.bone], blend);
        }
        p.setModelRot(*skel, part.bone, quat::nlerp(p.gq[part.bone], modelRot, blend));
    }
    return hipsWorld();
}

void Ragdoll::impulse(vec3 point, vec3 imp) {
    Part* best = nullptr;
    float bd = 1e9f;
    for (auto& part : parts) {
        float d = length(pw->position(part.body) - point);
        if (d < bd) { bd = d; best = &part; }
    }
    if (!best) return;
    pw->bodies().ActivateBody(best->body);
    pw->impulseAt(best->body, imp, point);
}

vec3 Ragdoll::hipsWorld() const { return parts.empty() ? vec3() : pw->position(parts[0].body); }
vec3 Ragdoll::hipsVelocity() const { return parts.empty() ? vec3() : pw->velocity(parts[0].body); }

}  // namespace nl
