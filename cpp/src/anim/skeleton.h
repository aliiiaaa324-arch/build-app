// Skeleton, pose (local rotations -> model-space globals), analytic two-bone IK.
#pragma once
#include "../core/math.h"
#include <string>
#include <vector>

namespace nl {

constexpr int MAX_BONES = 32;

struct Skeleton {
    int count = 0;
    std::vector<std::string> names;
    int parent[MAX_BONES];
    vec3 pivot[MAX_BONES];   // bind-space pivot (arms hanging down)
    mat4 rest[MAX_BONES];    // mesh space (modelled A-pose) -> bind space
    int find(const char* n) const {
        for (int i = 0; i < count; i++) if (names[size_t(i)] == n) return i;
        return -1;
    }
};

struct Pose {
    quat rot[MAX_BONES];      // local rotation of each bone about its pivot
    vec3 root;                // offset of the hips from their bind position
    // results of solve()
    quat gq[MAX_BONES];       // model-space rotation
    vec3 gp[MAX_BONES];       // model-space pivot position
    void reset() { for (auto& q : rot) q = quat(); root = vec3(); }
    void solve(const Skeleton& s);
    /// Rotate bone b by a model-space rotation q (about its own pivot) and re-solve.
    void rotateModel(const Skeleton& s, int b, quat q);
    /// Set bone b's model-space rotation directly and re-solve.
    void setModelRot(const Skeleton& s, int b, quat q);
    mat4 global(int b) const { return mat4::translate(gp[b]) * mat4::rotate(gq[b]); }
    void skin(const Skeleton& s, mat4* out) const;
};

/// Two-bone IK on the chain a -> b -> c (e.g. thigh, shin, foot) so that c's pivot reaches `target`.
/// `bendAxis` (model space) is used when the chain is straight. Returns how far the target remained out of reach.
float twoBoneIK(const Skeleton& s, Pose& p, int a, int b, int c, vec3 target, vec3 bendAxis, float weight = 1.0f);

}  // namespace nl
