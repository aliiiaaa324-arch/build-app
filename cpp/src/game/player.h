// Player: kinematic character controller (sphere sweeps with sliding, step-up, gravity, jump) driving a Human,
// plus a third-person orbit camera that pulls in when walls get between it and the player.
#pragma once
#include "human.h"
#include "../platform/app.h"
#include <functional>

namespace nl {

class Player {
public:
    Human body;
    vec3 vel;
    bool grounded = true;
    bool swimming = false;
    std::function<bool(float, float)> water;   // open water at (x, z)
    float swimSpeed = 1.1f, swimSprint = 1.9f;
    float walkSpeed = 1.6f, runSpeed = 4.2f, sprintSpeed = 6.8f;
    void spawn(PhysicsWorld& w, vec3 at, const Look& look);
    /// move relative to the camera yaw
    void update(float dt, const Input& in, float camYaw);
    vec3 position() const { return body.pos; }
private:
    PhysicsWorld* phys = nullptr;
    float radius = 0.3f;
    float t_ = 0;
    vec3 slide(vec3 from, vec3 delta, float height);
};

class CameraRig {
public:
    float yaw = 0, pitch = 0.22f, distance = 3.4f;
    vec3 focus;
    float lookSensitivity = 0.006f;
    void update(float dt, const Input& in, const Player& p, PhysicsWorld& w, Camera& cam);
private:
    float curDist = 3.4f;
    bool init = false;
};

}  // namespace nl
