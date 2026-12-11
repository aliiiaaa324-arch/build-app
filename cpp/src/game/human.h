// Realistic humans:
//  - CC0 MakeHuman meshes baked by tools/make_human.py (cpp/assets/humans/*.bin), 29-bone skeleton
//  - blend shapes (morph targets) for body weight / thinness / muscle, mixed by numeric weights at runtime
//  - procedural walk / run / idle gait, foot IK on uneven ground, hand IK and head look-at
//  - Jolt active ragdoll: hits and deaths are simulated, motors blend back to the animation
//  - secondary physics: ponytail hair chain (Verlet with head/neck/back collision) and soft-body breast jiggle
#pragma once
#include "../render/renderer.h"
#include "../anim/skeleton.h"
#include "../physics/physics.h"
#include "rigged.h"
#include <functional>
#include <map>

namespace nl {

/// Shared CPU data for one body variant (mesh space is height-normalised, facing +x, left side at -z).
struct HumanModel {
    Skeleton skel;
    std::vector<Vertex> verts;
    std::vector<uint32_t> indices;
    std::vector<vec4> boneIdx, boneW;
    std::vector<std::vector<vec3>> morphPos, morphNrm;   // heavy, thin, muscle, 8 face shapes, 9 expressions
    std::vector<std::vector<uint32_t>> morphIdx;         // vertices each morph moves (expressions are sparse)
    std::vector<std::string> sections;
    std::map<std::string, SubMesh> subs;
    std::map<std::string, vec3> joints;
    bool female = false;
    static HumanModel* get(const std::string& name);    // cached, nullptr if missing
    bool load(const std::string& rel);
};

enum class Outfit { Street, Swim };

/// Facial expression units (blend shapes after the body and face shapes), weights 0..1.
enum class Expr { BlinkL = 0, BlinkR, Smile, BrowUp, BrowInner, Frown, MouthOpen, Sad, Squint, Count };
/// Expression presets layered over blinking and eye movement.
enum class Mood { Neutral, Happy, Worried, Angry, Afraid, Sad };
constexpr int EXPR_COUNT = int(Expr::Count);
constexpr int EXPR_FIRST_MORPH = 11;   // 3 body + 8 face shapes come first

struct Look {
    bool female = false;
    vec3 skin{0.88f, 0.67f, 0.54f};
    vec3 hair{0.08f, 0.055f, 0.04f};
    vec3 top{0.85f, 0.85f, 0.86f};       // shirt / bikini top
    vec3 bottom{0.2f, 0.25f, 0.38f};     // pants / shorts / swim bottoms
    vec3 shoes{0.9f, 0.9f, 0.9f};
    int eye = 0;                          // 0 brown, 1 hazel, 2 blue
    Outfit outfit = Outfit::Street;
    bool shortSleeves = true;
    bool shorts = false;
    float height = 1.78f;
    float width = 1.0f;                   // frame breadth (shoulders / hips) relative to height: narrow 0.93 .. broad 1.08
    float heavy = 0, thin = 0, muscle = 0;   // body blend-shape weights 0..1
    /// face blend shapes: african, asian, caucasian (relative to an even mix), age, jaw, cheekbones, nose, brow
    float face[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    // garment pattern on the top (0 plain, 1 stripes, 2 check, 3 tropical print, 4 pinstripe, 5 camo) in top + top2
    int pattern = 0;
    vec3 top2{0.95f, 0.95f, 0.93f};
    // accessories: hat 0 none, 1 cap, 2 sun hat; sunglasses; bag 0 none, 1 backpack, 2 shoulder bag
    // hat 3 beanie, 4 bucket hat
    int hat = 0, bag = 0;
    bool glasses = false;
    // jewellery and extras: gold chain, wristwatch, earrings, contrasting sleeves (raglan / colour block)
    bool chain = false, watch = false, earrings = false, sleeves2 = false;
    // trousers: 0 plain, 4 pinstripe, 5 camo cargo, 7 tartan (in bottom + bottom2)
    int patternB = 0;
    vec3 bottom2{0.1f, 0.1f, 0.1f};
    // rigged outfits: a new colour for the main garment (suit / uniform), x < 0 keeps the original
    vec3 outfitColor{-1, -1, -1};
    vec3 hatColor{0.1f, 0.12f, 0.2f}, bagColor{0.12f, 0.12f, 0.13f};
    // a ready-made rigged character (.glb with its own skeleton, textures and clips) instead of the morphable body;
    // empty = the built-in body
    std::string rig;
    // a hair-only rig (same skeleton) worn instead of the rig's own hair; empty = the rig's hair
    std::string hairRig;
    static Look random(Rng& r, bool female, Outfit o);
    /// the two playable heroes: 0 Ethan (male), 1 Sofia (female)
    static Look hero(int which);
    /// body type 0 very thin, 1 slim, 2 average, 3 athletic, 4 heavy, 5 very heavy, 6 tall lanky, 7 short stocky; -1 random
    static void applyBody(Rng& r, Look& l, int type);
};

/// Ground query: height at (x, z) and its normal.
using GroundFn = std::function<float(float x, float z, vec3* normal)>;

class Human {
public:
    vec3 pos;                 // feet position on the ground (world)
    float yaw = 0;            // radians, 0 faces +z
    float speed = 0;          // m/s, drives the gait
    float phase = 0;
    Look look;
    bool dead = false;
    vec3 wind{1.2f, 0, 0.4f};
    vec3 eyeShift;            // how far the driver's head moved leaning to the wheel (world): the cockpit camera follows
    bool hideHead = false;    // first person (cockpit): the head and hair are not drawn, the arms and body are
    bool hasRig() const { return rig != nullptr; }
    bool seated = false;      // astride / on a seat (jet ski, boat): legs bent, hands forward on the controls
    float sit = 0;            // 0 standing .. 1 seated (blend used while getting in / out of a car)
    float duck = 0;           // head and back bent down (clearing a door frame)
    float legsIn = 1;         // 0 legs out over the sill .. 1 feet on the pedals
    float swim = 0;           // 0 on foot .. 1 swimming (breaststroke when moving, treading water when still)
    int lod = 0;              // 0 full detail, 1 no IK / secondary physics, 2 also animated at a reduced rate

    void setLook(const Look& l, bool hero = false);
    /// change blend-shape weights (smoothly re-blended on the CPU, no model swap)
    void setBodyShape(float heavy, float thin, float muscle);
    void attachPhysics(PhysicsWorld* w, GroundFn g) { phys = w; ground = std::move(g); }
    void update(float dt);
    void submit(Renderer& r);
    /// gunshot / punch / car impact at a world point; lethal hits drop the body into a ragdoll
    void hit(vec3 point, vec3 impulse, bool lethal);
    /// already down or staggering from an earlier hit (a second hit is not a new crime)
    bool reeling() const;
    void lookAt(const vec3* worldTarget) { hasLook = worldTarget != nullptr; if (worldTarget) lookTarget = *worldTarget; }
    void reach(int hand, const vec3* worldTarget);   // hand 0 left, 1 right; null clears
    /// grip a bar at the reach target: `along` runs along the bar (the wheel rim's tangent), `out` is the way the
    /// fingers wrap round it (from the driver over the rim); both world directions
    void grip(int hand, vec3 along, vec3 out, vec3 palm = vec3(0, 0, 0)) { gripOn[hand & 1] = true; gripAlong[hand & 1] = along; gripOut[hand & 1] = out; gripPalm[hand & 1] = palm; }
    /// facial expression: target weight of one unit (eased in over a few frames); mood sets a preset
    void setExpression(Expr e, float w) { exprGoal[int(e)] = clampf(w, 0.0f, 1.0f); }
    void setMood(Mood m);
    float expression(Expr e) const { return expr[int(e)]; }
    /// where the eyes look (world), or null for idle gaze with saccades
    void gazeAt(const vec3* worldTarget) { hasGaze = worldTarget != nullptr; if (worldTarget) gazeTarget = *worldTarget; }
    mat4 boneWorld(const char* bone) const;
    vec3 headWorld() const;
    /// speak a line: the lips shape the sounds of the text (visemes) over `seconds`, the head and hands move with
    /// the speech; works on rigged characters with face blend shapes and `faceAnim` on
    void say(const std::string& text, float seconds);
    bool talking() const { return talkT < talkLen; }
    bool faceAnim = false;    // blinks and lip sync (heroes and story people: each gets its own morphed mesh)

private:
    HumanModel* model = nullptr;
    Mesh mesh;                // this person's blended copy (blend shapes applied)
    std::vector<Material> mats;
    std::vector<std::pair<SubMesh, int>> draws;
    Pose pose;
    mat4 skinMats[MAX_BONES];
    float tilt = 0;           // forward lean of the whole body while swimming (radians)
    float timeAcc = 0, hipDrop = 0, pelvisIK = 0, lodAcc = 0;
    float shape[3] = {0, 0, 0};
    int hairCardsDraw = -1, hairShellDraw = -1;
    // face: expression weights (current / goal / last uploaded), blinking, gaze and saccades
    float expr[EXPR_COUNT] = {}, exprGoal[EXPR_COUNT] = {}, exprShown[EXPR_COUNT] = {};
    float blinkTimer = 2.0f, blinkT = -1.0f, saccadeTimer = 0.5f;
    vec2 saccade;
    bool hasGaze = false;
    vec3 gazeTarget;
    int bEye[2] = {-1, -1};
    std::vector<Vertex> shapedVerts;   // blend of body + face shapes (expressions are added on top)
    // accessories (hat, sunglasses, bag): one mesh in bind-pose space, every vertex skinned to the bone it rides on
    // garments: vertices that belong only to clothing (welded across uv seams) get smoothed and lifted off the body,
    // so a shirt drapes over the chest instead of showing every muscle; built per model + outfit and cached
    struct ClothTopo { int iterations = 6; std::vector<uint32_t> indices; std::vector<int> canon, movable; std::vector<int> nbrStart, nbr; std::vector<uint32_t> tris; };
    const ClothTopo* cloth = nullptr;
    void buildClothTopo(const std::vector<std::string>& sections);
    // rigged .glb character
    RigModel* rig = nullptr;
    std::vector<Material> rigMats;   // per-person copies (outfit recolour)
    RigModel* hairRig = nullptr;     // a grafted haircut, skinned with this rig's bones
    std::vector<Material> hairMats;
    bool ownHairHidden = false;
    std::vector<mat4> rigGlobal;
    mat4 rigSkin[32];
    float rigT[4] = {0, 0, 0, 0}, rigFall = 0, rigAcc = 0;
    vec3 rigSitOff;            // model-space shift that puts the seated hips on the seat (scaled units)
    void rigUpdate(float dt);
    void rigSubmit(Renderer& r);
    // face of a rigged character: blend-shape weights, the morphed copy of the mesh, the speech track
    Mesh morphMesh;
    bool morphReady = false;
    std::vector<Vertex> morphVerts;
    std::vector<float> morphW, morphShown;
    std::vector<uint32_t> morphTouched;
    uint32_t morphLo = 0, morphHi = 0;
    std::vector<uint8_t> visemes;
    std::vector<float> visemeAmp;
    float talkT = 0, talkLen = 0, talkAmt = 0, talkClock = 0, rigBlinkTimer = 2.5f, rigBlinkT = -1;
    void rigFace(float dt);
    void rigGestures(float dt);
    void rigReachIK();
    void rigGrip(int hand, const mat4& Minv);
    mat4 rigMatrix() const;
    Mesh accMesh;
    Material accMat[2];                // 0 fabric / leather (vertex colour), 1 glossy sunglasses
    SubMesh accSub[2];
    void buildAccessories();
    void facial(float dt);
    void applyExpressions();   // index in `draws` of the strand cards (skipped at the lowest LOD)
    // bone indices
    int bHips = -1, bSpine, bChest, bNeck, bHead, bJaw, bClav[2], bArm[2], bFore[2], bHand[2], bFing[2];
    int bThigh[2], bShin[2], bFoot[2], bToe[2], bBreast[2] = {-1, -1}, bPony[3] = {-1, -1, -1};
    // look-at / reach
    bool hasLook = false, hasReach[2] = {false, false};
    vec3 lookTarget, reachTarget[2];
    bool gripOn[2] = {false, false};
    vec3 gripAlong[2], gripOut[2], gripPalm[2];
    // physics
    PhysicsWorld* phys = nullptr;
    GroundFn ground;
    Ragdoll ragdoll;
    float hitTimer = 0, deadTimer = 0, physBlend = 0;
    // secondary motion
    vec3 prevChestW, chestVel;
    vec3 breastD[2], breastV[2];
    vec3 pony[4], ponyPrev[4];
    bool ponyInit = false;

    mat4 rigid() const;       // position * yaw (world units)
    mat4 modelMatrix() const; // rigid * height scale
    void blendMesh();
    void animate(float dt);
    void swimPose(float dt);
    float swimPh = 0;
    void footIK(float dt);
    void armIK();
    void secondary(float dt);
    void ponytail(float dt);
};

}  // namespace nl
