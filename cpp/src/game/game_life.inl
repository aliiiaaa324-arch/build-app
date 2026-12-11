// Life systems in the game (included inside class Game): the phone (messages with branching conversations, the social
// feed, contacts and the partner's help, status, settings / language), needs and body, the evidence-based police with
// patrol cars, car theft (locks, alarms, trackers), the chop shop, store robberies, the home (an apartment you enter,
// customise, sleep, shower, change clothes, train and eat in) and the birds.
    std::unordered_map<long long, unsigned char> mapCells;   // minimap land cover cache

Life life;
Wildlife birds;
Rng lifeRng{777};
float lastHour = -1, gameClock = 0, saveT = 0, fearT = 0, smellT = 0, tiredT = 0, bodyT = 0, coopCooldown = 0;
bool settingsOpen = false, prevPause = false;
bool fixedRes = getenv("NL_FIXEDRES") != nullptr;   // the player picked a resolution (no automatic scaling)
int settingsSel = 0;
bool prevUse = false, prevPhone = false, prevUp = false, prevDown = false, prevBack = false;
std::string hint;          // this frame's interaction prompt (bottom centre)
// phone
bool phoneOpen = false;
int phoneApp = 0;          // 0 home, 1 messages, 2 conversation, 3 social, 4 contacts, 5 status, 6 settings
int phoneSel = 0, talkIdx = -1, talkNode = 0;
// small menus (home desk, chop shop)
int deskMenu = -1, chopMenu = -1;
// theft / robbery / police
float breakT = 0;
Vehicle* breakCar = nullptr;
float robT = -1;
int robStore = -1;
std::map<int, float> robbedAt;
std::vector<Vehicle*> cops;
float copT = 0;
bool wasSeen = false;
int lastStars = 0;
int lastRecordTier = -1;
// home
bool atHome = false;
vec3 homeOrigin{20000.0f, 0.0f, 20000.0f};
vec3 homeDoor[2];
struct HomeSpot { vec3 p; int kind; };   // 0 exit, 1 bed, 2 shower, 3 wardrobe, 4 workout, 5 fridge, 6 desk
std::vector<HomeSpot> homeSpots;
struct HomePart { Mesh mesh; Material* mat; uint32_t n; };
std::vector<HomePart> homeParts;
std::vector<std::unique_ptr<Material>> homeMats;
bool homeSolid = false;
std::vector<PointLight> homeLamps;

static int carId(const Vehicle* v) { return v ? int((reinterpret_cast<uintptr_t>(v) >> 4) & 0x7fffffff) : -1; }
std::string lifeSavePath() const { return userDir() + "/neon_legacy_life.save"; }
vec3 topColor() const { return player.body.look.top; }
/// a hero's look with the player's saved choices (Sofia's make-up)
Look heroLook(int h) const {
    Look l = Look::hero(h);
    if (h == 0 && life.outfit > 0) l.rig = "characters/ethan_c" + std::to_string(std::clamp(life.outfit, 1, kOutfitCount - 1)) + ".glb";
    if (h == 1) l.rig = "characters/sofia_m" + std::to_string(std::clamp(life.makeup, 0, kMakeupCount - 1)) + ".glb";
    int hc = h == 0 ? life.hairEthan : life.hairSofia;
    if (h <= 1 && hc > 0) l.hairRig = std::string("characters/hair/") + (h == 0 ? "ethan_h" : "sofia_h") + std::to_string(hc) + ".glb";
    return l;
}
/// put on a top from the shop catalogue: the built-in body takes its colours and print, a rigged outfit (Ethan's
/// suit) is re-dyed in its main colour
void wearTop(int i) {
    if (i < 0 || i >= kTopCount) return;
    Look l = player.body.look;
    l.top = kTopColors[i];
    l.top2 = kTopColors2[i];
    l.pattern = kTopPattern[i];
    l.sleeves2 = false;
    if (!l.rig.empty()) l.outfitColor = i == 1 ? vec3(-1.0f) : kTopColors[i];   // black: the suit as made
    life.wearing = i;
    player.body.setLook(l, true);
}
/// Ethan's whole outfit (a different rigged model): the suit or one of the casual sets; the colour of the top is kept
/// only for the suit
void wearOutfit(int o) {
    if (o < 0 || o >= kOutfitCount || player.body.look.female) return;
    life.outfit = o;
    Look l = player.body.look;
    l.rig = heroLook(0).rig;
    if (o > 0) l.outfitColor = vec3(-1.0f);
    player.body.setLook(l, true);
}
int witnesses(vec3 p, float r) {
    int n = 0;
    for (size_t i = 0; i < crowd.size(); i++)
        if (Human* h = crowd.agentHuman(int(i))) if (!h->dead && length(h->pos - p) < r) n++;
    return n;
}
int carValue(const Vehicle* v) const {
    const CarModel* m = v->carModel();
    float base = m ? 3000.0f + m->topSpeed * 220.0f + (m->type == CarType::Sports ? 14000.0f : 0.0f) + (m->type == CarType::SUV ? 4000.0f : 0.0f) : 6000.0f;
    if (v->police) base *= 0.6f;
    return int(base * clampf(v->health / 100.0f, 0.2f, 1.0f));
}
void rollCar(Vehicle* v) {
    if (v->rolled) return;
    v->rolled = true;
    Rng r(uint64_t(carId(v)) * 31 + 7);
    const CarModel* m = v->carModel();
    bool lux = m && (m->type == CarType::Sports || m->topSpeed > 58.0f);
    v->locked = r.chance(0.65f);
    v->alarm = r.chance(lux ? 0.85f : 0.45f);
    v->tracker = r.chance(lux ? 0.7f : 0.12f);
}

// ---------------------------------------------------------------------------------------------------------------
// hidden relics: 40 small jade-and-gold statuettes tucked away from the walkways (behind buildings, in yard corners,
// at the far ends of beaches and parks). No map markers: each glints only when you are close
static constexpr int kRelicCount = 40;
std::vector<vec3> relicPos;
Mesh relicMesh;
uint32_t relicTris = 0;
Material relicMat;

void buildRelics() {
    relicPos.clear();
    Rng r(7741);
    for (int tries = 0; tries < 40000 && int(relicPos.size()) < kRelicCount; tries++) {
        if (!nav.size()) break;
        const NavNode& nn = nav.node(int(r.next() % unsigned(nav.size())));
        float a = r.uniform() * TAU, d = r.range(14.0f, 40.0f);
        vec2 q = nn.p + vec2(std::cos(a), std::sin(a)) * d;
        if (city.onRoad(q, 2.5f) || city.isWater(q) || city.areaAt(q) == "ocean") continue;
        if (nav.nearest(q, 11.0f) >= 0) continue;                       // well off the beaten path
        float g0 = phys.groundHeight(nn.p.x, nn.p.y, 30.0f), g = phys.groundHeight(q.x, q.y, 30.0f);
        if (std::fabs(g - g0) > 1.2f) continue;                          // not on a roof or inside a building
        bool clash = false;
        for (const vec3& o : relicPos) if (length(vec2(o.x, o.z) - q) < 90.0f) { clash = true; break; }
        if (clash) continue;
        relicPos.push_back(vec3(q.x, g, q.y));
    }
    MeshBuilder mb;
    mb.color = vec4(0.05f, 0.42f, 0.3f, 1);     // jade body
    mb.box(vec3(0, 0.16f, 0), vec3(0.06f, 0, 0), vec3(0, 0.1f, 0), vec3(0, 0, 0.05f));
    mb.box(vec3(0, 0.3f, 0), vec3(0.045f, 0, 0), vec3(0, 0.045f, 0), vec3(0, 0, 0.045f));
    mb.color = vec4(0.95f, 0.7f, 0.25f, 1);     // gold base and crown
    mb.box(vec3(0, 0.03f, 0), vec3(0.09f, 0, 0), vec3(0, 0.03f, 0), vec3(0, 0, 0.09f));
    mb.box(vec3(0, 0.36f, 0), vec3(0.05f, 0, 0), vec3(0, 0.012f, 0), vec3(0, 0, 0.05f));
    relicMesh = mb.build();
    relicTris = uint32_t(mb.idx.size());
    relicMat = Material();
    relicMat.roughness = 0.25f; relicMat.metallic = 0.6f; relicMat.specular = 0.9f; relicMat.emission = 0.35f;
    if (life.relics.size() != size_t(kRelicCount)) life.relics.assign(size_t(kRelicCount), '0');
    std::fprintf(stderr, "relics placed: %zu\n", relicPos.size());
}

int relicsFound() const { int n = 0; for (char c : life.relics) n += c == '1'; return n; }

void updateRelics(vec3 here) {
    if (myCar) return;
    for (size_t i = 0; i < relicPos.size() && i < life.relics.size(); i++) {
        if (life.relics[i] == '1') continue;
        vec3 d = relicPos[i] - here; d.y = 0;
        if (length(d) > 1.3f) continue;
        life.relics[i] = '1';
        int n = relicsFound();
        int reward = 500 + (n % 10 == 0 ? 5000 : 0) + (n == kRelicCount ? 50000 : 0);
        money += reward;
        notify(std::string(L("Hidden relic found ", "لقيت تحفة مخفية ")) + std::to_string(n) + "/" + std::to_string(kRelicCount) + "  +$" + std::to_string(reward), 5.0f);
        lifeSave();
    }
}

void submitRelics() {
    float tt = t;
    for (size_t i = 0; i < relicPos.size() && i < life.relics.size(); i++) {
        if (life.relics[i] == '1') continue;
        if (length(relicPos[i] - cam.pos) > 35.0f) continue;              // tiny: only seen up close
        DrawItem d;
        d.mesh = &relicMesh; d.sub = {0, relicTris, 0}; d.mat = &relicMat;
        d.model = mat4::translate(relicPos[i] + vec3(0, 0.05f + 0.04f * std::sin(tt * 2.0f + float(i)), 0)) * mat4::rotateY(tt * 0.8f + float(i));
        d.hasBounds = true; d.bmin = relicPos[i] - vec3(0.2f); d.bmax = relicPos[i] + vec3(0.2f, 0.6f, 0.2f);
        R.submit(d);
    }
}

void lifeInit() {
    life.init();
    std::ifstream f(lifeSavePath());
    if (f) {
        std::stringstream ss;
        ss << f.rdbuf();
        life.deserialize(ss.str());
        if (life.wearing > 0) wearTop(life.wearing);
        if (player.body.look.female && life.makeup > 0) { Look l = player.body.look; l.rig = heroLook(1).rig; player.body.setLook(l, true); }
        if (!player.body.look.female && life.outfit > 0) wearOutfit(life.outfit);
        if (life.hairEthan > 0 || life.hairSofia > 0) { Look l = player.body.look; l.hairRig = heroLook(l.female ? 1 : 0).hairRig; player.body.setLook(l, true); }
    } else {
        life.muscle = player.body.look.muscle;
        life.fat = 0.15f + player.body.look.heavy / 1.5f;
    }
    for (int h = 0; h < 2; h++) homeDoor[h] = heroPos[h] + vec3(2.5f, 0, 2.5f);
    birds.init(city, 99);
    buildRelics();
    buildHome();
    hotelsInit();
}

void lifeSave() {
    std::ofstream f(lifeSavePath());
    f << life.serialize();
}

// ---------------------------------------------------------------------------------------------------------------
// input: the phone and menus take the controls while open
void lifeInput(Input& in) {
    bool use = in.use && !prevUse, ph = in.phone && !prevPhone;
    bool up = in.move.y > 0.5f && !prevUp, down = in.move.y < -0.5f && !prevDown;
    bool back = in.jump && !prevBack;
    prevUse = in.use; prevPhone = in.phone; prevUp = in.move.y > 0.5f; prevDown = in.move.y < -0.5f; prevBack = in.jump;
    bool pz = in.pause && !prevPause;
    prevPause = in.pause;
    if (pz) { settingsOpen = !settingsOpen; settingsSel = 0; phoneOpen = false; }
    if (settingsOpen) {
        bool select = use || (in.enter && !prevEnter);
        int tapped = settingsTap();
        if (tapped >= 0) { settingsSel = tapped; select = true; }
        settingsNav(up, down, select, back);
        if (in.enter) prevEnter = true;
        in = Input();
        return;
    }
    if (ph && deskMenu < 0 && chopMenu < 0 && hotelMenu < 0) { phoneOpen = !phoneOpen; phoneApp = 0; phoneSel = 0; }
    bool menu = phoneOpen || deskMenu >= 0 || chopMenu >= 0 || hotelMenu >= 0;
    if (menu) {
        bool select = use || (in.enter && !prevEnter);
        if (phoneOpen) phoneNav(up, down, select, back || ph);
        else if (deskMenu >= 0) deskNav(up, down, select, back);
        else if (hotelMenu >= 0) hotelNav(up, down, select, back);
        else chopNav(up, down, select, back);
        if (in.enter) prevEnter = true;   // the confirm key does not also get you out of the car
        in.move = vec2(); in.look = vec2(); in.action = false; in.jump = false; in.sprint = false; in.enter = false; in.use = false;
        if (myCar) in.jump = true;   // handbrake while you look at the phone
        return;
    }
    if (!life.canSprint() && !myCar && in.sprint) {
        in.sprint = false;
        if (tiredT <= 0) { notify(L("Too tired or hungry to sprint - eat or sleep", "تعبان أو جوعان - كل أو نام"), 4.0f); tiredT = 20.0f; }
    }
    if (breakT > 0 || robT >= 0) { in.move = vec2(); in.enter = false; }
    if (use) useAction();
}

// E: whatever is at hand
void useAction() {
    vec3 p = player.position();
    if (atHome) {
        for (auto& s : homeSpots)
            if (length(vec2(s.p.x - p.x, s.p.z - p.z)) < 1.7f) { homeUse(s.kind); return; }
        return;
    }
    if (inMarket) {
        for (auto& s : marketSpots)
            if (length(vec2(s.p.x - p.x, s.p.z - p.z)) < 1.7f) { marketUse(s.kind); return; }
        return;
    }
    if (inHotel) {
        for (auto& s : hotelSpots)
            if (length(vec2(s.p.x - p.x, s.p.z - p.z)) < 1.7f) { hotelUse(s.kind); return; }
        return;
    }
    if (!myCar && !tr.car && hotelNear >= 0) { hotelIdx = hotelNear; hotelMenu = 0; return; }
    if (!myCar && !tr.car && length(vec2(homeDoor[hero].x - p.x, homeDoor[hero].z - p.z)) < 2.2f) { enterHome(); return; }
    if (myCar && length(vec2(myCar->position().x - shop.pos.x, myCar->position().z - shop.pos.z)) < 8.0f && (myCar->stolen || myCar->tracker)) {
        chopMenu = 0;
        return;
    }
    if (!myCar && storeNear >= 0 && robT < 0) { startRobbery(storeNear); return; }
    // at the nose or the tail of a car: lift the bonnet / the boot lid (or drop it shut)
    if (!myCar && !tr.car) {
        bool done = false;
        carsNear(p, 6.0f, [&](Vehicle* c) { if (!done && std::fabs(c->speed()) < 1.0f) done = c->toggleLid(p); });
    }
}

// ---------------------------------------------------------------------------------------------------------------
// per frame
// ---------------------------------------------------------------------------------------------------------------
// story: the scene of a mission plays as subtitles; Ricky and Nuwair wait at the markers of the jobs they give
std::vector<SceneLine> sceneQ;
float sceneT = 0;
bool storyShot = false;   // test shot: hold the people and the line where the shot put them
float lineTime(const SceneLine& l) { return 2.4f + float((arabic() ? l.ar : l.en).size()) * (arabic() ? 0.035f : 0.055f); }
/// the body that says a line: the hero being played, or a story contact standing in the world
Human* speakerBody(const std::string& who) {
    if ((who == "ETHAN" && hero == 0) || (who == "SOFIA" && hero == 1)) return &player.body;
    auto it = contactNpc.find(who);
    return it != contactNpc.end() && it->second && contactShown[who] ? it->second.get() : nullptr;
}
/// the speaker's lips shape the words of the line (as shown, in the current language); the others look at them
void speakLine() {
    if (sceneQ.empty()) return;
    const SceneLine& l = sceneQ.front();
    Human* h = speakerBody(l.who);
    if (h) h->say(arabic() ? l.ar : l.en, lineTime(l) - 0.9f);
}
void playScene(const Mission& m) { sceneQ = m.scene; sceneT = 0; speakLine(); }
void updateScene(float dt) {
    if (sceneQ.empty() || storyShot) return;
    sceneT += dt;
    if (sceneT > lineTime(sceneQ.front())) { sceneQ.erase(sceneQ.begin()); sceneT = 0; speakLine(); }
}
void drawScene(float s) {
    if (sceneQ.empty() || !subtitles()) return;   // the lines are still spoken (lips) when subtitles are off
    const SceneLine& l = sceneQ.front();
    float W = float(R.width()), H = float(R.height());
    float a = clampf(std::min(sceneT * 4.0f, (lineTime(l) - sceneT) * 4.0f), 0, 1);
    std::string who = camp.speaker(l.who), line = arabic() ? l.ar : l.en;
    static const std::map<std::string, vec4> cols = {{"ETHAN", {0.55f, 0.8f, 1, 1}}, {"SOFIA", {1, 0.6f, 0.75f, 1}},
        {"RICKY", {1, 0.78f, 0.35f, 1}}, {"NUWAIR", {0.75f, 0.6f, 1, 1}}, {"KANE", {1, 0.4f, 0.35f, 1}}, {"VALE", {0.6f, 0.9f, 0.7f, 1}}, {"MAX", {0.55f, 0.7f, 0.95f, 1}}, {"JIM", {0.85f, 0.85f, 0.6f, 1}}};
    auto it = cols.find(l.who);
    vec4 c = it != cols.end() ? it->second : vec4(1, 1, 1, 1);
    c.w = a;
    float sz = 22 * s, lh = sz * 1.35f, maxW = std::min(W * 0.62f, 900 * s);
    std::string name = who + ": ";
    float ww = ui.measure(sz, name);
    // wrap the line by words; the speaker's name leads the first row
    std::vector<std::string> rows;
    std::string cur, word;
    auto push = [&](const std::string& wd) {
        std::string tryRow = cur.empty() ? wd : cur + " " + wd;
        float lim = maxW - (rows.empty() ? ww : 0);
        if (!cur.empty() && ui.measure(sz, tryRow) > lim) { rows.push_back(cur); cur = wd; }
        else cur = tryRow;
    };
    for (char ch : line) { if (ch == ' ') { if (!word.empty()) push(word); word.clear(); } else word += ch; }
    if (!word.empty()) push(word);
    if (!cur.empty()) rows.push_back(cur);
    float bw = 0;
    for (size_t i = 0; i < rows.size(); ++i) bw = std::max(bw, ui.measure(sz, rows[i]) + (i == 0 ? ww : 0));
    float h = lh * rows.size(), y = H - 120 * s - h, x0 = (W - bw) * 0.5f;
    ui.rect(x0 - 20 * s, y - 10 * s, bw + 40 * s, h + 16 * s, vec4(0, 0, 0, 0.55f * a), 8 * s);
    for (size_t i = 0; i < rows.size(); ++i) {
        float ry = y + lh * i, rw = ui.measure(sz, rows[i]) + (i == 0 ? ww : 0);
        float rx = (W - rw) * 0.5f;
        if (arabic()) {   // right to left: the name on the right
            if (i == 0) ui.text(rx + rw, ry, sz, who + ":", c, UI::Right, false);
            ui.text(rx + rw - (i == 0 ? ww : 0), ry, sz, rows[i], vec4(1, 1, 1, a), UI::Right, false);
        } else {
            if (i == 0) ui.text(rx, ry, sz, name, c, UI::Left, false);
            ui.text(rx + (i == 0 ? ww : 0), ry, sz, rows[i], vec4(1, 1, 1, a), UI::Left, false);
        }
    }
}

std::map<std::string, std::unique_ptr<Human>> contactNpc;
std::map<std::string, bool> contactShown;
void updateContacts(float dt) {
    if (storyShot) { for (auto& [w, h] : contactNpc) if (h) h->update(dt); return; }
    for (const char* who : {"RICKY", "NUWAIR"}) {
        auto& h = contactNpc[who];
        if (!h) {
            auto it = camp.cast.find(who);
            if (it == camp.cast.end() || it->second.model.empty()) continue;
            RigModel* rm = RigModel::get(it->second.model);
            if (!rm) continue;
            Look lk = Look::hero(std::string(who) == "NUWAIR" ? 1 : 0);
            lk.rig = it->second.model;
            lk.hairRig.clear();
            lk.height = rm->naturalHeight();
            h = std::make_unique<Human>();
            h->setLook(lk, true);
            h->faceAnim = true;
        }
        // the nearest job this person gives that can be started now (or the one in progress, at its first stop)
        int pick = -1;
        float best = 1e9f;
        vec3 here = myCar ? myCar->position() : player.position();
        for (size_t i = 0; i < camp.missions.size(); i++) {
            const Mission& m = camp.missions[i];
            if (m.contact != who) continue;
            bool ok = camp.active < 0 ? camp.available(int(i)) : (camp.active == int(i) && camp.stage <= 1);
            if (!ok) continue;
            float d = length(m.at[0] - here);
            if (d < best) { best = d; pick = int(i); }
        }
        contactShown[who] = pick >= 0 && best < 250.0f;
        if (!contactShown[who]) continue;
        const Mission& m = camp.missions[size_t(pick)];
        // beside the marker, facing whoever walks up to it
        vec3 at = m.at[0] + vec3(1.6f, 0, 0.8f);
        vec3 d = here - at;
        h->pos = vec3(at.x, m.at[0].y, at.z);
        h->yaw = std::atan2(d.x, d.z);
        h->update(dt);
    }
}
void submitContacts() {
    for (auto& [who, h] : contactNpc)
        if (h && contactShown[who] && length(h->pos - cam.pos) < 120.0f) h->submit(R);
}

void lifeUpdate(float dt, const Input& input) {
    hint.clear();
    updateScene(dt);
    updateContacts(dt);
    vec3 here = myCar ? myCar->position() : (myBoat ? myBoat->position() : player.position());
    // game time
    float dh = 0;
    if (lastHour >= 0) { dh = tod.hour - lastHour; if (dh < -12) dh += 24; if (dh < 0) dh = 0; }
    lastHour = tod.hour;
    gameClock += dh;
    int activity = player.swimming ? 3 : (!myCar && length(input.move) > 0.1f ? (input.sprint ? 2 : 1) : 0);
    life.update(dt, dh, activity);
    tiredT = std::max(0.0f, tiredT - dt);
    coopCooldown = std::max(0.0f, coopCooldown - dh);
    // body follows the fitness numbers
    if ((bodyT -= dt) <= 0) {
        bodyT = 4.0f;
        float heavy = clampf((life.fat - 0.15f) * 1.5f, 0, 1);
        Look l = player.body.look;
        if (std::fabs(l.heavy - heavy) > 0.08f || std::fabs(l.muscle - life.muscle) > 0.08f) {
            l.heavy = heavy; l.muscle = life.muscle;
            player.body.setLook(l, true);
        }
    }
    // needs warnings
    if ((smellT -= dt) <= 0) {
        smellT = 40.0f;
        // (no hunger / energy / hygiene needs: only health matters)
    }
    // reputation: people get out of your way
    if (!myCar && (fearT -= dt) <= 0) {
        fearT = 2.0f;
        float fr = life.fear();
        if (fr > 0.5f) crowd.alarm(player.position(), 3.0f + 9.0f * (fr - 0.5f) * 2.0f);
    }
    // car alarms: lights flash, people look round, it is reported
    for (auto& c : parked) {
        if (c->alarmT <= 0) continue;
        c->alarmT -= dt;
        c->lightsOn = std::fmod(t, 0.6f) < 0.3f;
        if (c->alarmT <= 0) c->lightsOn = false;
    }
    // breaking into a locked car
    if (breakT > 0) {
        breakT -= dt;
        hint = L("Breaking in...", "تكسير الشباك...");
        if (breakT <= 0 && breakCar) {
            Vehicle* c = breakCar;
            breakCar = nullptr;
            c->smash(9.5f, vec3(0.1f, 1.05f, -0.85f), vec3(0, 0, 1));
            c->locked = false;
            if (c->alarm) {
                c->alarmT = 25.0f;
                int w = witnesses(c->position(), 35.0f);
                crowd.alarm(c->position(), 18.0f);
                notify(L("Car alarm!", "إنذار السيارة!"), 3.0f);
                life.crime(1, c->position(), w, topColor(), carId(c), {"Car alarm goes off in a break-in", "إنذار سيارة يدوي بعد محاولة سرقة"});
            }
            toggleCar();
        }
    }
    // robbery in progress
    if (robT >= 0) {
        const Store& s = stores.list[size_t(robStore)];
        if (myCar || length(vec2(s.door.x - player.position().x, s.door.z - player.position().z)) > 4.0f) {
            notify(L("Robbery abandoned", "تركت السرقة"), 3.0f);
            robT = -1;
        } else {
            robT += dt;
            hint = L("Robbing the till...", "تسرق الكاشير...");
            if (robT >= 4.0f) {
                int lo[5] = {600, 300, 200, 500, 900}, hi[5] = {1500, 900, 700, 1200, 2200};
                int k = int(s.kind);
                int cash = lo[k] + lifeRng.below(hi[k] - lo[k]);
                money += cash;
                int w = witnesses(s.door, 30.0f) + 1;
                life.crime(s.kind == StoreKind::Guns ? 3 : 2, s.door, w, topColor(), -1,
                           {"Armed robbery at " + s.name + " - suspect wore a " + topName(topColor(), false) + " top",
                            "سطو مسلح على " + s.nameAr + " - المشتبه يلبس " + topName(topColor(), true)});
                robbedAt[robStore] = gameClock;
                crowd.alarm(s.door, 40.0f);
                birds.scare(s.door, 30.0f);
                notify(std::string(L("You took $", "أخذت $")) + std::to_string(cash), 5.0f);
                robT = -1;
            }
        }
    }
    // police: evidence and search area
    {
        int car = myCar ? carId(myCar) : -1;
        life.heat.tracked = myCar && myCar->stolen && myCar->tracker;
        bool seen = life.police(dt, here, topColor(), car, lifeRng);
        if (life.heat.stars > 0 && lastStars == 0) notify(L("Police are looking for you", "الشرطة تدور عليك"), 4.0f);
        if (seen && !wasSeen && life.heat.unseen == 0) notify(L("The police spotted you!", "الشرطة شافتك!"), 3.0f);
        if (!seen && wasSeen && life.heat.unseen > 4.0f) {
            notify(L("You're out of sight - leave the search area or change clothes", "اختفيت - اطلع من منطقة البحث أو غير ملابسك"), 5.0f);
            wasSeen = false;
        }
        if (seen) wasSeen = true;
        if (life.heat.stars == 0 && lastStars > 0) notify(L("The police lost you", "الشرطة فقدت أثرك"), 4.0f);
        {   // the record moving between levels is told to the player
            int t = life.recordTier();
            if (lastRecordTier >= 0 && t != lastRecordTier) {
                static const char* en[] = {"clean", "minor offences", "known to the police", "dangerous", "most wanted"};
                static const char* ar[] = {"نظيف", "مخالفات بسيطة", "معروف عند الشرطة", "خطير", "المطلوب الأول"};
                notify(std::string(t > lastRecordTier ? L("Criminal record worse: ", "سجلك الإجرامي زاد: ") : L("Criminal record eased: ", "سجلك الإجرامي خف: ")) + L(en[t], ar[t]), 5.0f);
            }
            lastRecordTier = t;
        }
        lastStars = life.heat.stars;
        wanted = life.heat.stars;
        updateCops(dt);
    }
    updateHealth(dt);
    updateRelics(here);
    // birds
    {
        float threat = (input.sprint && !myCar) ? 1.0f : (myCar ? clampf(std::fabs(myCar->speed()) / 10.0f, 0, 1) : 0.2f);
        birds.update(dt, here, threat, [this](float x, float z) { return phys.groundHeight(x, z, 30.0f); });
    }
    // prompts
    if (hint.empty() && !phoneOpen) {
        vec3 p = player.position();
        if (atHome) {
            static const char* en[7] = {"E  Leave", "E  Sleep 8 hours", "E  Shower", "E  Change clothes", "E  Work out (30 min)", "E  Eat ($8)", "E  Customise home"};
            static const char* ar[7] = {"E  اطلع", "E  نام 8 ساعات", "E  تروش", "E  غير ملابسك", "E  تمرن (30 دقيقة)", "E  كل ($8)", "E  عدل البيت"};
            for (auto& s : homeSpots) if (length(vec2(s.p.x - p.x, s.p.z - p.z)) < 1.7f) { hint = L(en[s.kind], ar[s.kind]); break; }
        } else if (inMarket) {
            for (auto& s : marketSpots) if (length(vec2(s.p.x - p.x, s.p.z - p.z)) < 1.7f) { hint = marketHint(s.kind); break; }
        } else if (inHotel) {
            static const char* en[6] = {"E  Check out", "E  Sleep 8 hours", "E  Shower / bath", "E  Minibar ($15)", "E  Room service ($45)", "E  Change clothes"};
            static const char* ar[6] = {"E  اطلع من الفندق", "E  نام 8 ساعات", "E  تروش / حمام", "E  الميني بار ($15)", "E  روم سيرفس ($45)", "E  غير ملابسك"};
            for (auto& s : hotelSpots) if (length(vec2(s.p.x - p.x, s.p.z - p.z)) < 1.7f) { hint = L(en[s.kind], ar[s.kind]); break; }
        } else if (!myCar && length(vec2(homeDoor[hero].x - p.x, homeDoor[hero].z - p.z)) < 2.2f) hint = L("E  Enter your apartment", "E  ادخل شقتك");
        else if (myCar && length(vec2(myCar->position().x - shop.pos.x, myCar->position().z - shop.pos.z)) < 8.0f && (myCar->stolen || myCar->tracker))
            hint = L("E  Chop shop: sell, strip or untrack this car", "E  التشليح: بيع أو فك أو شيل التتبع");
    }
    hotelPrompt(player.position());
    // save now and then
    if ((saveT += dt) > 60.0f) { saveT = 0; lifeSave(); }
}

std::string topName(vec3 c, bool ar) const {
    int best = 0;
    float bd = 1e9f;
    for (int i = 0; i < kTopCount; i++) { float d = length(kTopColors[i] - c); if (d < bd) { bd = d; best = i; } }
    return ar ? kTopNamesAr[best] : kTopNames[best];
}

void startRobbery(int i) {
    auto it = robbedAt.find(i);
    if (it != robbedAt.end() && gameClock - it->second < 24.0f) { notify(L("This place was hit today - come back tomorrow", "المحل انسرق اليوم - تعال بكرة"), 3.0f); return; }
    robT = 0;
    robStore = i;
    crowd.alarm(stores.list[size_t(i)].door, 20.0f);
    notify(L("Hands up! Empty the register!", "ارفع يدك! فضّي الكاشير!"), 3.0f);
}

// ---------------------------------------------------------------------------------------------------------------
// police patrol cars: they drive to where you were last seen and chase you when they see you
vec3 roadPointNear(vec3 p, float lo, float hi) {
    vec3 best = p;
    float be = 1e9f;
    for (int k = 0; k < 60; k++) {
        const auto& rd = city.roads[size_t(lifeRng.below(int(city.roads.size())))];
        if (rd.highway || rd.pts.empty()) continue;
        vec2 q = rd.pts[size_t(lifeRng.below(int(rd.pts.size())))];
        float d = length(q - vec2(p.x, p.z)), e = d < lo ? lo - d : (d > hi ? d - hi : 0);
        if (city.isWater(q)) continue;
        if (e < be) { be = e; best = vec3(q.x, 0, q.y); if (e == 0) break; }
    }
    return best;
}

// ---------------------------------------------------------------------------------------------------------------
// health and armour: crashes and police fire hurt, armour soaks damage first, health creeps back to half on its own
float hp = 100, armor = 0, hurtFlash = 0, lastCarHp = -1, downT = -1;
void hurt(float d) {
    if (downT >= 0 || d <= 0) return;
    float soak = std::min(armor, d * 0.7f);
    armor -= soak;
    hp = std::max(0.0f, hp - (d - soak));
    hurtFlash = 1.0f;
}
void updateHealth(float dt) {
    hurtFlash = std::max(0.0f, hurtFlash - dt * 1.5f);
    if (downT >= 0) {
        // knocked out: wake up at the start of the city a little poorer, with the heat gone
        downT += dt;
        if (downT > 3.0f) {
            if (myCar) toggleCar();
            int bill = std::min(money, 500);
            money -= bill;
            life.heat = Heat();
            life.record = clampf(life.record + 6.0f, 0, 100);   // the arrest goes on file
            player.spawn(phys, city.spawn + vec3(0, 0.5f, 0), heroLook(hero));
            hp = 100; armor = 0; downT = -1; lastCarHp = -1;
            notify(std::string(L("You woke up at the clinic - bill $", "صحيت في العيادة - الفاتورة $")) + std::to_string(bill), 6.0f);
        }
        return;
    }
    // crashes: the car's damage passes on to the people in it
    if (myCar) {
        if (lastCarHp >= 0 && myCar->health < lastCarHp - 0.5f) hurt((lastCarHp - myCar->health) * 0.6f);
        lastCarHp = myCar->health;
    } else lastCarHp = -1;
    // police at three stars and up open fire when they can see you and are close
    if (life.heat.stars >= 3 && life.heat.unseen < 1.0f) {
        vec3 me = myCar ? myCar->position() : player.position();
        for (Vehicle* c : cops)
            if (c != myCar && length(c->position() - me) < 35.0f) hurt(dt * (myCar ? 3.0f : 7.0f));
    }
    if (hp < 50) hp = std::min(50.0f, hp + dt * 0.8f);
    if (hp <= 0) { downT = 0; notify(L("You're down", "سقطت"), 3.0f); }
}

void updateCops(float dt) {
    vec3 me = myCar ? myCar->position() : player.position();
    int want = (atHome || inHotel || inMarket) ? 0 : std::min(3, std::max(0, life.heat.stars - 1));
    copT -= dt;
    if (int(cops.size()) < want && copT <= 0) {
        copT = 6.0f;
        vec3 at = roadPointNear(life.heat.lastSeen, 90.0f, 170.0f);
        parked.emplace_back(new Vehicle());
        parked.back()->create(phys, CarType::Police, at + vec3(0, 0.3f, 0), lifeRng.range(0, TAU), vec3(0.9f, 0.9f, 0.9f), true, "police");
        parked.back()->police = true;
        parked.back()->rolled = true;
        cops.push_back(parked.back().get());
    }
    for (size_t i = 0; i < cops.size(); i++) {
        Vehicle* c = cops[i];
        bool gone = (want == 0 && length(c->position() - cam.pos) > 60.0f) || length(c->position() - me) > 400.0f;
        if (gone && c != myCar) {
            parked.erase(std::remove_if(parked.begin(), parked.end(), [c](const std::unique_ptr<Vehicle>& v) { return v.get() == c; }), parked.end());
            cops.erase(cops.begin() + long(i));
            i--;
            continue;
        }
        if (c == myCar) continue;   // you stole a police car
        c->lightsOn = std::fmod(t * 2.0f + float(i), 1.0f) < 0.5f;
        if (want == 0) { c->drive(0, 0, true); continue; }
        // drive at the target: you if they can see you, else the last place you were seen
        vec3 target = life.heat.unseen < 2.0f ? me : life.heat.lastSeen;
        vec3 d = target - c->position();
        float dist = length(vec2(d.x, d.z));
        vec3 f = c->forward(), rt(-f.z, 0, f.x);
        float side = dot(normalize(vec3(d.x, 0, d.z) + vec3(1e-4f, 0, 0)), rt), ahead = dot(normalize(vec3(d.x, 0, d.z) + vec3(1e-4f, 0, 0)), f);
        float steer = clampf(side * 2.2f, -1, 1);
        float thr = dist > 25.0f ? 1.0f : (dist > 9.0f ? 0.5f : 0.0f);
        if (ahead < -0.2f) { thr = dist > 15.0f ? 0.7f : -0.6f; steer = side > 0 ? 1.0f : -1.0f; }
        c->drive(thr, steer, dist < 7.0f);
        // busted: a cop right beside you while they can see you, on foot or stopped in a car (they pull you out).
        // Everything on you that the law takes is confiscated: all the cash you carry, the gun and its ammunition
        bool stoppedInCar = myCar && !myBoat && std::fabs(myCar->speed()) < 1.5f;
        if ((!myCar || stoppedInCar) && dist < 6.5f && life.heat.unseen < 1.0f && std::fabs(c->speed()) < 4.0f) {
            if (stoppedInCar) toggleCar();   // dragged out of the car
            int cash = money;
            int rounds = ammo + ammoReserve;
            money = 0;
            ammo = 0; ammoReserve = 0; reloadT = 0;
            life.heat = Heat();
            std::string msg = std::string(L("BUSTED - confiscated: $", "انمسكت - صادروا: $")) + std::to_string(cash);
            if (rounds > 0) msg += L(", your pistol and ", "، مسدسك و") + std::to_string(rounds) + L(" rounds", " طلقة");
            notify(msg, 7.0f);
            break;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------
// car theft hook (called from toggleCar before getting in): true = the entry is handled here
bool theftBeforeEnter(Vehicle* best, bool carjack) {
    if (best->owned || best->stolen) return false;
    vec3 p = player.position();
    if (carjack) {
        best->rolled = true;
        best->stolen = true;
        best->tracker = lifeRng.chance(0.2f);
        life.crime(2, p, witnesses(p, 35.0f) + 1, topColor(), carId(best), {"Carjacking in broad daylight", "سرقة سيارة بالقوة في وضح النهار"});
        return false;
    }
    rollCar(best);
    if (best->locked && breakT <= 0) {
        breakT = 1.2f;
        breakCar = best;
        vec3 d = best->position() - p;
        player.body.yaw = std::atan2(d.x, d.z);
        return true;
    }
    best->stolen = true;
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// chop shop
void chopNav(bool up, bool down, bool select, bool back) {
    if (back || !myCar) { chopMenu = -1; return; }
    if (up) chopMenu = (chopMenu + 3) % 4;
    if (down) chopMenu = (chopMenu + 1) % 4;
    if (!select) return;
    Vehicle* c = myCar;
    int v = carValue(c);
    float bonus = 1.0f + (life.reputation > 50 ? 0.2f : 0.0f) + (life.contact("MARCO") ? life.contact("MARCO")->friendship / 400.0f : 0.0f);
    if (chopMenu == 0) {
        int price = int(v * 0.45f * bonus);
        money += price;
        if (life.heat.descCar == carId(c)) life.heat.descCar = -1;
        toggleCar(true);
        parked.erase(std::remove_if(parked.begin(), parked.end(), [c](const std::unique_ptr<Vehicle>& x) { return x.get() == c; }), parked.end());
        cops.erase(std::remove(cops.begin(), cops.end(), c), cops.end());
        life.friendship("MARCO", 3);
        notify(std::string(L("Car sold to Marco: +$", "بعت السيارة لماركو: +$")) + std::to_string(price), 5.0f);
    } else if (chopMenu == 1) {
        int price = int(v * 0.2f * bonus);
        money += price;
        c->health = std::min(c->health, 35.0f);
        life.friendship("MARCO", 1);
        notify(std::string(L("Parts stripped and sold: +$", "فكيت القطع وبعتها: +$")) + std::to_string(price), 5.0f);
    } else if (chopMenu == 2) {
        if (!c->tracker) notify(L("This car has no tracker", "هذي السيارة ما فيها تتبع"), 3.0f);
        else if (money < 600) notify(L("Not enough money", "لا يوجد مال كافٍ"), 3.0f);
        else { money -= 600; c->tracker = false; if (life.heat.descCar == carId(c)) life.heat.descCar = -1; notify(L("Tracker removed -$600", "شلت جهاز التتبع -$600"), 4.0f); }
    }
    chopMenu = -1;
}

// ---------------------------------------------------------------------------------------------------------------
// home: an apartment (built away from the city; you go in through your door in the street)
Material* homeMat(vec3 c, float rough, float metal = 0, float opacity = 1, float emission = 0) {
    homeMats.emplace_back(new Material());
    Material* m = homeMats.back().get();
    m->tint = lin(c); m->roughness = rough; m->metallic = metal; m->opacity = opacity;
    if (emission > 0) { m->emissive = TextureCache::solid(255, 255, 255); m->emission = emission; m->castShadow = false; }
    if (opacity < 1) { m->twoSided = true; m->castShadow = false; }
    return m;
}

void buildHome() {
    homeParts.clear();
    homeMats.clear();
    homeSpots.clear();
    homeLamps.clear();
    static const vec3 walls[6] = {{0.93f, 0.91f, 0.86f}, {0.55f, 0.66f, 0.72f}, {0.86f, 0.72f, 0.6f}, {0.42f, 0.5f, 0.42f}, {0.25f, 0.27f, 0.3f}, {0.95f, 0.8f, 0.78f}};
    static const vec3 floors[3] = {{0.45f, 0.3f, 0.18f}, {0.82f, 0.82f, 0.8f}, {0.6f, 0.55f, 0.48f}};
    static const float floorRough[3] = {0.45f, 0.18f, 1.0f};
    int lvl = life.homeFurniture;
    Material* wall = homeMat(walls[life.homeWall % 6], 0.9f);
    Material* floor = homeMat(floors[life.homeFloor % 3], floorRough[life.homeFloor % 3]);
    Material* ceil = homeMat({0.96f, 0.96f, 0.95f}, 0.95f);
    Material* wood = homeMat(lvl >= 2 ? vec3(0.2f, 0.12f, 0.07f) : vec3(0.55f, 0.4f, 0.26f), 0.5f);
    Material* fabric = homeMat(lvl == 0 ? vec3(0.45f, 0.45f, 0.48f) : (lvl == 1 ? vec3(0.2f, 0.32f, 0.45f) : vec3(0.55f, 0.45f, 0.35f)), 0.95f);
    Material* sheet = homeMat({0.94f, 0.94f, 0.92f}, 0.9f);
    Material* blanket = homeMat(lvl >= 1 ? vec3(0.6f, 0.2f, 0.22f) : vec3(0.35f, 0.4f, 0.5f), 0.95f);
    Material* metal = homeMat({0.75f, 0.76f, 0.78f}, 0.3f, 1.0f);
    Material* black = homeMat({0.03f, 0.03f, 0.035f}, 0.35f);
    Material* white = homeMat({0.92f, 0.92f, 0.92f}, 0.25f);
    Material* glass = homeMat({0.8f, 0.9f, 0.95f}, 0.05f, 0, 0.25f);
    Material* screen = homeMat({0.08f, 0.16f, 0.32f}, 0.2f, 0, 1, 0.5f);
    Material* lamp = homeMat({1.0f, 0.93f, 0.8f}, 0.5f, 0, 1, 3.0f);
    Material* plant = homeMat({0.15f, 0.42f, 0.16f}, 0.8f);
    Material* rug = homeMat(lvl >= 2 ? vec3(0.55f, 0.15f, 0.12f) : vec3(0.75f, 0.7f, 0.6f), 1.0f);
    Material* mat = homeMat({0.1f, 0.35f, 0.3f}, 0.9f);
    soft::texture(sheet, "fab_linen", 0.35f, true);
    soft::texture(blanket, "fab_linen", 0.35f, true);
    soft::texture(fabric, "fab_uphol", 0.4f, true);
    soft::texture(rug, "fab_carpet", 0.6f, true);
    soft::texture(wood, "wood_dark", 0.9f, false);
    wood->tint = lvl >= 2 ? vec3(0.8f, 0.75f, 0.7f) : vec3(1.0f, 1.0f, 1.0f);
    wood->roughness = 0.8f;
    std::map<Material*, MeshBuilder> b;
    vec3 O = homeOrigin;
    auto box = [&](Material* m, vec3 c, vec3 h, bool solid = false) {
        size_t from = b[m].v.size();
        b[m].box(O + c, vec3(h.x, 0, 0), vec3(0, h.y, 0), vec3(0, 0, h.z));
        soft::metricUV(b[m], from);
        if (solid && !homeSolid) phys.addStaticBox(O + c, h);
    };
    const float W = 7.0f, D = 5.0f, H = 3.3f;
    // shell: floor, ceiling, four walls (thick, solid), skirting
    box(floor, {0, -0.1f, 0}, {W, 0.1f, D}, true);
    box(ceil, {0, H + 0.1f, 0}, {W, 0.1f, D});   // not solid: the feet probe the ground from above
    box(wall, {0, H * 0.5f, D + 0.15f}, {W + 0.3f, H * 0.5f + 0.2f, 0.15f}, true);
    box(wall, {0, H * 0.5f, -D - 0.15f}, {W + 0.3f, H * 0.5f + 0.2f, 0.15f}, true);
    box(wall, {W + 0.15f, H * 0.5f, 0}, {0.15f, H * 0.5f + 0.2f, D}, true);
    box(wall, {-W - 0.15f, H * 0.5f, 0}, {0.15f, H * 0.5f + 0.2f, D}, true);
    for (float z : {-D + 0.03f, D - 0.03f}) box(white, {0, 0.06f, z}, {W, 0.06f, 0.03f});
    // a window with the city at night painted as a glowing panel
    box(black, {0, 1.8f, D - 0.02f}, {1.6f, 0.9f, 0.03f});
    box(screen, {0, 1.8f, D - 0.09f}, {1.5f, 0.8f, 0.01f});
    // front door (exit)
    box(wood, {0, 1.05f, -D + 0.05f}, {0.5f, 1.05f, 0.05f});
    box(metal, {0.38f, 1.0f, -D + 0.12f}, {0.03f, 0.03f, 0.06f});
    homeSpots.push_back({O + vec3(0, 0, -D + 1.0f), 0});
    // bed: frame, mattress, sheet, blanket, pillows, side tables with lamps
    {   // a soft bed (soft::bed), head against the back wall, lying toward the room
        Material* pillowM = homeMat({0.96f, 0.96f, 0.95f}, 0.9f);
        Material* throwM = homeMat(lvl >= 2 ? vec3(0.75f, 0.62f, 0.38f) : vec3(0.85f, 0.83f, 0.78f), 0.95f);
        soft::texture(pillowM, "fab_linen", 0.3f, true);
        soft::texture(throwM, "fab_knit", 0.22f, true);
        soft::BedMats bm{&b[fabric], &b[sheet], &b[sheet], &b[blanket], &b[pillowM], &b[throwM], &b[fabric], &b[wood], &b[wood]};
        soft::bed(bm, mat4::translate(O + vec3(-5.0f, 0, 4.5f)) * mat4::rotateY(PI * 0.5f), 1.5f, 1.0f, 2.2f);
        if (!homeSolid) phys.addStaticBox(O + vec3(-5.0f, 0.3f, 2.9f), vec3(1.05f, 0.3f, 1.6f));
    }
    for (float x : {-6.45f, -3.55f}) { box(wood, {x, 0.28f, 4.3f}, {0.28f, 0.28f, 0.25f}); box(lamp, {x, 0.75f, 4.3f}, {0.1f, 0.18f, 0.1f}); }
    homeSpots.push_back({O + vec3(-5.0f, 0, 1.0f), 1});
    // shower: tray, glass walls, head; a sink
    box(white, {5.9f, 0.05f, 3.9f}, {0.9f, 0.05f, 0.9f});
    box(glass, {5.0f, 1.1f, 3.9f}, {0.02f, 1.05f, 0.9f});
    box(glass, {5.9f, 1.1f, 3.0f}, {0.9f, 1.05f, 0.02f});
    box(metal, {6.6f, 2.1f, 4.6f}, {0.12f, 0.02f, 0.12f});
    box(white, {6.7f, 0.85f, 1.8f}, {0.25f, 0.08f, 0.35f}, true);
    box(metal, {6.85f, 1.05f, 1.8f}, {0.03f, 0.12f, 0.03f});
    homeSpots.push_back({O + vec3(5.9f, 0, 2.3f), 2});
    // wardrobe
    box(wood, {6.55f, 1.1f, -1.2f}, {0.4f, 1.1f, 1.0f}, true);
    box(metal, {6.13f, 1.1f, -1.25f}, {0.02f, 0.15f, 0.02f});
    box(metal, {6.13f, 1.1f, -1.15f}, {0.02f, 0.15f, 0.02f});
    homeSpots.push_back({O + vec3(5.4f, 0, -1.2f), 3});
    // workout corner: mat, bench, dumbbells, a bar
    box(mat, {-5.2f, 0.01f, -2.6f}, {1.1f, 0.01f, 0.7f});
    box(black, {-5.2f, 0.45f, -2.6f}, {0.8f, 0.06f, 0.17f}, true);
    for (float x : {-5.8f, -4.6f}) box(metal, {x, 0.22f, -2.6f}, {0.04f, 0.22f, 0.12f});
    for (float x : {-6.2f, -4.2f}) { box(black, {x, 0.08f, -3.5f}, {0.08f, 0.08f, 0.08f}); box(black, {x + 0.3f, 0.08f, -3.5f}, {0.08f, 0.08f, 0.08f}); box(metal, {x + 0.15f, 0.08f, -3.5f}, {0.15f, 0.02f, 0.02f}); }
    homeSpots.push_back({O + vec3(-5.2f, 0, -1.6f), 4});
    // kitchen: counter, sink, stove, fridge
    box(white, {2.2f, 0.45f, 4.6f}, {1.8f, 0.45f, 0.35f}, true);
    box(black, {2.2f, 0.92f, 4.6f}, {1.82f, 0.02f, 0.37f});
    box(metal, {1.4f, 0.93f, 4.6f}, {0.3f, 0.01f, 0.22f});
    box(black, {3.0f, 0.94f, 4.6f}, {0.35f, 0.01f, 0.25f});
    box(lvl >= 1 ? metal : white, {4.4f, 0.95f, 4.55f}, {0.42f, 0.95f, 0.38f}, true);
    homeSpots.push_back({O + vec3(3.6f, 0, 3.7f), 5});
    // living room: sofa, coffee table, rug, TV
    box(rug, {0, 0.005f, -0.8f}, {lvl >= 1 ? 2.2f : 1.6f, 0.005f, 1.4f});
    box(fabric, {0, 0.25f, -2.6f}, {1.5f, 0.25f, 0.45f}, true);
    box(fabric, {0, 0.65f, -3.0f}, {1.5f, 0.4f, 0.12f});
    for (float x : {-1.55f, 1.55f}) box(fabric, {x, 0.4f, -2.65f}, {0.12f, 0.4f, 0.5f});
    box(wood, {0, 0.22f, -1.2f}, {0.7f, 0.04f, 0.4f});
    for (float x : {-0.6f, 0.6f}) for (float z : {-1.5f, -0.9f}) box(wood, {x, 0.1f, z}, {0.03f, 0.1f, 0.03f});
    float tvW = lvl >= 2 ? 1.3f : (lvl == 1 ? 0.95f : 0.7f);
    box(wood, {0, 0.25f, 0.9f}, {1.2f, 0.25f, 0.3f}, true);
    box(black, {0, 1.0f + tvW * 0.3f, 0.95f}, {tvW, tvW * 0.56f, 0.03f});
    box(screen, {0, 1.0f + tvW * 0.3f, 0.91f}, {tvW * 0.95f, tvW * 0.52f, 0.005f});
    // desk with a laptop (home menu)
    box(wood, {-1.8f, 0.75f, 4.6f}, {0.7f, 0.03f, 0.35f}, true);
    for (float x : {-2.4f, -1.2f}) box(wood, {x, 0.37f, 4.6f}, {0.03f, 0.37f, 0.3f});
    box(black, {-1.8f, 0.8f, 4.55f}, {0.2f, 0.01f, 0.14f});
    box(screen, {-1.8f, 0.93f, 4.68f}, {0.2f, 0.13f, 0.005f});
    homeSpots.push_back({O + vec3(-1.8f, 0, 3.8f), 6});
    // décor by level
    if (lvl >= 1) {
        for (vec3 pp : {vec3(-6.5f, 0, -4.4f), vec3(6.5f, 0, -4.4f), vec3(-0.9f, 0, 4.6f)}) { box(white, pp + vec3(0, 0.25f, 0), {0.2f, 0.25f, 0.2f}); box(plant, pp + vec3(0, 0.85f, 0), {0.35f, 0.4f, 0.35f}); }
        box(wood, {-6.75f, 1.1f, 0.6f}, {0.22f, 1.1f, 0.9f}, true);
        for (int sh = 0; sh < 4; sh++) box(fabric, {-6.6f, 0.4f + sh * 0.5f, 0.6f}, {0.08f, 0.15f, 0.75f});
    }
    if (lvl >= 2) {
        for (float x : {-3.0f, 3.0f}) { box(black, {x, 1.8f, -D + 0.04f}, {0.6f, 0.45f, 0.02f}); box(blanket, {x, 1.8f, -D + 0.06f}, {0.52f, 0.37f, 0.005f}); }
        box(lamp, {0, H - 0.02f, 0}, {W - 0.6f, 0.01f, 0.04f});   // LED strip
    }
    for (vec3 l : {vec3(-4, H - 0.05f, 1.5f), vec3(0, H - 0.05f, -1), vec3(4, H - 0.05f, 2)}) {
        box(lamp, l, {0.25f, 0.03f, 0.25f});
        PointLight pl;
        pl.pos = O + l - vec3(0, 0.3f, 0);
        pl.radius = 9.0f;
        pl.color = vec3(30.0f, 27.0f, 22.0f);
        homeLamps.push_back(pl);
    }
    homeSolid = true;
    for (auto& [m, mb] : b) {
        HomePart p;
        p.mesh = mb.build();
        p.mat = m;
        p.n = uint32_t(mb.idx.size());
        homeParts.push_back(std::move(p));
    }
}

void enterHome() {
    atHome = true;
    player.body.pos = homeOrigin + vec3(0, 0.05f, -3.6f);
    player.body.yaw = 0;
    rig.yaw = 0;
    notify(L("Home sweet home", "البيت"), 3.0f);
}

void leaveHome() {
    atHome = false;
    player.body.pos = homeDoor[hero] + vec3(0, 0.1f, 0);
    lifeSave();
}

void advanceHours(float h) {
    tod.hour = std::fmod(tod.hour + h, 24.0f);
    lastHour = tod.hour;
    gameClock += h;
}

void homeUse(int kind) {
    switch (kind) {
        case 0: leaveHome(); break;
        case 1:
            life.sleep(8);
            advanceHours(8);
            if (life.heat.stars > 0) life.heat = Heat();   // they gave up while you slept
            lifeSave();
            notify(L("You slept 8 hours - progress saved", "نمت 8 ساعات - تم الحفظ"), 4.0f);
            break;
        case 2: life.shower(); advanceHours(0.25f); notify(L("Fresh and clean", "تروشت ونظفت"), 3.0f); break;
        case 3: {
            if (!player.body.look.female && life.outfitsOwned > 0) {
                int o = (life.outfit + 1) % (life.outfitsOwned + 1);
                wearOutfit(o);
                notify(std::string(L("Changed into: ", "\xd9\x84\xd8\xa8\xd8\xb3\xd8\xaa: ")) + L(kOutfitNames[o], kOutfitNamesAr[o]), 3.0f);
                break;
            }
            if (life.wardrobe.size() < 2) { notify(L("Buy more clothes at a clothes store", "اشتر ملابس من محل الملابس"), 3.0f); break; }
            int cur = 0;
            for (size_t i = 0; i < life.wardrobe.size(); i++) if (life.wardrobe[i] == life.wearing) cur = int(i);
            int next = life.wardrobe[size_t(cur + 1) % life.wardrobe.size()];
            wearTop(next);
            notify(std::string(L("Changed into: ", "لبست: ")) + L(kTopNames[next], kTopNamesAr[next]), 3.0f);
            break;
        }
        case 4:
            life.workout(30);
            advanceHours(0.5f);
            life.friendship("SAM", 1);
            notify(L("Workout done: muscle up, fat down", "خلصت التمرين: عضلات أكثر ودهون أقل"), 3.0f);
            break;
        case 5:
            if (money < 8) { notify(L("Not enough money", "لا يوجد مال كافٍ"), 3.0f); break; }
            money -= 8;
            life.eat(0.5f);
            advanceHours(0.3f);
            notify(L("You ate", "أكلت"), 2.5f);
            break;
        case 6: deskMenu = 0; break;
    }
}

void deskNav(bool up, bool down, bool select, bool back) {
    if (back) { deskMenu = -1; return; }
    if (up) deskMenu = (deskMenu + 3) % 4;
    if (down) deskMenu = (deskMenu + 1) % 4;
    if (!select) return;
    auto pay = [&](int c) { if (money < c) { notify(L("Not enough money", "لا يوجد مال كافٍ"), 3.0f); return false; } money -= c; return true; };
    if (deskMenu == 0 && pay(150)) life.homeWall = (life.homeWall + 1) % 6;
    else if (deskMenu == 1 && pay(300)) life.homeFloor = (life.homeFloor + 1) % 3;
    else if (deskMenu == 2) {
        if (life.homeFurniture >= 2) notify(L("Already the best furniture", "عندك أفضل أثاث"), 3.0f);
        else if (pay(life.homeFurniture == 0 ? 2000 : 6000)) life.homeFurniture++;
    } else if (deskMenu == 3) { deskMenu = -1; return; }
    buildHome();
    lifeSave();
}

// ---------------------------------------------------------------------------------------------------------------
// phone
std::vector<int> availableTalks() const {
    std::vector<int> v;
    const char* self = hero == 0 ? "ETHAN" : "SOFIA";
    for (size_t i = 0; i < life.talks.size(); i++) {
        const Conversation& c = life.talks[i];
        if (c.done || c.contact == self) continue;
        float fr = (c.contact == "SOFIA" || c.contact == "ETHAN") ? life.affinity : 100.0f;
        if (fr < c.minFriendship) continue;
        v.push_back(int(i));
    }
    return v;
}

int phoneRows() const {
    switch (phoneApp) {
        case 0: return 5;
        case 1: return std::max(1, int(availableTalks().size()));
        case 2: return talkIdx >= 0 ? int(life.talks[size_t(talkIdx)].nodes[size_t(talkNode)].choices.size()) : 0;
        case 3: return 1 + int(life.feed.size());
        case 4: return int(life.contacts.size());
        case 6: return 1;
        default: return 1;
    }
}

void phoneNav(bool up, bool down, bool select, bool back) {
    int n = std::max(1, phoneRows());
    if (up) phoneSel = (phoneSel + n - 1) % n;
    if (down) phoneSel = (phoneSel + 1) % n;
    if (back) {
        if (phoneApp == 0) phoneOpen = false;
        else { phoneApp = phoneApp == 2 ? 1 : 0; phoneSel = 0; }
        return;
    }
    if (!select) return;
    switch (phoneApp) {
        case 0: phoneApp = phoneSel == 4 ? 6 : phoneSel + 1 + (phoneSel >= 1 ? 1 : 0); phoneSel = 0; break;   // messages, social, contacts, status, settings
        case 1: {
            auto v = availableTalks();
            if (v.empty()) break;
            talkIdx = v[size_t(phoneSel) % v.size()];
            talkNode = 0;
            phoneApp = 2;
            phoneSel = 0;
            break;
        }
        case 2: {
            Conversation& c = life.talks[size_t(talkIdx)];
            const DialogueChoice& ch = c.nodes[size_t(talkNode)].choices[size_t(phoneSel)];
            life.friendship(c.contact, ch.friendship);
            life.reputation = clampf(life.reputation + ch.reputation, 0, 100);
            if (!ch.route.empty()) life.routeVotes[ch.route]++;
            if (ch.next >= 0 && ch.next < int(c.nodes.size())) { talkNode = ch.next; phoneSel = 0; }
            else {
                c.done = true;
                phoneApp = 1;
                phoneSel = 0;
                lifeSave();
            }
            break;
        }
        case 3:
            if (phoneSel == 0) {   // post a photo: followers grow with your fame
                int gain = 20 + int(life.reputation * 3) + lifeRng.below(40);
                life.followers += gain;
                std::string me = hero == 0 ? "Ethan" : "Sofia", meAr = hero == 0 ? "إيثان" : "صوفيا";
                life.post({me, meAr}, {"New photo from " + std::string(city.cityAt(vec2(player.position().x, player.position().z))), "صورة جديدة من المدينة"}, gain * 3);
            }
            break;
        case 4: {
            Contact& ct = life.contacts[size_t(phoneSel)];
            bool partner = (ct.id == "SOFIA" && hero == 0) || (ct.id == "ETHAN" && hero == 1);
            if (partner) {
                // the partner helps: a distraction for the police, or cash when things are quiet
                if (coopCooldown > 0) notify(L("Your partner can't help again yet", "شريكك ما يقدر يساعد الحين"), 3.0f);
                else if (life.affinity < 45) notify(L("Your partner doesn't pick up...", "شريكك ما رد..."), 3.0f);
                else if (life.heat.stars > 0) { life.heat.stars--; life.heat.unseen = 0; coopCooldown = 3; notify(L("Your partner pulled the police away from you", "شريكك شتت الشرطة عنك"), 4.0f); }
                else { money += 300; coopCooldown = 3; notify(L("Your partner sent you $300", "شريكك أرسل لك $300"), 4.0f); }
                life.friendship(ct.id, 1);
            } else if (ct.id != "SOFIA" && ct.id != "ETHAN") {
                life.friendship(ct.id, 1.5f);
                notify(std::string(L("You called ", "اتصلت بـ ")) + ct.name.str(), 2.5f);
            }
            break;
        }
        case 6:
            phoneOpen = false; settingsOpen = true; settingsSel = 0;   // the settings live in the game's own menu
            break;
    }
}

void drawPhone(float s) {
    if (!phoneOpen) return;
    float W = float(R.width()), H = float(R.height());
    float pw = 380 * s, ph = 680 * s, px = W - pw - 60 * s, py = H - ph - 30 * s;
    vec4 accent(0.914f, 0.722f, 0.373f, 1), text(0.95f, 0.96f, 0.95f, 1), muted(0.67f, 0.71f, 0.73f, 1);
    ui.rect(px - 10 * s, py - 10 * s, pw + 20 * s, ph + 20 * s, vec4(0.05f, 0.05f, 0.06f, 0.98f), 40 * s);
    ui.rect(px, py, pw, ph, vec4(0.03f, 0.05f, 0.08f, 0.97f), 32 * s);
    ui.rect(px + pw * 0.38f, py + 8 * s, pw * 0.24f, 18 * s, vec4(0, 0, 0, 1), 9 * s);   // the notch
    int hh = int(tod.hour) % 24, mm = int((tod.hour - std::floor(tod.hour)) * 60);
    char tm[16];
    std::snprintf(tm, sizeof tm, "%02d:%02d", hh, mm);
    ui.text(px + 26 * s, py + 10 * s, 18 * s, tm, text, UI::Left, false);
    float x0 = px + 22 * s, x1 = px + pw - 22 * s, y = py + 50 * s;
    UI::Align al = arabic() ? UI::Right : UI::Left;
    float tx = arabic() ? x1 : x0;
    auto title = [&](const std::string& t) { ui.text(tx, y, 30 * s, t, text, al, false); y += 48 * s; };
    auto row = [&](int i, const std::string& a, const std::string& b, float h = 62) {
        bool sel = i == phoneSel;
        ui.rect(x0 - 6 * s, y - 4 * s, x1 - x0 + 12 * s, h * s - 8 * s, sel ? vec4(accent.x, accent.y, accent.z, 0.22f) : vec4(1, 1, 1, 0.04f), 12 * s);
        ui.text(tx, y + 2 * s, 21 * s, a, text, al, false);
        if (!b.empty()) ui.text(tx, y + 28 * s, 16 * s, b, muted, al, false);
        y += h * s;
    };
    switch (phoneApp) {
        case 0: {
            title(L("Phone", "الهاتف"));
            int unread = int(availableTalks().size());
            row(0, L("Messages", "الرسائل"), unread ? std::to_string(unread) + L(" new", " جديدة") : std::string());
            row(1, L("Pulse - social", "بلس - تواصل"), std::to_string(life.followers) + L(" followers", " متابع"));
            row(2, L("Contacts", "جهات الاتصال"), L("friends and your partner", "الأصدقاء وشريكك"));
            row(3, L("Status", "الحالة"), L("needs, body, reputation", "الاحتياجات والجسم والسمعة"));
            row(4, L("Settings", "الإعدادات"), std::string(L("Language: English", "اللغة: العربية")));
            break;
        }
        case 1: {
            title(L("Messages", "الرسائل"));
            auto v = availableTalks();
            if (v.empty()) row(0, L("No new messages", "لا توجد رسائل جديدة"), "");
            for (size_t i = 0; i < v.size() && i < 8; i++) {
                const Conversation& c = life.talks[size_t(v[i])];
                Contact* ct = life.contact(c.contact);
                row(int(i), ct ? ct->name.str() : c.contact, c.title.str());
            }
            break;
        }
        case 2: {
            const Conversation& c = life.talks[size_t(talkIdx)];
            const DialogueNode& nd = c.nodes[size_t(talkNode)];
            Contact* ct = life.contact(c.contact);
            title(ct ? ct->name.str() : c.contact);
            const std::string& line = (!nd.cond.empty() && life.condition(nd.cond) && !nd.altLine.en.empty()) ? nd.altLine.str() : nd.line.str();
            // their message bubble, wrapped by words
            std::vector<std::string> lines;
            {
                std::string cur, word;
                auto flush = [&]() { if (!cur.empty()) lines.push_back(cur); cur.clear(); };
                for (size_t i = 0; i <= line.size(); i++) {
                    if (i == line.size() || line[i] == ' ') {
                        std::string tryS = cur.empty() ? word : cur + " " + word;
                        if (ui.measure(19 * s, tryS) > pw - 80 * s) { flush(); cur = word; } else cur = tryS;
                        word.clear();
                    } else word += line[i];
                }
                flush();
            }
            float bh = (lines.size() * 26 + 20) * s;
            ui.rect(x0, y, pw - 70 * s, bh, vec4(0.16f, 0.2f, 0.26f, 1), 16 * s);
            float ly = y + 10 * s;
            for (auto& l : lines) { ui.text(arabic() ? x0 + pw - 90 * s : x0 + 14 * s, ly, 19 * s, l, text, al, false); ly += 26 * s; }
            y += bh + 20 * s;
            for (size_t i = 0; i < nd.choices.size(); i++) row(int(i), nd.choices[i].text.str(), "", 56);
            break;
        }
        case 3: {
            title(L("Pulse", "بلس"));
            row(0, L("Post a photo", "انشر صورة"), std::to_string(life.followers) + L(" followers", " متابع"));
            for (size_t i = 0; i < life.feed.size() && y < py + ph - 80 * s; i++)
                row(int(i) + 1, life.feed[i].author.str() + "  \xe2\x99\xa5 " + std::to_string(life.feed[i].likes), life.feed[i].text.str(), 66);
            break;
        }
        case 4: {
            title(L("Contacts", "جهات الاتصال"));
            for (size_t i = 0; i < life.contacts.size(); i++) {
                const Contact& c = life.contacts[i];
                bool self = (c.id == "ETHAN" && hero == 0) || (c.id == "SOFIA" && hero == 1);
                if (self) { if (int(i) == phoneSel) phoneSel = (phoneSel + 1) % int(life.contacts.size()); continue; }
                float fr = (c.id == "SOFIA" || c.id == "ETHAN") ? life.affinity : c.friendship;
                char b[96];
                std::snprintf(b, sizeof b, "%s  \xc2\xb7  %d%%", c.role.str().c_str(), int(fr));
                row(int(i), c.name.str(), b, 56);
            }
            break;
        }
        case 5: {
            title(L("Status", "الحالة"));
            auto bar = [&](const char* en, const char* ar, float v, vec4 c) {
                ui.text(tx, y, 18 * s, L(en, ar), muted, al, false);
                ui.rect(x0, y + 24 * s, x1 - x0, 10 * s, vec4(1, 1, 1, 0.1f), 5 * s);
                ui.rect(x0, y + 24 * s, (x1 - x0) * clampf(v, 0, 1), 10 * s, c, 5 * s);
                y += 46 * s;
            };
            bar("Health", "الصحة", hp / 100, vec4(0.36f, 0.78f, 0.38f, 1));
            bar("Armour", "الدرع", armor / 100, vec4(0.32f, 0.62f, 0.95f, 1));
            bar("Muscle", "العضلات", life.muscle, vec4(0.9f, 0.3f, 0.3f, 1));
            bar("Body fat", "الدهون", life.fat, vec4(0.85f, 0.8f, 0.4f, 1));
            bar("Criminal reputation", "السمعة الإجرامية", life.reputation / 100, vec4(0.7f, 0.3f, 0.9f, 1));
            bar("Partner trust", "ثقة الشريك", life.affinity / 100, vec4(1.0f, 0.5f, 0.6f, 1));
            {   // the criminal record: what the city's files say about you, and where it is taking the story
                static const char* tierEn[] = {"Clean", "Minor offences", "Known to the police", "Dangerous", "Most wanted"};
                static const char* tierAr[] = {"نظيف", "مخالفات بسيطة", "معروف عند الشرطة", "خطير", "المطلوب الأول"};
                int t = life.recordTier();
                vec4 rc = t == 0 ? vec4(0.4f, 0.85f, 0.5f, 1) : t <= 2 ? vec4(0.95f, 0.7f, 0.25f, 1) : vec4(0.95f, 0.25f, 0.2f, 1);
                bar("Criminal record", "السجل الإجرامي", life.record / 100, rc);
                ui.text(tx, y - 12 * s, 16 * s, std::string(L(tierEn[t], tierAr[t])) + "  -  " +
                        (t >= 4 ? L("the story is heading for a dark ending", "القصة رايحة لنهاية مظلمة")
                         : t == 0 ? L("a clean record opens the way out", "السجل النظيف يفتح لك طريق الخلاص")
                                  : L("stay peaceful and it fades", "خلك مسالم ويخف")), rc, al, false);
                y += 26 * s;
            }
            std::string lean = life.leaningRoute();
            if (!lean.empty()) ui.text(tx, y, 18 * s, std::string(L("Your choices lean to: ", "قراراتك تميل إلى: ")) + lean, accent, al, false);
            break;
        }
        case 6: {
            title(L("Settings", "الإعدادات"));
            row(0, L("Open the game menu", "افتح قائمة اللعبة"), L("Graphics, subtitles, language", "الجودة، الترجمة، اللغة"));
            break;
        }
    }
    ui.text(px + pw * 0.5f, py + ph - 34 * s, 15 * s, L("W/S move   E select   Space back   Tab close", "W/S تنقل   E اختيار   Space رجوع   Tab إغلاق"), muted, UI::Center, false);
}

// ---------------------------------------------------------------------------------------------------------------
// settings menu (Esc / Start / MENU button): pauses the world. Rows: resume, graphics, render resolution,
// subtitles, language
enum { SET_RESUME, SET_QUALITY, SET_RES, SET_DRIVE, SET_SUBS, SET_LANG, SET_COUNT };
struct SettingsLayout { float x, y, w, rowH, top; };
SettingsLayout settingsLayout() const {
    float W = float(R.width()), H = float(R.height()), s = H / 720.0f;
    float w = std::min(W * 0.9f, 640 * s), rowH = 64 * s, h = 110 * s + rowH * SET_COUNT + 76 * s;
    return {(W - w) * 0.5f, (H - h) * 0.5f, w, rowH, (H - h) * 0.5f + 96 * s};
}
int settingsTap() const {
    SettingsLayout l = settingsLayout();
    for (vec2 p : taps)
        for (int i = 0; i < SET_COUNT; i++)
            if (p.x > l.x && p.x < l.x + l.w && p.y > l.top + i * l.rowH && p.y < l.top + (i + 1) * l.rowH) return i;
    return -1;
}
std::string settingsValue(int i) const {
    char b[32];
    switch (i) {
        case SET_QUALITY: return GraphicsQuality::name(graphicsQuality().preset, arabic());
        case SET_RES:
            if (fixedRes) { std::snprintf(b, sizeof b, "%d%%", int(R.renderScale() * 100 + 0.5f)); return b; }
            return L("Auto", "تلقائي");
        case SET_SUBS: return subtitles() ? L("On", "تشغيل") : L("Off", "إيقاف");
        case SET_DRIVE: {
            static const char* en[3] = {"Analogue", "Arrows", "Steering wheel"};
            static const char* ar[3] = {"أنالوق", "أسهم", "دركسون"};
            return L(en[driveControls() % 3], ar[driveControls() % 3]);
        }
        case SET_LANG: return arabic() ? "العربية" : "English";
        default: return "";
    }
}
void settingsNav(bool up, bool down, bool select, bool back) {
    if (back) { settingsOpen = false; return; }
    if (up) settingsSel = (settingsSel + SET_COUNT - 1) % SET_COUNT;
    if (down) settingsSel = (settingsSel + 1) % SET_COUNT;
    if (!select) return;
    switch (settingsSel) {
        case SET_RESUME: settingsOpen = false; return;
        case SET_QUALITY: {   // Low -> Medium -> High -> Ultra -> Max -> Low, applied at once
            int q = (graphicsQuality().preset + 1) % 5;
            graphicsQuality().applyPreset(q);
            savedQuality() = q;
            if (R.renderScale() > std::max(1.0f, graphicsQuality().maxScale)) R.setRenderScale(1.0f);
            break;
        }
        case SET_RES: {   // Auto -> 100 % -> 85 % -> 70 % -> Auto (lower = faster on weak devices)
            static const float steps[3] = {1.0f, 0.85f, 0.7f};
            if (!fixedRes) { fixedRes = true; R.setRenderScale(steps[0]); }
            else {
                int k = 0;
                for (int j = 0; j < 3; j++) if (std::fabs(R.renderScale() - steps[j]) < 0.03f) k = j;
                if (k == 2) fixedRes = false;
                else R.setRenderScale(steps[k + 1]);
            }
            break;
        }
        case SET_SUBS: subtitles() = !subtitles(); break;
        case SET_DRIVE: driveControls() = (driveControls() + 1) % 3; break;
        case SET_LANG: language() = arabic() ? Lang::EN : Lang::AR; break;
    }
    saveLanguage();
}
void drawSettings(float s) {
    if (!settingsOpen) return;
    float W = float(R.width()), H = float(R.height());
    vec4 accent(0.914f, 0.722f, 0.373f, 1), muted(0.67f, 0.71f, 0.73f, 1);
    ui.rect(0, 0, W, H, vec4(0, 0, 0, 0.55f), 0);
    SettingsLayout l = settingsLayout();
    float h = 110 * s + l.rowH * SET_COUNT + 76 * s;
    ui.rect(l.x, l.y, l.w, h, vec4(0.012f, 0.02f, 0.027f, 0.94f), 18 * s);
    ui.rect(l.x, l.y + 10 * s, 4 * s, h - 20 * s, accent, 2 * s);
    bool ar = arabic();
    float xa = ar ? l.x + l.w - 34 * s : l.x + 34 * s, xb = ar ? l.x + 34 * s : l.x + l.w - 34 * s;
    UI::Align la = ar ? UI::Right : UI::Left, lb = ar ? UI::Left : UI::Right;
    ui.text(xa, l.y + 26 * s, 34 * s, L("SETTINGS", "الإعدادات"), vec4(1, 1, 1, 1), la, false);
    static const char* en[SET_COUNT] = {"Resume", "Graphics quality", "Resolution", "Driving controls", "Subtitles", "Language"};
    static const char* arT[SET_COUNT] = {"متابعة اللعب", "جودة الرسومات", "الدقة", "تحكم القيادة", "الترجمة", "اللغة"};
    for (int i = 0; i < SET_COUNT; i++) {
        float ry = l.top + i * l.rowH;
        if (i == settingsSel) ui.rect(l.x + 16 * s, ry + 4 * s, l.w - 32 * s, l.rowH - 8 * s, vec4(accent.x, accent.y, accent.z, 0.22f), 12 * s);
        ui.text(xa, ry + 18 * s, 25 * s, ar ? arT[i] : en[i], vec4(1, 1, 1, 0.96f), la, false);
        std::string v = settingsValue(i);
        if (!v.empty()) ui.text(xb, ry + 18 * s, 25 * s, v + (ar ? "" : "  >"), accent, lb, false);
    }
    ui.text(l.x + l.w * 0.5f, l.y + h - 36 * s, 16 * s,
            L("W/S move   E / tap change   Space or Esc back", "W/S تنقل   E أو لمس للتغيير   Space أو Esc رجوع"), muted, UI::Center, false);
}

void drawSmallMenu(float s, const std::string& title, const std::vector<std::string>& rows, int sel) {
    float W = float(R.width()), H = float(R.height());
    float w = 460 * s, h = (90 + rows.size() * 56) * s, x = (W - w) * 0.5f, y = H * 0.25f;
    vec4 accent(0.914f, 0.722f, 0.373f, 1);
    ui.rect(x, y, w, h, vec4(0.012f, 0.02f, 0.027f, 0.92f), 14 * s);
    ui.rect(x, y + 6 * s, 3 * s, h - 12 * s, accent, 1.5f * s);
    UI::Align al = arabic() ? UI::Right : UI::Left;
    float tx = arabic() ? x + w - 24 * s : x + 24 * s;
    ui.text(tx, y + 18 * s, 26 * s, title, vec4(1, 1, 1, 1), al, false);
    for (size_t i = 0; i < rows.size(); i++) {
        float ry = y + 70 * s + i * 56 * s;
        if (int(i) == sel) ui.rect(x + 12 * s, ry - 6 * s, w - 24 * s, 48 * s, vec4(accent.x, accent.y, accent.z, 0.22f), 10 * s);
        ui.text(tx, ry + 4 * s, 21 * s, rows[i], vec4(1, 1, 1, 0.95f), al, false);
    }
}

void drawLifeHud(float s) {
    float W = float(R.width()), H = float(R.height());
    if (robT >= 0) {
        float w = 360 * s, x = (W - w) * 0.5f, y = H * 0.7f;
        ui.rect(x, y, w, 12 * s, vec4(0, 0, 0, 0.6f), 6 * s);
        ui.rect(x, y, w * clampf(robT / 4.0f, 0, 1), 12 * s, vec4(0.95f, 0.3f, 0.25f, 1), 6 * s);
    }
    if (!hint.empty()) {
        float w = ui.measure(22 * s, hint) + 44 * s, x = (W - w) * 0.5f, y = H - 210 * s;
        ui.rect(x, y, w, 44 * s, vec4(0.012f, 0.02f, 0.027f, 0.84f), 6 * s);
        ui.text(x + w * 0.5f, y + 10 * s, 22 * s, hint, vec4(1, 1, 1, 1), UI::Center, false);
    }
    if (deskMenu >= 0) {
        static const char* wallsEn[6] = {"Cream", "Steel blue", "Terracotta", "Sage", "Charcoal", "Blush"};
        static const char* wallsAr[6] = {"كريمي", "أزرق", "طوبي", "أخضر هادئ", "فحمي", "وردي"};
        static const char* floorEn[3] = {"Oak wood", "Marble tile", "Carpet"};
        static const char* floorAr[3] = {"خشب", "رخام", "موكيت"};
        static const char* furnEn[3] = {"Basic", "Modern", "Luxury"};
        static const char* furnAr[3] = {"بسيط", "مودرن", "فاخر"};
        std::vector<std::string> rows = {
            std::string(L("Wall colour: ", "لون الجدار: ")) + L(wallsEn[life.homeWall % 6], wallsAr[life.homeWall % 6]) + "  ($150)",
            std::string(L("Floor: ", "الأرضية: ")) + L(floorEn[life.homeFloor % 3], floorAr[life.homeFloor % 3]) + "  ($300)",
            std::string(L("Furniture: ", "الأثاث: ")) + L(furnEn[life.homeFurniture], furnAr[life.homeFurniture]) + (life.homeFurniture < 2 ? (life.homeFurniture == 0 ? "  ->  $2000" : "  ->  $6000") : ""),
            L("Close", "إغلاق")};
        drawSmallMenu(s, L("Customise your home", "عدل بيتك"), rows, deskMenu);
    }
    if (chopMenu >= 0 && myCar) {
        int v = carValue(myCar);
        std::vector<std::string> rows = {
            std::string(L("Sell the car  +$", "بيع السيارة  +$")) + std::to_string(int(v * 0.45f)),
            std::string(L("Strip parts  +$", "فك القطع  +$")) + std::to_string(int(v * 0.2f)),
            std::string(L("Remove tracker  -$600", "شيل التتبع  -$600")) + (myCar->tracker ? "" : L("  (none)", "  (ما فيه)")),
            L("Close", "إغلاق")};
        drawSmallMenu(s, L("Marco's chop shop", "تشليح ماركو"), rows, chopMenu);
    }
    drawHotelMenu(s);
    drawPhone(s);
}

void lifeSubmit() {
    submitContacts();
    if (length(cam.pos - homeOrigin) < 60.0f)
        for (auto& p : homeParts) {
            DrawItem d;
            d.mesh = &p.mesh;
            d.sub = {0, p.n, 0};
            d.mat = p.mat;
            d.model = mat4();
            R.submit(d);
        }
    if (!atHome && !inHotel && !inMarket) {
        // your front door in the street: a green ring
        DrawItem d;
        d.mesh = &shopMarker; d.sub = {0, shopMarkerCount, 0}; d.mat = &homeMarkMat;
        d.model = mat4::translate(homeDoor[hero]) * mat4::scale(vec3(0.4f));
        d.hasBounds = true; d.bmin = homeDoor[hero] - vec3(2, 1, 2); d.bmax = homeDoor[hero] + vec3(2, 1, 2);
        if (shopMarkerCount) R.submit(d);
        birds.submit(R, cam.pos);
        submitRelics();
    }
}
Material homeMarkMat;
