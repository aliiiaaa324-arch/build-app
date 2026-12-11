#include "life.h"
#include "../render/gpu.h"
#include "../../third_party/json.hpp"
#include <algorithm>
#include <cstdio>
#include <sstream>

namespace nl {

using json = nlohmann::json;

const vec3 kTopColors[kTopCount] = {{0.85f, 0.85f, 0.86f}, {0.08f, 0.08f, 0.09f}, {0.72f, 0.1f, 0.12f}, {0.1f, 0.28f, 0.6f},
                                    {0.2f, 0.45f, 0.25f}, {0.9f, 0.6f, 0.15f}, {0.55f, 0.2f, 0.55f}, {0.45f, 0.42f, 0.38f},
                                    {0.08f, 0.12f, 0.3f}, {0.75f, 0.12f, 0.14f}, {0.1f, 0.42f, 0.38f}, {0.16f, 0.17f, 0.2f},
                                    {0.32f, 0.36f, 0.24f}, {0.06f, 0.06f, 0.07f}, {0.55f, 0.1f, 0.12f}, {0.55f, 0.72f, 0.88f},
                                    {0.1f, 0.25f, 0.65f}, {0.9f, 0.3f, 0.45f}};
const vec3 kTopColors2[kTopCount] = {{0.95f, 0.95f, 0.93f}, {0.95f, 0.95f, 0.93f}, {0.95f, 0.95f, 0.93f}, {0.95f, 0.95f, 0.93f},
                                     {0.95f, 0.95f, 0.93f}, {0.95f, 0.95f, 0.93f}, {0.95f, 0.95f, 0.93f}, {0.95f, 0.95f, 0.93f},
                                     {0.95f, 0.95f, 0.93f}, {0.95f, 0.95f, 0.93f}, {0.95f, 0.8f, 0.3f}, {0.7f, 0.7f, 0.72f},
                                     {0.18f, 0.2f, 0.14f}, {0.95f, 0.95f, 0.93f}, {0.06f, 0.06f, 0.07f}, {0.97f, 0.97f, 0.95f},
                                     {0.98f, 0.82f, 0.2f}, {0.25f, 0.55f, 0.85f}};
const char* kOutfitNames[kOutfitCount] = {"Dark suit", "Tee and jeans", "Camp shirt and shorts", "Street tee and cargos", "Sweater and jeans",
                                          "Tank top and jeans", "Resort shirt and trousers"};
const char* kOutfitNamesAr[kOutfitCount] = {"بدلة سوداء", "تيشيرت وجينز", "قميص صيفي وشورت", "تيشيرت واسع وبنطلون كارغو", "بلوفر وجينز",
                                            "فانيلة وجينز", "قميص استوائي وبنطلون"};
const int kTopPattern[kTopCount] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
const char* kMakeupNames[kMakeupCount] = {"No make-up", "Nude natural", "Red lips, winged liner", "Berry smoky eyes", "Soft pink", "Coral glow"};
const char* kMakeupNamesAr[kMakeupCount] = {"بدون مكياج", "مكياج ناعم طبيعي", "روج أحمر وآيلاينر", "عيون سموكي وروج توتي", "وردي ناعم", "مرجاني مشرق"};
const char* kEthanHairNames[kEthanHairCount] = {"Classic short, moustache", "Short crop, clean-shaven", "Side part, moustache", "Classic short, goatee",
                                                  "Cornrows, goatee", "Side part, goatee", "Short crop, moustache", "Classic short, clean-shaven", "Short crop, goatee"};
const char* kEthanHairNamesAr[kEthanHairCount] = {"قصة كلاسيك مع شنب", "قصة قصيرة وحلاقة ناعمة", "فرق جانبي مع شنب", "قصة كلاسيك وسكسوكة",
                                                    "ضفائر كورن رو وسكسوكة", "فرق جانبي وسكسوكة", "قصة قصيرة مع شنب", "قصة كلاسيك وحلاقة ناعمة", "قصة قصيرة وسكسوكة"};
const char* kSofiaHairNames[kSofiaHairCount] = {"Long and loose", "Bob", "Ponytail", "Braid", "Blunt bob with bangs", "Pixie crop", "Braided bun", "Afro"};
const char* kSofiaHairNamesAr[kSofiaHairCount] = {"شعر طويل مسدول", "قصة بوب", "ذيل حصان", "ضفيرة", "بوب مع غرة", "قصة قصيرة", "كعكة مضفرة", "أفرو"};
const char* kTopNames[kTopCount] = {"White", "Black", "Red", "Blue", "Green", "Orange", "Purple", "Grey",
                                    "Breton stripes", "Gingham check", "Tropical print", "Pinstripe", "Camo", "Polka dots",
                                    "Tartan", "Florals", "Sports jersey", "Tie-dye"};
const char* kTopNamesAr[kTopCount] = {"أبيض", "أسود", "أحمر", "أزرق", "أخضر", "برتقالي", "بنفسجي", "رمادي",
                                      "مخطط بحري", "مربعات", "استوائي مشجر", "مقلم رسمي", "عسكري مموه", "منقط",
                                      "كاروهات اسكتلندي", "ورود", "تيشيرت رياضي", "تاي داي ملوّن"};

void Life::init() {
    loadTalks();
    if (feed.empty()) {
        post({"Neon Bay News", "أخبار نيون باي"}, {"Clear skies today and packed beaches", "طقس صافي اليوم وزحمة على الشاطئ"}, 812);
        post({"Lina", "لينا"}, {"Today's burger: the Coral with mango sauce", "برغر اليوم: برغر المرجان بصوص المانجو"}, 96);
    }
}

void Life::loadTalks() {
    std::string text = Assets::readText("life/talks.json");
    json d = json::parse(text, nullptr, false);
    if (d.is_discarded() || !d.is_object()) { std::fprintf(stderr, "life: talks missing\n"); return; }
    auto s = [](const json& j, const char* k) { auto it = j.find(k); return it != j.end() && it->is_string() ? it->get<std::string>() : std::string(); };
    auto t = [](const json& j, const char* k) {
        Text x;
        auto it = j.find(k);
        if (it == j.end()) return x;
        if (it->is_string()) { x.en = it->get<std::string>(); return x; }
        if (it->is_object()) {
            if (it->contains("en") && (*it)["en"].is_string()) x.en = (*it)["en"].get<std::string>();
            if (it->contains("ar") && (*it)["ar"].is_string()) x.ar = (*it)["ar"].get<std::string>();
        }
        return x;
    };
    auto f = [](const json& j, const char* k) { auto it = j.find(k); return it != j.end() && it->is_number() ? it->get<float>() : 0.0f; };
    if (contacts.empty())
        for (auto& c : d.value("contacts", json::array())) { Contact x; x.id = s(c, "id"); x.name = t(c, "name"); x.role = t(c, "role"); contacts.push_back(x); }
    talks.clear();
    for (auto& tk : d.value("talks", json::array())) {
        Conversation cv;
        cv.contact = s(tk, "contact");
        cv.title = t(tk, "title");
        cv.minFriendship = f(tk, "min");
        for (auto& n : tk.value("nodes", json::array())) {
            DialogueNode nd;
            nd.line = t(n, "line");
            nd.altLine = t(n, "altLine");
            nd.cond = s(n, "cond");
            for (auto& c : n.value("choices", json::array())) {
                DialogueChoice ch;
                ch.text = t(c, "text");
                ch.friendship = f(c, "friendship");
                ch.reputation = f(c, "reputation");
                ch.route = s(c, "route");
                ch.next = c.contains("next") && c["next"].is_number() ? c["next"].get<int>() : -1;
                nd.choices.push_back(ch);
            }
            cv.nodes.push_back(nd);
        }
        talks.push_back(cv);
    }
    std::fprintf(stderr, "life: %zu contacts, %zu conversations\n", contacts.size(), talks.size());
}

void Life::update(float dt, float gameHours, int activity) {
    // needs fall with time, faster when you exert yourself
    float act = activity == 2 ? 2.2f : (activity == 3 ? 2.8f : (activity == 1 ? 1.2f : 1.0f));
    // (needs are gone from the game: only health matters; they stay full so nothing that reads them penalises you)
    (void)act;
    hunger = energy = hygiene = 100;
    // body: exercise burns fat and builds a little muscle; starving burns muscle; time slowly wears both down
    if (activity >= 2) { fat = clampf(fat - dt * 0.00035f, 0, 1); muscle = clampf(muscle + dt * 0.00008f, 0, 1); }
    if (hunger < 10) muscle = clampf(muscle - gameHours * 0.01f, 0, 1);
    // reputation fades slowly when you lie low
    if (heat.stars == 0) reputation = clampf(reputation - gameHours * 0.15f, 0, 100);
    // the record: after a calm day it starts to fade, faster the longer you keep out of trouble
    peaceful += gameHours;
    if (heat.stars == 0 && peaceful > 2.0f) record = clampf(record - gameHours * (peaceful > 24.0f ? 0.9f : 0.4f), 0, 100);
    for (auto& p : feed) p.age += dt;
}

void Life::eat(float amount) {
    hunger = clampf(hunger + 60.0f * amount, 0, 100);
    // overeating (eating when already full) puts on fat
    if (hunger > 95) fat = clampf(fat + 0.02f * amount, 0, 1);
    else fat = clampf(fat + 0.004f * amount, 0, 1);
}

void Life::sleep(float hours) { energy = clampf(energy + hours * 13.0f, 0, 100); hunger = clampf(hunger - hours * 2.0f, 0, 100); }
void Life::shower() { hygiene = 100; }
void Life::workout(float minutes) {
    float k = minutes / 30.0f;
    muscle = clampf(muscle + 0.03f * k * (hunger > 20 ? 1.0f : 0.3f), 0, 1);
    fat = clampf(fat - 0.015f * k, 0, 1);
    energy = clampf(energy - 12.0f * k, 0, 100);
    hunger = clampf(hunger - 8.0f * k, 0, 100);
    hygiene = clampf(hygiene - 20.0f * k, 0, 100);
}

void Life::crime(int severity, vec3 where, int witnesses, vec3 top, int car, const Text& what) {
    reputation = clampf(reputation + severity * 2.5f, 0, 100);
    record = clampf(record + severity * 3.5f, 0, 100);   // aggression: violence and theft fill the record
    peaceful = 0;
    if (witnesses <= 0 && severity < 3) return;   // nobody saw it: no description, no search
    heat.stars = std::min(5, std::max(heat.stars, severity));
    heat.lastSeen = where;
    heat.search = 60.0f;
    heat.unseen = 0;
    heat.descTop = top;
    heat.descCar = car;
    if (!what.en.empty()) post({"Breaking News", "أخبار عاجلة"}, what, 300 + witnesses * 120 + severity * 200);
}

bool Life::police(float dt, vec3 pos, vec3 top, int car, Rng& rng) {
    if (heat.stars == 0) { heat.tracked = false; return false; }
    // do you still match the description? (same top colour on foot, or the same car)
    bool looks = length(top - heat.descTop) < 0.08f;
    bool sameCar = car >= 0 && car == heat.descCar;
    bool match = car >= 0 ? sameCar : looks;
    float d = length(vec2(pos.x - heat.lastSeen.x, pos.z - heat.lastSeen.z));
    bool seen = false;
    if (heat.tracked && car >= 0) seen = true;                       // tracker: they always know
    else if (d < heat.search && match) seen = rng.chance(dt * (0.25f + 0.12f * heat.stars));   // patrols in the area spot you
    else if (d < heat.search * 0.35f) seen = rng.chance(dt * 0.05f);   // a close look even in other clothes
    if (seen) {
        heat.lastSeen = pos;
        heat.unseen = 0;
        heat.search = std::max(40.0f, heat.search * 0.7f);
        if (car >= 0) heat.descCar = car;
        return true;
    }
    // out of sight: the search widens, and after a while they give up a star (sooner if you no longer match)
    heat.unseen += dt * (match ? 1.0f : 2.5f);
    heat.search = std::min(320.0f, heat.search + dt * (6.0f + heat.stars * 2.0f));
    if (heat.unseen > 18.0f + heat.stars * 8.0f) {
        heat.stars--;
        heat.unseen = 0;
        heat.search = std::max(60.0f, heat.search * 0.8f);
    }
    return false;
}

void Life::post(const Text& author, const Text& text, int likes) {
    feed.insert(feed.begin(), {author, text, likes, 0});
    if (feed.size() > 30) feed.pop_back();
}

Contact* Life::contact(const std::string& id) {
    for (auto& c : contacts) if (c.id == id) return &c;
    return nullptr;
}

void Life::friendship(const std::string& id, float d) {
    if (id == "SOFIA" || id == "ETHAN") affinity = clampf(affinity + d, 0, 100);
    if (Contact* c = contact(id)) { c->friendship = clampf(c->friendship + d, 0, 100); c->met = true; }
}

std::string Life::leaningRoute() const {
    std::string best;
    int n = 0;
    for (auto& [k, v] : routeVotes) if (v > n) { n = v; best = k; }
    return best;
}

bool Life::condition(const std::string& c) const {
    if (c.empty()) return false;
    auto num = [&](const char* key) { return std::atof(c.c_str() + std::string(key).size()); };
    if (c.rfind("rep>", 0) == 0) return reputation > num("rep>");
    if (c.rfind("stars>", 0) == 0) return heat.stars > num("stars>");
    if (c.rfind("friend>", 0) == 0) return affinity > num("friend>");
    if (c.rfind("muscle>", 0) == 0) return muscle * 100.0f > num("muscle>");
    return false;
}

float Life::fear() const { return clampf(reputation / 100.0f * 0.7f + heat.stars * 0.08f, 0, 1); }

std::string Life::serialize() const {
    std::ostringstream o;
    o << "needs " << hunger << " " << energy << " " << hygiene << "\n";
    o << "body " << muscle << " " << fat << "\n";
    o << "rep " << reputation << " " << affinity << " " << followers << "\n";
    o << "record " << record << " " << peaceful << "\n";
    o << "home " << homeWall << " " << homeFloor << " " << homeFurniture << "\n";
    o << "wardrobe"; for (int w : wardrobe) o << " " << w; o << "\n";
    o << "wearing " << wearing << "\n";
    o << "penthouse " << (penthouse ? 1 : 0) << "\n";
    o << "relics " << (relics.empty() ? std::string("-") : relics) << "\n";
    o << "makeup " << makeup << "\n";
    o << "hair " << hairEthan << " " << hairSofia << "\n";
    o << "outfit " << outfit << "\n";
    o << "outfits " << outfitsOwned << "\n";
    for (auto& c : contacts) o << "friend " << c.id << " " << c.friendship << " " << int(c.met) << "\n";
    for (size_t i = 0; i < talks.size(); i++) if (talks[i].done) o << "talk " << i << "\n";
    for (auto& [k, v] : routeVotes) o << "vote " << k << " " << v << "\n";
    return o.str();
}

void Life::deserialize(const std::string& s) {
    std::istringstream in(s);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream l(line);
        std::string k;
        l >> k;
        if (k == "needs") l >> hunger >> energy >> hygiene;
        else if (k == "body") l >> muscle >> fat;
        else if (k == "rep") l >> reputation >> affinity >> followers;
        else if (k == "record") l >> record >> peaceful;
        else if (k == "home") l >> homeWall >> homeFloor >> homeFurniture;
        else if (k == "penthouse") { int v = 0; l >> v; penthouse = v != 0; }
        else if (k == "relics") { l >> relics; if (relics == "-") relics.clear(); }
        else if (k == "hair") {
            l >> hairEthan >> hairSofia;
            if (hairEthan < 0 || hairEthan >= kEthanHairCount) hairEthan = 0;
            if (hairSofia < 0 || hairSofia >= kSofiaHairCount) hairSofia = 0;
        }
        else if (k == "makeup") { l >> makeup; if (makeup < 0 || makeup >= kMakeupCount) makeup = 0; }
        else if (k == "outfits") { l >> outfitsOwned; outfitsOwned = std::clamp(outfitsOwned, 0, kOutfitCount - 1); }
        else if (k == "outfit") { l >> outfit; if (outfit < 0 || outfit >= kOutfitCount) outfit = 0; }
        else if (k == "wearing") { l >> wearing; if (wearing < 0 || wearing >= kTopCount) wearing = 0; }
        else if (k == "wardrobe") { wardrobe.clear(); int w; while (l >> w) if (w >= 0 && w < kTopCount) wardrobe.push_back(w); if (wardrobe.empty()) wardrobe.push_back(0); }
        else if (k == "friend") { std::string id; float f; int m; l >> id >> f >> m; if (Contact* c = contact(id)) { c->friendship = f; c->met = m != 0; } }
        else if (k == "talk") { size_t i; l >> i; if (i < talks.size()) talks[i].done = true; }
        else if (k == "vote") { std::string r; int v; l >> r >> v; routeVotes[r] = v; }
    }
}

}  // namespace nl
