// NEON LEGACY engine - small vector / matrix / quaternion library (column-major matrices, right-handed, y up).
#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace nl {

constexpr float PI = 3.14159265358979f;
constexpr float TAU = 6.28318530717959f;

struct vec2 {
    float x = 0, y = 0;
    vec2() = default;
    constexpr vec2(float x_, float y_) : x(x_), y(y_) {}
    vec2 operator+(vec2 b) const { return {x + b.x, y + b.y}; }
    vec2 operator-(vec2 b) const { return {x - b.x, y - b.y}; }
    vec2 operator*(float s) const { return {x * s, y * s}; }
    vec2 operator/(float s) const { return {x / s, y / s}; }
    vec2& operator+=(vec2 b) { x += b.x; y += b.y; return *this; }
    vec2& operator-=(vec2 b) { x -= b.x; y -= b.y; return *this; }
    vec2& operator*=(float s) { x *= s; y *= s; return *this; }
};

struct vec3 {
    float x = 0, y = 0, z = 0;
    vec3() = default;
    constexpr vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    explicit constexpr vec3(float s) : x(s), y(s), z(s) {}
    vec3 operator+(vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    vec3 operator-(vec3 b) const { return {x - b.x, y - b.y, z - b.z}; }
    vec3 operator*(vec3 b) const { return {x * b.x, y * b.y, z * b.z}; }
    vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    vec3 operator-() const { return {-x, -y, -z}; }
    vec3& operator+=(vec3 b) { x += b.x; y += b.y; z += b.z; return *this; }
    vec3& operator-=(vec3 b) { x -= b.x; y -= b.y; z -= b.z; return *this; }
    vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    float& operator[](int i) { return (&x)[i]; }
    float operator[](int i) const { return (&x)[i]; }
};
inline vec3 operator*(float s, vec3 v) { return v * s; }

struct vec4 {
    float x = 0, y = 0, z = 0, w = 0;
    vec4() = default;
    constexpr vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    vec4(vec3 v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    vec3 xyz() const { return {x, y, z}; }
    vec4 operator+(vec4 b) const { return {x + b.x, y + b.y, z + b.z, w + b.w}; }
    vec4 operator-(vec4 b) const { return {x - b.x, y - b.y, z - b.z, w - b.w}; }
    vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
    float& operator[](int i) { return (&x)[i]; }
    float operator[](int i) const { return (&x)[i]; }
};

inline float dot(vec2 a, vec2 b) { return a.x * b.x + a.y * b.y; }
inline float dot(vec3 a, vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length(vec2 a) { return std::sqrt(dot(a, a)); }
inline float length(vec3 a) { return std::sqrt(dot(a, a)); }
inline vec2 normalize(vec2 a) { float l = length(a); return l > 1e-9f ? a / l : vec2(0, 0); }
inline vec3 normalize(vec3 a) { float l = length(a); return l > 1e-9f ? a / l : vec3(0, 0, 0); }
inline vec3 cross(vec3 a, vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float cross2(vec2 a, vec2 b) { return a.x * b.y - a.y * b.x; }
inline vec3 min(vec3 a, vec3 b) { return {a.x < b.x ? a.x : b.x, a.y < b.y ? a.y : b.y, a.z < b.z ? a.z : b.z}; }
inline vec3 max(vec3 a, vec3 b) { return {a.x > b.x ? a.x : b.x, a.y > b.y ? a.y : b.y, a.z > b.z ? a.z : b.z}; }
inline vec3 lerp(vec3 a, vec3 b, float t) { return a + (b - a) * t; }
inline vec2 min(vec2 a, vec2 b) { return vec2(std::min(a.x, b.x), std::min(a.y, b.y)); }
inline vec2 max(vec2 a, vec2 b) { return vec2(std::max(a.x, b.x), std::max(a.y, b.y)); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float saturate(float v) { return clampf(v, 0, 1); }
inline float smoothstep(float a, float b, float x) { float t = saturate((x - a) / (b - a)); return t * t * (3 - 2 * t); }
inline float damp(float rate, float dt) { return 1.0f - std::exp(-rate * dt); }
inline float wrapAngle(float a) { while (a > PI) a -= TAU; while (a < -PI) a += TAU; return a; }

struct quat {
    float x = 0, y = 0, z = 0, w = 1;
    quat() = default;
    constexpr quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    static quat axisAngle(vec3 axis, float a) {
        vec3 n = normalize(axis);
        float s = std::sin(a * 0.5f);
        return {n.x * s, n.y * s, n.z * s, std::cos(a * 0.5f)};
    }
    /// shortest rotation taking direction a onto b
    static quat fromTo(vec3 a, vec3 b) {
        a = normalize(a); b = normalize(b);
        float d = dot(a, b);
        if (d < -0.99999f) {
            vec3 ax = cross(vec3(1, 0, 0), a);
            if (length(ax) < 1e-4f) ax = cross(vec3(0, 1, 0), a);
            return axisAngle(ax, PI);
        }
        vec3 c = cross(a, b);
        quat q{c.x, c.y, c.z, 1 + d};
        float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        return {q.x / l, q.y / l, q.z / l, q.w / l};
    }
    quat operator*(quat b) const {
        return {w * b.x + x * b.w + y * b.z - z * b.y,
                w * b.y - x * b.z + y * b.w + z * b.x,
                w * b.z + x * b.y - y * b.x + z * b.w,
                w * b.w - x * b.x - y * b.y - z * b.z};
    }
    vec3 rotate(vec3 v) const {
        vec3 u{x, y, z};
        vec3 t = cross(u, v) * 2.0f;
        return v + t * w + cross(u, t);
    }
    quat inverse() const { return {-x, -y, -z, w}; }
    quat normalized() const { float l = std::sqrt(x * x + y * y + z * z + w * w); return l > 1e-12f ? quat{x / l, y / l, z / l, w / l} : quat(); }
    /// rotation vector (axis * angle) of this rotation, shortest way
    vec3 toRotVec() const {
        quat q = w < 0 ? quat{-x, -y, -z, -w} : *this;
        float s = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
        if (s < 1e-7f) return {q.x * 2, q.y * 2, q.z * 2};
        float a = 2.0f * std::atan2(s, q.w);
        return vec3(q.x, q.y, q.z) * (a / s);
    }
    static quat nlerp(quat a, quat b, float t) {
        if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = {-b.x, -b.y, -b.z, -b.w};
        return quat{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t}.normalized();
    }
    static quat fromRotVec(vec3 v) { float a = length(v); return a < 1e-8f ? quat() : axisAngle(v / a, a); }
};

/// Column-major 4x4 matrix: m[col*4 + row].
struct mat4 {
    float m[16];
    mat4() { for (int i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.f : 0.f; }
    float& operator()(int row, int col) { return m[col * 4 + row]; }
    float operator()(int row, int col) const { return m[col * 4 + row]; }
    static mat4 identity() { return mat4(); }
    mat4 operator*(const mat4& b) const {
        mat4 r;
        for (int c = 0; c < 4; c++)
            for (int rr = 0; rr < 4; rr++) {
                float s = 0;
                for (int k = 0; k < 4; k++) s += (*this)(rr, k) * b(k, c);
                r(rr, c) = s;
            }
        return r;
    }
    vec4 operator*(vec4 v) const {
        vec4 r;
        for (int rr = 0; rr < 4; rr++) r[rr] = (*this)(rr, 0) * v.x + (*this)(rr, 1) * v.y + (*this)(rr, 2) * v.z + (*this)(rr, 3) * v.w;
        return r;
    }
    vec3 point(vec3 p) const { vec4 r = (*this) * vec4(p, 1); return r.xyz(); }
    vec3 dir(vec3 p) const { vec4 r = (*this) * vec4(p, 0); return r.xyz(); }
    static mat4 translate(vec3 t) { mat4 r; r(0, 3) = t.x; r(1, 3) = t.y; r(2, 3) = t.z; return r; }
    static mat4 scale(vec3 s) { mat4 r; r(0, 0) = s.x; r(1, 1) = s.y; r(2, 2) = s.z; return r; }
    static mat4 rotate(quat q) {
        mat4 r;
        float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z, xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
        r(0, 0) = 1 - 2 * (yy + zz); r(0, 1) = 2 * (xy - wz); r(0, 2) = 2 * (xz + wy);
        r(1, 0) = 2 * (xy + wz); r(1, 1) = 1 - 2 * (xx + zz); r(1, 2) = 2 * (yz - wx);
        r(2, 0) = 2 * (xz - wy); r(2, 1) = 2 * (yz + wx); r(2, 2) = 1 - 2 * (xx + yy);
        return r;
    }
    static mat4 rotateY(float a) { return rotate(quat::axisAngle({0, 1, 0}, a)); }
    static mat4 trs(vec3 t, quat q, vec3 s) { return translate(t) * rotate(q) * scale(s); }
    static mat4 perspective(float fovy, float aspect, float n, float f) {
        mat4 r;
        float t = 1.0f / std::tan(fovy * 0.5f);
        for (int i = 0; i < 16; i++) r.m[i] = 0;
        r(0, 0) = t / aspect; r(1, 1) = t;
        r(2, 2) = (f + n) / (n - f); r(2, 3) = 2 * f * n / (n - f);
        r(3, 2) = -1;
        return r;
    }
    static mat4 ortho(float l, float rr, float b, float t, float n, float f) {
        mat4 r;
        r(0, 0) = 2 / (rr - l); r(1, 1) = 2 / (t - b); r(2, 2) = -2 / (f - n);
        r(0, 3) = -(rr + l) / (rr - l); r(1, 3) = -(t + b) / (t - b); r(2, 3) = -(f + n) / (f - n);
        return r;
    }
    static mat4 lookAt(vec3 eye, vec3 at, vec3 up) {
        vec3 f = normalize(at - eye);
        vec3 s = normalize(cross(f, up));
        vec3 u = cross(s, f);
        mat4 r;
        r(0, 0) = s.x; r(0, 1) = s.y; r(0, 2) = s.z;
        r(1, 0) = u.x; r(1, 1) = u.y; r(1, 2) = u.z;
        r(2, 0) = -f.x; r(2, 1) = -f.y; r(2, 2) = -f.z;
        r(0, 3) = -dot(s, eye); r(1, 3) = -dot(u, eye); r(2, 3) = dot(f, eye);
        return r;
    }
    mat4 transposed() const { mat4 r; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) r(i, j) = (*this)(j, i); return r; }
    mat4 inverse() const {
        const float* a = m;
        float inv[16];
        inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] + a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
        inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] - a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
        inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] + a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
        inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] - a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
        inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] - a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
        inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] + a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
        inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] - a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
        inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] + a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
        inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] + a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
        inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] - a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
        inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] + a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
        inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] - a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
        inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] - a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
        inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] + a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
        inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] - a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
        inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
        float det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
        mat4 r;
        float id = std::fabs(det) > 1e-20f ? 1.0f / det : 0.0f;
        for (int i = 0; i < 16; i++) r.m[i] = inv[i] * id;
        return r;
    }
};

inline quat quatFromMat(const mat4& m) {
    float tr = m(0, 0) + m(1, 1) + m(2, 2);
    quat q;
    if (tr > 0) {
        float s = std::sqrt(tr + 1.0f) * 2;
        q = {(m(2, 1) - m(1, 2)) / s, (m(0, 2) - m(2, 0)) / s, (m(1, 0) - m(0, 1)) / s, 0.25f * s};
    } else if (m(0, 0) > m(1, 1) && m(0, 0) > m(2, 2)) {
        float s = std::sqrt(1.0f + m(0, 0) - m(1, 1) - m(2, 2)) * 2;
        q = {0.25f * s, (m(0, 1) + m(1, 0)) / s, (m(0, 2) + m(2, 0)) / s, (m(2, 1) - m(1, 2)) / s};
    } else if (m(1, 1) > m(2, 2)) {
        float s = std::sqrt(1.0f + m(1, 1) - m(0, 0) - m(2, 2)) * 2;
        q = {(m(0, 1) + m(1, 0)) / s, 0.25f * s, (m(1, 2) + m(2, 1)) / s, (m(0, 2) - m(2, 0)) / s};
    } else {
        float s = std::sqrt(1.0f + m(2, 2) - m(0, 0) - m(1, 1)) * 2;
        q = {(m(0, 2) + m(2, 0)) / s, (m(1, 2) + m(2, 1)) / s, 0.25f * s, (m(1, 0) - m(0, 1)) / s};
    }
    return q.normalized();
}

/// Small deterministic RNG (xorshift64*).
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 2654435761ull + 0x9E3779B97F4A7C15ull) { if (!s) s = 1; next(); }
    uint64_t next() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return s * 2685821657736338717ull; }
    float uniform() { return float(next() >> 40) / float(1ull << 24); }
    float range(float a, float b) { return a + (b - a) * uniform(); }
    int below(int n) { return int(next() % uint64_t(n)); }
    bool chance(float p) { return uniform() < p; }
};

/// sRGB colour -> linear (gamma 2.2)
inline vec3 lin(vec3 c) { return vec3(std::pow(c.x, 2.2f), std::pow(c.y, 2.2f), std::pow(c.z, 2.2f)); }

}  // namespace nl
