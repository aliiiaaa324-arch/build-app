// Opening titles: a ~34 s cinematic over the city before play starts (any tap / F / Space skips after a second).
// Six shots, each with its own time of day and a slow camera move: dawn over the ocean, golden hour on the strip,
// the two heroes, the city at night, then the title. Letterbox bars, fades between shots, lines of text in
// English or Arabic.
bool introOn = false;
float introT = 0, introHour = 8.4f;
bool introPrevTap = false;
bool introFrozen = false;   // test shots hold one moment of the titles

struct IntroShot { float len, hour; };
static constexpr int kIntroShots = 6;
const IntroShot introShots[kIntroShots] = {{6.0f, 6.4f}, {5.5f, 18.1f}, {5.5f, 18.4f}, {5.5f, 18.6f}, {6.0f, 21.8f}, {6.5f, 22.4f}};

void introStart() {
    introOn = true;
    introT = 0;
    introHour = tod.hour;
}

float introLength() const {
    float s = 0;
    for (const auto& sh : introShots) s += sh.len;
    return s;
}

/// which shot is playing and how far into it (0..1)
int introShot(float& u) const {
    float t = introT;
    for (int i = 0; i < kIntroShots; i++) {
        if (t < introShots[i].len) { u = t / introShots[i].len; return i; }
        t -= introShots[i].len;
    }
    u = 1;
    return kIntroShots - 1;
}

static float introEase(float x) { x = clampf(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }

/// advance the titles and place the camera; returns false once they are over (or skipped)
bool introUpdate(float dt, const Input& in) {
    if (!introOn) return false;
    bool tap = in.enter || in.jump || in.action || in.touchCount > 0;
    if (!introFrozen) introT += dt;
    if (!introFrozen && ((tap && !introPrevTap && introT > 1.0f) || introT >= introLength())) {
        introOn = false;
        tod.hour = introHour;
        freeCam = false;
        introPrevTap = tap;
        notify(L("Neon Bay. Find Ricky at the marker.", "نيون باي. روح لريكي عند العلامة."), 6.0f);
        return false;
    }
    introPrevTap = tap;
    float u;
    int s = introShot(u);
    tod.hour = introShots[s].hour + u * 0.15f;
    freeCam = true;
    float e = introEase(u);
    vec3 P = player.position();
    switch (s) {
        case 0:   // dawn: high over the Atlantic, drifting toward the beach and the skyline
            cam.pos = vec3(520.0f - 140.0f * e, 70.0f - 25.0f * e, -420.0f + 40.0f * e);
            cam.target = vec3(40.0f, 12.0f, -480.0f + 30.0f * e);
            cam.fov = 0.75f;
            break;
        case 1:   // golden hour: low along Ocean Drive, rolling north past the palms
            cam.pos = vec3(-6.0f, 1.3f + 0.4f * e, -620.0f + 70.0f * e);
            cam.target = vec3(4.0f, 2.2f, -520.0f + 70.0f * e);
            cam.fov = 0.9f;
            break;
        case 2: {   // Ethan: a slow half-orbit in front of the face
            float a = player.body.yaw - 0.7f + 1.0f * e;
            vec3 h = P + vec3(0, 1.68f, 0);
            cam.pos = h + vec3(std::sin(a) * 1.5f, 0.05f, std::cos(a) * 1.5f);
            cam.target = h + vec3(0, -0.05f, 0);
            cam.fov = 0.6f;
            break;
        }
        case 3: {   // Sofia, wherever she is in her day, seen from the front
            Human* sh = crowd.agentHuman(otherIdx);
            vec3 q = sh ? sh->pos : P + vec3(3, 0, 0);
            float a = (sh ? sh->yaw : 0.0f) + 0.6f - 0.9f * e;
            vec3 h = q + vec3(0, 1.55f, 0);
            cam.pos = h + vec3(std::sin(a) * 1.6f, 0.1f - 0.1f * e, std::cos(a) * 1.6f);
            cam.target = h + vec3(0, -0.05f, 0);
            cam.fov = 0.6f;
            break;
        }
        case 4:   // night: a sweep over the lit strip
            cam.pos = vec3(60.0f, 55.0f - 15.0f * e, -700.0f + 260.0f * e);
            cam.target = vec3(-20.0f, 5.0f, -560.0f + 260.0f * e);
            cam.fov = 0.85f;
            break;
        default:   // the title: pushing in on the street at night, toward the hero
            cam.pos = P + vec3(18.0f - 8.0f * e, 9.0f - 4.0f * e, 18.0f - 8.0f * e);
            cam.target = P + vec3(0, 1.4f, 0);
            cam.fov = 0.8f;
            break;
    }
    return true;
}

/// letterbox, fades and the lines of each shot
void introDraw() {
    if (!introOn || !uiOk) return;
    float W = float(R.width()), H = float(R.height()), s = H / 720.0f;
    float u;
    int sh = introShot(u);
    float len = introShots[sh].len, t = u * len;
    ui.begin(R.width(), R.height());
    float bar = H * 0.11f;
    ui.rect(0, 0, W, bar, vec4(0, 0, 0, 1));
    ui.rect(0, H - bar, W, bar, vec4(0, 0, 0, 1));
    // fade in from black at the start of each shot, out at its end (the first shot opens from black slowly)
    float fin = sh == 0 ? clampf(t / 2.0f, 0.0f, 1.0f) : clampf(t / 0.5f, 0.0f, 1.0f);
    float fout = sh == kIntroShots - 1 ? 1.0f : clampf((len - t) / 0.5f, 0.0f, 1.0f);
    float shade = 1.0f - std::min(fin, fout);
    if (shade > 0.001f) ui.rect(0, 0, W, H, vec4(0, 0, 0, shade));
    // text appears a moment into the shot and leaves before it ends
    float ta = clampf((t - 0.7f) / 0.6f, 0.0f, 1.0f) * clampf((len - t - 0.3f) / 0.5f, 0.0f, 1.0f);
    if (sh == kIntroShots - 1) ta = clampf((t - 0.5f) / 1.0f, 0.0f, 1.0f);
    vec4 amber(1.0f, 0.78f, 0.32f, ta), white(1, 1, 1, ta), soft(1, 1, 1, 0.75f * ta);
    float lx = W * 0.07f, ly = H - bar - 120 * s;
    auto big = [&](const std::string& a, const std::string& b) {
        ui.text(lx, ly, 46 * s, a, white, UI::Left);
        ui.text(lx, ly + 54 * s, 24 * s, b, soft, UI::Left);
    };
    auto who = [&](const std::string& name, const std::string& line) {
        ui.rect(lx, ly - 10 * s, 4 * s, 96 * s, amber);
        ui.text(lx + 18 * s, ly - 6 * s, 56 * s, name, amber, UI::Left);
        ui.text(lx + 18 * s, ly + 56 * s, 24 * s, line, soft, UI::Left);
    };
    switch (sh) {
        case 0: big(L("NEON BAY", "نيون باي"), L("The city the papers call Miami. Every dream here has a price.", "المدينة اللي الجرايد تسميها ميامي. كل حلم هنا له ثمن.")); break;
        case 1: big(L("Some come for the sun...", "ناس تجي عشان الشمس..."), L("...and stay for the money.", "...وتبقى عشان الفلوس.")); break;
        case 2: who(L("ETHAN", "إيثان"), L("Came home with nothing left to lose.", "رجع لمدينته وما عنده شي يخسره.")); break;
        case 3: who(L("SOFIA", "صوفيا"), L("Plays to win. Never plays fair.", "تلعب عشان تفوز... وما تلعب بنظافة.")); break;
        case 4: big(L("One city. Two names on every list.", "مدينة وحدة. واسمين على كل قائمة."), L("Ricky owes. Nuwair collects.", "ريكي عليه دين. ونوير تحصّل.")); break;
        default: {
            float g = 0.5f + 0.5f * std::sin(introT * 3.0f);
            float ty = H * 0.36f;
            // neon title: a soft pink glow under crisp white letters
            for (int k = 0; k < 3; k++) {
                float o = (3 - k) * 2.5f * s;
                ui.text(W * 0.5f + o, ty + o, 96 * s, "NEON LEGACY", vec4(1.0f, 0.2f, 0.6f, 0.18f * ta), UI::Center, false);
                ui.text(W * 0.5f - o, ty - o, 96 * s, "NEON LEGACY", vec4(0.2f, 0.9f, 1.0f, 0.14f * ta), UI::Center, false);
            }
            ui.text(W * 0.5f, ty, 96 * s, "NEON LEGACY", white, UI::Center);
            ui.rect(W * 0.5f - 160 * s * ta, ty + 108 * s, 320 * s * ta, 3 * s, vec4(1.0f, 0.3f, 0.65f, ta));
            ui.text(W * 0.5f, ty + 124 * s, 24 * s, L("A story of debts, family and Florida nights", "قصة ديون وعائلة وليالي فلوريدا"), soft, UI::Center);
            if (t > 2.0f) ui.text(W * 0.5f, H - bar - 60 * s, 22 * s, L("Tap to begin", "المس الشاشة للبدء"), vec4(1, 1, 1, (0.45f + 0.45f * g) * ta), UI::Center);
            break;
        }
    }
    if (introT > 1.0f && sh < kIntroShots - 1) ui.text(W - 24 * s, H - bar + 14 * s, 18 * s, L("Tap to skip", "المس للتخطي"), vec4(1, 1, 1, 0.45f), UI::Right);
    ui.end();
}
