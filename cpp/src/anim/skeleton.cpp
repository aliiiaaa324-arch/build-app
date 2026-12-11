#include "skeleton.h"
#include <cmath>

namespace nl {

void Pose::solve(const Skeleton& s) {
    for (int b = 0; b < s.count; b++) {
        int par = s.parent[b];
        if (par < 0) {
            gq[b] = rot[b];
            gp[b] = s.pivot[b] + root;
        } else {
            gq[b] = (gq[par] * rot[b]).normalized();
            gp[b] = gp[par] + gq[par].rotate(s.pivot[b] - s.pivot[par]);
        }
    }
}

void Pose::rotateModel(const Skeleton& s, int b, quat q) {
    int par = s.parent[b];
    quat pq = par < 0 ? quat() : gq[par];
    rot[b] = (pq.inverse() * q * pq * rot[b]).normalized();
    solve(s);
}

void Pose::setModelRot(const Skeleton& s, int b, quat q) {
    int par = s.parent[b];
    quat pq = par < 0 ? quat() : gq[par];
    rot[b] = (pq.inverse() * q).normalized();
    solve(s);
}

void Pose::skin(const Skeleton& s, mat4* out) const {
    for (int b = 0; b < s.count; b++) out[b] = global(b) * mat4::translate(-s.pivot[b]) * s.rest[b];
}

float twoBoneIK(const Skeleton& s, Pose& p, int a, int b, int c, vec3 target, vec3 bendAxis, float weight) {
    if (weight <= 0.0f) return 0.0f;
    vec3 A = p.gp[a], B = p.gp[b], C = p.gp[c];
    target = lerp(C, target, weight);
    float lab = length(B - A), lbc = length(C - B);
    float lat = length(target - A);
    float miss = std::max(0.0f, lat - (lab + lbc));
    lat = clampf(lat, std::fabs(lab - lbc) + 1e-4f, lab + lbc - 1e-4f);
    // 1) bend the middle joint so |A C| = |A target|
    float cur = std::acos(clampf(dot(normalize(A - B), normalize(C - B)), -1.0f, 1.0f));
    float want = std::acos(clampf((lab * lab + lbc * lbc - lat * lat) / (2.0f * lab * lbc), -1.0f, 1.0f));
    vec3 axis = cross(B - A, C - B);
    if (length(axis) < 1e-6f) axis = bendAxis;
    axis = normalize(axis);
    p.rotateModel(s, b, quat::axisAngle(axis, cur - want));
    // 2) swing the whole chain onto the target
    C = p.gp[c];
    p.rotateModel(s, a, quat::fromTo(C - A, target - A));
    return miss;
}

}  // namespace nl
