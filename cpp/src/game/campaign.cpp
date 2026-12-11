#include "campaign.h"
#include "../core/i18n.h"
#include "../render/gpu.h"
#include "../../third_party/json.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sys/stat.h>

namespace nl {

using json = nlohmann::json;

namespace {
std::string str(const json& j, const char* k) { auto it = j.find(k); return it != j.end() && it->is_string() ? it->get<std::string>() : std::string(); }
int num(const json& j, const char* k) { auto it = j.find(k); return it != j.end() && it->is_number() ? it->get<int>() : 0; }
std::vector<std::string> strs(const json& j, const char* k) {
    std::vector<std::string> out;
    auto it = j.find(k);
    if (it != j.end() && it->is_array())
        for (auto& e : *it) if (e.is_string()) out.push_back(e.get<std::string>());
    return out;
}
uint64_t hashId(const std::string& s) { uint64_t h = 1469598103934665603ull; for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; } return h; }
}  // namespace

bool Campaign::load() {
    std::string text = Assets::readText("campaign/neon_legacy_campaign.json");
    if (text.empty()) { std::fprintf(stderr, "campaign: file missing\n"); return false; }
    json d = json::parse(text, nullptr, false);
    if (d.is_discarded() || !d.is_object()) { std::fprintf(stderr, "campaign: bad json\n"); return false; }
    if (d.contains("chapters") && d["chapters"].is_array())
        for (auto& c : d["chapters"]) chapters.push_back({num(c, "number"), str(c, "title"), str(c, "city"), str(c, "summary"), str(c, "title_ar"), str(c, "summary_ar")});
    if (d.contains("characters") && d["characters"].is_object())
        for (auto& [k, v] : d["characters"].items()) cast[k] = {str(v, "name"), str(v, "name_ar"), str(v, "model")};
    if (d.contains("missions") && d["missions"].is_array())
        for (auto& m : d["missions"]) {
            Mission x;
            x.id = str(m, "id");
            x.type = str(m, "type");
            x.main = x.type != "side";
            x.title = str(m, "title");
            x.protagonist = str(m, "protagonist");
            x.city = str(m, "city");
            x.summary = str(m, "summary");
            x.chapterTitle = str(m, "chapter_title");
            x.activity = str(m, "activity_type");
            x.unlock = str(m, "unlock");
            x.chapter = std::max(1, num(m, "chapter"));
            x.reward = std::max(0, num(m, "reward"));
            x.minutes = num(m, "estimated_minutes");
            x.repeatable = m.contains("repeatable") && m["repeatable"].is_boolean() && m["repeatable"].get<bool>();
            x.objectives = strs(m, "objectives");
            x.objectivesAr = strs(m, "objectives_ar");
            x.titleAr = str(m, "title_ar");
            x.summaryAr = str(m, "summary_ar");
            x.chapterTitleAr = str(m, "chapter_title_ar");
            x.contact = str(m, "contact");
            if (m.contains("scene") && m["scene"].is_array())
                for (auto& l : m["scene"]) x.scene.push_back({str(l, "who"), str(l, "en"), str(l, "ar")});
            x.requires = strs(m, "requires");
            while (x.objectives.size() < 3) x.objectives.push_back("");
            if (!x.id.empty()) missions.push_back(std::move(x));
        }
    if (d.contains("ending_system") && d["ending_system"].contains("endings"))
        for (auto& e : d["ending_system"]["endings"])
            endings.push_back({str(e, "id"), str(e, "title"), str(e, "route"), str(e, "description"), str(e, "epilogue"), strs(e, "requirements"), str(e, "title_ar"), str(e, "description_ar")});
    std::fprintf(stderr, "campaign: %zu missions, %zu chapters, %zu endings\n", missions.size(), chapters.size(), endings.size());
    return !missions.empty();
}

void Campaign::place(const City& city) {
    // candidate spots: the kerb beside ordinary streets (not highways), on land, in each city
    std::vector<vec2> mia, ny;
    for (const auto& rd : city.roads) {
        if (rd.highway || rd.pts.size() < 2) continue;
        for (size_t k = 0; k + 1 < rd.pts.size(); k++) {
            vec2 a = rd.pts[k], b = rd.pts[k + 1], d = b - a;
            float len = length(d);
            if (len < 1.0f) continue;
            vec2 n = vec2(-d.y, d.x) / len;
            for (float t = 20.0f; t < len; t += 70.0f) {
                vec2 p = a + d * (t / len) + n * (rd.width * 0.5f + 2.5f);
                if (city.isWater(p)) continue;
                std::string area = city.areaAt(p);
                if (area == "ocean") continue;
                const char* c = city.cityAt(p);
                if (*c == 'N') ny.push_back(p); else if (*c == 'M') mia.push_back(p);
            }
        }
    }
    std::fprintf(stderr, "campaign: %zu Miami / %zu New York spots\n", mia.size(), ny.size());
    for (auto& m : missions) {
        bool inNY = m.city.find("فورت لودرديل") != std::string::npos || m.city.find("\xd9\x86\xd9\x8a\xd9\x88\xd9\x8a\xd9\x88\xd8\xb1\xd9\x83") != std::string::npos;   // the northern city (Fort Lauderdale; older data: New York)
        bool inMia = m.city.find("\xd9\x85\xd9\x8a\xd8\xa7\xd9\x85\xd9\x8a") != std::string::npos;               // ميامي
        Rng r(hashId(m.id));
        // both cities: the story moves between them, start in Miami unless only New York exists
        const std::vector<vec2>* pool = (inNY && !inMia) ? &ny : &mia;
        if (pool->empty()) pool = pool == &ny ? &mia : &ny;
        if (pool->empty()) { for (auto& a : m.at) a = vec3(); continue; }
        vec2 p0 = (*pool)[size_t(r.below(int(pool->size())))];
        vec2 prev = p0;
        m.at[0] = vec3(p0.x, 0, p0.y);
        for (int k = 1; k < 3; k++) {
            // the next place 250..650 m from the last one (main missions travel further), in the same city
            float lo = m.main ? 300.0f : 200.0f, hi = m.main ? 700.0f : 480.0f;
            vec2 best = prev;
            float bestErr = 1e9f;
            for (int tries = 0; tries < 80; tries++) {
                vec2 q = (*pool)[size_t(r.below(int(pool->size())))];
                float dd = length(q - prev), err = dd < lo ? lo - dd : (dd > hi ? dd - hi : 0.0f);
                if (err < bestErr) { bestErr = err; best = q; if (err == 0) break; }
            }
            m.at[k] = vec3(best.x, 0, best.y);
            prev = best;
        }
    }
}

int Campaign::find(const std::string& id) const {
    for (size_t i = 0; i < missions.size(); i++) if (missions[i].id == id) return int(i);
    return -1;
}

bool Campaign::requirementsMet(int i) const {
    for (auto& r : missions[size_t(i)].requires) if (!done.count(r)) return false;
    return true;
}

bool Campaign::available(int i) const {
    const Mission& m = missions[size_t(i)];
    if (done.count(m.id) && !m.repeatable) return false;
    if (m.chapter > chapter) return false;
    return requirementsMet(i);
}

int Campaign::hero(int i) const {
    const std::string& p = missions[size_t(i)].protagonist;
    bool e = p.find("ETHAN") != std::string::npos, s = p.find("SOFIA") != std::string::npos;
    return e && s ? -1 : (s ? 1 : 0);
}

void Campaign::start(int i) { active = i; stage = 1; }   // reaching the start marker is the first objective

bool Campaign::advance() {
    if (active < 0) return false;
    if (++stage < 3) return false;
    const Mission& m = missions[size_t(active)];
    done.insert(m.id);
    active = -1;
    stage = 0;
    updateChapter();
    return true;
}

void Campaign::updateChapter() {
    // a chapter is over when every main mission in it is done
    for (;;) {
        bool any = false, all = true;
        for (auto& m : missions)
            if (m.main && m.chapter == chapter) { any = true; if (!done.count(m.id)) all = false; }
        if (!any || !all) break;
        int last = 0;
        for (auto& m : missions) last = std::max(last, m.chapter);
        if (chapter >= last) {
            if (ending < 0) ending = resolveEnding();
            break;
        }
        chapter++;
    }
}

int Campaign::mainDone() const { int n = 0; for (auto& m : missions) if (m.main && done.count(m.id)) n++; return n; }
int Campaign::sideDone() const { int n = 0; for (auto& m : missions) if (!m.main && done.count(m.id)) n++; return n; }

int Campaign::resolveEnding() const {
    auto it = routeFlags.find("final_route");
    std::string route = it != routeFlags.end() ? it->second : "";
    if (route == "BETRAYAL") route = "POWER";   // four endings: a betrayal leans to power
    for (size_t i = 0; i < endings.size(); i++) if (endings[i].route == route) return int(i);
    return endings.empty() ? -1 : 0;
}

std::string Campaign::savePath() {
    const char* home = std::getenv("HOME");
    if (!home) home = std::getenv("USERPROFILE");   // Windows
    std::string base = home ? home : ".";
    struct stat st;
    if (stat((base + "/Documents").c_str(), &st) == 0 && S_ISDIR(st.st_mode)) base += "/Documents";
    return base + "/neon_legacy_campaign.save";
}

bool Campaign::save(const std::string& path) const {
    std::ofstream f(path);
    if (!f) return false;
    f << "chapter " << chapter << "\n";
    for (auto& [k, v] : routeFlags) f << "flag " << k << " " << v << "\n";
    for (auto& id : done) f << "done " << id << "\n";
    return bool(f);
}

bool Campaign::restore(const std::string& path) {
    std::ifstream f(path);
    if (!f) return false;
    std::string key;
    while (f >> key) {
        if (key == "chapter") f >> chapter;
        else if (key == "done") { std::string id; f >> id; if (find(id) >= 0) done.insert(id); }
        else if (key == "flag") { std::string k, v; f >> k >> v; routeFlags[k] = v; }
        else { std::string rest; std::getline(f, rest); }
    }
    chapter = std::max(1, chapter);
    updateChapter();
    return true;
}

std::string Mission::name() const { return arabic() && !titleAr.empty() ? titleAr : title; }
std::string Mission::about() const { return arabic() && !summaryAr.empty() ? summaryAr : summary; }
std::string Mission::objective(int k) const {
    if (k < 0 || k >= int(objectives.size())) return "";
    if (arabic() && k < int(objectivesAr.size()) && !objectivesAr[size_t(k)].empty()) return objectivesAr[size_t(k)];
    return objectiveText(objectives[size_t(k)]);
}
std::string Campaign::speaker(const std::string& who) const {
    auto it = cast.find(who);
    if (it == cast.end()) return who;
    return arabic() && !it->second.nameAr.empty() ? it->second.nameAr : it->second.name;
}

std::string objectiveText(const std::string& en) {
    if (!arabic()) return en;
    if (en == "Reach the mission briefing location") return "\xd8\xa7\xd8\xb0\xd9\x87\xd8\xa8 \xd8\xa5\xd9\x84\xd9\x89 \xd9\x85\xd9\x83\xd8\xa7\xd9\x86 \xd8\xa7\xd9\x84\xd8\xa7\xd8\xac\xd8\xaa\xd9\x85\xd8\xa7\xd8\xb9";   // اذهب إلى مكان الاجتماع
    if (en == "Complete the operation's key objective") return "\xd9\x86\xd9\x81\xd9\x91\xd8\xb0 \xd8\xa7\xd9\x84\xd9\x87\xd8\xaf\xd9\x81 \xd8\xa7\xd9\x84\xd8\xb1\xd8\xa6\xd9\x8a\xd8\xb3\xd9\x8a \xd9\x84\xd9\x84\xd8\xb9\xd9\x85\xd9\x84\xd9\x8a\xd8\xa9";   // نفّذ الهدف الرئيسي للعملية
    if (en == "Get the crew safely to the extraction point") return "\xd8\xae\xd8\xb0 \xd8\xa7\xd9\x84\xd9\x81\xd8\xb1\xd9\x8a\xd9\x82 \xd8\xa5\xd9\x84\xd9\x89 \xd9\x86\xd9\x82\xd8\xb7\xd8\xa9 \xd8\xa7\xd9\x84\xd8\xa5\xd8\xae\xd9\x84\xd8\xa7\xd8\xa1";   // خذ الفريق إلى نقطة الإخلاء
    if (en == "Find the activity giver") return "\xd8\xa7\xd8\xb9\xd8\xab\xd8\xb1 \xd8\xb9\xd9\x84\xd9\x89 \xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8 \xd8\xa7\xd9\x84\xd9\x85\xd9\x87\xd9\x85\xd8\xa9";   // اعثر على صاحب المهمة
    if (en == "Complete the challenge") return "\xd8\xa3\xd9\x83\xd9\x85\xd9\x84 \xd8\xa7\xd9\x84\xd8\xaa\xd8\xad\xd8\xaf\xd9\x8a";   // أكمل التحدي
    if (en == "Return for the reward") return "\xd8\xa7\xd8\xb1\xd8\xac\xd8\xb9 \xd9\x84\xd8\xa7\xd8\xb3\xd8\xaa\xd9\x84\xd8\xa7\xd9\x85 \xd8\xa7\xd9\x84\xd9\x85\xd9\x83\xd8\xa7\xd9\x81\xd8\xa3\xd8\xa9";   // ارجع لاستلام المكافأة
    return en;
}

}  // namespace nl
