// Engine unit tests (no GPU needed): math, frustum culling, polygon geometry, two-bone IK, A* navigation,
// Jolt physics queries, time of day, grass meadow field. Run with `ctest` or `./neon_tests`.
#include "../src/core/math.h"
#include "../src/render/renderer.h"
#include "../src/world/geometry.h"
#include "../src/anim/skeleton.h"
#include "../src/ai/navgraph.h"
#include "../src/physics/physics.h"
#include "../src/world/timeofday.h"
#include "../src/world/grass.h"
#include "../src/world/weather.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

using namespace nl;

namespace {
int failures = 0, checks = 0;
std::vector<std::pair<const char*, std::function<void()>>>& registry() {
    static std::vector<std::pair<const char*, std::function<void()>>> r;
    return r;
}
struct Reg {
    Reg(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); }
};
const char* current = "";
void check(bool ok, const char* expr, const char* file, int line) {
    checks++;
    if (!ok) {
        failures++;
        std::printf("  FAIL [%s] %s:%d: %s\n", current, file, line, expr);
    }
}
#define CHECK(e) check((e), #e, __FILE__, __LINE__)
#define NEAR(a, b, eps) check(std::fabs(double(a) - double(b)) <= (eps), #a " ~= " #b, __FILE__, __LINE__)
#define TEST(name) static void name(); static Reg reg_##name(#name, name); static void name()

bool near3(vec3 a, vec3 b, float eps) { return length(a - b) <= eps; }
}  // namespace

// ------------------------------------------------------------------ math

TEST(quat_rotation) {
    quat q = quat::axisAngle({0, 1, 0}, PI * 0.5f);
    CHECK(near3(q.rotate({1, 0, 0}), {0, 0, -1}, 1e-5f));
    quat f = quat::fromTo(normalize(vec3(1, 2, 3)), vec3(0, 1, 0));
    CHECK(near3(f.rotate(normalize(vec3(1, 2, 3))), {0, 1, 0}, 1e-5f));
    // rotation vector round trip
    quat r = quat::axisAngle(normalize(vec3(0.3f, -1, 0.2f)), 1.1f);
    quat r2 = quat::fromRotVec(r.toRotVec());
    CHECK(near3(r2.rotate({1, 2, 3}), r.rotate({1, 2, 3}), 1e-4f));
}

TEST(mat4_inverse_and_quat_extraction) {
    quat q = quat::axisAngle(normalize(vec3(1, 1, 0)), 0.7f);
    mat4 m = mat4::trs({3, -2, 5}, q, {1, 1, 1});
    mat4 i = m * m.inverse();
    float err = 0;
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) err += std::fabs(i(r, c) - (r == c ? 1.0f : 0.0f));
    CHECK(err < 1e-4f);
    quat back = quatFromMat(m);
    CHECK(near3(back.rotate({0, 0, 1}), q.rotate({0, 0, 1}), 1e-4f));
    CHECK(near3(m.point({0, 0, 0}), {3, -2, 5}, 1e-5f));
}

TEST(frustum_culling) {
    Camera cam;
    cam.pos = {0, 2, 0};
    cam.target = {0, 2, -10};
    Frustum fr;
    fr.fromMatrix(mat4::perspective(cam.fov, 16.0f / 9.0f, cam.nearZ, cam.farZ) * cam.view());
    CHECK(fr.visible({-1, 1, -21}, {1, 3, -19}));         // in front
    CHECK(!fr.visible({-1, 1, 19}, {1, 3, 21}));          // behind
    CHECK(!fr.visible({200, 1, -11}, {202, 3, -9}));      // far off to the side
    CHECK(!fr.visible({-1, 1, -4000}, {1, 3, -3500}));    // beyond the far plane
}

// ------------------------------------------------------------------ geometry

TEST(polygon_area_and_containment) {
    std::vector<vec2> sq = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    NEAR(std::fabs(polygonArea(sq)), 4.0, 1e-5);
    CHECK(pointInPolygon({1, 1}, sq));
    CHECK(!pointInPolygon({3, 1}, sq));
}

TEST(triangulate_concave) {
    // L-shaped (concave) footprint
    std::vector<vec2> L = {{0, 0}, {4, 0}, {4, 1}, {1, 1}, {1, 3}, {0, 3}};
    auto idx = triangulate(L);
    CHECK(idx.size() == (L.size() - 2) * 3);
    float area = 0;
    for (size_t i = 0; i + 2 < idx.size(); i += 3) {
        vec2 a = L[idx[i]], b = L[idx[i + 1]], c = L[idx[i + 2]];
        area += std::fabs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) * 0.5f;
        // every triangle's centroid lies inside the polygon (no ear crosses the notch)
        CHECK(pointInPolygon((a + b + c) / 3.0f, L));
    }
    NEAR(area, std::fabs(polygonArea(L)), 1e-4);
}

// ------------------------------------------------------------------ animation

static Skeleton legChain() {
    Skeleton s;
    s.count = 3;
    s.names = {"thigh", "shin", "foot"};
    s.parent[0] = -1; s.parent[1] = 0; s.parent[2] = 1;
    s.pivot[0] = {0, 1.0f, 0};
    s.pivot[1] = {0, 0.5f, 0};
    s.pivot[2] = {0, 0.0f, 0};
    for (int i = 0; i < 3; i++) s.rest[i] = mat4::identity();
    return s;
}

TEST(two_bone_ik_reaches_target) {
    Skeleton s = legChain();
    Pose p;
    p.reset();
    p.solve(s);
    CHECK(near3(p.gp[2], {0, 0, 0}, 1e-5f));
    vec3 target(0.25f, 0.2f, 0.1f);
    float miss = twoBoneIK(s, p, 0, 1, 2, target, {0, 0, 1});
    p.solve(s);
    CHECK(miss < 1e-3f);
    CHECK(near3(p.gp[2], target, 2e-3f));
    // bone lengths are preserved
    NEAR(length(p.gp[1] - p.gp[0]), 0.5, 1e-3);
    NEAR(length(p.gp[2] - p.gp[1]), 0.5, 1e-3);
}

TEST(two_bone_ik_out_of_reach) {
    Skeleton s = legChain();
    Pose p;
    p.reset();
    p.solve(s);
    float miss = twoBoneIK(s, p, 0, 1, 2, {0, -1.0f, 0}, {0, 0, 1});
    CHECK(miss > 0.5f);   // 2 m below the hip, chain is 1 m long
}

// ------------------------------------------------------------------ navigation

TEST(astar_shortest_path_and_unreachable) {
    NavGraph g;
    // 5x5 grid with a wall in column 2 except the top row
    int id[5][5];
    for (int x = 0; x < 5; x++)
        for (int y = 0; y < 5; y++) id[x][y] = g.add(vec2(float(x) * 10, float(y) * 10), Zone::Park);
    for (int x = 0; x < 5; x++)
        for (int y = 0; y < 5; y++) {
            bool wall = x == 2 && y < 4;
            if (wall) continue;
            if (x + 1 < 5 && !(x + 1 == 2 && y < 4)) g.link(id[x][y], id[x + 1][y]);
            if (y + 1 < 5) g.link(id[x][y], id[x][y + 1]);
        }
    auto path = g.path(id[0][0], id[4][0]);
    CHECK(!path.empty());
    CHECK(path.front() == id[0][0] && path.back() == id[4][0]);
    // detour over the top row: 4 up + 4 across + 4 down = 12 steps -> 13 nodes
    CHECK(path.size() == 13);
    for (size_t i = 0; i + 1 < path.size(); i++)
        NEAR(length(g.node(path[i]).p - g.node(path[i + 1]).p), 10.0, 1e-4);
    int island = g.add(vec2(500, 500), Zone::Beach);
    CHECK(g.path(id[0][0], island).empty());
    CHECK(g.nearest(vec2(41, 2)) == id[4][0]);
}

// ------------------------------------------------------------------ physics

TEST(physics_ground_queries) {
    PhysicsWorld w;
    w.addGroundPlane(0.0f);
    w.addStaticBox({5, 0.5f, 0}, {1, 0.5f, 1});           // 1 m high block at x = 5
    vec3 n;
    NEAR(w.groundHeight(0, 0, 10, &n), 0.0, 1e-3);
    CHECK(n.y > 0.99f);
    NEAR(w.groundHeight(5, 0, 10), 1.0, 1e-3);
    RayHit r = w.ray({0, 0.5f, 0}, {10, 0.5f, 0});
    CHECK(r.hit);
    NEAR(r.point.x, 4.0, 1e-3);                            // block face
    RayHit s = w.sweepSphere({0, 0.5f, 0}, {10, 0.5f, 0}, 0.3f);
    CHECK(s.hit && s.fraction < r.fraction);              // the sphere touches earlier than the ray
}

// ------------------------------------------------------------------ world

TEST(time_of_day) {
    TimeOfDay t;
    t.hour = 12.0f;
    NEAR(t.sunElevation(), 68.0, 0.01);
    NEAR(t.nightFactor(), 0.0, 1e-4);
    t.hour = 0.0f;
    CHECK(t.sunElevation() < -60.0f);
    NEAR(t.nightFactor(), 1.0, 1e-4);
    t.hour = 23.5f;
    t.speed = 1.0f;
    t.advance(1.0f);
    NEAR(t.hour, 0.5, 1e-4);                                // wraps around midnight
    Environment env;
    t.hour = 12.0f;
    t.lighting(env);
    CHECK(env.sunDir.y > 0.9f);
    CHECK(std::string(t.skyTexture()) == "sky/sky_day.jpg");                             // high noon sun
    t.hour = 22.0f;
    t.lighting(env);
    CHECK(std::string(t.skyTexture()) == "sky/sky_night.jpg");
    CHECK(env.sunColor.x < 0.3f && env.exposure > 2.0f && env.lightScale > 0.99f);
}

TEST(grass_meadow_field) {
    float mn = 1, mx = 0;
    for (int i = 0; i < 2000; i++) {
        float m = GrassField::meadow(float(i % 50) * 3.7f, float(i / 50) * 4.1f);
        mn = std::min(mn, m);
        mx = std::max(mx, m);
    }
    CHECK(mn >= 0.0f && mx <= 1.0f);
    CHECK(mx - mn > 0.5f);                                  // both short and tall grass occur
    NEAR(GrassField::meadow(12.3f, 45.6f), GrassField::meadow(12.3f, 45.6f), 0.0);   // deterministic
}

TEST(weather_transitions) {
    Weather w;
    w.set(Weather::Clear, true);
    CHECK(w.rain == 0.0f && w.wetness == 0.0f);
    w.set(Weather::Storm);
    float peakWet = 0;
    for (int i = 0; i < 6000; i++) { w.update(0.1f); peakWet = std::max(peakWet, w.wetness); }   // 10 minutes
    NEAR(w.cloud, 1.0, 1e-4);
    NEAR(w.rain, 1.0, 1e-4);
    CHECK(w.wetness > 0.99f && w.puddles > 0.9f);
    w.set(Weather::Clear);
    for (int i = 0; i < 300; i++) w.update(0.1f);
    CHECK(w.rain < 0.5f);                                     // rain stops before the sky clears
    for (int i = 0; i < 30000; i++) w.update(0.1f);           // 50 minutes of sun
    NEAR(w.rain, 0.0, 1e-4);
    CHECK(w.wetness < 0.01f && w.puddles < 0.01f);            // the ground dries
    Environment e1, e2;
    w.set(Weather::Clear, true); w.apply(e1);
    w.set(Weather::Storm, true); w.apply(e2);
    CHECK(e2.sunColor.x < e1.sunColor.x * 0.5f && e2.rain > 0.9f && e2.windScale > e1.windScale);
}

int main() {
    for (auto& [name, fn] : registry()) {
        current = name;
        int before = failures;
        fn();
        std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", name);
    }
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
