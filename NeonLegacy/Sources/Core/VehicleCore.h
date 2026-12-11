// NEON LEGACY — vehicle core (C++17). Drivetrain, gearbox, suspension and tyre model.
// Plain C interface so Swift can call it through the bridging header.
#ifndef NL_VEHICLE_CORE_H
#define NL_VEHICLE_CORE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float mass;         // kg
    float accelRef;     // m/s^2 of the original arcade tune (sets engine power)
    float topSpeed;     // m/s
    float wheelRadius;  // m
    float length;       // m
    float width;        // m
    float cgHeight;     // m
    float grip;         // lateral g
} NLCarParams;

typedef struct {
    float rpm;
    int   gear;         // 1..6 (reverse handled by the caller)
    float shiftTimer;   // > 0 while the clutch is open during a shift
    float boost;        // turbo spool 0..1
} NLDrivetrain;

typedef struct {
    float heave, heaveVel;   // body vertical offset (m)
    float roll, rollVel;     // rad
    float pitch, pitchVel;   // rad
    float comp[4];           // per-wheel compression (FL, FR, RL, RR), m
    float noisePhase;
} NLSuspension;

/// Engine + 6-speed automatic gearbox. Returns forward acceleration (m/s^2) for the throttle,
/// updates rpm/gear/shift state. vf = forward speed (m/s), throttle 0..1.
float nl_drive_accel(NLDrivetrain *d, const NLCarParams *p, float vf, float throttle, float dt);

/// Idle / coast: keeps rpm following road speed without driving.
void nl_drive_coast(NLDrivetrain *d, const NLCarParams *p, float vf, float dt);

/// Spring-damper body motion from longitudinal/lateral acceleration and road roughness.
void nl_suspension_step(NLSuspension *s, const NLCarParams *p, float longAcc, float latAcc, float speed, float dt);

/// Lateral grip limit (rad/s yaw) with load transfer, speed and handbrake.
float nl_yaw_limit(const NLCarParams *p, const NLSuspension *s, float speed, int handbrake);

#ifdef __cplusplus
}
#endif
#endif
