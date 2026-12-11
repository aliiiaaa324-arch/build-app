// Rigged characters from binary glTF (.glb): a skinned mesh with its own skeleton, materials and animation clips
// (Idle / Walk / Run), such as characters exported from character generators with a Mixamo-style rig. The skeleton
// is reduced to the body bones (fingers and end bones fold into their parents) so a draw fits the 32-bone shader.
// A model without clips borrows them, by bone name, from another model with the same rig.
#pragma once
#include "../render/renderer.h"
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace nl {

struct RigClip {
    struct Channel {
        std::string node;            // target bone name
        int path = 0;                // 0 translation, 1 rotation, 2 scale
        bool step = false;
        std::vector<float> times;
        std::vector<vec4> values;
    };
    std::string name;
    float duration = 0;
    float hipsRestY = 1;             // the source rig's hips height (to scale translation between units)
    std::vector<Channel> channels;
};

struct RigNode {
    std::string name;
    int parent = -1;
    vec3 t;
    quat r;
    vec3 s{1, 1, 1};
};

class RigModel {
public:
    std::vector<RigNode> nodes;
    std::vector<int> order;                  // parents before children
    std::vector<int> joints;                 // kept joints (node indices), at most 32
    std::vector<mat4> invBind;               // one per kept joint
    Mesh mesh;
    std::vector<SubMesh> subs;               // one per drawn primitive; material = index into mats
    std::vector<Material> mats;
    std::vector<std::string> matNames;       // lower-case glTF material names (outfit recolouring)
    std::vector<RigClip> clips;
    vec3 bmin{1e9f}, bmax{-1e9f};            // bind-pose bounds (model units)
    int hips = -1;
    bool ok = false;
    std::vector<vec3> skinP, skinN;          // skin vertices (bind pose), kept so a grafted beard can be laid on them
    std::vector<Vertex> hairVerts;           // a skin-less file with facial hair keeps its vertices until laid on a body
    std::vector<uint32_t> hairIdx, facialV;
    const RigModel* laidOn = nullptr;
    // blend shapes (face: blinks, brows, jaw, the 15 visemes of speech), sparse position deltas over the whole
    // vertex buffer; the bind-pose buffer is kept so a talking person can have a morphed copy of the mesh
    struct Morph { std::vector<uint32_t> v; std::vector<vec3> d; };
    std::vector<std::string> morphNames;
    std::vector<Morph> morphs;
    std::vector<Vertex> restVerts;
    std::vector<uint32_t> restIdx;
    std::vector<vec4> restBones, restWeights;
    int morph(const char* name) const {
        for (size_t i = 0; i < morphNames.size(); i++) if (morphNames[i] == name) return int(i);
        return -1;
    }
    /// pull this file's facial hair cards onto the body's skin (once per body; re-uploads the mesh)
    void layFacialHairOn(const RigModel& body);

    /// cached load; relative to the asset roots
    static RigModel* get(const std::string& rel);
    int clip(const char* name) const;
    /// the model's own standing height in metres (files in centimetres are converted), kept to adult proportions
    float naturalHeight() const {
        float h = bmax.y - bmin.y;
        if (h > 10.0f) h *= 0.01f;
        return h < 1.0f || h > 2.5f ? 1.75f : std::min(std::max(h, 1.5f), 1.96f);
    }
    /// local transforms for the node hierarchy after blending clips (times in seconds, weights sum ~1)
    /// `extra`: local rotations applied on top of the clips (node index, rotation in the bone's own frame)
    void evaluate(const int* clipIdx, const float* times, const float* weights, int n, std::vector<mat4>& global,
                  const std::vector<std::pair<int, quat>>* extra = nullptr) const;
    /// node index of a bone by name (rig prefixes ignored), or -1
    int node(const char* name) const;
    /// skinning matrices for the kept joints from global node transforms
    void skin(const std::vector<mat4>& global, mat4* out) const;

private:
    bool load(const std::string& rel);
    // per-clip, per-channel resolved node index for this model
    std::vector<std::vector<int>> channelNode;
    void resolveClips();
};

}  // namespace nl
