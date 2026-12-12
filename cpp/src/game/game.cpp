// Neon Legacy game: Miami world, player, crowd, camera.
#include "softbed.h"
#include "../platform/app.h"
#include "../render/renderer.h"
#include "../render/gltf.h"
#include "../physics/physics.h"
#include "../world/city.h"
#include "human.h"
#include "rigged.h"
#include "player.h"
#include "../ai/crowd.h"
#include "../world/grass.h"
#include "../world/timeofday.h"
#include "../world/weather.h"
#include "../ai/traffic.h"
#include "vehicle.h"
#include "../render/ui.h"
#include "boat.h"
#include "stores.h"
#include "campaign.h"
#include "../core/i18n.h"
#include "life.h"
#include "../world/wildlife.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <fstream>
#include <map>
#include <unordered_map>
#include <sstream>

namespace nl {

class Game : public App {
#include "game_life.inl"
#include "game_hotel.inl"
#include "game_market.inl"
#include "game_crash.inl"
#include "game_intro.inl"
public:
    Renderer R;
    Camera cam;
    Environment env;
    PhysicsWorld phys;
    City city;
    Player player;
    NavGraph nav;
    Crowd crowd;
    GrassField grass;
    TimeOfDay tod;
    Weather weather;
    TrafficSystem traffic;
    std::vector<std::unique_ptr<Human>> lineup;     // test line-up of random people (body / face variety)
    std::vector<std::unique_ptr<Vehicle>> parked;   // cars the player left (physical, standing)
    bool shotFreezeTraffic = false;                // car close-ups: the traffic stands still
    bool shotLamps = false;                        // car photos: the parked cars show their lamps
    Vehicle* myCar = nullptr;                      // the car being driven (owned by `parked`)
    std::vector<std::unique_ptr<Boat>> boats;     // speedboats and jet skis (moored, or cruising with AI)
    Boat* myBoat = nullptr;
    std::function<bool(float, float)> waterFn;
    // workshop (respray / finish / window tint): drive in and stop on the marker
    struct Workshop {
        vec3 pos{-106.5f, 0, -250.0f};
        bool open = false;
        int row = 0, color = 0, finish = 0, tint = 1, engine = 0;
        int origColor = -1;
        vec3 origPaint;
        int origFinish = 0, origTint = 1, origEngine = 0;
        float cooldown = 0;
    } shop;
    vec2 prevMove;
    bool prevJump = false, prevCamera = false;
    Mesh shopMarker;
    Material shopMarkerMat;
    uint32_t shopMarkerCount = 0;
    struct ShopColor { const char* ar; const char* en; vec3 c; };
    static const ShopColor* shopColors(int& n) {
        static const ShopColor c[] = {
            {"\xd8\xa3\xd8\xa8\xd9\x8a\xd8\xb6", "White", {0.93f, 0.93f, 0.91f}}, {"\xd8\xa3\xd8\xb3\xd9\x88\xd8\xaf", "Black", {0.03f, 0.03f, 0.035f}},
            {"\xd9\x81\xd8\xb6\xd9\x8a", "Silver", {0.66f, 0.67f, 0.69f}}, {"\xd8\xb1\xd8\xb5\xd8\xa7\xd8\xb5\xd9\x8a", "Graphite", {0.25f, 0.26f, 0.28f}},
            {"\xd9\x83\xd8\xad\xd9\x84\xd9\x8a", "Midnight Blue", {0.05f, 0.09f, 0.22f}}, {"\xd8\xa3\xd8\xad\xd9\x85\xd8\xb1", "Racing Red", {0.62f, 0.04f, 0.04f}},
            {"\xd8\xb9\xd9\x86\xd8\xa7\xd8\xa8\xd9\x8a", "Burgundy", {0.3f, 0.03f, 0.06f}}, {"\xd8\xa3\xd8\xae\xd8\xb6\xd8\xb1", "British Green", {0.05f, 0.18f, 0.11f}},
            {"\xd8\xb4\xd8\xa7\xd9\x85\xd8\xa8\xd8\xa7\xd9\x86\xd9\x8a", "Champagne", {0.66f, 0.6f, 0.48f}}, {"\xd8\xa8\xd8\xb1\xd8\xaa\xd9\x82\xd8\xa7\xd9\x84\xd9\x8a", "Orange", {0.9f, 0.35f, 0.05f}},
            {"\xd8\xa3\xd8\xb5\xd9\x81\xd8\xb1", "Yellow", {0.95f, 0.75f, 0.08f}}, {"\xd8\xa3\xd8\xb2\xd8\xb1\xd9\x82 \xd8\xb3\xd9\x85\xd8\xa7\xd9\x88\xd9\x8a", "Sky Blue", {0.3f, 0.55f, 0.85f}}};
        n = int(sizeof c / sizeof c[0]);
        return c;
    }
    int shopCost() const {
        if (!myCar) return 0;
        int n; const ShopColor* c = shopColors(n);
        int cost = 0;
        if (length(lin(c[shop.color].c) - shop.origPaint) > 1e-3f) cost += 500;
        if (shop.finish != shop.origFinish) cost += 300;
        if (shop.tint != shop.origTint) cost += 150;
        static const int stagePrice[4] = {0, 1500, 4000, 9000};   // cold-air intake, intercooler, stage-3 tune
        for (int st = shop.origEngine + 1; st <= shop.engine; st++) cost += stagePrice[st];
        return cost;
    }
    void shopPreview() {
        int n; const ShopColor* c = shopColors(n);
        myCar->respray(lin(c[shop.color].c), shop.finish);
        myCar->setTint(shop.tint);
        myCar->setEngineStage(shop.engine);
    }
    void shopOpen() {
        shop.open = true;
        shop.row = 0;
        shop.origPaint = myCar->paintColor();
        shop.origFinish = myCar->finish;
        shop.origTint = myCar->tintLevel;
        shop.origEngine = shop.engine = myCar->engineStage;
        myCar->hoodTarget = 1;   // the bonnet goes up so the engine and its parts are on show
        int n; const ShopColor* c = shopColors(n);
        shop.color = 0;
        float best = 1e9f;
        for (int i = 0; i < n; i++) { float d = length(lin(c[i].c) - shop.origPaint); if (d < best) { best = d; shop.color = i; } }
        shop.finish = shop.origFinish;
        shop.tint = shop.origTint;
    }
    void shopClose(bool apply) {
        shop.open = false;
        shop.cooldown = 3.0f;
        if (!myCar) return;
        if (apply) {
            int cost = shopCost();
            if (cost > money) { notify("Not enough money", 3.0f); apply = false; }
            else { money -= cost; if (cost) notify(L("Car modified -$", "\xd8\xaa\xd9\x85 \xd8\xaa\xd8\xb9\xd8\xaf\xd9\x8a\xd9\x84 \xd8\xa7\xd9\x84\xd8\xb3\xd9\x8a\xd8\xa7\xd8\xb1\xd8\xa9 -$") + std::to_string(cost), 4.0f); }
        }
        myCar->hoodTarget = 0;
        if (!apply) { myCar->respray(shop.origPaint, shop.origFinish); myCar->setTint(shop.origTint); myCar->setEngineStage(shop.origEngine); }
    }
    void shopUpdate(float dt, const Input& in) {
        shop.cooldown = std::max(0.0f, shop.cooldown - dt);
        if (!myCar) { shop.open = false; return; }
        vec3 cp = myCar->position();
        bool inside = length(vec2(cp.x - shop.pos.x, cp.z - shop.pos.z)) < 5.0f;
        if (!shop.open) {
            if (inside && std::fabs(myCar->speed()) < 1.0f && shop.cooldown <= 0) shopOpen();
            return;
        }
        int n; shopColors(n);
        auto edge = [](float now, float prev, float sgn) { return now * sgn > 0.5f && prev * sgn <= 0.5f; };
        if (edge(in.move.y, prevMove.y, -1)) shop.row = (shop.row + 1) % 4;
        if (edge(in.move.y, prevMove.y, 1)) shop.row = (shop.row + 3) % 4;
        int dir = edge(in.move.x, prevMove.x, 1) ? 1 : (edge(in.move.x, prevMove.x, -1) ? -1 : 0);
        if (dir) {
            if (shop.row == 0) shop.color = (shop.color + dir + n) % n;
            if (shop.row == 1) shop.finish = (shop.finish + dir + 4) % 4;
            if (shop.row == 2) shop.tint = (shop.tint + dir + 4) % 4;
            if (shop.row == 3) shop.engine = (shop.engine + dir + 4) % 4;
            shopPreview();
        }
        if (in.jump && !prevJump) shopClose(true);
    }
    void drawShop(float s) {
        float W = float(R.width()), H = float(R.height());
        // marker hint when driving nearby
        if (!shop.open) {
            if (!myCar) return;
            vec3 cp = myCar->position();
            float d = length(vec2(cp.x - shop.pos.x, cp.z - shop.pos.z));
            if (d < 60.0f && d > 5.0f) ui.text(W * 0.5f, H - 60 * s, 24 * s, L("Workshop nearby - stop on the yellow marker", "\xd8\xa7\xd9\x84\xd9\x88\xd8\xb1\xd8\xb4\xd8\xa9 \xd9\x82\xd8\xb1\xd9\x8a\xd8\xa8\xd8\xa9 - \xd9\x82\xd9\x81 \xd8\xb9\xd9\x84\xd9\x89 \xd8\xa7\xd9\x84\xd8\xb9\xd9\x84\xd8\xa7\xd9\x85\xd8\xa9 \xd8\xa7\xd9\x84\xd8\xb5\xd9\x81\xd8\xb1\xd8\xa7\xd8\xa1"), vec4(1, 0.85f, 0.3f, 1), UI::Center);
            return;
        }
        int n; const ShopColor* c = shopColors(n);
        const char* finAr[4] = {L("Gloss", "\xd9\x84\xd8\xa7\xd9\x85\xd8\xb9"), L("Metallic", "\xd9\x85\xd9\x8a\xd8\xaa\xd8\xa7\xd9\x84\xd9\x8a\xd9\x83"), L("Pearl", "\xd9\x84\xd8\xa4\xd9\x84\xd8\xa4\xd9\x8a"), L("Matte", "\xd9\x85\xd8\xb7\xd9\x81\xd9\x8a")};
        static const char* finEn[4] = {"Gloss", "Metallic", "Pearl", "Matte"};
        const char* tintAr[4] = {L("Clear", "\xd8\xb4\xd9\x81\xd8\xa7\xd9\x81"), L("Light", "\xd8\xae\xd9\x81\xd9\x8a\xd9\x81"), L("Medium", "\xd9\x85\xd8\xaa\xd9\x88\xd8\xb3\xd8\xb7"), L("Dark", "\xd8\xba\xd8\xa7\xd9\x85\xd9\x82")};
        float pw = 430 * s, px = W - pw - 30 * s, py = 110 * s, rh = 64 * s;
        ui.rect(px, py, pw, 90 * s + rh * 4 + 70 * s, vec4(0.02f, 0.03f, 0.05f, 0.78f), 16 * s);
        ui.text(px + pw - 24 * s, py + 18 * s, 34 * s, L("WORKSHOP", "\xd8\xa7\xd9\x84\xd9\x88\xd8\xb1\xd8\xb4\xd8\xa9"), vec4(1, 0.85f, 0.3f, 1), UI::Right);
        
        const char* labels[4] = {L("Colour", "\xd8\xa7\xd9\x84\xd9\x84\xd9\x88\xd9\x86"), L("Finish", "\xd8\xa7\xd9\x84\xd8\xaa\xd8\xb4\xd8\xb7\xd9\x8a\xd8\xa8"), L("Window tint", "\xd8\xaa\xd8\xb8\xd9\x84\xd9\x8a\xd9\x84 \xd8\xa7\xd9\x84\xd8\xb2\xd8\xac\xd8\xa7\xd8\xac"), L("Engine", "المحرك")};
        const char* engAr[4] = {L("Stock", "أصلي"), L("Cold-air intake", "فلتر هواء رياضي"), L("+ Intercooler", "+ إنتركولر"), L("Stage 3 tune", "برمجة ستيج 3")};
        std::string vals[4] = {L(c[shop.color].en, c[shop.color].ar), finAr[shop.finish], std::string(tintAr[shop.tint]) + "  " + std::to_string(shop.tint * 30) + "%",
                               std::string(engAr[shop.engine]) + "  +" + std::to_string(int(std::lround((Vehicle::stageTorque(shop.engine) - 1.0f) * 100.0f))) + "%"};
        for (int r = 0; r < 4; r++) {
            float y = py + 80 * s + r * rh;
            bool sel = r == shop.row;
            if (sel) ui.rect(px + 12 * s, y - 6 * s, pw - 24 * s, rh - 8 * s, vec4(1, 0.85f, 0.3f, 0.18f), 10 * s);
            ui.text(px + pw - 28 * s, y + 2 * s, 22 * s, labels[r], vec4(1, 1, 1, 0.7f), UI::Right);
            ui.text(px + 28 * s, y + 2 * s, 24 * s, std::string(sel ? "<  " : "") + vals[r] + (sel ? "  >" : ""), vec4(1, 1, 1, 1), UI::Left);
            if (r == 0) {   // colour swatch
                vec3 cc = c[shop.color].c;
                ui.rect(px + pw - 150 * s, y + 4 * s, 26 * s, 26 * s, vec4(cc.x, cc.y, cc.z, 1), 13 * s);
            }
        }
        float y = py + 80 * s + 4 * rh + 4 * s;
        std::string cost = "$" + std::to_string(shopCost());
        ui.text(px + pw - 28 * s, y, 24 * s, L("Cost ", "\xd8\xa7\xd9\x84\xd8\xaa\xd9\x83\xd9\x84\xd9\x81\xd8\xa9 ") + cost, vec4(0.45f, 0.95f, 0.55f, 1), UI::Right);
        ui.text(px + 28 * s, y + 2 * s, 18 * s, "W/S  A/D  Space=OK  F=Exit", vec4(1, 1, 1, 0.55f), UI::Left);
    }
    void spawnBoats() {
        auto add = [&](BoatType t, vec2 p, float yaw, vec3 col, bool cruise, vec2 centre = vec2()) {
            boats.emplace_back(new Boat());
            boats.back()->create(t, vec3(p.x, 0, p.y), yaw, col);
            if (cruise) boats.back()->cruise(centre);
        };
        // Miami: moored off South Beach (east of the sand), more out on the Atlantic
        add(BoatType::JetSki, vec2(239.0f, -343.0f), 0.0f, vec3(0.95f, 0.75f, 0.1f), false);
        add(BoatType::JetSki, vec2(239.5f, -347.0f), 0.0f, vec3(0.1f, 0.35f, 0.85f), false);
        add(BoatType::Speedboat, vec2(243.0f, -356.0f), 0.0f, vec3(0.1f, 0.2f, 0.5f), false);
        add(BoatType::Speedboat, vec2(420.0f, -420.0f), 0.0f, vec3(0.55f, 0.05f, 0.05f), true, vec2(360.0f, -420.0f));
        add(BoatType::JetSki, vec2(330.0f, -250.0f), 0.0f, vec3(0.1f, 0.6f, 0.3f), true, vec2(310.0f, -250.0f));
        // Fort Lauderdale: on the New River, moored and cruising along it (east-west)
        {
            vec2 R = city.libertyAt;
            int placed = 0;
            static const vec3 cols[4] = {{0.05f, 0.05f, 0.06f}, {0.85f, 0.1f, 0.1f}, {0.9f, 0.9f, 0.9f}, {0.1f, 0.25f, 0.45f}};
            for (float dx : {0.0f, 40.0f, -60.0f, 110.0f, -140.0f, 180.0f}) {
                if (placed == 4) break;
                vec2 p = R + vec2(dx, 0);
                // stay inside the river with room around
                bool ok = city.isWater(p);
                for (float r : {6.0f}) for (int k = 0; k < 8 && ok; k++) ok = city.isWater(p + vec2(std::cos(k * 0.785f), std::sin(k * 0.785f)) * r);
                if (!ok) continue;
                bool cruise = placed >= 2;
                add(placed == 1 ? BoatType::JetSki : BoatType::Speedboat, p, PI * 0.5f, cols[placed], cruise, p + vec2(cruise ? -50.0f : 0.0f, 0));
                placed++;
            }
        }
    }
    bool prevEnter = false;
    vec3 chaseCam;
    int shotFrame = 0;
    std::string shotName;
    CameraRig rig;
    bool freeCam = false;
    Input scripted;
    bool useScripted = false;
    std::vector<std::unique_ptr<Human>> people;
    UI ui;
    bool uiOk = false;
    // HUD state (money / wanted level are filled in by the police and economy systems)
    int money = 2500;
    int wanted = 0;
    struct Notice { std::string text; float t; };
    std::vector<Notice> notices;
    void notify(const std::string& s, float secs = 5.0f) { notices.push_back({s, secs}); if (notices.size() > 3) notices.erase(notices.begin()); }
    void drawHud(float dt);
    // ---- on-screen controls (iPhone): floating joystick on the left, look by dragging on the right, action buttons
    struct TouchBtn { const char* ar; const char* en; vec2 c; float r; bool held = false; bool show = true; };
    enum { B_FIRE, B_JUMP, B_SPRINT, B_ENTER, B_CAMERA, B_HERO, B_MENU, B_LEFT, B_RIGHT, B_GAS, B_PEDAL, B_COUNT };
    std::vector<vec2> taps;   // fingers that touched down this frame (menus)
    TouchBtn btns[B_COUNT];
    bool touchUI = false;
    int joyId = -1, lookId = -1;
    // steering wheel controls: the finger on the wheel turns it (angle from where it landed)
    int wheelId = -1;
    float wheelLast = 0, wheelAng = 0;
    vec2 wheelC; float wheelR = 0;
    bool pedalMode() const { return (myCar || myBoat) && driveControls() != 0; }
    vec2 joyOrigin, joyKnob, lookLast;
    std::vector<int> knownIds;
    void layoutTouch() {
        float W = float(R.width()), H = float(R.height()), u = H / 720.0f;
        bool car = myCar || myBoat;
        btns[B_FIRE] = {L("FIRE", "\xd8\xa5\xd8\xb7\xd9\x84\xd8\xa7\xd9\x82"), "FIRE", vec2(W - 120 * u, H - 150 * u), 58 * u};
        btns[B_JUMP] = {car ? L("BRAKE", "\xd9\x81\xd8\xb1\xd8\xa7\xd9\x85\xd9\x84") : L("JUMP", "\xd9\x82\xd9\x81\xd8\xb2"), car ? "BRAKE" : "JUMP", vec2(W - 250 * u, H - 95 * u), 44 * u};
        btns[B_SPRINT] = {L("SPRINT", "\xd8\xb1\xd9\x83\xd8\xb6"), "SPRINT", vec2(W - 250 * u, H - 215 * u), 40 * u};
        btns[B_ENTER] = {car ? L("EXIT", "\xd9\x86\xd8\xb2\xd9\x88\xd9\x84") : L("ENTER", "\xd8\xb1\xd9\x83\xd9\x88\xd8\xa8"), car ? "EXIT" : "ENTER", vec2(W - 120 * u, H - 290 * u), 40 * u};
        btns[B_CAMERA] = {L("VIEW", "\xd9\x83\xd8\xa7\xd9\x85\xd9\x8a\xd8\xb1\xd8\xa7"), "VIEW", vec2(W - 60 * u, 230 * u), 32 * u};
        btns[B_HERO] = {L("HERO", "\xd8\xaa\xd8\xa8\xd8\xaf\xd9\x8a\xd9\x84"), "HERO", vec2(W - 60 * u, 310 * u), 32 * u};
        btns[B_MENU] = {L("MENU", "\xd8\xa7\xd9\x84\xd9\x82\xd8\xa7\xd8\xa6\xd9\x85\xd8\xa9"), "MENU", vec2(W - 60 * u, 150 * u), 30 * u};
        btns[B_FIRE].show = !car;
        // arrows / steering wheel: pedals on the right (gas, brake-then-reverse), the handbrake above them
        bool pedals = car && driveControls() != 0;
        btns[B_LEFT] = {"", "", vec2(300 * u, H - 110 * u), 52 * u};
        btns[B_RIGHT] = {"", "", vec2(450 * u, H - 110 * u), 52 * u};
        btns[B_GAS] = {L("GAS", "بنزين"), "GAS", vec2(W - 110 * u, H - 140 * u), 62 * u};
        btns[B_PEDAL] = {L("BRAKE", "فرامل"), "BRAKE", vec2(W - 250 * u, H - 105 * u), 50 * u};
        btns[B_LEFT].show = btns[B_RIGHT].show = pedals && driveControls() == 1;
        btns[B_GAS].show = btns[B_PEDAL].show = pedals;
        if (pedals) { btns[B_JUMP].c = vec2(W - 250 * u, H - 235 * u); btns[B_JUMP].r = 38 * u; btns[B_JUMP].en = "HANDBRAKE"; btns[B_JUMP].ar = L("HANDBRAKE", "فرامل يد"); }
        wheelC = vec2(370 * u, H - 165 * u); wheelR = 92 * u;
        btns[B_SPRINT].show = !car;
        btns[B_CAMERA].show = car;
        btns[B_HERO].show = !car;
    }
    void applyTouch(Input& in) {
        touchUI = true;
        layoutTouch();
        float W = float(R.width()), H = float(R.height()), u = H / 720.0f;
        for (auto& b : btns) b.held = false;
        bool joySeen = false, lookSeen = false, wheelSeen = false;
        bool wheelMode = pedalMode() && driveControls() == 2;
        vec2 look;
        for (int i = 0; i < in.touchCount; i++) {
            const TouchPoint& tp = in.touches[i];
            bool isNew = std::find(knownIds.begin(), knownIds.end(), tp.id) == knownIds.end();
            if (isNew) taps.push_back(tp.p);
            if (tp.id == joyId) { joySeen = true; joyKnob = tp.p; continue; }
            if (tp.id == wheelId) {
                wheelSeen = true;
                float a = std::atan2(tp.p.y - wheelC.y, tp.p.x - wheelC.x), d = a - wheelLast;
                while (d > PI) d -= TAU;
                while (d < -PI) d += TAU;
                wheelAng = clampf(wheelAng + d, -PI * 0.75f, PI * 0.75f);
                wheelLast = a;
                continue;
            }
            if (tp.id == lookId) { lookSeen = true; look = look + (tp.p - lookLast); lookLast = tp.p; continue; }
            bool onBtn = false;
            for (auto& b : btns)
                if (b.show && length(tp.p - b.c) < b.r * 1.15f) { b.held = true; onBtn = true; }
            if (onBtn || !isNew) continue;
            // a new finger: left half lower part starts the joystick where it lands; anywhere else drags the camera
            if (wheelMode && wheelId < 0 && length(tp.p - wheelC) < wheelR * 1.25f) {
                wheelId = tp.id; wheelSeen = true; wheelLast = std::atan2(tp.p.y - wheelC.y, tp.p.x - wheelC.x);
            } else if (!pedalMode() && joyId < 0 && tp.p.x < W * 0.45f && tp.p.y > H * 0.3f) { joyId = tp.id; joyOrigin = joyKnob = tp.p; joySeen = true; }
            else if (lookId < 0) { lookId = tp.id; lookLast = tp.p; lookSeen = true; }
        }
        if (!joySeen) joyId = -1;
        if (!wheelSeen) { wheelId = -1; wheelAng *= 0.8f; if (std::fabs(wheelAng) < 0.01f) wheelAng = 0; }   // let go: it centres itself
        if (pedalMode()) {
            float steer = driveControls() == 2 ? clampf(wheelAng / (PI * 0.5f), -1.0f, 1.0f)
                                               : (btns[B_RIGHT].held ? 1.0f : 0.0f) - (btns[B_LEFT].held ? 1.0f : 0.0f);
            float pedal = (btns[B_GAS].held ? 1.0f : 0.0f) - (btns[B_PEDAL].held ? 1.0f : 0.0f);
            in.move = vec2(steer, pedal);
        }
        if (!lookSeen) lookId = -1;
        knownIds.clear();
        for (int i = 0; i < in.touchCount; i++) knownIds.push_back(in.touches[i].id);
        if (joyId >= 0) {
            vec2 d = joyKnob - joyOrigin;
            float R0 = 70 * u, L = length(d);
            if (L > R0) { joyKnob = joyOrigin + d * (R0 / L); d = joyKnob - joyOrigin; }
            in.move = vec2(d.x / R0, -d.y / R0);
            if (L > R0 * 1.05f) in.sprint = true;   // push past the rim to run
        }
        in.look = in.look + look;
        in.action = in.action || btns[B_FIRE].held;
        in.jump = in.jump || btns[B_JUMP].held;
        in.sprint = in.sprint || btns[B_SPRINT].held;
        in.enter = in.enter || btns[B_ENTER].held;
        in.camera = in.camera || btns[B_CAMERA].held;
        in.switchHero = in.switchHero || btns[B_HERO].held;
        in.pause = in.pause || btns[B_MENU].held;
    }
    void drawTouch(float u) {
        if (!touchUI) return;
        vec4 edge(1, 1, 1, 0.35f), fill(0.02f, 0.03f, 0.05f, 0.35f), accent(0.914f, 0.722f, 0.373f, 1);
        float H = float(R.height());
        if (!pedalMode()) {
            vec2 base = joyId >= 0 ? joyOrigin : vec2(330 * u, H - 150 * u);
            vec2 knob = joyId >= 0 ? joyKnob : base;
            ui.circle(base, 72 * u, fill);
            ui.ring(base, 72 * u, 2.5f * u, edge);
            ui.circle(knob, 30 * u, joyId >= 0 ? vec4(accent.x, accent.y, accent.z, 0.85f) : vec4(1, 1, 1, 0.45f));
        } else if (driveControls() == 2) {
            // a steering wheel: rim, three spokes and a hub, turned with the finger; a mark at the top shows centre
            // see-through: a thick leather rim with grip bumps, three wide spokes and a round hub, all half clear
            bool held = wheelId >= 0;
            float al = held ? 0.62f : 0.42f;
            vec4 leather(1, 1, 1, held ? 0.32f : 0.2f), hi(1, 1, 1, held ? 0.85f : 0.6f);   // clear glass, white edges
            ui.ring(wheelC, wheelR, 20 * u, leather, 72);
            ui.ring(wheelC, wheelR + 9 * u, 1.5f * u, hi, 72);                 // outer and inner edge highlights
            ui.ring(wheelC, wheelR - 9 * u, 1.5f * u, hi, 72);
            for (int k = 0; k < 36; k++) {                                     // grip bumps round the rim
                float a = TAU * k / 36.0f + wheelAng;
                vec2 d(std::cos(a), std::sin(a));
                ui.line(wheelC + d * (wheelR - 6 * u), wheelC + d * (wheelR + 6 * u), 2 * u, vec4(1, 1, 1, al * 0.18f));
            }
            for (float sa : {0.0f, PI, PI * 0.5f}) {   // spokes: left, right and down (screen y grows down)
                float a = sa + wheelAng;
                vec2 d(std::cos(a), std::sin(a));
                ui.line(wheelC + d * 30.0f * u, wheelC + d * (wheelR - 8 * u), 18 * u, leather);
                ui.line(wheelC + d * 30.0f * u, wheelC + d * (wheelR - 8 * u), 2 * u, vec4(1, 1, 1, al * 0.35f));
            }
            float top = -PI * 0.5f + wheelAng;   // the centre mark at 12 o'clock
            ui.line(wheelC + vec2(std::cos(top), std::sin(top)) * (wheelR - 9 * u), wheelC + vec2(std::cos(top), std::sin(top)) * (wheelR + 9 * u), 7 * u, vec4(accent.x, accent.y, accent.z, 0.85f));
            ui.circle(wheelC, 34 * u, vec4(1, 1, 1, held ? 0.25f : 0.14f));
            ui.ring(wheelC, 34 * u, 2 * u, hi);
            ui.ring(wheelC, 14 * u, 2 * u, vec4(accent.x, accent.y, accent.z, al));
        }
        for (auto& b : btns) {
            if (!b.show) continue;
            bool special = &b == &btns[B_GAS] || &b == &btns[B_PEDAL];
            if (!special) {
                ui.circle(b.c, b.r, b.held ? vec4(accent.x, accent.y, accent.z, 0.45f) : vec4(fill.x, fill.y, fill.z, 0.28f));
                ui.ring(b.c, b.r, 2.5f * u, b.held ? accent : vec4(1, 1, 1, 0.3f));
            }
            if (&b == &btns[B_LEFT] || &b == &btns[B_RIGHT]) {   // see-through arrow keys
                float sg = &b == &btns[B_LEFT] ? -1.0f : 1.0f, a = b.r * 0.45f;
                vec2 c = b.c;
                ui.tri(c + vec2(sg * a, 0), c + vec2(-sg * a * 0.6f, -a), c + vec2(-sg * a * 0.6f, a), vec4(1, 1, 1, b.held ? 0.95f : 0.7f));
                continue;
            }
            if (&b == &btns[B_GAS] || &b == &btns[B_PEDAL]) {     // pedals: tall throttle, wide brake, with rubber ribs
                bool gas = &b == &btns[B_GAS];
                float pw = gas ? b.r * 1.1f : b.r * 1.8f, ph = gas ? b.r * 2.1f : b.r * 1.5f;
                float x0 = b.c.x - pw * 0.5f, y0 = b.c.y - ph * 0.5f;
                vec4 face(1, 1, 1, b.held ? 0.3f : 0.16f);
                {   // white outline
                    vec4 e(1, 1, 1, b.held ? 0.85f : 0.55f);
                    float t = 2.5f * u, r = 10 * u;
                    ui.line(vec2(x0 + r, y0), vec2(x0 + pw - r, y0), t, e); ui.line(vec2(x0 + r, y0 + ph), vec2(x0 + pw - r, y0 + ph), t, e);
                    ui.line(vec2(x0, y0 + r), vec2(x0, y0 + ph - r), t, e); ui.line(vec2(x0 + pw, y0 + r), vec2(x0 + pw, y0 + ph - r), t, e);
                    ui.line(vec2(x0, y0 + r), vec2(x0 + r, y0), t, e); ui.line(vec2(x0 + pw - r, y0), vec2(x0 + pw, y0 + r), t, e);
                    ui.line(vec2(x0, y0 + ph - r), vec2(x0 + r, y0 + ph), t, e); ui.line(vec2(x0 + pw - r, y0 + ph), vec2(x0 + pw, y0 + ph - r), t, e);
                }
                ui.rect(x0, y0, pw, ph, face, 12 * u);
                if (b.held) ui.rect(x0, y0, pw, ph, vec4(accent.x, accent.y, accent.z, 0.25f), 12 * u);
                int ribs = gas ? 7 : 5;
                for (int k = 0; k < ribs; k++) {
                    float y = y0 + ph * (k + 1.0f) / (ribs + 1.0f);
                    ui.line(vec2(x0 + pw * 0.18f, y), vec2(x0 + pw * 0.82f, y), 3 * u, vec4(1, 1, 1, 0.5f));
                }
                float ts = 17 * u;
                ui.text(b.c.x, y0 + ph + 6 * u, ts, L(b.en, b.ar), vec4(1, 1, 1, 0.8f), UI::Center, false);
                continue;
            }
            float ts = std::min(22.0f * u, b.r * 0.5f);
            ui.text(b.c.x, b.c.y - ts * 0.45f, ts * 0.8f, L(b.en, b.ar), vec4(1, 1, 1, 0.95f), UI::Center, false);
        }
    }
    // weapon: a pistol with a magazine and reserve ammunition
    std::vector<PointLight> frameLights, stationLights;
    Stores stores;
    // campaign (the owner's 100 missions): start markers, the active objective, rewards, chapters, endings
    Campaign camp;
    Mesh beam;
    uint32_t beamCount = 0;
    Material beamMat, objMat, sideMat;
    float campHint = 0;
    vec3 objectivePos() const { return camp.active >= 0 ? camp.missions[size_t(camp.active)].at[camp.stage] : vec3(); }
    void campaignUpdate(float dt, vec3 here) {
        campHint = std::max(0.0f, campHint - dt);
        if (camp.missions.empty()) return;
        if (camp.active >= 0) {
            vec3 o = objectivePos();
            if (length(vec2(o.x - here.x, o.z - here.z)) < (myCar ? 7.0f : 4.0f)) {
                const Mission& m = camp.missions[size_t(camp.active)];
                bool last = m.main && m.chapter == camp.chapters.back().number;
                if (last && camp.stage == 2 && !camp.routeFlags.count("final_route")) {
                    // the route of the ending follows how the city was played (side work, money, who finishes it)
                    int sides = camp.sideDone();
                    std::string lean = life.leaningRoute();   // the choices in your conversations decide first
                    std::string route = !lean.empty() ? lean : money >= 1000000 ? "POWER" : (sides >= 40 ? "LOYALTY" : (sides >= 20 ? "REDEMPTION" : "SACRIFICE"));
                    // the criminal record outweighs everything at the extremes: a violent past ends in power and blood,
                    // a clean one opens the way out
                    if (life.recordTier() >= 4) route = "POWER";
                    else if (life.recordTier() == 0 && route == "POWER") route = "REDEMPTION";
                    else if (life.recordTier() == 0 && route == "SACRIFICE") route = "REDEMPTION";
                    camp.routeFlags["final_route"] = route;
                }
                int idx = camp.active;
                if (camp.advance()) {
                    money += m.reward;
                    if (!m.main) life.kindness(3.0f);   // honest side work eases the record
                    if (life.affinity > 70) { money += m.reward / 10; notify(L("Partner bonus +10%", "مكافأة الشريك +10%"), 4.0f); }
                    life.post({"Pulse", "بلس"}, {"Something big just went down in the city...", "شي كبير صار بالمدينة..."}, 500 + lifeRng.below(900));
                    notify(L("Mission complete: ", "\xd8\xa7\xd9\x83\xd8\xaa\xd9\x85\xd9\x84\xd8\xaa \xd8\xa7\xd9\x84\xd9\x85\xd9\x87\xd9\x85\xd8\xa9: ") + camp.missions[size_t(idx)].name() + "  +$" + std::to_string(camp.missions[size_t(idx)].reward), 6.0f);
                    if (camp.ending >= 0) { const Ending& en = camp.endings[size_t(camp.ending)]; notify((arabic() && !en.titleAr.empty() ? en.titleAr + " - " + en.descriptionAr : en.title + " - " + en.description), 14.0f); }
                    camp.save(Campaign::savePath());
                } else {
                    notify(camp.missions[size_t(camp.active)].objective(camp.stage), 4.0f);
                }
            }
            return;
        }
        // not on a mission: walk or drive into a start marker
        for (size_t i = 0; i < camp.missions.size(); i++) {
            if (!camp.available(int(i))) continue;
            vec3 a = camp.missions[i].at[0];
            if (length(vec2(a.x - here.x, a.z - here.z)) > (myCar ? 7.0f : 4.0f)) continue;
            int h = camp.hero(int(i));
            if (h >= 0 && h != hero) {
                if (campHint <= 0) { notify(std::string(h == 1 ? L("This mission is for Sofia", "\xd9\x87\xd8\xb0\xd9\x87 \xd8\xa7\xd9\x84\xd9\x85\xd9\x87\xd9\x85\xd8\xa9 \xd9\x84\xd8\xb5\xd9\x88\xd9\x81\xd9\x8a\xd8\xa7") : L("This mission is for Ethan", "\xd9\x87\xd8\xb0\xd9\x87 \xd8\xa7\xd9\x84\xd9\x85\xd9\x87\xd9\x85\xd8\xa9 \xd9\x84\xd8\xa5\xd9\x8a\xd8\xab\xd8\xa7\xd9\x86")) + " - C", 3.0f); campHint = 3.0f; }
                continue;
            }
            camp.start(int(i));
            const Mission& m = camp.missions[i];
            notify(m.id + "  " + m.name(), 6.0f);
            notify(m.objective(1), 6.0f);
            playScene(m);
            break;
        }
    }
    float storeCooldown = 0, storeHint = 0;
    int storeNear = -1;
    // buy at the store the player stands at (on foot at the counter, or in a car at a pump)
    void storeBuy(int i, bool atPump) {
        const Store& s = stores.list[i];
        auto pay = [&](int c) { if (money < c) { notify(L("Not enough money", "\xd9\x84\xd8\xa7 \xd9\x8a\xd9\x88\xd8\xac\xd8\xaf \xd9\x85\xd8\xa7\xd9\x84 \xd9\x83\xd8\xa7\xd9\x81\xd9\x8d"), 3.0f); return false; } money -= c; return true; };
        storeCooldown = 1.5f;
        if (atPump) {
            if (!myCar) return;
            int cost = std::max(5, int((50.0f - myCar->fuel) * 1.2f));
            if (pay(cost)) { myCar->fuel = 50.0f; notify(L(s.name, s.nameAr) + L(": tank filled -$", ": \xd8\xaa\xd9\x85 \xd8\xaa\xd8\xb9\xd8\xa8\xd8\xa6\xd8\xa9 \xd8\xa7\xd9\x84\xd8\xae\xd8\xb2\xd8\xa7\xd9\x86 -$") + std::to_string(cost), 4.0f); }
            return;
        }
        switch (s.kind) {
            case StoreKind::Beauty: {
                // make-up counter: Sofia tries the next look (the artist does it in the chair: an hour passes)
                if (!player.body.look.female) { notify(L("Nothing here for you - Sofia would love this place", "ما في شي لك هنا - سوفيا بتحب هالمحل"), 3.0f); break; }
                int next = (life.makeup + 1) % kMakeupCount;
                int price = next == 0 ? 0 : 90;
                if (price == 0 || pay(price)) {
                    life.makeup = next;
                    Look l = player.body.look;
                    l.rig = heroLook(1).rig;
                    player.body.setLook(l, true);
                    advanceHours(next == 0 ? 0.1f : 1.0f);
                    notify(L(s.name, s.nameAr) + ": " + L(kMakeupNames[next], kMakeupNamesAr[next]) + (price ? " -$90" : ""), 4.0f);
                    lifeSave();
                }
                break;
            }
            case StoreKind::Barber: {
                // the barber's chair: the next haircut for whoever is playing (half an hour passes)
                bool f = player.body.look.female;
                int& cur = f ? life.hairSofia : life.hairEthan;
                int count = f ? kSofiaHairCount : kEthanHairCount;
                if (pay(40)) {
                    cur = (cur + 1) % count;
                    Look l = player.body.look;
                    l.hairRig = heroLook(f ? 1 : 0).hairRig;
                    player.body.setLook(l, true);
                    advanceHours(0.5f);
                    notify(L(s.name, s.nameAr) + ": " + L(f ? kSofiaHairNames[cur] : kEthanHairNames[cur], f ? kSofiaHairNamesAr[cur] : kEthanHairNamesAr[cur]) + " -$40", 4.0f);
                    lifeSave();
                }
                break;
            }
            case StoreKind::Guns:
                if (life.heat.stars >= 3) { notify(L("The clerk won't serve someone the police are after", "البياع ما يبيع لواحد مطلوب للشرطة"), 3.0f); break; }
                if (pay(250)) { ammoReserve += 48; armor = 100; notify(L(s.name, s.nameAr) + L(": +48 rounds and body armour -$250", ": +48 طلقة ودرع واقي -$250"), 4.0f); }
                break;
            case StoreKind::Diner:
            case StoreKind::Convenience:
            case StoreKind::Fuel: {
                bool diner = s.kind == StoreKind::Diner;
                Contact* lina = life.contact("LINA");
                int price = diner ? (lina && lina->friendship > 60 ? 0 : 25) : 12;
                if (pay(price)) {
                    life.eat(diner ? 0.8f : 0.35f);
                    hp = std::min(100.0f, hp + (diner ? 45.0f : 20.0f));
                    if (diner) life.friendship("LINA", 2);
                    notify(L(s.name, s.nameAr) + L(price ? ": you ate -$" : ": on the house", price ? ": أكلت -$" : ": على حساب المحل") + (price ? std::to_string(price) : std::string()), 4.0f);
                }
                break;
            }
            case StoreKind::Clothes: {
                // Ethan: a whole new outfit (casual sets), worn now and kept at home
                if (!player.body.look.female && life.outfitsOwned < kOutfitCount - 1) {
                    int o = life.outfitsOwned + 1;
                    if (pay(450)) {
                        life.outfitsOwned = o;
                        wearOutfit(o);
                        lifeSave();
                        notify(L(s.name, s.nameAr) + ": " + L(kOutfitNames[o], kOutfitNamesAr[o]) + " -$450", 4.0f);
                    }
                    break;
                }
                // a top you don't own yet: wear it now (a new look for the witnesses' description) and keep it at home
                int pick = -1;
                for (int k = 0; k < kTopCount && pick < 0; k++) {
                    int c = (int(gameClock * 7) + k) % kTopCount;
                    if (std::find(life.wardrobe.begin(), life.wardrobe.end(), c) == life.wardrobe.end()) pick = c;
                }
                if (pick < 0) { notify(L("You already own every top here", "عندك كل الملابس اللي هنا"), 3.0f); break; }
                int price = kTopPattern[pick] ? 260 : 180;
                if (pay(price)) {
                    life.wardrobe.push_back(pick);
                    wearTop(pick);
                    notify(L(s.name, s.nameAr) + ": " + L(kTopNames[pick], kTopNamesAr[pick]) + " -$" + std::to_string(price), 4.0f);
                }
                break;
            }
        }
    }
    int ammo = 12, ammoReserve = 84;
    bool prevFire = false;
    float reloadT = 0;
    float t = 0;
    bool newYork = false;
    int hero = 0;                  // 0 Ethan, 1 Sofia
    vec3 heroPos[2];
    bool prevSwitch = false, prevTravel = false, restart = false;
    bool wantsRestart() const override { return restart; }
    /// GTA-style character switch: the current hero stays where they are, the camera cuts to the other one
    void switchHero() {
        if (myCar) return;
        heroPos[hero] = player.position();
        // pick up the other hero where their stroll took them
        if (auto h = crowd.removeResident(otherIdx)) heroPos[1 - hero] = h->pos;
        hero = 1 - hero;
        options().hero = hero;
        player.spawn(phys, heroPos[hero] + vec3(0, 0.5f, 0), heroLook(hero));
        placeOtherHero();
    }
    int otherIdx = -1;   // crowd index of the hero you are not playing (lives their own life in the world)
    void placeOtherHero() {
        auto h = std::make_unique<Human>();
        h->setLook(heroLook(1 - hero), true);
        h->pos = heroPos[1 - hero];
        h->yaw = PI;
        otherIdx = crowd.addResident(std::move(h));
    }

    bool init(int w, int h) override {
        if (savedQuality() >= 0) graphicsQuality().applyPreset(savedQuality());
        if (!R.init(w, h)) return false;
        if (const char* sc = getenv("NL_SCALE")) R.setRenderScale(float(std::atof(sc)));   // test the upscaled path
        newYork = std::string(options().city) == "NewYork";
        if (!city.load(options().city, phys)) return false;
        tod.hour = newYork ? 9.5f : 8.4f;   // Miami morning: the sun comes up over the ocean
        tod.speed = 1.0f / 120.0f;  // one game hour every two real minutes
        weather.setAutomatic(true, newYork ? 11 : 5);   // Miami: showers and the odd storm; New York: greyer days
        tod.apply(env, &city);
        nav.build(city);
        grass.init(city);
        crowd.init(city, nav, phys, 40, 7);
        traffic.build(city);
        traffic.init(phys, 110, 9);   // busier streets (spawns now pick lanes near the player)
        stores.build(city, phys);
        stationLights = stores.lights();
        if (camp.load()) { camp.place(city); camp.restore(Campaign::savePath()); }
        homeMarkMat.tint = vec3(0.2f, 1.0f, 0.45f);
        homeMarkMat.emissive = TextureCache::solid(60, 255, 120);
        homeMarkMat.emission = 2.0f;
        homeMarkMat.castShadow = false;
        {
            // mission marker: a tall soft light column (start markers amber for the story, teal for side work)
            MeshBuilder mb;
            const int sg = 24;
            for (int k = 0; k < sg; k++) {
                float a0 = TAU * k / sg, a1 = TAU * (k + 1) / sg;
                vec3 q[4] = {vec3(std::cos(a0) * 1.1f, 0.0f, std::sin(a0) * 1.1f), vec3(std::cos(a1) * 1.1f, 0.0f, std::sin(a1) * 1.1f),
                             vec3(std::cos(a1) * 0.7f, 60.0f, std::sin(a1) * 0.7f), vec3(std::cos(a0) * 0.7f, 60.0f, std::sin(a0) * 0.7f)};
                mb.quad(q, normalize(vec3(std::cos(a0), 0, std::sin(a0))));
            }
            beam = mb.build();
            beamCount = uint32_t(mb.idx.size());
            auto setup = [](Material& m, vec3 c) {
                m.tint = c * 0.3f;
                m.emissive = TextureCache::solid(uint8_t(c.x * 255), uint8_t(c.y * 255), uint8_t(c.z * 255));
                m.emission = 0.35f;
                m.opacity = 0.14f; m.twoSided = true; m.castShadow = false;
            };
            setup(beamMat, vec3(1.0f, 0.68f, 0.18f));
            setup(objMat, vec3(0.25f, 0.85f, 1.0f));
            setup(sideMat, vec3(0.3f, 1.0f, 0.6f));
        }
        {
            // two heroes, each with their own place in the world; the second waits a block away
            heroPos[0] = city.spawn + vec3(9.5f, 0.5f, 0);
            heroPos[1] = city.spawn + vec3(9.5f, 0.5f, -60.0f);
            hero = options().hero;
            player.spawn(phys, heroPos[hero], heroLook(hero));
            placeOtherHero();
            rig.yaw = PI;   // look north along the sidewalk
        }
        cam.pos = city.spawn + vec3(-6, 2.2f, 8);
        cam.target = city.spawn + vec3(0, 1.4f, 0);
        cam.fov = 0.9f;
        uiOk = ui.init();
        waterFn = [this](float x, float z) { return city.isWater(vec2(x, z)); };
        player.water = waterFn;
        spawnBoats();
        {
            // workshop marker: a yellow ring painted on the asphalt with a soft glow
            MeshBuilder mb;
            const int sg = 48;
            for (int k = 0; k < sg; k++) {
                float a0 = TAU * k / sg, a1 = TAU * (k + 1) / sg;
                vec3 q[4] = {vec3(std::cos(a0) * 3.6f, 0.02f, std::sin(a0) * 3.6f), vec3(std::cos(a1) * 3.6f, 0.02f, std::sin(a1) * 3.6f),
                             vec3(std::cos(a1) * 3.2f, 0.02f, std::sin(a1) * 3.2f), vec3(std::cos(a0) * 3.2f, 0.02f, std::sin(a0) * 3.2f)};
                mb.quad(q, vec3(0, 1, 0));
            }
            shopMarker = mb.build();
            shopMarkerCount = uint32_t(mb.idx.size());
            shopMarkerMat.tint = vec3(1.0f, 0.7f, 0.1f);
            shopMarkerMat.emissive = TextureCache::solid(255, 180, 30);
            shopMarkerMat.emission = 2.0f;
            shopMarkerMat.castShadow = false;
        }
        lifeInit();
        notify(hero == 0 ? L("You are Ethan - C to switch to Sofia", "\xd8\xa3\xd9\x86\xd8\xaa \xd8\xa5\xd9\x8a\xd8\xab\xd8\xa7\xd9\x86 - C \xd9\x84\xd9\x84\xd8\xaa\xd8\xa8\xd8\xaf\xd9\x8a\xd9\x84 \xd8\xa5\xd9\x84\xd9\x89 \xd8\xb5\xd9\x88\xd9\x81\xd9\x8a\xd8\xa7") : L("You are Sofia - C to switch to Ethan", "\xd8\xa3\xd9\x86\xd8\xaa\xd9\x8a \xd8\xb5\xd9\x88\xd9\x81\xd9\x8a\xd8\xa7 - C \xd9\x84\xd9\x84\xd8\xaa\xd8\xa8\xd8\xaf\xd9\x8a\xd9\x84 \xd8\xa5\xd9\x84\xd9\x89 \xd8\xa5\xd9\x8a\xd8\xab\xd8\xa7\xd9\x86"), 8.0f);
        introStart();   // the opening titles play first (a test shot turns them off)
        return true;
    }
    /// fire along the camera view: the first pedestrian hit goes down (ragdoll), everyone nearby panics
    /// every car standing or driving near a point (parked, traffic)
    template <class F> void carsNear(vec3 p, float r, F f) {
        for (auto& c : parked) if (length(c->position() - p) < r) f(c.get());
        for (size_t i = 0; i < traffic.size(); i++) if (Vehicle* c = traffic.car(int(i))) if (length(c->position() - p) < r) f(c);
    }
    // a punch: the right fist goes out to the panel and back; its weight comes from the hero's muscle
    float punchT = -1;
    vec3 punchAt;
    bool tryPunch() {
        vec3 p = player.position();
        vec3 f(std::sin(rig.yaw), 0, std::cos(rig.yaw));
        vec3 sh = p + vec3(0, 1.3f * player.body.look.height / 1.78f, 0);
        bool hit = false;
        carsNear(p, 6.0f, [&](Vehicle* c) {
            if (hit || c == myCar) return;
            for (float dy : {0.0f, -0.35f, -0.6f}) {   // shoulder height first, then lower (a door, a wing)
                vec3 from = sh + vec3(0, dy, 0);
                for (float t = 0.2f; t < 1.0f; t += 0.05f)
                    if (c->contains(from + f * t, 0.02f)) {
                        float power = clampf(0.25f + life.muscle * 0.9f, 0.2f, 1.0f);
                        c->punch(from, f, power);
                        life.crime(1, p, witnesses(p, 25.0f), topColor(), -1, {"Vandalism", "تخريب ممتلكات"});
                        punchAt = from + f * t;
                        punchT = 0;
                        hit = true;
                        return;
                    }
            }
        });
        return hit;
    }
    // the phone in the hero's hand: open it on foot and the right hand brings a phone up in front of the chest,
    // screen turned to the face; it goes back down when the phone is put away
    bool phoneHeld = false;
    vec3 phoneAt, phoneX, phoneY, phoneZ;
    Mesh phoneMesh;
    uint32_t phoneBodyN = 0, phoneScreenN = 0;
    Material phoneBodyMat, phoneScreenMat;
    void updatePhoneHold() {
        bool want = phoneOpen && !myCar && !myBoat && punchT < 0 && !player.body.dead;
        if (!want) { if (phoneHeld) { player.body.reach(1, nullptr); phoneHeld = false; } return; }
        const Human& b = player.body;
        float h = b.look.height, yw = b.yaw;
        vec3 fwd(std::sin(yw), 0, std::cos(yw)), right(-std::cos(yw), 0, std::sin(yw));
        phoneAt = b.pos + fwd * 0.30f + right * 0.06f + vec3(0, h * 0.70f, 0);
        vec3 eye = b.pos + vec3(0, h * 0.93f, 0) + fwd * 0.08f;
        phoneZ = normalize(eye - phoneAt);                 // the screen looks at the eyes
        phoneX = normalize(cross(vec3(0, 1, 0), phoneZ));
        phoneY = cross(phoneZ, phoneX);
        vec3 grip = phoneAt - phoneZ * 0.02f - phoneY * 0.03f;   // the palm behind and below the screen's middle
        player.body.reach(1, &grip);
        phoneHeld = true;
    }
    void submitPhone() {
        if (!phoneHeld) return;
        if (!phoneBodyN) {
            MeshBuilder mb;
            mb.color = vec4(1, 1, 1, 1);
            mb.box(vec3(0, 0, 0), vec3(0.036f, 0, 0), vec3(0, 0.075f, 0), vec3(0, 0, 0.0042f));          // aluminium frame
            phoneBodyN = uint32_t(mb.idx.size());
            mb.box(vec3(0, 0, 0.0044f), vec3(0.0335f, 0, 0), vec3(0, 0.0715f, 0), vec3(0, 0, 0.0003f));   // glass screen
            phoneScreenN = uint32_t(mb.idx.size()) - phoneBodyN;
            phoneMesh = mb.build();
            phoneBodyMat.tint = vec3(0.16f, 0.16f, 0.17f); phoneBodyMat.metallic = 0.9f; phoneBodyMat.roughness = 0.3f;
            phoneScreenMat.tint = vec3(0.02f, 0.03f, 0.05f); phoneScreenMat.roughness = 0.05f; phoneScreenMat.specular = 0.9f;
            phoneScreenMat.emissive = TextureCache::solid(70, 120, 190); phoneScreenMat.emission = 1.4f;
        }
        mat4 M;
        M.m[0] = phoneX.x; M.m[1] = phoneX.y; M.m[2] = phoneX.z; M.m[3] = 0;
        M.m[4] = phoneY.x; M.m[5] = phoneY.y; M.m[6] = phoneY.z; M.m[7] = 0;
        M.m[8] = phoneZ.x; M.m[9] = phoneZ.y; M.m[10] = phoneZ.z; M.m[11] = 0;
        M.m[12] = phoneAt.x; M.m[13] = phoneAt.y; M.m[14] = phoneAt.z; M.m[15] = 1;
        DrawItem d;
        d.mesh = &phoneMesh; d.model = M;
        d.sub = {0, phoneBodyN, 0}; d.mat = &phoneBodyMat; R.submit(d);
        d.sub = {phoneBodyN, phoneScreenN, 0}; d.mat = &phoneScreenMat; R.submit(d);
    }
    void updatePunch(float dt) {
        if (punchT < 0) return;
        punchT += dt;
        if (punchT < 0.28f) { vec3 tgt = punchAt; player.body.reach(1, &tgt); }
        else { player.body.reach(1, nullptr); punchT = -1; }
    }
    void shoot() {
        if (tryPunch()) return;   // up against a car: a fist, not a bullet
        if (reloadT > 0 || ammo <= 0) return;
        if (--ammo == 0 && ammoReserve > 0) reloadT = 1.6f;
        vec3 dir = normalize(cam.target - cam.pos);
        vec3 hp;
        int who = crowd.raycast(cam.pos, dir, 80.0f, &hp);
        if (shotName == "panic" && who < 0) {
            // test shot: aim at the closest pedestrian
            float best = 1e9f;
            for (size_t i = 0; i < crowd.size(); i++) {
                Human* h = crowd.agentHuman(int(i));
                if (!h || h->dead) continue;
                float d = length(h->pos - player.position());
                if (d < best && d > 2.0f) { best = d; who = int(i); hp = h->pos + vec3(0, 1.3f, 0); dir = normalize(hp - cam.pos); }
            }
        }
        vec3 me = player.position();
        if (who >= 0) {
            crowd.agentHuman(who)->hit(hp, dir * 320.0f + vec3(0, 40.0f, 0), true);
            life.crime(4, me, witnesses(me, 45.0f), topColor(), -1, {"Shots fired, a person is down", "إطلاق نار وفيه مصاب"});
        } else {
            life.crime(1, me, witnesses(me, 35.0f), topColor(), -1, {"Shots fired in the street", "إطلاق نار بالشارع"});
        }
        crowd.alarm(me, 70.0f);
    }

    void toggleCar(bool instant = false) {
        if (tr.car) return;
        if (myBoat) {
            // step off: onto the shore if it is close, else into the water beside the hull
            vec3 f = myBoat->forward(), left(f.z, 0, -f.x);
            myBoat->occupied = false;
            player.body.seated = false;
            vec3 out = myBoat->position() + left * (myBoat->type == BoatType::JetSki ? 1.2f : 1.8f);
            for (float k = 1.0f; k < 8.0f && waterFn(out.x, out.z); k += 1.0f) {
                vec3 tryP = myBoat->position() - f * k;   // the shore behind (moored with the stern to the beach)
                if (!waterFn(tryP.x, tryP.z)) { out = tryP; break; }
            }
            player.body.pos = vec3(out.x, waterFn(out.x, out.z) ? -1.4f : 0.0f, out.z);
            myBoat = nullptr;
            return;
        }
        if (!myCar) {
            vec3 p = player.position();
            Boat* bb = nullptr;
            float bd = 1e9f;
            for (auto& b : boats) {
                float d = length(vec2(b->position().x - p.x, b->position().z - p.z)) - b->size * 0.5f;
                if (d < 4.5f && d < bd) { bd = d; bb = b.get(); }
            }
            if (bb) { myBoat = bb; bb->occupied = true; player.body.seated = true; player.body.swim = 0; chaseCam = vec3(); return; }
        }
        if (myCar && !instant && myCar->cockpitAvailable()) {
            // animated: open the door, swing out of the seat, stand up, shut the door
            tr = Transit();
            tr.car = myCar;
            tr.entering = false;
            myCar->drive(0, 0, true);
            myCar->cockpit = false;
            return;
        }
        if (myCar) {
            // step out on the driver's side (left), the car stays where it is with the handbrake on
            vec3 f = myCar->forward(), left(f.z, 0, -f.x);
            myCar->drive(0, 0, true);
            myCar->occupied = false;
            player.body.seated = false;
            myCar->cockpit = false;
            vec3 out = myCar->position() + left * 1.6f;
            player.body.pos = vec3(out.x, phys.groundHeight(out.x, out.z, out.y + 2.0f), out.z);
            rig.yaw = std::atan2(f.x, f.z);
            myCar = nullptr;
            return;
        }
        vec3 p = player.position();
        Vehicle* best = nullptr;
        float bd = 4.0f;
        for (auto& c : parked)
            if (length(c->position() - p) < bd) { bd = length(c->position() - p); best = c.get(); }
        if (!best) {
            int i = traffic.nearestCar(p, 4.5f);
            if (i >= 0) {
                // carjack: the AI car becomes a physical car the player drives
                parked.push_back(traffic.take(i));
                parked.back()->makePhysical();
                best = parked.back().get();
                crowd.alarm(p, 25.0f);
                theftBeforeEnter(best, true);
            }
        }
        if (best && theftBeforeEnter(best, false)) return;   // locked: break a window first
        if (best && !instant && best->cockpitAvailable()) {
            // animated: walk to the driver's door, open it, duck in and sit down, swing the legs in, shut it
            tr = Transit();
            tr.car = best;
            tr.entering = true;
            best->occupied = true;
            return;
        }
        if (best) { myCar = best; myCar->occupied = true; chaseCam = vec3(); }
    }

    // ---- getting in and out of a car ----
    struct Transit { Vehicle* car = nullptr; bool entering = true; int phase = 0; float t = 0; vec3 from; float yaw0 = 0; } tr;
    /// root (feet) position that puts the hips on the driver's seat
    vec3 seatRoot(Vehicle* c) const { return c->driverSeatWorld() - vec3(0, 0.56f * player.body.look.height, 0); }
    vec3 doorStand(Vehicle* c) { vec3 d = c->doorStandWorld(); d.y = phys.groundHeight(d.x, d.z, d.y + 2.0f); return d; }
    void handsOnWheel(bool on) {
        if (!on || !myCar) { player.body.reach(0, nullptr); player.body.reach(1, nullptr); return; }
        const CarModel* cm = myCar->carModel();
        const CarInterior& in = cm->interior;
        float r = in.wheelRadius * 0.92f, st = myCar->steerAngle() * 3.0f;   // hands follow the wheel as it turns
        // the rim's plane: square to the steering column (tilted on the modelled cars, upright on the generated cabins)
        const bool ownCabin = cm->clean && !in.generated;
        vec3 ax = ownCabin ? normalize(cm->steerAxis) : vec3(-1, 0, 0);
        vec3 side = normalize(vec3(0, 0, 1) - ax * ax.z), up = normalize(cross(side, ax));
        if (up.y < 0) up = up * -1.0f;
        for (int h = 0; h < 2; h++) {
            float a = (h ? 0.25f : PI - 0.25f) - st;   // ten-to-two
            vec3 radial = up * std::sin(a) + side * std::cos(a);
            vec3 tang = up * std::cos(a) - side * std::sin(a);
            vec3 o = myCar->localToWorld(vec3(0, 0, 0));
            vec3 p;
            if (true) {   // every wheel, own or generated
                // a real grip: the hand comes from behind and outside the rim, the knuckles point forward and in,
                // the palm faces the rim and the fingers close round its front and back toward the driver
                vec3 f = normalize(radial * -0.35f - ax * 0.8f);
                vec3 palm = normalize(cross(tang, f));
                if (dot(palm, radial * -1.0f + ax * 0.3f) < 0) palm = palm * -1.0f;
                vec3 rim = in.wheelCentre + radial * r;
                p = rim - f * 0.075f - palm * 0.035f;
                vec3 w = myCar->localToWorld(p);
                player.body.reach(h, &w);
                player.body.grip(h, myCar->localToWorld(tang) - o, myCar->localToWorld(f) - o, myCar->localToWorld(palm) - o);
            } else {
                p = in.wheelCentre + ax * 0.02f + radial * r;
                vec3 w = myCar->localToWorld(p);
                player.body.reach(h, &w);
                vec3 wrap = normalize(radial * 0.55f - ax * 0.85f);
                player.body.grip(h, myCar->localToWorld(tang) - o, myCar->localToWorld(wrap) - o);
            }
            if (getenv("NL_GRIPDBG")) std::fprintf(stderr, "wheel c %.3f %.3f %.3f ax %.2f %.2f %.2f r %.3f  hand%d local %.3f %.3f %.3f\n", in.wheelCentre.x, in.wheelCentre.y, in.wheelCentre.z, ax.x, ax.y, ax.z, r, h, p.x, p.y, p.z);
        }
    }
    void updateTransit(float dt) {
        Vehicle* c = tr.car;
        Human& b = player.body;
        float cy = c->yaw();
        tr.t += dt;
        auto ease = [](float k) { k = clampf(k, 0.0f, 1.0f); return k * k * (3.0f - 2.0f * k); };
        c->drive(0, 0, true);
        if (tr.entering) {
            if (tr.phase == 0) {   // walk to the door
                vec3 d = doorStand(c), to = d - b.pos;
                to.y = 0;
                float dist = length(to);
                if (dist < 0.1f || tr.t > 5.0f) { tr.phase = 1; tr.t = 0; c->doorTarget = 1; tr.from = b.pos; tr.yaw0 = b.yaw; }
                else {
                    float sp = std::min(1.6f, dist * 3.0f + 0.4f);
                    vec3 step = to * (std::min(dist, sp * dt) / dist);
                    b.pos = vec3(b.pos.x + step.x, phys.groundHeight(b.pos.x + step.x, b.pos.z + step.z, b.pos.y + 1.5f), b.pos.z + step.z);
                    b.yaw += wrapAngle(std::atan2(to.x, to.z) - b.yaw) * damp(10.0f, dt);
                    b.speed = sp;
                }
            } else if (tr.phase == 1) {   // face the car, pull the handle, the door swings open
                float k = ease(tr.t / 0.6f);
                b.pos = lerp(tr.from, doorStand(c), k);
                b.yaw = tr.yaw0 + wrapAngle(cy - tr.yaw0) * k;
                b.speed = 0;
                vec3 handle = c->localToWorld(c->carModel()->interior.driverHip + vec3(0.75f, 0.45f, -c->carModel()->width * 0.5f));
                b.reach(1, tr.t < 0.45f ? &handle : nullptr);
                if (tr.t > 0.6f) { tr.phase = 2; tr.t = 0; b.reach(1, nullptr); }
            } else if (tr.phase == 2) {   // turn the back to the seat, duck under the roof line, sit, swing the legs in
                float k = tr.t / 1.1f;
                float m = ease(k / 0.75f);
                b.pos = lerp(doorStand(c), seatRoot(c), m);
                b.yaw = cy + PI * 0.5f * ease(k / 0.6f);
                b.sit = ease(k / 0.7f);
                b.duck = std::sin(PI * clampf(k / 0.8f, 0.0f, 1.0f)) * 0.9f;
                b.legsIn = ease((k - 0.55f) / 0.45f);
                b.speed = 0;
                if (k >= 1.0f) { tr.phase = 3; tr.t = 0; c->doorTarget = 0; }
            } else {   // pull the door shut, hands to the wheel
                b.pos = seatRoot(c);
                b.yaw = cy + PI * 0.5f;
                if (tr.t > 0.45f) {
                    myCar = c; myCar->occupied = true; chaseCam = vec3();
                    b.seated = true; b.sit = 1; b.duck = 0; b.legsIn = 1;
                    tr = Transit();
                }
            }
        } else {
            if (tr.phase == 0) {   // the door opens
                c->doorTarget = 1;
                handsOnWheel(false);
                b.pos = seatRoot(c);
                b.yaw = cy + PI * 0.5f;
                if (tr.t > 0.5f) { tr.phase = 1; tr.t = 0; b.seated = false; b.sit = 1; }
            } else if (tr.phase == 1) {   // legs out over the sill, duck, stand up beside the car
                float k = tr.t / 1.0f;
                b.legsIn = 1.0f - ease(k / 0.35f);
                float m = ease((k - 0.2f) / 0.8f);
                b.pos = lerp(seatRoot(c), doorStand(c), m);
                b.yaw = cy + PI * 0.5f - PI * 0.5f * ease((k - 0.1f) / 0.6f);
                b.sit = 1.0f - ease((k - 0.25f) / 0.75f);
                b.duck = std::sin(PI * clampf((k - 0.15f) / 0.8f, 0.0f, 1.0f)) * 0.9f;
                b.speed = 0;
                if (k >= 1.0f) { tr.phase = 2; tr.t = 0; }
            } else {   // step back and push the door shut
                vec3 f = c->forward(), left(f.z, 0, -f.x);
                vec3 d = doorStand(c) + left * (0.35f * ease(tr.t / 0.5f));
                b.pos = vec3(d.x, phys.groundHeight(d.x, d.z, d.y + 1.5f), d.z);
                b.yaw = cy;
                b.sit = 0; b.duck = 0; b.legsIn = 1;
                if (tr.t > 0.25f) c->doorTarget = 0;
                if (tr.t > 0.55f) {
                    c->occupied = false;
                    rig.yaw = std::atan2(f.x, f.z);
                    myCar = nullptr;
                    tr = Transit();
                }
            }
        }
        b.update(dt);
    }
    /// pedestrians struck by the player's car are thrown (ragdoll) and the crowd panics
    void runOver() {
        float v = std::fabs(myCar->speed());
        if (v < 3.0f) return;
        vec3 c = myCar->position(), f = myCar->forward();
        for (size_t i = 0; i < crowd.size(); i++) {
            Human* h = crowd.agentHuman(int(i));
            if (!h || h->dead) continue;
            vec3 r = h->pos - c;
            float along = dot(r, f), lat = std::fabs(r.x * f.z - r.z * f.x);
            if (along > -2.4f && along < 2.6f && lat < 1.1f) {
                bool fresh = !h->reeling();
                h->hit(h->pos + vec3(0, 0.9f, 0), (f * v * 75.0f) + vec3(0, v * 30.0f, 0), v > 7.0f);
                crowd.alarm(h->pos, 40.0f);
                if (fresh) life.crime(v > 7.0f ? 4 : 2, h->pos, witnesses(h->pos, 40.0f), topColor(), carId(myCar), {"Hit and run", "دهس وهروب"});
            }
        }
    }

    float frameAvg = 1.0f / 60.0f, resHold = 2.0f;   // dynamic resolution
    void resize(int w, int h) override { R.resize(w, h); }

    bool setShot(const char* name) override {
        std::string s = name;
        vec3 sp = city.spawn;
        shotName = s;
        introOn = false;
        if (s.rfind("intro", 0) == 0 && s.size() == 6) {
            // the opening titles, frozen in the middle of shot N (intro0 .. intro5)
            introStart();
            int n = std::clamp(s[5] - '0', 0, kIntroShots - 1);
            for (int i = 0; i < n; i++) introT += introShots[i].len;
            introT += introShots[n].len * (n == kIntroShots - 1 ? 0.7f : 0.5f);
            introFrozen = true;
            return true;
        }
        shotFrame = 0;
        freeCam = true;
        useScripted = false;
        tod.speed = 0.0f;           // test shots are rendered at a fixed time of day
        tod.hour = 8.4f;
        weather = Weather();
        weather.set(Weather::Clear, true);
        player.body.setMood(Mood::Neutral);
        player.body.gazeAt(nullptr);
        if (s == "happy" || s == "angry" || s == "afraid" || s == "sad") {
            player.body.setMood(s == "happy" ? Mood::Happy : s == "angry" ? Mood::Angry : s == "afraid" ? Mood::Afraid : Mood::Sad);
            s = "portrait";
        }
        if (s == "player") { freeCam = false; useScripted = true; scripted = Input(); scripted.move = {0.0f, 1.0f}; return true; }
        if (s == "ethanface" || s == "sofiaface" || s == "ethanside" || s == "sofiaside" || s == "sofiaback") {
            // portrait close-ups of one hero (front, three-quarter side, back of the head)
            lineup.clear();
            int who = s[0] == 's' ? 1 : 0;
            vec3 base(-101.5f, 0.17f, -330.0f);
            lineup.emplace_back(new Human());
            lineup.back()->setLook(Look::hero(who), true);
            lineup.back()->pos = base;
            lineup.back()->yaw = PI * 0.5f;
            tod.hour = 10.5f;
            float hh = Look::hero(who).height * 0.93f;
            vec3 dir = s.find("side") != std::string::npos ? normalize(vec3(1, 0, 0.9f)) : (s == "sofiaback" ? normalize(vec3(-1, 0, 0.6f)) : vec3(1, 0, 0));
            cam.pos = base + dir * 0.62f + vec3(0, hh + 0.02f, 0);
            cam.target = base + vec3(0, hh - 0.01f, 0);
            cam.fov = 0.6f;
            return true;
        }
        if (s == "highway" || s == "highwaynight" || s == "highwaycar") {
            // on the interstate between the cities: looking north toward the New York skyline
            const CityRoad* hw = nullptr;
            for (auto& r : city.roads) if (r.highway) hw = &r;
            if (!hw) return false;
            vec2 p = hw->pts[s == "highwaycar" ? 12 : 10], q = hw->pts[s == "highwaycar" ? 13 : 12];
            vec2 d = normalize(q - p), side(-d.y, d.x);
            if (s == "highwaynight") tod.hour = 21.0f; else tod.hour = 16.5f;
            if (s == "highwaycar") {
                for (auto& v : parked) if (v.get() != myCar) v.reset();
                parked.erase(std::remove(parked.begin(), parked.end(), nullptr), parked.end());
                parked.emplace_back(new Vehicle());
                vec2 cp = p + d * 20.0f + side * 6.0f;
                parked.back()->create(phys, CarType::Sedan, vec3(cp.x, 0, cp.y), std::atan2(d.x, d.y) - PI * 0.5f, vec3(0.06f, 0.12f, 0.35f), true, "sedan_black");
                vec2 c = cp - d * 9.0f + side * 2.5f;
                cam.pos = vec3(c.x, 2.4f, c.y); cam.target = vec3(cp.x + d.x * 40.0f, 1.5f, cp.y + d.y * 40.0f); cam.fov = 0.9f;
            } else {
                vec2 c = p + side * 4.0f;
                cam.pos = vec3(c.x, 3.0f, c.y); cam.target = vec3(c.x + d.x * 100.0f, 8.0f, c.y + d.y * 100.0f); cam.fov = 0.95f;
            }
            freeCam = true;
            return true;
        }
        if (s == "liberty" || s == "libertynight" || s == "libertyclose" || s == "libertyface" || s == "libertyrobe" || s == "libertyfig") {
            // the statue across the water, from the Manhattan shore (or close from the island)
            vec2 L = city.libertyAt;
            tod.hour = s == "libertynight" ? 21.0f : 17.2f;
            if (s == "libertyface") { tod.hour = 15.5f; cam.pos = vec3(L.x + 7.0f, 64.5f, L.y + 15.0f); cam.target = vec3(L.x, 64.0f, L.y + 0.4f); cam.fov = 0.6f; freeCam = true; return true; }
            if (s == "libertyfig") { tod.hour = 16.0f; cam.pos = vec3(L.x + 22.0f, 42.0f, L.y + 58.0f); cam.target = vec3(L.x, 56.0f, L.y); cam.fov = 0.85f; freeCam = true; return true; }
            if (s == "libertyrobe") { tod.hour = 15.5f; cam.pos = vec3(L.x + 14.0f, 40.0f, L.y + 26.0f); cam.target = vec3(L.x, 48.0f, L.y); cam.fov = 0.9f; freeCam = true; return true; }
            if (s == "libertyclose") { cam.pos = vec3(L.x + 30.0f, 4.0f, L.y + 75.0f); cam.target = vec3(L.x, 52.0f, L.y); cam.fov = 1.0f; }
            else { cam.pos = vec3(L.x + 330.0f, 6.0f, L.y + 160.0f); cam.target = vec3(L.x, 40.0f, L.y); cam.fov = 0.6f; }
            freeCam = true;
            return true;
        }
        if (s == "herowalk") { freeCam = true; return true; }
        if (s == "swim" || s == "swimidle") {
            // the hero swims out from South Beach (breaststroke), or treads water
            if (myBoat) toggleCar();
            player.body.pos = vec3(250.0f, -1.4f, -330.0f);
            player.body.yaw = PI * 0.5f;
            rig.yaw = PI * 0.5f;
            tod.hour = 11.0f;
            freeCam = s == "swimidle";
            useScripted = true;
            scripted = Input();
            if (s == "swim") scripted.move = {0.0f, 1.0f};
            else { cam.pos = vec3(254.0f, 0.6f, -327.5f); cam.target = vec3(250.0f, 0.3f, -330.0f); cam.fov = 0.8f; }
            return true;
        }
        if (s == "boat" || s == "jetski" || s == "boatside" || s == "jetskiside") {
            // drive a moored boat / jet ski out to sea (chase camera), or a side view of it under way
            bool js = s.rfind("jetski", 0) == 0;
            Boat* b = nullptr;
            for (auto& x : boats) if ((x->type == BoatType::JetSki) == js && !x->occupied) { b = x.get(); break; }
            if (!b) return false;
            if (myBoat) toggleCar();
            player.body.pos = b->position() - vec3(3.0f, 0, 0);
            toggleCar();
            if (myBoat != b) { myBoat = b; b->occupied = true; player.body.seated = true; }
            tod.hour = 15.5f;
            useScripted = true;
            scripted = Input();
            scripted.move = {0.25f, 1.0f};
            freeCam = s.find("side") != std::string::npos;
            return true;
        }
        if (s == "aerial" || s == "aerialnight" || s == "riverwalk") {
            // over the spawn city: high and looking across it (riverwalk: low on the New River)
            vec3 P = player.position();
            tod.hour = s == "aerialnight" ? 21.5f : 17.0f;
            if (s == "riverwalk") { vec2 R = city.libertyAt; tod.hour = 17.5f; cam.pos = vec3(R.x - 60.0f, 4.0f, R.y + 8.0f); cam.target = vec3(R.x + 60.0f, 6.0f, R.y - 10.0f); cam.fov = 0.95f; }
            else { cam.pos = P + vec3(-260.0f, 190.0f, 320.0f); cam.target = P + vec3(0, 20.0f, -60.0f); cam.fov = 0.9f; }
            return true;
        }
        if (s == "streetview") {   // eye level at the spawn, looking up the street
            vec3 P = player.position();
            tod.hour = 16.0f;
            cam.pos = P + vec3(4.0f, 1.7f, 6.0f); cam.target = P + vec3(-10.0f, 3.0f, -60.0f); cam.fov = 1.0f;
            return true;
        }
        if (s == "harbor") {
            // New York harbour: boats on the water, the statue, the Manhattan shore
            vec2 L = city.libertyAt;
            tod.hour = 16.8f;
            (void)L; cam.pos = vec3(city.libertyAt.x + 30.0f, 6.0f, city.libertyAt.y + 40.0f); cam.target = vec3(city.libertyAt.x, 0.5f, city.libertyAt.y); cam.fov = 0.9f;
            return true;
        }
        if (s == "touch") {
            // iPhone controls: thumb on the joystick pushing forward-right, a finger on the fire button
            useScripted = true;
            scripted = Input();
            scripted.touchControls = true;
            layoutTouch();
            float H = float(R.height()), u = H / 720.0f;
            joyId = 1; joyOrigin = vec2(330 * u, H - 150 * u);
            knownIds = {1, 2};
            scripted.touchCount = 2;
            scripted.touches[0] = {1, joyOrigin + vec2(40 * u, -55 * u)};
            scripted.touches[1] = {2, btns[B_FIRE].c};
            tod.hour = 17.0f;
            return true;
        }
        if (s == "glasscrack" || s == "glassshatter") {
            // window damage: a hard knock crazes the glass, a crash shatters it onto the road (the nose is crumpled too)
            if (myBoat) toggleCar(true);
            myCar = nullptr;
            for (auto& v : parked) v.reset();
            parked.clear();
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, vec3(-104.0f, 0, -330.0f), PI * 0.5f, lin(vec3(0.85f, 0.85f, 0.86f)), true, "suv_white");
            Vehicle* c = parked.back().get();
            tod.hour = 16.0f;
            useScripted = true;
            scripted = Input();
            float L = c->carModel()->length;
            c->smash(9.0f, vec3(L * 0.5f, 0.7f, 0.2f), vec3(-1, 0, 0));
            if (s == "glassshatter") { c->smash(12.0f, vec3(L * 0.45f, 0.8f, -0.4f), vec3(-1, -0.2f, 0.3f)); c->smash(14.0f, vec3(L * 0.5f, 0.6f, 0.4f), vec3(-1, 0, -0.2f)); }
            freeCam = true;
            vec3 f = c->forward(), left(f.z, 0, -f.x), at = c->position();
            cam.pos = at + f * 4.6f + left * 2.2f + vec3(0, 1.7f, 0);
            cam.target = at + f * 0.6f + vec3(0, 0.8f, 0);
            cam.fov = 0.85f;
            return true;
        }
        if (s == "enterdoor" || s == "entersit" || s == "exitout" || s == "doorshut") {
            // getting in / out: a frame from the middle of each stage (the shot is taken after `warm` frames, 1.33 s)
            if (myBoat) toggleCar(true);
            myCar = nullptr;
            for (auto& v : parked) v.reset();
            parked.clear();
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, vec3(-104.0f, 0, -330.0f), PI * 0.5f, lin(vec3(0.62f, 0.05f, 0.06f)), true, "sedan_90s");
            Vehicle* c = parked.back().get();
            tod.hour = 15.0f;
            useScripted = true;
            scripted = Input();
            tr = Transit();
            tr.car = c;
            c->occupied = true;
            float cy = c->yaw();
            const float W = 40.0f / 30.0f;
            if (s == "enterdoor") { tr.entering = true; tr.phase = 1; tr.t = 0.42f - W; tr.from = doorStand(c); tr.yaw0 = cy - 0.6f; c->doorTarget = 1; player.body.pos = tr.from; }
            else if (s == "entersit") { tr.entering = true; tr.phase = 2; tr.t = 0.55f - W; c->doorOpen = c->doorTarget = 1; player.body.pos = doorStand(c); }
            else if (s == "exitout") { tr.entering = false; tr.phase = 1; tr.t = 0.5f - W; c->doorOpen = c->doorTarget = 1; player.body.pos = seatRoot(c); player.body.sit = 1; }
            else { tr = Transit(); myCar = c; player.body.seated = true; player.body.pos = seatRoot(c); }
            freeCam = true;
            vec3 f = c->forward(), left(f.z, 0, -f.x), at = c->position();
            cam.pos = at + left * 4.2f + f * 2.6f + vec3(0, 1.6f, 0);
            cam.target = at + f * 0.2f + left * 0.6f + vec3(0, 0.75f, 0);
            cam.fov = 0.9f;
            return true;
        }
        if (s == "cockpit" || s == "interior" || s == "interiorside" || s == "hands") {
            // the cabin: driver's view, a look in through the open side, a three-quarter view through the glass
            if (myBoat) toggleCar();
            myCar = nullptr;
            for (auto& v : parked) v.reset();
            parked.clear();
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, vec3(-104.0f, 0, -330.0f), PI * 0.5f, lin(vec3(0.93f, 0.93f, 0.91f)), true, getenv("NL_CAR") ? getenv("NL_CAR") : (s == "cockpit" ? "sports_red" : "sedan_90s"));
            myCar = parked.back().get();
            myCar->occupied = true;
            tod.hour = 13.0f;
            useScripted = true;
            scripted = Input();
            vec3 c = myCar->position();
            if (s == "hands") {
                // a close look at the grip from the passenger side
                myCar->cockpit = true; freeCam = true;
                if (getenv("NL_STEER")) scripted.move.x = float(atof(getenv("NL_STEER")));
                const CarModel* cm = myCar->carModel();
                vec3 wc = myCar->localToWorld(cm->interior.wheelCentre);
                vec3 lf(myCar->forward().z, 0, -myCar->forward().x);
                float sideK = getenv("NL_SIDE") ? float(atof(getenv("NL_SIDE"))) : 1.0f;
                cam.pos = wc + lf * (0.55f * sideK) - myCar->forward() * 0.35f + vec3(0, 0.22f, 0);
                cam.target = wc + vec3(0, -0.02f, 0);
                cam.fov = 0.9f;
            } else if (s == "cockpit") { myCar->cockpit = true; freeCam = false; if (getenv("NL_STEER")) scripted.move.x = float(atof(getenv("NL_STEER"))); if (getenv("NL_THROTTLE")) scripted.move.y = float(atof(getenv("NL_THROTTLE"))); }
            else if (s == "interior") { myCar->cockpit = true; freeCam = true; vec3 e = myCar->eyeWorld(); vec3 lf(myCar->forward().z, 0, -myCar->forward().x); cam.pos = e + vec3(0, 0.08f, 0) - myCar->forward() * 0.45f - lf * 0.45f; cam.target = e + myCar->forward() * 1.0f - vec3(0, 0.3f, 0) - lf * 0.2f; cam.fov = 1.25f; }
            else { freeCam = true; myCar->setTint(0); cam.pos = c + vec3(2.4f, 1.9f, -2.6f); cam.target = c + vec3(0, 0.9f, 0.1f); cam.fov = 0.85f; }
            return true;
        }
        if (s == "workshop" || s == "glass" || s == "carreflect") {
            // the workshop menu over a car being resprayed; or a close look through the windows / at the reflections
            if (myBoat) toggleCar();
            myCar = nullptr;
            for (auto& v : parked) v.reset();
            parked.clear();
            parked.emplace_back(new Vehicle());
            vec3 at = s == "workshop" ? shop.pos : vec3(-104.0f, 0, -330.0f);
            parked.back()->create(phys, CarType::Sedan, at, PI * 0.5f, lin(vec3(0.66f, 0.67f, 0.69f)), true, "sedan_black");
            myCar = parked.back().get();
            myCar->occupied = true;
            tod.hour = s == "carreflect" ? 17.4f : 14.5f;
            freeCam = true;
            useScripted = true;
            scripted = Input();
            vec3 c = myCar->position();
            if (s == "workshop") {
                shopOpen();
                shop.color = 5; shop.finish = 1; shop.tint = 2;
                shopPreview();
                cam.pos = c + vec3(5.5f, 1.6f, -4.5f); cam.target = c + vec3(0, 0.7f, 0); cam.fov = 0.8f;
            } else if (s == "glass") {
                myCar->setTint(0);
                cam.pos = c + vec3(3.4f, 1.35f, -1.0f); cam.target = c + vec3(0, 1.0f, 0.2f); cam.fov = 0.75f;
            } else {
                myCar->respray(lin(vec3(0.03f, 0.03f, 0.035f)), 0);
                cam.pos = c + vec3(4.0f, 1.0f, -5.0f); cam.target = c + vec3(0, 0.7f, 0); cam.fov = 0.75f;
            }
            return true;
        }
        if (s == "carflood") {
            // drive off the beach into the Atlantic: the car floods and sinks
            if (myBoat) toggleCar();
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, vec3(226.0f, 0, -320.0f), 0.0f, lin(vec3(0.66f, 0.67f, 0.69f)), true);
            myCar = parked.back().get();
            myCar->occupied = true;
            freeCam = true;
            useScripted = true;
            scripted = Input();
            scripted.move = {0.0f, 1.0f};
            cam.pos = vec3(240.0f, 3.0f, -300.0f); cam.target = vec3(245.0f, 0.0f, -320.0f); cam.fov = 0.9f;
            tod.hour = 12.0f;
            return true;
        }
        if (s == "hud" || s == "hudcar") {
            // HUD check: wanted stars, money, notifications in Arabic and English, car speedometer
            wanted = 3;
            money = 48250;
            notices.clear();
            notify("Wanted: police are looking for a red sports car", 30.0f);
            if (s == "hudcar") s = "drive"; else { cam.pos = vec3(-110, 1.7f, -300); cam.target = vec3(-110, 5.0f, -420); cam.fov = 0.95f; return true; }
        }
        if (s == "heroes" || s == "heroesface") {
            // Ethan and Sofia side by side, sunlit
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            for (int i = 0; i < 2; i++) {
                lineup.emplace_back(new Human());
                lineup.back()->setLook(Look::hero(i), true);
                lineup.back()->pos = base + vec3(0, 0, (i - 0.5f) * 0.9f);
                lineup.back()->yaw = PI * 0.5f;
            }
            tod.hour = 11.0f;
            bool face = s == "heroesface";
            cam.pos = base + vec3(face ? 1.6f : 3.6f, face ? 1.62f : 1.2f, 0);
            cam.target = base + vec3(0, face ? 1.58f : 0.95f, 0);
            cam.fov = face ? 0.75f : 0.8f;
            // NL_CAM: camera position and target relative to the pair, for close looks at one hero
            if (const char* e = getenv("NL_CAM")) {
                float v[6];
                if (std::sscanf(e, "%f,%f,%f,%f,%f,%f", v, v + 1, v + 2, v + 3, v + 4, v + 5) == 6) {
                    cam.pos = base + vec3(v[0], v[1], v[2]); cam.target = base + vec3(v[3], v[4], v[5]); cam.fov = 0.7f;
                }
            }
            return true;
        }
        if (s == "rigs" || s == "rigsface") {
            // the rigged characters: Ethan in the suit standing and walking, police officers standing and running
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            const char* rigs[4] = {"characters/ethan_suit.glb", "characters/ethan_suit.glb", "characters/police_officer.glb", "characters/police_officer.glb"};
            float speeds[4] = {0.0f, 1.4f, 0.0f, 3.6f};
            for (int i = 0; i < 4; i++) {
                Look lk = Look::hero(0);
                lk.rig = rigs[i];
                if (i >= 2) lk.height = 1.86f;
                lineup.emplace_back(new Human());
                lineup.back()->setLook(lk, false);
                lineup.back()->pos = base + vec3(0, 0, (i - 1.5f) * 1.1f);
                lineup.back()->yaw = i == 1 || i == 3 ? 0.0f : PI * 0.5f;
                lineup.back()->speed = speeds[i];
            }
            tod.hour = 10.5f;
            if (s == "rigsface") { cam.pos = base + vec3(1.2f, 1.75f, -0.55f); cam.target = base + vec3(0, 1.62f, -1.65f); cam.fov = 0.55f; }
            else { cam.pos = base + vec3(5.2f, 1.5f, 0); cam.target = base + vec3(0, 0.95f, 0); cam.fov = 0.8f; }
            return true;
        }
        if (s == "relic" || s == "relicfar") {
            // a hidden relic up close, or from the nearest walkway (how hard it is to spot)
            if (relicPos.empty()) return false;
            vec3 rp = relicPos[3 % relicPos.size()];
            tod.hour = 16.5f;
            if (s == "relic") { cam.pos = rp + vec3(1.1f, 0.9f, 0.9f); cam.target = rp + vec3(0, 0.2f, 0); cam.fov = 0.8f; }
            else {
                int nn = nav.nearest(vec2(rp.x, rp.z), 80.0f);
                vec2 w = nn >= 0 ? nav.node(nn).p : vec2(rp.x + 15.0f, rp.z);
                cam.pos = vec3(w.x, rp.y + 1.65f, w.y); cam.target = rp + vec3(0, 0.3f, 0); cam.fov = 0.9f;
            }
            return true;
        }
        if (s == "sitpose") {
            // the car-seat pose of the rigged heroes, side on, in the open (hips at seat height above the ground)
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            for (int i = 0; i < 2; i++) {
                lineup.emplace_back(new Human());
                lineup.back()->setLook(heroLook(i), false);
                lineup.back()->seated = true;
                lineup.back()->pos = base + vec3(0, -0.25f, (i - 0.5f) * 1.4f);
                lineup.back()->yaw = 0;
            }
            tod.hour = 11.0f;
            cam.pos = base + vec3(3.6f, 1.0f, 0); cam.target = base + vec3(0, 0.7f, 0); cam.fov = 0.8f;
            return true;
        }
        if (s == "haircuts" || s == "haircuts_e" || s == "haircuts_s") {
            // every haircut from the barber: Ethan's in the back row, Sofia's in front (_e / _s: one hero, close up)
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            int only = s == "haircuts_e" ? 0 : s == "haircuts_s" ? 1 : -1;
            for (int h = 0; h < 2; h++) {
                if (only >= 0 && h != only) continue;
                int n = h == 0 ? kEthanHairCount : kSofiaHairCount;
                for (int i = 0; i < n; i++) {
                    Look lk = Look::hero(h);
                    if (i > 0) lk.hairRig = std::string("characters/hair/") + (h == 0 ? "ethan_h" : "sofia_h") + std::to_string(i) + ".glb";
                    lineup.emplace_back(new Human());
                    lineup.back()->setLook(lk, false);
                    lineup.back()->pos = base + vec3(h == 0 ? -0.9f : 0.0f, 0, (i - (n - 1) * 0.5f) * 0.62f + (h == 0 ? 0.31f : 0.0f));
                    lineup.back()->yaw = PI * 0.5f + (i & 1 ? 0.5f : -0.35f);
                    if (only >= 0) lineup.back()->pos = base + vec3(0, 0, (i - (n - 1) * 0.5f) * 0.5f);
                }
            }
            tod.hour = 10.5f;
            cam.pos = base + vec3(3.4f, 1.75f, 0); cam.target = base + vec3(-0.4f, 1.5f, 0); cam.fov = 0.9f;
            if (only >= 0) { float hy = only == 0 ? 1.85f : 1.6f; cam.pos = base + vec3(2.3f, hy, 0); cam.target = base + vec3(0, hy - 0.05f, 0); cam.fov = 0.95f; }
            return true;
        }
        if (s == "makeup" || s == "makeupfull") {
            // Sofia's make-up looks from the beauty store, side by side
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            bool full = s == "makeupfull";
            for (int i = 0; i < kMakeupCount; i++) {
                Look lk = Look::hero(1);
                lk.rig = "characters/heroine.glb";   // the old per-make-up models were replaced by the CC-BY heroine
                lineup.emplace_back(new Human());
                lineup.back()->setLook(lk, false);
                lineup.back()->pos = base + vec3(0, 0, (i - 2.5f) * (full ? 0.9f : 0.42f));
                lineup.back()->yaw = PI * 0.5f;
            }
            tod.hour = 10.5f;
            if (full) { cam.pos = base + vec3(5.0f, 1.3f, 0); cam.target = base + vec3(0, 0.95f, 0); cam.fov = 0.8f; }
            else { cam.pos = base + vec3(1.7f, 1.58f, 0); cam.target = base + vec3(0, 1.55f, 0); cam.fov = 0.95f; }
            return true;
        }
        if (s == "ara" || s == "araclose" || s == "ara2" || s == "ara3") {
            // generated people (characters/ara/cNN.glb): each a different person, standing in a row
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            int first = s == "ara2" ? 11 : s == "ara3" ? 19 : 1, n = 0;
            for (int i = first; i < first + 12; i++) {
                char path[64]; std::snprintf(path, sizeof(path), "characters/ara/p%02d.glb", i);
                RigModel* rm = RigModel::get(path);
                if (!rm) continue;
                Look lk = Look::hero(0);
                lk.rig = path;
                lk.height = rm->naturalHeight();
                lineup.emplace_back(new Human());
                lineup.back()->setLook(lk, false);
                lineup.back()->pos = base + vec3(0, 0, (n - 5.5f) * 0.95f);
                lineup.back()->yaw = PI * 0.5f;
                n++;
            }
            tod.hour = 11.0f;
            if (s == "araclose") { cam.pos = base + vec3(2.6f, 1.5f, -2.4f); cam.target = base + vec3(0, 1.35f, -2.4f); cam.fov = 0.8f; }
            else { cam.pos = base + vec3(9.5f, 1.3f, 0); cam.target = base + vec3(0, 0.95f, 0); cam.fov = 0.85f; }
            return true;
        }
        if (s == "crashscene" || s == "crashafter") {
            // a T-bone at ~80 km/h: the player's car into the side of a stopped car; the frame is taken just after
            // the hit (crashscene) or once everything has come to rest (crashafter, with a longer warm-up)
            if (myBoat) toggleCar(true);
            myCar = nullptr;
            for (auto& v : parked) v.reset();
            parked.clear();
            puffs.clear();
            vec3 hitAt(-104.0f, 0, -330.0f);
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, hitAt, 0.0f, lin(vec3(0.85f, 0.85f, 0.86f)), true, "sedan_black");
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, hitAt + vec3(0, 0, 9.0f), PI * 0.5f, lin(vec3(0.62f, 0.05f, 0.06f)), true, "sedan_90s");
            myCar = parked.back().get();
            myCar->occupied = true;
            myCar->launch(myCar->forward() * 22.0f);
            useScripted = true;
            scripted = Input();
            scripted.move = {0.0f, 1.0f};
            freeCam = true;
            tod.hour = 17.2f;
            cam.pos = hitAt + vec3(-5.2f, 1.45f, 5.6f);
            cam.target = hitAt + vec3(0.3f, 0.75f, 1.6f);
            cam.fov = 0.95f;
            return true;
        }
        if (s == "mirrorswipe") {
            // two cars brush flanks head-on in opposite lanes: the mirrors snap off and tumble on the road
            if (myBoat) toggleCar(true);
            myCar = nullptr;
            for (auto& v : parked) v.reset();
            parked.clear();
            puffs.clear();
            vec3 at(-104.0f, 0, -330.0f);
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, at, PI, lin(vec3(0.85f, 0.85f, 0.86f)), true, "sedan_black");
            vec3 f0 = parked.back()->forward(), side0(-f0.z, 0, f0.x);
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, at + f0 * 16.0f + side0 * 1.82f, 0.0f, lin(vec3(0.62f, 0.05f, 0.06f)), true, "sedan_90s");
            myCar = parked.back().get();
            myCar->occupied = true;
            myCar->launch(myCar->forward() * 14.0f);
            useScripted = true;
            scripted = Input();
            scripted.move = {0.0f, 0.4f};
            freeCam = true;
            tod.hour = 16.8f;
            cam.pos = at + f0 * -3.5f + side0 * 5.0f + vec3(0, 2.2f, 0);
            cam.target = at + f0 * 1.0f + side0 * 0.9f + vec3(0, 0.4f, 0);
            cam.fov = 1.05f;
            return true;
        }
        if (s == "carcrash" || s == "carboom") {
            // crash effects: a smoking car, one on fire, sparks off a hit; or a burning car going up
            if (myBoat) toggleCar(true);
            myCar = nullptr;
            for (auto& v : parked) v.reset();
            parked.clear();
            puffs.clear();
            const char* ids[3] = {"sedan_90s", "suv_white", "sedan_black"};
            for (int i = 0; i < 3; i++) {
                parked.emplace_back(new Vehicle());
                parked.back()->create(phys, CarType::Sedan, vec3(-104.0f, 0, -336.0f + i * 6.5f), PI * 0.5f, lin(vec3(0.5f, 0.52f, 0.55f)), true, ids[i]);
            }
            parked[0]->health = 30.0f;
            parked[1]->health = 0.0f;
            parked[1]->fireT = s == "carboom" ? 8.6f : 1.0f;
            parked[2]->smash(10.0f, vec3(2.2f, 0.6f, 0.3f), vec3(-1, 0, 0));
            tod.hour = s == "carboom" ? 20.5f : 17.5f;
            vec3 at = parked[1]->position();
            cam.pos = at + vec3(12.0f, 3.0f, 3.0f);
            cam.target = at + vec3(0, 0.9f, 0);
            cam.fov = 0.85f;
            return true;
        }
        if (s == "ethanfits") {
            // Ethan's wardrobe: the suit and the casual sets side by side
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            for (int i = 0; i < kOutfitCount; i++) {
                Look lk = Look::hero(0);
                if (i > 0) lk.rig = "characters/ethan_c" + std::to_string(i) + ".glb";
                lineup.emplace_back(new Human());
                lineup.back()->setLook(lk, false);
                lineup.back()->pos = base + vec3(0, 0, (i - (kOutfitCount - 1) * 0.5f) * 1.1f);
                lineup.back()->yaw = PI * 0.5f;
            }
            tod.hour = 11.0f;
            cam.pos = base + vec3(8.0f, 1.3f, 0); cam.target = base + vec3(0, 0.95f, 0); cam.fov = 0.85f;
            return true;
        }
        if (s == "fashion" || s == "fashionclose" || s == "suits") {
            // the new clothes: prints, colour-block sleeves, trousers, hats and jewellery; or Ethan's suit re-dyed
            Rng rr(57);
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            int n = s == "suits" ? 4 : 8;
            for (int i = 0; i < n; i++) {
                Look lk = Look::random(rr, i % 2 == 1, Outfit::Street);
                lk.rig.clear();
                lk.height = lk.female ? 1.66f : 1.79f;
                lk.heavy = lk.thin = 0; lk.muscle = 0.2f;
                lk.bag = 0; lk.glasses = false;
                static const int pats[8] = {9, 6, 7, 8, 0, 10, 1, 3};
                static const int hatsI[8] = {3, 4, 0, 0, 4, 3, 1, 0};
                lk.pattern = pats[i % 8]; lk.hat = hatsI[i % 8];
                lk.shortSleeves = i % 3 != 2; lk.shorts = false;
                lk.chain = i == 0 || i == 4; lk.watch = i % 2 == 0; lk.earrings = lk.female;
                lk.sleeves2 = i == 4; lk.patternB = i == 2 ? 5 : i == 6 ? 7 : 0;
                if (i == 2) { lk.bottom = vec3(0.34f, 0.36f, 0.26f); lk.bottom2 = vec3(0.2f, 0.21f, 0.15f); }
                if (i == 6) { lk.bottom = vec3(0.45f, 0.1f, 0.12f); lk.bottom2 = vec3(0.08f); }
                if (i == 4) { lk.top = vec3(0.92f); lk.top2 = vec3(0.1f, 0.15f, 0.35f); }
                if (s == "suits") {
                    static const vec3 cols[4] = {{-1, -1, -1}, {0.12f, 0.17f, 0.35f}, {0.85f, 0.85f, 0.86f}, {0.55f, 0.1f, 0.12f}};
                    lk = Look::hero(0);
                    lk.outfitColor = cols[i];
                }
                lineup.emplace_back(new Human());
                lineup.back()->setLook(lk, false);
                lineup.back()->pos = base + vec3(0, 0, (i - (n - 1) * 0.5f) * 1.15f);
                lineup.back()->yaw = PI * 0.5f;
            }
            tod.hour = 11.0f;
            if (s == "fashionclose") { cam.pos = base + vec3(3.2f, 1.45f, -1.7f); cam.target = base + vec3(0, 1.25f, -1.7f); cam.fov = 0.8f; }
            else if (s == "suits") { cam.pos = base + vec3(5.6f, 1.3f, 0); cam.target = base + vec3(0, 0.95f, 0); cam.fov = 0.8f; }
            else { cam.pos = base + vec3(8.5f, 1.3f, 0); cam.target = base + vec3(0, 0.95f, 0); cam.fov = 0.85f; }
            return true;
        }
        if (s == "lineup" || s == "faces" || s == "lineup2") {
            // eight random people side by side (body types, heights), or a close row of faces
            Rng rr(s == "lineup2" ? 991 : 31);
            lineup.clear();
            vec3 base(-101.5f, 0.17f, -330.0f);
            for (int i = 0; i < 8; i++) {
                lineup.emplace_back(new Human());
                Look lk = Look::random(rr, i % 2 == 1, Outfit::Street);
                if (s != "faces") { float hm = lk.female ? 1.64f : 1.77f; lk.height = hm; Look::applyBody(rr, lk, i); lk.height = clampf(lk.height, 1.5f, 2.0f); }
                lineup.back()->setLook(lk, false);
                lineup.back()->pos = base + vec3(0, 0, (i - 3.5f) * (s == "faces" ? 0.7f : 1.15f));
                lineup.back()->yaw = PI * 0.5f;
            }
            tod.hour = 11.0f;
            if (s == "faces") { cam.pos = base + vec3(2.3f, 1.6f, 0); cam.target = base + vec3(0, 1.5f, 0); cam.fov = 1.05f; }
            else { cam.pos = base + vec3(8.5f, 1.3f, 0); cam.target = base + vec3(0, 0.95f, 0); cam.fov = 0.85f; }
            return true;
        }
        if (s == "people" || s == "people2") {
            // street level beside the densest group of passers-by (a check of the crowd as you meet it)
            int best = -1; float bestD = 1e9f;
            for (size_t i = 0; i < crowd.size(); i++) {
                Human* a = crowd.agentHuman(int(i));
                if (!a) continue;
                float near[3] = {1e9f, 1e9f, 1e9f};
                for (size_t j = 0; j < crowd.size(); j++) {
                    Human* b = crowd.agentHuman(int(j));
                    if (!b || j == i) continue;
                    float d = length(b->pos - a->pos);
                    for (int k = 0; k < 3; k++) if (d < near[k]) { for (int m = 2; m > k; m--) near[m] = near[m - 1]; near[k] = d; break; }
                }
                float score = near[0] + near[1] + near[2];
                if (s == "people2") { vec3 d = a->pos - sp; d.y = 0; if (length(d) < 30.0f) continue; }
                if (score < bestD) { bestD = score; best = int(i); }
            }
            if (best < 0) return false;
            vec3 c = crowd.agentHuman(best)->pos;
            freeCam = true;
            cam.pos = c + vec3(4.5f, 1.6f, 3.0f); cam.target = c + vec3(0, 1.1f, 0); cam.fov = 0.95f;
            tod.hour = 11.0f;
            return true;
        }
        if (s == "crowd") { freeCam = false; useScripted = true; scripted = Input(); scripted.move = {0.0f, 0.4f}; return true; }
        if ((s == "parasols" || s == "lifeguard") && !(s == "parasols" ? city.beachSpots : city.towerSpots).empty()) {
            auto& v = s == "parasols" ? city.beachSpots : city.towerSpots;
            auto [p, sea] = v[v.size() / 3];
            vec2 al(sea.y, -sea.x);
            vec2 c = s == "parasols" ? p - sea * 9.0f + al * 6.0f : p - sea * 12.0f + al * 7.0f;
            freeCam = true; cam.pos = vec3(c.x, 1.7f, c.y); cam.target = vec3(p.x + sea.x * 4.0f, 1.2f, p.y + sea.y * 4.0f); cam.fov = 0.9f;
            tod.hour = 15.0f;
            return true;
        }
        if (s == "beachcrowd") { freeCam = true; cam.pos = vec3(95, 1.7f, -330); cam.target = vec3(140, 0.9f, -360); cam.fov = 0.9f; return true; }
        if (s == "panic") { freeCam = false; useScripted = true; scripted = Input(); return true; }
        if (s == "player_turn") { freeCam = false; useScripted = true; scripted = Input(); scripted.move = {0.8f, 0.6f}; scripted.look = {6.0f, 0}; return true; }
        if (s == "portrait" || s == "bodyshot") {
            // close-up in front of the player (realism check of skin, face, clothes)
            vec3 pp = player.position();
            float y = player.body.yaw;
            vec3 f(std::sin(y), 0, std::cos(y)), r(f.z, 0, -f.x);
            bool face = s == "portrait";
            cam.pos = pp + f * (face ? 0.85f : 2.3f) + r * (face ? 0.25f : 0.6f) + vec3(0, face ? 1.62f : 1.15f, 0);
            cam.target = pp + vec3(0, face ? 1.6f : 0.95f, 0);
            cam.fov = face ? 0.55f : 0.75f;
            player.body.gazeAt(&cam.pos);   // eye contact with the camera
            return true;
        }
        if (s == "grass") { cam.pos = sp + vec3(4, 0.9f, 6); cam.target = sp + vec3(16, 0.2f, -4); cam.fov = 0.9f; return true; }
        if ((s == "kit" || s == "kitnight" || s == "kitstreet") && !city.kitFronts.empty()) {
            // a modelled Miami building, from across the street (NL_KIT picks which one)
            size_t k = getenv("NL_KIT") ? size_t(atoi(getenv("NL_KIT"))) % city.kitFronts.size() : 0;
            auto [p, f] = city.kitFronts[k];
            vec2 rt(f.y, -f.x);
            if (s == "kitnight") tod.hour = 21.5f;
            float back = s == "kitstreet" ? 9.0f : 22.0f;
            vec2 e = p + f * back + rt * (s == "kitstreet" ? 14.0f : 4.0f);
            cam.pos = vec3(e.x, 1.8f, e.y);
            cam.target = vec3(p.x, s == "kitstreet" ? 5.0f : 7.0f, p.y);
            cam.fov = 1.0f;
            return true;
        }
        if (s == "edge" || s == "edgeair" || s == "edgewest") {
            // the end of the world: walls at edgeMin/edgeMax, sea beyond
            vec2 lo = city.edgeMin, hi = city.edgeMax;
            float mz = 0.5f * (lo.y + hi.y);
            if (s == "edge") { cam.pos = vec3(hi.x - 40, 6, -300); cam.target = vec3(hi.x + 400, 0, -300); }
            else if (s == "edgewest") { cam.pos = vec3(lo.x + 40, 6, -300); cam.target = vec3(lo.x - 400, 0, -300); }
            else { cam.pos = vec3(hi.x + 300, 700, mz + 900); cam.target = vec3(0.5f * (lo.x + hi.x), 0, mz); }
            cam.fov = 1.0f;
            return true;
        }
        if (s == "facadenight") { tod.hour = 21.5f; cam.pos = vec3(-104, 1.7f, -330); cam.target = vec3(-130, 3.0f, -338); cam.fov = 0.9f; return true; }
        if (s == "noon" || s == "dusk" || s == "night") {
            tod.hour = s == "noon" ? 12.5f : (s == "dusk" ? 18.15f : 21.5f);
            cam.pos = vec3(-110, 1.7f, -300); cam.target = vec3(-110, 5.0f, -420); cam.fov = 0.95f;
            return true;
        }
        if (s == "rain" || s == "storm") {
            tod.hour = s == "rain" ? 15.0f : 17.0f;
            weather.set(s == "rain" ? Weather::Rain : Weather::Storm, true);
            cam.pos = vec3(-110, 1.7f, -300); cam.target = vec3(-110, 4.0f, -420); cam.fov = 0.95f;
            return true;
        }
        if (s == "rainpark") {
            tod.hour = 15.0f;
            weather.set(Weather::Rain, true);
            cam.pos = sp + vec3(4, 0.9f, 6); cam.target = sp + vec3(16, 0.2f, -4); cam.fov = 0.9f;
            return true;
        }
        if (s == "drive" || s == "drivecam") {
            // the player takes a car on the avenue and drives north
            if (!myCar) {
                parked.emplace_back(new Vehicle());
                parked.back()->create(phys, CarType::Sports, vec3(-106.5f, 0, -300), PI * 0.5f, vec3(0.6f, 0.03f, 0.03f), true);
                myCar = parked.back().get();
                myCar->occupied = true;
            }
            freeCam = false;
            useScripted = true;
            scripted = Input();
            scripted.move = {0.0f, 1.0f};
            chaseCam = vec3();
            return true;
        }
        if (s.rfind("car_", 0) == 0 || s == "cars" || s == "carnight") {
            // close look at the real models: one car (car_<id>) or a kerb line-up, sunlit or at night with lamps on
            static const char* lineup[] = {"sf_gourami", "sf_esedan", "sf_smallsuv", "sf_sedan", "sf_pickup"};
            bool one = s.rfind("car_", 0) == 0;
            myCar = nullptr;   // the line-up takes the kerb (a car left there would end up underneath)
            for (auto& v : parked) v.reset();
            parked.erase(std::remove(parked.begin(), parked.end(), nullptr), parked.end());
            traffic.clearKerbNear(vec3(-102.0f, 0, -325.0f), 25.0f);   // no kerb-parked car between the camera and the model
            // and no traffic: a passing car would knock the model out of the picture; the rest stand still
            for (int k; (k = traffic.nearestCar(vec3(-104.0f, 0, -330.0f), 60.0f)) >= 0;) traffic.take(k);
            shotFreezeTraffic = true;
            shotLamps = true;
            int n = one ? 1 : 5;
            bool night = s == "carnight" || getenv("NL_NIGHT");
            tod.hour = night ? 21.3f : 15.6f;
            for (int i = 0; i < n; i++) {
                parked.emplace_back(new Vehicle());
                static const vec3 cols[] = {{0.93f, 0.93f, 0.91f}, {0.58f, 0.05f, 0.05f}, {0.66f, 0.67f, 0.69f}, {0.09f, 0.16f, 0.33f}, {0.03f, 0.03f, 0.035f}};
                vec3 col = cols[i];
                if (one) {   // a close-up: a real factory colour chosen by the model's name (deep metallics, pearl white, silver)
                    static const vec3 factory[] = {{0.05f, 0.09f, 0.22f}, {0.42f, 0.03f, 0.04f}, {0.62f, 0.63f, 0.65f}, {0.02f, 0.02f, 0.025f},
                                                   {0.88f, 0.88f, 0.86f}, {0.16f, 0.17f, 0.18f}, {0.08f, 0.2f, 0.14f}, {0.35f, 0.3f, 0.24f}};
                    uint32_t h = 2166136261u;
                    for (const char* c = s.c_str() + 4; *c; c++) h = (h ^ uint8_t(*c)) * 16777619u;
                    col = factory[h % 8];
                }
                CarType ct = CarType::Sedan;
                if (one && s.compare(4, 4, "taxi") == 0) ct = CarType::Taxi;
                if (one && s.compare(4, 6, "police") == 0) ct = CarType::Police;
                parked.back()->create(phys, ct, vec3(-104.0f, 0, -330 + i * 6.5f), PI * 0.5f, lin(col), !getenv("NL_KINE"), one ? s.c_str() + 4 : lineup[i]);
                parked.back()->lightsOn = night || one;   // single-car photos: headlights and tail lights on
            }
            if (one) {
                cam.target = vec3(-104.0f, 0.7f, -330.3f);
                // big vehicles (ambulance, police SUV) need the camera further back to fit in the picture
                bool big = s.find("ambulance") != std::string::npos || s.find("police_suv") != std::string::npos;
                cam.pos = cam.target + vec3(4.8f, 0.55f, -4.7f) * (big ? 1.45f : 1.0f);
                cam.fov = 0.7f;
            }
            if (getenv("NL_LIDS") && one) {   // test: bonnet and boot up, a quarter view from the front corner
                auto& c = parked.back();
                if (getenv("NL_PUNCH")) {   // test: three hard punches, at the door, the wing and the side window
                    vec3 f = c->localToWorld(vec3(0, 0, 0)) - c->localToWorld(vec3(0, 0, 1));
                    vec3 side = normalize(f);
                    for (vec3 lp : {vec3(0.3f, 0.75f, 0), vec3(1.3f, 0.7f, 0), vec3(-0.2f, 1.2f, 0)}) {
                        vec3 at = c->localToWorld(lp) - side * 1.5f;
                        c->punch(at, side, 1.0f); c->punch(at, side, 1.0f);
                    }
                }
                c->hoodOpen = c->hoodTarget = 1; c->bootOpen = c->bootTarget = std::atoi(getenv("NL_LIDS")) > 1 ? 1.0f : 0.0f;
                if (getenv("NL_ENGSTAGE")) c->setEngineStage(std::atoi(getenv("NL_ENGSTAGE")));
                if (getenv("NL_ENGCAM")) { cam.pos = vec3(-103.0f, 1.75f, -334.2f); cam.target = vec3(-104.0f, 0.55f, -331.9f); cam.fov = 0.62f; }
                if (const char* e = getenv("NL_CAM")) std::sscanf(e, "%f,%f,%f,%f,%f,%f", &cam.pos.x, &cam.pos.y, &cam.pos.z, &cam.target.x, &cam.target.y, &cam.target.z);
                else if (getenv("NL_EXHCAM")) { cam.pos = vec3(-105.3f, 0.5f, -325.9f); cam.target = vec3(-104.0f, 0.3f, -328.2f); cam.fov = 0.6f; }
                else { cam.pos = getenv("NL_LIDBACK") ? vec3(-99.0f, 2.3f, -325.2f) : vec3(-99.0f, 2.3f, -335.4f); cam.target = vec3(-104.0f, 0.6f, -330.3f); cam.fov = 0.7f; }
            }
            else if (getenv("NL_WHEELCAM")) { cam.pos = vec3(-109.5f, 0.2f, -328.4f); cam.target = vec3(-104.0f, 0.2f, -328.4f); cam.fov = 0.45f; }   // wheel at ground level
            else if (!one) { cam.pos = vec3(-97.0f, 1.6f, -337.0f); cam.target = vec3(-104.0f, 0.8f, -318.0f); cam.fov = 0.85f; }
            return true;
        }
        if (s == "settings" || s == "settings_ar") {
            if (s == "settings_ar") language() = Lang::AR;
            settingsOpen = true; settingsSel = 1;
            cam.pos = sp + vec3(-14, 1.7f, 18); cam.target = sp + vec3(-6, 3.0f, -30); cam.fov = 0.95f;
            return true;
        }
        if (s == "phone" || s == "phonetalk" || s == "phonestatus" || s == "phonear" || s == "phoneset") {
            if (s == "phonear" || s == "phoneset") language() = Lang::AR;
            phoneOpen = true;
            phoneApp = s == "phonetalk" ? 2 : (s == "phonestatus" ? 5 : (s == "phoneset" ? 6 : 0));
            phoneSel = s == "phoneset" ? 2 : 0;
            if (s == "phonetalk") { talkIdx = availableTalks().front(); talkNode = 0; }
            cam.pos = sp + vec3(-14, 1.7f, 18); cam.target = sp + vec3(-6, 3.0f, -30); cam.fov = 0.95f;
            return true;
        }
        if (s == "market") {
            phoneOpen = false;
            tod.hour = 11.0f;
            int st = 0;
            for (size_t i = 0; i < stores.list.size(); i++) if (stores.list[i].kind == StoreKind::Convenience) { st = int(i); break; }
            enterMarket(st);
            vec3 O = marketOrigin;
            player.body.pos = O + vec3(1.6f, 0.05f, -kMkD + 4.5f);
            const char* c = getenv("NL_CAM");
            float v[6];
            if (c && std::sscanf(c, "%f,%f,%f,%f,%f,%f", v, v + 1, v + 2, v + 3, v + 4, v + 5) == 6) {
                cam.pos = O + vec3(v[0], v[1], v[2]); cam.target = O + vec3(v[3], v[4], v[5]);
            } else {
                cam.pos = O + vec3(kMkW - 1.0f, 2.3f, -kMkD + 1.0f);
                cam.target = O + vec3(-2.0f, 0.9f, kMkD * 0.5f);
            }
            cam.fov = 1.15f;
            return true;
        }
        if ((s == "hotel" || s == "hotelsuite" || s == "hotelpent") && !hotels.empty()) {
            phoneOpen = false;
            hotelIdx = 0;
            tod.hour = s == "hotel" ? 11.0f : 18.6f;
            enterHotelRoom(s == "hotel" ? 0 : (s == "hotelsuite" ? 1 : 2));
            vec3 O = roomOrigin();
            float W = hotelTier >= 1 ? 8.5f : 5.5f, D = hotelTier >= 1 ? 6.0f : 4.5f;
            player.body.pos = O + vec3(W * 0.3f, 0.05f, D * 0.2f);
            cam.pos = O + vec3(W - 0.6f, 2.2f, -D + 0.6f);
            cam.target = O + vec3(-W * 0.35f, 0.8f, D * 0.45f);
            cam.fov = 1.2f;
            if (getenv("NL_BED")) {   // a close look at the bed
                float bx = -W + 2.25f, bz = hotelTier >= 1 ? 0.4f : 0.6f;
                player.body.pos = O + vec3(W - 1.0f, 0.05f, -D + 1.0f);
                cam.pos = O + vec3(bx + 2.4f, 1.55f, bz + 2.1f);
                cam.target = O + vec3(bx - 0.4f, 0.55f, bz - 0.1f);
                cam.fov = 0.85f;
            }
            return true;
        }
        if (s == "hotelfront" && !hotels.empty()) {
            const Hotel& h = hotels[size_t(std::min<int>(int(hotels.size()) - 1, std::atoi(getenv("NL_KIT") ? getenv("NL_KIT") : "0")))];
            phoneOpen = false;
            player.body.pos = h.door + h.out * 2.0f + vec3(0, 0.1f, 0);
            hotelPrompt(player.position());
            hotelIdx = hotelNear >= 0 ? hotelNear : 0;
            hotelMenu = 0;
            vec3 side = cross(h.out, vec3(0, 1, 0));
            cam.pos = h.door + h.out * 16.0f + side * 6.0f + vec3(0, 3.0f, 0);
            cam.target = h.door + vec3(0, 6.0f, 0) - h.out * 3.0f;
            cam.fov = 1.0f;
            tod.hour = 17.5f;
            return true;
        }
        if (s == "home" || s == "homelux") {
            if (s == "homelux") { life.homeFurniture = 2; life.homeWall = 1; life.homeFloor = 1; buildHome(); }
            phoneOpen = false;
            enterHome();
            player.body.pos = homeOrigin + vec3(-2.0f, 0.05f, -1.0f);
            cam.pos = homeOrigin + vec3(5.6f, 2.5f, -4.4f);
            cam.target = homeOrigin + vec3(-2.5f, 0.6f, 2.0f);
            cam.fov = 1.15f;
            tod.hour = 20.5f;
            return true;
        }
        if (s == "birds") {
            if (atHome) leaveHome();
            phoneOpen = false;
            player.body.pos = sp;
            birds.update(0.01f, sp, 0, [this](float x, float z) { return phys.groundHeight(x, z, 30.0f); });
            vec3 f;
            if (birds.flockAt(0, f)) {
                cam.pos = f + vec3(2.6f, 0.9f, 2.2f);
                cam.target = f + vec3(0, 0.15f, 0);
                cam.fov = 0.7f;
                player.body.pos = f + vec3(40, 0, 40);
            }
            return true;
        }
        if (s == "police") {
            if (atHome) leaveHome();
            phoneOpen = false;
            player.body.pos = sp;
            life.crime(3, sp, 5, topColor(), -1, {"Test", "Test"});
            tod.hour = 21.5f;
            for (int i = 0; i < 2; i++) {
                parked.emplace_back(new Vehicle());
                parked.back()->create(phys, CarType::Police, sp + vec3(-14.0f + i * 7.0f, 0.3f, -6.0f), 0.3f, vec3(0.9f, 0.9f, 0.9f), true, "police");
                parked.back()->police = true; parked.back()->rolled = true;
                cops.push_back(parked.back().get());
            }
            cam.pos = sp + vec3(-4, 2.2f, 8); cam.target = sp + vec3(-10, 0.8f, -6); cam.fov = 0.95f;
            return true;
        }
        if (s == "mission" || s == "missionrun") {
            // the first story mission: its start beam seen from down the street, or under way towards objective 2
            if (camp.missions.empty()) return true;
            camp.abandon();
            if (s == "missionrun") camp.start(0);
            vec3 at = camp.missions[0].at[s == "mission" ? 0 : 1];
            vec3 from = at + vec3(14.0f, 0, 10.0f);
            player.body.pos = from;
            player.body.yaw = std::atan2(at.x - from.x, at.z - from.z);
            cam.pos = from + normalize(from - at) * 6.0f + vec3(0, 2.4f, 0);
            cam.target = at + vec3(0, 4.0f, 0);
            cam.fov = 1.0f;
            tod.hour = 18.6f;
            return true;
        }
        if (s == "fuel" || s == "fuelnight" || s == "shop" || s == "shopnight") {
            // the first fuel station / shop the city planned, seen from across its street
            bool fuel = s[0] == 'f';
            for (auto& st : stores.list) {
                if ((st.kind == StoreKind::Fuel) != fuel) continue;
                vec3 out = st.front * -1.0f;
                vec3 side(out.z, 0, -out.x);
                float back = fuel ? 30.0f : 17.0f;
                cam.pos = st.centre - out * back + side * (fuel ? 9.0f : 5.0f) + vec3(0, 2.2f, 0);
                cam.target = st.centre + vec3(0, fuel ? 2.4f : 2.0f, 0);
                cam.fov = 0.95f;
                tod.hour = s.size() > 5 ? 21.0f : 16.0f;
                player.body.pos = st.door - out * 1.5f;
                break;
            }
            return true;
        }
        if (s == "story" || s == "story_ar" || s == "storyface") {
            // Ricky and Nuwair side by side on the sidewalk with a line of the story playing
            if (s == "story_ar") language() = Lang::AR;
            updateContacts(0.0f);
            vec3 base = vec3(-101.5f, 0.17f, -330.0f);
            const char* who[2] = {"RICKY", "NUWAIR"};
            for (int i = 0; i < 2; i++)
                if (auto& h = contactNpc[who[i]]) { h->pos = base + vec3(0, 0, i * 1.2f - 0.6f); h->yaw = PI * 0.5f; h->update(0.016f); contactShown[who[i]] = true; }
            for (auto& m : camp.missions) if (m.id == "M30") sceneQ = m.scene;   // Nuwair's Rules
            sceneT = 1.0f;
            storyShot = true;
            // the line in progress: its speaker is mid-sentence (a Ricky or Nuwair line, so the lips are in shot)
            while (sceneQ.size() > 1 && sceneQ.front().who != "RICKY" && sceneQ.front().who != "NUWAIR") sceneQ.erase(sceneQ.begin());
            speakLine();
            cam.pos = base + vec3(4.2f, 1.6f, 0.3f); cam.target = base + vec3(0, 1.05f, 0); cam.fov = 0.75f;
            if (s == "storyface")   // close on the speaker's face
                if (Human* h = speakerBody(sceneQ.front().who)) {
                    vec3 hp = h->headWorld();
                    cam.pos = hp + vec3(0.75f, 0.0f, 0.12f); cam.target = hp + vec3(0, -0.03f, 0); cam.fov = 0.45f;
                }
            tod.hour = 17.5f;
            return true;
        }
        if (s.rfind("props", 0) == 0 && s.size() <= 6) {
            // close look at the street furniture nearest the start
            int want = s.size() == 6 ? s[5] - '1' : 0, seen = 0;
            std::vector<std::pair<float, size_t>> near;
            for (size_t i = 0; i < city.propsPlaced.size(); i++) near.push_back({length(city.propsPlaced[i].first - vec2(sp.x, sp.z)), i});
            std::sort(near.begin(), near.end());
            for (auto& [d, i] : near) {
                if (i && length(city.propsPlaced[i].first - city.propsPlaced[near[0].second].first) < 6.0f * seen) continue;
                if (seen++ < want) continue;
                vec2 p = city.propsPlaced[i].first, f = city.propsPlaced[i].second, rt(f.y, -f.x);
                vec2 e = p + f * 3.2f + rt * 1.6f;
                cam.pos = vec3(e.x, 1.6f, e.y); cam.target = vec3(p.x, 0.6f, p.y); cam.fov = 0.8f;
                break;
            }
            tod.hour = 15.0f;
            return true;
        }
        if (s == "carshow") {
            // three-quarter view of a parked car at the kerb
            for (auto it = parked.begin(); it != parked.end();)   // the spot to itself
                if (*it && length((*it)->position() - vec3(-104.0f, 0, -330)) < 9.0f && it->get() != myCar) it = parked.erase(it); else ++it;
            parked.emplace_back(new Vehicle());
            parked.back()->create(phys, CarType::Sedan, vec3(-104.0f, 0, -330), PI * 0.5f, vec3(0.06f, 0.12f, 0.35f), true, getenv("NL_CAR"));
            traffic.clearKerbNear(vec3(-104.0f, 0, -330), 9.0f);
            cam.pos = vec3(-99.5f, 1.35f, -335.5f); cam.target = vec3(-104.0f, 0.75f, -330.5f); cam.fov = 0.8f;
            return true;
        }
        if (s == "traffic") {
            // elevated view over a signalised junction (Washington Avenue / 9th Street)
            cam.pos = vec3(-262, 9.0f, -392); cam.target = vec3(-250, 0.5f, -412); cam.fov = 0.95f;
            traffic.clock = 3.0f;
            return true;
        }
        if (s == "street") { cam.pos = sp + vec3(-14, 1.7f, 18); cam.target = sp + vec3(-6, 3.0f, -30); cam.fov = 0.95f; return true; }
        if (s == "beach") { cam.pos = sp + vec3(10, 1.8f, 10); cam.target = sp + vec3(60, 0.8f, -6); cam.fov = 0.9f; return true; }
        if (s == "aerial") { cam.pos = sp + vec3(-160, 120, 160); cam.target = sp + vec3(-30, 0, -80); cam.fov = 0.9f; return true; }
        if (s == "skyline") { cam.pos = sp + vec3(-260, 230, 260); cam.target = sp + vec3(0, 20, -60); cam.fov = 0.9f; return true; }
        if (s == "sandtop") { cam.pos = sp + vec3(80, 40, 40); cam.target = sp + vec3(120, 0, -40); cam.fov = 0.9f; return true; }
        if (s == "avenue") { cam.pos = vec3(-110, 1.7f, -300); cam.target = vec3(-110, 6.0f, -420); cam.fov = 0.95f; return true; }
        if (s == "facade") { cam.pos = vec3(-104, 1.7f, -330); cam.target = vec3(-130, 3.0f, -338); cam.fov = 0.9f; return true; }
        if (s == "facadeup") { cam.pos = vec3(-104, 1.7f, -330); cam.target = vec3(-128, 16.0f, -345); cam.fov = 0.9f; return true; }
        return false;
    }

    void frame(float dt, const Input& in, unsigned fbo) override {
        (void)in;
        Input touched = useScripted ? scripted : in;
        // opening titles: the world runs, the player waits
        if (introOn && introUpdate(dt, touched)) touched = Input();
        touchUI = false;
        taps.clear();
        if (getenv("NL_DRIVECTRL")) driveControls() = std::atoi(getenv("NL_DRIVECTRL")) % 3;
        if (touched.touchControls || getenv("NL_TOUCH")) applyTouch(touched);   // NL_TOUCH: test shots of the phone controls
        lifeInput(touched);
        if (settingsOpen) dt = 0.0f;   // the settings menu pauses the world
        t += dt;
        const Input& input = touched;
        // scripted events for test shots
        shotFrame++;
        if (myBoat && shotName.size() > 4 && shotName.compare(shotName.size() - 4, 4, "side") == 0) {
            vec3 f = myBoat->forward(), sd(-f.z, 0, f.x);
            cam.pos = myBoat->position() + sd * 7.0f + f * 3.0f + vec3(0, 1.6f, 0);
            cam.target = myBoat->position() + vec3(0, 0.6f, 0);
            cam.fov = 0.8f;
        }
        if (shotName == "herowalk") {   // test: follow the hero you are not playing as they stroll
            if (Human* h = crowd.agentHuman(otherIdx)) { cam.target = h->pos + vec3(0, 1.0f, 0); cam.pos = h->pos + vec3(3.5f, 1.8f, 3.5f); }
        }
        if (input.switchHero && !prevSwitch) switchHero();
        prevSwitch = input.switchHero;
        // the two cities are one world: drive the interstate north to New York, south to Miami
        {
            const char* c = city.cityAt(vec2(player.position().x, player.position().z));
            if (myCar) c = city.cityAt(vec2(myCar->position().x, myCar->position().z));
            if (*c) newYork = c[0] == 'N';
        }
        bool fire = input.action;
        if (shotName == "panic" && shotFrame == 30) fire = true;
        tod.advance(dt);
        weather.update(dt);
        tod.apply(env, &city);
        weather.apply(env);
        if (const char* sky = weather.skyOverride(tod.sunElevation())) env.sky = TextureCache::load(sky, true, false);
        // car lights: dusk to dawn (and in storms) every car near the camera drives with its lamps on; their beams join
        // the street lamps as local lights
        {
            bool dark = env.lightScale > 0.2f || weather.skyOverride(tod.sunElevation()) != nullptr;
            frameLights = city.lights;
            for (auto& sl : stationLights) frameLights.push_back(sl);
            auto lit = [&](Vehicle* v, bool driven) {
                if (!v) return;
                bool near = length(v->position() - cam.pos) < 140.0f;
                v->lightsOn = (dark && driven && (near || v == myCar)) || (shotLamps && near);
                if (v->lightsOn && near) v->addLights(frameLights);
            };
            crashLights(frameLights);
            // parked cars stand dark (only the one you drive lights up): their beams would also take every local
            // light slot from the street lamps
            for (auto& c : parked) lit(c.get(), c.get() == myCar);
            for (size_t i = 0; i < traffic.size(); i++) lit(traffic.car(int(i)), true);
            env.lights = &frameLights;
            if (dark && env.lightScale < 0.2f) env.lightScale = 0.35f;   // storm by day: lamps count
        }
        // get in / out of a car (F): the nearest parked car, or pull a driver out of traffic
        if (input.camera && !prevCamera && myCar && myCar->cockpitAvailable()) myCar->cockpit = !myCar->cockpit;
        prevCamera = input.camera;
        // stores: at a counter on foot or at a pump in a car, the action key buys instead of entering a car
        stores.setNight(clampf(env.lightScale * 2.0f, 0.0f, 1.0f));
        storeCooldown = std::max(0.0f, storeCooldown - dt);
        {
            int atPump = (myCar && std::fabs(myCar->speed()) < 1.5f) ? stores.nearPump(myCar->position(), 2.6f) : -1;
            int atDoor = (!myCar && !tr.car) ? stores.nearDoor(player.position(), 2.2f) : -1;
            storeNear = atPump >= 0 ? atPump : atDoor;
            if (input.enter && !prevEnter && storeNear >= 0 && !shop.open && storeCooldown <= 0) {
                if (atPump < 0 && stores.list[size_t(storeNear)].kind == StoreKind::Convenience && !inMarket) enterMarket(storeNear);
                else storeBuy(storeNear, atPump >= 0);
                prevEnter = true;
            }
        }
        campaignUpdate(dt, myCar ? myCar->position() : (myBoat ? myBoat->position() : player.position()));
        if (input.enter && !prevEnter) { if (shop.open) shopClose(false); else toggleCar(); }
        shopUpdate(dt, input);
        prevEnter = input.enter;
        player.body.faceAnim = true;   // the hero blinks and talks
        if (tr.car) {
            updateTransit(dt);
        } else if (myBoat) {
            myBoat->drive(input.move.y, input.move.x);
            float hgt = player.body.look.height;
            player.body.pos = myBoat->seat() - vec3(0, 0.5f * hgt, 0);
            player.body.yaw = myBoat->heading() + PI * 0.5f;
            player.body.speed = 0;
            player.body.update(dt);
        } else if (myCar) {
            if (shop.open) myCar->drive(0, 0, true);
            else myCar->drive(input.move.y, input.move.x, input.jump);
            if (myCar->cockpitAvailable()) {   // the driver sits in the seat, hands on the wheel
                player.body.seated = true;
                handsOnWheel(true);
                player.body.pos = myCar->driverSeatWorld() - vec3(0, 0.56f * player.body.look.height, 0);
                player.body.yaw = myCar->yaw() + PI * 0.5f;
                player.body.speed = 0;
                player.body.update(dt);
            } else {
                player.body.pos = myCar->position();
                player.body.yaw = myCar->yaw() + PI * 0.5f;
            }
        } else {
            player.update(dt, input, rig.yaw);
        }
        if (reloadT > 0 && (reloadT -= dt) <= 0) { int n = std::min(12, ammoReserve); ammo = n; ammoReserve -= n; }
        if (fire && !prevFire && !myCar && !myBoat && !tr.car) shoot();
        updatePunch(dt);
        updatePhoneHold();
        prevFire = fire;
        phys.step(dt);
        for (auto& c : parked) c->update(dt);
        for (auto& b : boats) b->update(dt, t, waterFn);
        if (myCar && !tr.car && myCar->cockpitAvailable()) {
            // the car has moved this step: keep the seated driver (posed in the car's frame above) in the seat, or at
            // speed the body trails a few dozen centimetres behind the cockpit camera
            player.body.pos = myCar->driverSeatWorld() - vec3(0, 0.56f * player.body.look.height, 0);
            player.body.yaw = myCar->yaw() + PI * 0.5f;
        }
        // cars driven into the sea: the engine floods, the car slows hard and goes down; the driver has to swim out
        for (auto& c : parked) {
            vec3 cp = c->position();
            if (!c->physical() || !waterFn(cp.x, cp.z)) continue;
            if (c->sink == 0.0f && c.get() == myCar) notify(L("The car sank - swim to the shore", "\xd8\xa7\xd9\x84\xd8\xb3\xd9\x8a\xd8\xa7\xd8\xb1\xd8\xa9 \xd8\xba\xd8\xb1\xd9\x82\xd8\xaa - \xd8\xa7\xd8\xb3\xd8\xa8\xd8\xad \xd9\x84\xd9\x84\xd8\xb4\xd8\xa7\xd8\xb7\xd8\xa6"), 5.0f);
            c->health = 0;
            c->sink = std::min(c->sink + dt * 0.45f, 0.95f);   // rests on the shallow bottom, roof awash
            c->dampen(std::max(0.0f, 1.0f - 2.2f * dt), std::max(0.0f, 1.0f - 2.0f * dt));
            if (c.get() == myCar && c->sink > 0.6f) {   // bail out
                toggleCar(true);
                player.body.pos.y = -1.4f;
            }
        }
        for (auto& h : lineup) h->update(dt);
        if (myCar) runOver();
        crashUpdate(dt);
        {
            std::vector<vec3> obstacles;
            obstacles.reserve(crowd.size() + 2);
            for (size_t i = 0; i < crowd.size(); i++)
                if (Human* h = crowd.agentHuman(int(i))) obstacles.push_back(h->pos);
            obstacles.push_back(player.position());
            for (auto& c : parked) obstacles.push_back(c->position());
            if (!shotFreezeTraffic) traffic.update(dt, player.position(), obstacles);
        }
        crowd.update(dt, player.position(), cam);
        for (auto& p : people) p->update(dt);
        if (!freeCam) {
            if (myBoat) {
                vec3 f = myBoat->forward();
                float back = (myBoat->type == BoatType::JetSki ? 5.0f : 8.5f) + std::fabs(myBoat->speed()) * 0.08f;
                vec3 want = myBoat->position() - f * back + vec3(0, myBoat->type == BoatType::JetSki ? 2.0f : 3.0f, 0);
                chaseCam = length(chaseCam) < 1e-3f ? want : lerp(chaseCam, want, damp(3.0f, dt));
                cam.pos = chaseCam;
                cam.target = myBoat->position() + f * 5.0f + vec3(0, 0.8f, 0);
                cam.fov = 0.95f + clampf(std::fabs(myBoat->speed()) * 0.004f, 0.0f, 0.15f);
            } else if (tr.car) {
                rig.update(dt, Input(), player, phys, cam);
            } else if (myCar && myCar->cockpit) {
                // driver's view: from the eyes, over the wheel and the dashboard
                vec3 f = myCar->forward();
                cam.pos = myCar->eyeWorld() + player.body.eyeShift * 0.6f;
                cam.target = cam.pos + f * 10.0f + vec3(0, -1.2f, 0) + vec3(f.z, 0, -f.x) * rig.yaw * 0.0f;
                cam.fov = 1.0f;
            } else if (myCar) {
                // chase camera: behind and above, lagging a little on turns, pulled back with speed
                vec3 f = myCar->forward();
                float back = 6.2f + std::fabs(myCar->speed()) * 0.06f;
                vec3 want = myCar->position() - f * back + vec3(0, 2.3f, 0);
                chaseCam = length(chaseCam) < 1e-3f ? want : lerp(chaseCam, want, damp(4.0f, dt));
                cam.pos = chaseCam;
                cam.target = myCar->position() + f * 4.0f + vec3(0, 1.0f, 0);
                cam.fov = 0.95f + clampf(std::fabs(myCar->speed()) * 0.004f, 0.0f, 0.15f);
            } else {
                rig.update(dt, input, player, phys, cam);
            }
        }
        lifeUpdate(dt, input);
        if (inMarket) { for (auto& l : marketLamps) frameLights.push_back(l); env.lightScale = std::max(env.lightScale, 1.0f); env.lights = &frameLights; }
        if (inHotel) { for (auto& l : hotelLamps) frameLights.push_back(l); env.lightScale = std::max(env.lightScale, 1.0f); env.lights = &frameLights; }
        if (atHome) { for (auto& l : homeLamps) frameLights.push_back(l); env.lightScale = std::max(env.lightScale, 1.0f); env.lights = &frameLights; }
        R.begin();
        city.viewPos = cam.pos;
        city.submit(R);
        grass.update(cam, float(R.width()) / float(std::max(R.height(), 1)));
        grass.submit(R);
        for (auto& p : people) p->submit(R);
        // in the cockpit the driver stays visible below the eyes: arms on the wheel, legs to the pedals
        player.body.hideHead = myCar && myCar->cockpit;
        // a car without a modelled cabin has no seat to pose the driver in: the driver stays out of sight behind the
        // tinted glass rather than standing up through the roof
        bool driverHidden = myCar && !tr.car && !myCar->cockpitAvailable();
        if (!driverHidden && (!myCar || !myCar->cockpit || player.body.hasRig())) player.body.submit(R);
        submitPhone();
        {
            DrawItem d;
            d.mesh = &shopMarker; d.sub = {0, shopMarkerCount, 0}; d.mat = &shopMarkerMat;
            d.model = mat4::translate(shop.pos);
            d.hasBounds = true; d.bmin = shop.pos - vec3(4, 1, 4); d.bmax = shop.pos + vec3(4, 1, 4);
            if (shopMarkerCount) R.submit(d);
        }
        stores.submit(R, cam.pos);
        lifeSubmit();
        hotelSubmit();
        marketSubmit();
        if (beamCount) {
            auto drawBeam = [&](vec3 p, Material* m) {
                if (length(p - cam.pos) > 900.0f) return;
                DrawItem d;
                d.mesh = &beam; d.sub = {0, beamCount, 0}; d.mat = m;
                d.model = mat4::translate(p);
                d.hasBounds = true; d.bmin = p - vec3(1.2f, 0, 1.2f); d.bmax = p + vec3(1.2f, 60, 1.2f);
                R.submit(d);
                DrawItem r2 = d;   // ring on the ground
                r2.mesh = &shopMarker; r2.sub = {0, shopMarkerCount, 0};
                r2.bmin = p - vec3(4, 1, 4); r2.bmax = p + vec3(4, 1, 4);
                R.submit(r2);
            };
            if (camp.active >= 0) drawBeam(objectivePos(), &objMat);
            else
                for (size_t i = 0; i < camp.missions.size(); i++)
                    if (camp.available(int(i))) drawBeam(camp.missions[i].at[0], camp.missions[i].main ? &beamMat : &sideMat);
        }
        traffic.submit(R, cam);
        crashSubmit();
        for (auto& c : parked) c->submit(R, cam);
        for (auto& b : boats) b->submit(R);
        crowd.submit(R, cam.pos);
        for (auto& h : lineup) h->submit(R);
        // 60 fps target: the scene resolution follows the frame time (UI and text stay at full resolution)
        if (shotName.empty() && !fixedRes) {
            frameAvg = frameAvg * 0.95f + dt * 0.05f;
            resHold -= dt;
            if (resHold <= 0) {
                if (frameAvg > 1.0f / 50.0f && R.renderScale() > std::min(graphicsQuality().minScale(), platformUpscaler() ? 0.67f : 0.8f)) { R.setRenderScale(R.renderScale() - 0.05f); resHold = 0.6f; }   // never blurrier than this
                else if (frameAvg < 1.0f / 58.0f && R.renderScale() < 1.0f) { R.setRenderScale(R.renderScale() + 0.05f); resHold = 3.0f; }
            }
        }
        R.render(cam, env, t, fbo);
        prevMove = input.move;
        prevJump = input.jump;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (introOn) introDraw();
        else drawHud(dt);
    }
};

void Game::drawHud(float dt) {
    if (!uiOk || shotName == "nohud") return;
    for (auto& n : notices) n.t -= dt;
    notices.erase(std::remove_if(notices.begin(), notices.end(), [](const Notice& n) { return n.t <= 0; }), notices.end());
    float W = float(R.width()), H = float(R.height()), s = H / 720.0f * 0.7f;   // compact HUD: small, readable text
    ui.begin(R.width(), R.height());
    vec4 white(1, 1, 1, 1), dim(0.85f, 0.88f, 0.92f, 0.9f), panel(0.02f, 0.03f, 0.05f, 0.55f);
    // the HUD look of the owner's NEON LEGACY HUD pack (ported from its Godot source): dark translucent panels with a
    // thin amber edge, small caps labels, warm amber accents
    const vec4 accent(0.914f, 0.722f, 0.373f, 1), text(0.953f, 0.957f, 0.945f, 1), muted(0.667f, 0.71f, 0.733f, 1);
    const vec4 pnl(0.012f, 0.020f, 0.027f, 0.84f);
    auto panelAt = [&](float x, float y, float w, float h) { ui.rect(x, y, w, h, pnl, 6 * s); ui.rect(x, y + 4 * s, 3 * s, h - 8 * s, accent, 1.5f * s); };
    vec3 here = myCar ? myCar->position() : (myBoat ? myBoat->position() : player.position());
    // top right: available funds and wanted stars
    {
        std::string m = std::to_string(money), g;
        for (size_t i = 0; i < m.size(); i++) { if (i && (m.size() - i) % 3 == 0) g += ','; g += m[i]; }
        float w = 250 * s, x = W - w - 26 * s, y = 26 * s;
        panelAt(x, y, w, 78 * s);
        ui.text(x + 20 * s, y + 10 * s, 15 * s, "AVAILABLE FUNDS", muted, UI::Left, false);
        ui.text(x + 20 * s, y + 30 * s, 38 * s, "$" + g, text, UI::Left);
        float sx = W - 26 * s;
        for (int i = 4; i >= 0; i--) {
            bool on = i < wanted;
            bool flash = on && std::fmod(t, 0.6f) < 0.3f;
            sx -= ui.text(sx, y + 86 * s, 26 * s, on ? "\xe2\x98\x85" : "\xe2\x98\x86", on ? (flash ? vec4(0.3f, 0.5f, 1, 1) : accent) : vec4(1, 1, 1, 0.4f), UI::Right) + 2 * s;
        }
    }
    // top left: current contract: the mission in progress (objective and distance), otherwise the next story mission
    // to start, otherwise free roam with the workshop
    {
        float x = 26 * s, y = 26 * s, w = 400 * s, h = 108 * s;
        panelAt(x, y, w, h);
        vec3 goal = shop.pos;
        std::string title = L("Free roam", "\xd8\xaa\xd8\xac\xd9\x88\xd9\x91\xd9\x84 \xd8\xad\xd8\xb1");   // free roam
        std::string sub = L("Car workshop", "\xd8\xa7\xd9\x84\xd9\x88\xd8\xb1\xd8\xb4\xd8\xa9 \xd9\x84\xd8\xaa\xd8\xb9\xd8\xaf\xd9\x8a\xd9\x84 \xd8\xa7\xd9\x84\xd8\xb3\xd9\x8a\xd8\xa7\xd8\xb1\xd8\xa7\xd8\xaa");   // the workshop
        std::string label = "CURRENT CONTRACT";
        if (camp.active >= 0) {
            const Mission& m = camp.missions[size_t(camp.active)];
            goal = objectivePos();
            title = m.name();
            sub = m.objective(camp.stage);
            label = m.id + "  \xc2\xb7  " + std::to_string(camp.stage + 1) + "/3  \xc2\xb7  $" + std::to_string(m.reward);
        } else {
            int best = -1;
            float bd = 1e9f;
            for (size_t i = 0; i < camp.missions.size(); i++) {
                if (!camp.available(int(i)) || !camp.missions[i].main) continue;
                float d = length(vec2(camp.missions[i].at[0].x - here.x, camp.missions[i].at[0].z - here.z));
                if (d < bd) { bd = d; best = int(i); }
            }
            if (best >= 0) {
                const Mission& m = camp.missions[size_t(best)];
                goal = m.at[0];
                title = m.name();
                int hh = camp.hero(best);
                sub = L("Start at the marker", "\xd8\xa7\xd8\xa8\xd8\xaf\xd8\xa3 \xd8\xa7\xd9\x84\xd9\x85\xd9\x87\xd9\x85\xd8\xa9 \xd9\x85\xd9\x86 \xd8\xa7\xd9\x84\xd8\xb9\xd9\x84\xd8\xa7\xd9\x85\xd8\xa9");   // start at the marker
                if (hh >= 0 && hh != hero) sub += hh == 1 ? L(" (Sofia)", " (\xd8\xb5\xd9\x88\xd9\x81\xd9\x8a\xd8\xa7)") : L(" (Ethan)", " (\xd8\xa5\xd9\x8a\xd8\xab\xd8\xa7\xd9\x86)");
                char ch[48];
                int mains = 0; for (auto& mm : camp.missions) mains += mm.main ? 1 : 0;
                std::snprintf(ch, sizeof ch, "CHAPTER %02d  \xc2\xb7  %d/%d", camp.chapter, camp.mainDone(), mains);
                label = ch;
            }
        }
        float d = length(vec2(goal.x - here.x, goal.z - here.z));
        char dist[32];
        if (d > 1000) std::snprintf(dist, sizeof dist, "%.1f km", d / 1000.0f); else std::snprintf(dist, sizeof dist, "%d m", int(d));
        ui.text(x + 20 * s, y + 10 * s, 15 * s, label, accent, UI::Left, false);
        ui.text(x + w - 18 * s, y + 30 * s, 28 * s, title, text, UI::Right);
        ui.text(x + w - 18 * s, y + 60 * s, 20 * s, sub, muted, UI::Right);
        ui.text(x + 20 * s, y + 80 * s, 18 * s, dist, accent, UI::Left, false);
    }
    // bottom left: minimap of the real streets around you, turned with the camera, city and district on top
    {
        float mw = 340 * s, mh = 244 * s, mx = 26 * s, my = H - mh - 26 * s;
        ui.rect(mx, my, mw, mh, vec4(0.012f, 0.020f, 0.027f, 0.9f), 6 * s);
        float ix = mx + 8 * s, iy = my + 8 * s, iw = mw - 16 * s, ih = mh - 30 * s;
        {
            // health (left, wider) and armour (right) under the map; health turns red when low and flashes when hit
            float by = my + mh - 16 * s, bh = 8 * s, gap = 6 * s, hw = (iw - gap) * 0.62f, aw = iw - gap - hw;
            float low = hp < 30 ? 0.5f + 0.5f * std::sin(t * 8.0f) : 0.0f;
            vec4 hc = hp < 30 ? vec4(0.85f, 0.2f + 0.1f * low, 0.18f, 1) : vec4(0.36f, 0.78f, 0.38f, 1);
            hc = hc + vec4(1, 1, 1, 0) * (hurtFlash * 0.5f);
            ui.rect(ix, by, hw, bh, vec4(hc.x * 0.25f, hc.y * 0.25f, hc.z * 0.25f, 0.9f), 2 * s);
            ui.rect(ix, by, hw * clampf(hp / 100.0f, 0, 1), bh, hc, 2 * s);
            ui.rect(ix + hw + gap, by, aw, bh, vec4(0.08f, 0.16f, 0.25f, 0.9f), 2 * s);
            ui.rect(ix + hw + gap, by, aw * clampf(armor / 100.0f, 0, 1), bh, vec4(0.32f, 0.62f, 0.95f, 1), 2 * s);
        }
        ui.rect(ix, iy, iw, ih, vec4(0.15f, 0.17f, 0.19f, 1), 3 * s);
        vec3 fd = cam.target - cam.pos;
        if (myCar) fd = myCar->forward();
        vec2 f = normalize(vec2(fd.x, fd.z) + vec2(1e-5f, 0)), r(-f.y, f.x);
        const float range = 160.0f, sc = (ih * 0.5f) / range;
        vec2 ctr(ix + iw * 0.5f, iy + ih * 0.62f);
        auto toMap = [&](vec2 w) { vec2 d = w - vec2(here.x, here.z); return ctr + vec2(dot(d, r), -dot(d, f)) * sc; };
        auto clipLine = [&](vec2 a, vec2 b, vec2& oa, vec2& ob) {   // Liang-Barsky against the map window
            float t0 = 0, t1 = 1;
            vec2 d = b - a;
            float pp[4] = {-d.x, d.x, -d.y, d.y}, qq[4] = {a.x - ix, ix + iw - a.x, a.y - iy, iy + ih - a.y};
            for (int k = 0; k < 4; k++) {
                if (std::fabs(pp[k]) < 1e-6f) { if (qq[k] < 0) return false; continue; }
                float tt = qq[k] / pp[k];
                if (pp[k] < 0) t0 = std::max(t0, tt); else t1 = std::min(t1, tt);
                if (t0 > t1) return false;
            }
            oa = a + d * t0; ob = a + d * t1;
            return true;
        };
        // land cover under the streets: sea and bay, beaches, parks (classified once per 12 m cell and cached)
        {
            const float CELL = 12.0f;
            int reach = int(range * 1.9f / CELL) + 1;
            int cx0 = int(std::floor(here.x / CELL)), cz0 = int(std::floor(here.z / CELL));
            int budget = 900;
            for (int dz = -reach; dz <= reach; dz++)
                for (int dx = -reach; dx <= reach; dx++) {
                    int gx = cx0 + dx, gz = cz0 + dz;
                    long long key = (long long)(gx + 1000000) * 2000003LL + (gz + 1000000);
                    auto it = mapCells.find(key);
                    unsigned char kind;
                    if (it == mapCells.end()) {
                        if (budget-- <= 0) continue;
                        vec2 c((gx + 0.5f) * CELL, (gz + 0.5f) * CELL);
                        std::string a = city.areaAt(c);
                        kind = waterFn(c.x, c.y) || a == "ocean" ? 1 : (a == "sand" ? 2 : (a == "park" || a == "grass" ? 3 : 0));
                        mapCells[key] = kind;
                    } else kind = it->second;
                    if (!kind) continue;
                    static const vec4 cols[4] = {{0, 0, 0, 0}, {0.09f, 0.42f, 0.74f, 1}, {0.86f, 0.75f, 0.5f, 1}, {0.22f, 0.55f, 0.27f, 1}};
                    // the cell's corners on the map, clipped to the map window (Sutherland-Hodgman), drawn as a fan
                    float x0 = gx * CELL, z0 = gz * CELL, e = CELL + 0.6f;
                    vec2 poly[12], tmp[12];
                    int n = 4;
                    poly[0] = toMap(vec2(x0, z0)); poly[1] = toMap(vec2(x0 + e, z0)); poly[2] = toMap(vec2(x0 + e, z0 + e)); poly[3] = toMap(vec2(x0, z0 + e));
                    bool any = false;
                    for (int k = 0; k < 4; k++) if (poly[k].x > ix && poly[k].x < ix + iw && poly[k].y > iy && poly[k].y < iy + ih) any = true;
                    if (!any) {
                        vec2 m = (poly[0] + poly[2]) * 0.5f;
                        if (m.x < ix - CELL * sc * 1.5f || m.x > ix + iw + CELL * sc * 1.5f || m.y < iy - CELL * sc * 1.5f || m.y > iy + ih + CELL * sc * 1.5f) continue;
                    }
                    for (int edge = 0; edge < 4 && n > 0; edge++) {
                        auto inside = [&](vec2 q) { return edge == 0 ? q.x >= ix : edge == 1 ? q.x <= ix + iw : edge == 2 ? q.y >= iy : q.y <= iy + ih; };
                        auto cut = [&](vec2 a, vec2 b) {
                            float t2 = edge == 0 ? (ix - a.x) / (b.x - a.x) : edge == 1 ? (ix + iw - a.x) / (b.x - a.x)
                                     : edge == 2 ? (iy - a.y) / (b.y - a.y) : (iy + ih - a.y) / (b.y - a.y);
                            return a + (b - a) * t2;
                        };
                        int m = 0;
                        for (int k = 0; k < n; k++) {
                            vec2 a = poly[k], b = poly[(k + 1) % n];
                            bool ia = inside(a), ib = inside(b);
                            if (ia && ib) tmp[m++] = b;
                            else if (ia && !ib) tmp[m++] = cut(a, b);
                            else if (!ia && ib) { tmp[m++] = cut(a, b); tmp[m++] = b; }
                        }
                        n = m;
                        for (int k = 0; k < n; k++) poly[k] = tmp[k];
                    }
                    for (int k = 1; k + 1 < n; k++) ui.tri(poly[0], poly[k], poly[k + 1], cols[kind]);
                }
        }
        for (const auto& rd : city.roads) {
            vec4 col = rd.highway ? vec4(0.75f, 0.62f, 0.38f, 0.9f) : (rd.avenue ? vec4(0.52f, 0.6f, 0.63f, 0.95f) : vec4(0.36f, 0.43f, 0.46f, 0.9f));
            float th = std::max(1.5f * s, rd.width * sc * 0.8f);
            for (size_t k = 0; k + 1 < rd.pts.size(); k++) {
                vec2 a = rd.pts[k], b = rd.pts[k + 1];
                vec2 m = (a + b) * 0.5f;
                if (length(m - vec2(here.x, here.z)) > range * 2.5f + length(b - a)) continue;
                vec2 oa, ob;
                if (clipLine(toMap(a), toMap(b), oa, ob)) ui.line(oa, ob, th, col);
            }
        }
        // the workshop and the player (arrow pointing where they face)
        vec2 sp = toMap(vec2(shop.pos.x, shop.pos.z));
        if (sp.x > ix && sp.x < ix + iw && sp.y > iy && sp.y < iy + ih) ui.circle(sp, 6 * s, accent);
        // missions: start markers (story amber, side green) and the active objective (blue, pinned to the rim when far)
        auto pin = [&](vec3 w, vec4 c, float rad, bool clampToRim) {
            vec2 p = toMap(vec2(w.x, w.z));
            if (p.x > ix + rad && p.x < ix + iw - rad && p.y > iy + 40 * s + rad && p.y < iy + ih - rad) { ui.circle(p, rad, c); return; }
            if (!clampToRim) return;
            vec2 d = p - ctr;
            float k = 1.0f;
            if (std::fabs(d.x) > 1e-3f) k = std::min(k, (iw * 0.5f - rad - 2) / std::fabs(d.x));
            if (d.y < 0) k = std::min(k, (ctr.y - iy - 40 * s - rad) / -d.y); else if (d.y > 0) k = std::min(k, (iy + ih - ctr.y - rad) / d.y);
            ui.circle(ctr + d * k, rad, c);
        };
        // police search area: where you were last seen, growing while they look for you
        if (life.heat.stars > 0) {
            vec2 c = toMap(vec2(life.heat.lastSeen.x, life.heat.lastSeen.z));
            float rr = life.heat.search * sc;
            bool flash = std::fmod(t, 0.8f) < 0.4f;
            vec4 col = flash ? vec4(0.25f, 0.45f, 1.0f, 0.9f) : vec4(1.0f, 0.25f, 0.25f, 0.9f);
            if (rr < iw) ui.ring(c, rr, 2.5f * s, col);
        }
        if (camp.active >= 0) pin(objectivePos(), vec4(0.3f, 0.8f, 1.0f, 1), 7 * s, true);
        else
            for (size_t i = 0; i < camp.missions.size(); i++)
                if (camp.available(int(i))) pin(camp.missions[i].at[0], camp.missions[i].main ? vec4(1.0f, 0.68f, 0.2f, 1) : vec4(0.3f, 1.0f, 0.6f, 1), 5 * s, camp.missions[i].main);
        float hy = myCar ? myCar->yaw() + PI * 0.5f : (myBoat ? myBoat->heading() + PI * 0.5f : player.body.yaw);
        vec2 hd(std::sin(hy), std::cos(hy));
        vec2 dir = normalize(vec2(dot(hd, r), -dot(hd, f))), side(-dir.y, dir.x);
        ui.tri(ctr + dir * 11 * s, ctr - dir * 7 * s + side * 7 * s, ctr - dir * 7 * s - side * 7 * s, text);
        const char* c = city.cityAt(vec2(here.x, here.z));
        std::string cname = *c == 'N' ? "FORT LAUDERDALE" : (*c == 'M' ? "MIAMI" : "INTERSTATE 95");
        std::string area = city.areaAt(vec2(here.x, here.z)), district = "DOWNTOWN";
        if (waterFn(here.x, here.z)) district = *c == 'N' ? "NEW RIVER" : "ATLANTIC";
        else if (area == "sand") district = "BEACH";
        else if (area == "park") district = "PARK";
        else if (area == "ocean") district = "HARBOR";
        ui.rect(ix, iy, iw, 40 * s, vec4(0.012f, 0.020f, 0.027f, 0.7f), 3 * s);
        ui.text(ix + 10 * s, iy + 4 * s, 15 * s, cname, accent, UI::Left, false);
        int hh = int(tod.hour) % 24, mmn = int((tod.hour - std::floor(tod.hour)) * 60.0f);
        char tm[16];
        std::snprintf(tm, sizeof tm, "%02d:%02d", hh, mmn);
        ui.text(ix + 10 * s, iy + 20 * s, 14 * s, district + "  \xc2\xb7  " + (hero == 0 ? "ETHAN" : "SOFIA"), text, UI::Left, false);
        ui.text(ix + iw - 10 * s, iy + 6 * s, 20 * s, tm, text, UI::Right, false);
    }
    // bottom right (on foot): equipped weapon and ammunition
    if (!myCar && !myBoat && !tr.car && !phoneOpen) {
        float w = 280 * s, h = 70 * s, x = W - w - 26 * s, y = H - h - 26 * s;
        if (touchUI) y = H * 0.30f;
        panelAt(x, y, w, h);
        ui.text(x + 18 * s, y + 9 * s, 14 * s, "EQUIPPED", muted, UI::Left, false);
        ui.text(x + 18 * s, y + 30 * s, 26 * s, "PISTOL", text, UI::Left, false);
        char am[32];
        if (reloadT > 0) std::snprintf(am, sizeof am, "RELOAD");
        else std::snprintf(am, sizeof am, "%d / %d", ammo, ammoReserve);
        ui.text(x + w - 16 * s, y + 34 * s, 22 * s, am, accent, UI::Right, false);
    }
    // no speedometer on screen (removed at the owner's request): speed is read off the car's own dials in the cockpit
    // notifications under the contract panel, newest last, fading out
    {
        float y = 150 * s;
        for (auto& n : notices) {
            float a = clampf(n.t / 0.6f, 0, 1);
            float w = ui.measure(22 * s, n.text) + 32 * s;
            ui.rect(26 * s, y, w, 40 * s, vec4(pnl.x, pnl.y, pnl.z, pnl.w * a), 6 * s);
            ui.text(26 * s + w - 16 * s, y + 8 * s, 22 * s, n.text, vec4(1, 1, 1, a), UI::Right);
            y += 48 * s;
        }
    }
    // store prompt: name of the place and what the action key buys there
    if (storeNear >= 0 && storeNear < int(stores.list.size())) {
        const Store& st = stores.list[storeNear];
        std::string what;
        bool pump = myCar != nullptr;
        if (pump) what = L("Fill up", "\xd8\xaa\xd8\xb9\xd8\xa8\xd8\xa6\xd8\xa9 \xd8\xa7\xd9\x84\xd9\x88\xd9\x82\xd9\x88\xd8\xaf");   // fill up
        else switch (st.kind) {
            case StoreKind::Guns: what = L("Ammo + armour $250", "ذخيرة + درع $250"); break;   // ammo
            case StoreKind::Beauty: what = L("Make-up $90", "مكياج $90"); break;
            case StoreKind::Barber: what = L("Haircut $40", "قصة شعر $40"); break;
            case StoreKind::Clothes: what = L("New clothes $180", "\xd9\x85\xd9\x84\xd8\xa7\xd8\xa8\xd8\xb3 \xd8\xac\xd8\xaf\xd9\x8a\xd8\xaf\xd8\xa9 $180"); break;   // new clothes
            case StoreKind::Diner: what = L("Meal $25", "\xd9\x88\xd8\xac\xd8\xa8\xd8\xa9 $25"); break;   // a meal
            default: what = L("Snack $12", "\xd9\x88\xd8\xac\xd8\xa8\xd8\xa9 \xd8\xae\xd9\x81\xd9\x8a\xd9\x81\xd8\xa9 $12"); break;   // a snack
        }
        std::string line = L(st.name, st.nameAr) + "  -  F  " + what + (pump ? "" : L("   E  Rob", "   E  سرقة"));
        float w = ui.measure(24 * s, line) + 40 * s, x = (W - w) * 0.5f, y = H - 150 * s;
        panelAt(x, y, w, 48 * s);
        ui.text(x + w - 18 * s, y + 10 * s, 24 * s, line, text, UI::Right);
    }
    drawLifeHud(s);
    drawScene(s);
    if (!settingsOpen) drawTouch(H / 720.0f);
    drawSettings(s);
    drawShop(s);
    ui.end();
}

App* createApp() { return new Game(); }
GameOptions& options() { static GameOptions o; return o; }

}  // namespace nl
