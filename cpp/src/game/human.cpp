#include "human.h"
#include "../world/geometry.h"
#include "../../third_party/json.hpp"
#include <cmath>
#include <tuple>
#include <algorithm>
#include <map>
#include <cstdlib>
#include <cstring>
#include <cstdio>

namespace nl {

static mat4 alignDir(vec3 a, vec3 b) { return mat4::rotate(quat::fromTo(normalize(a), normalize(b))); }
static mat4 about(vec3 p, const mat4& r) { return mat4::translate(p) * r * mat4::translate(-p); }
static quat euler(float x, float y, float z) {
    return quat::axisAngle({0, 1, 0}, y) * quat::axisAngle({0, 0, 1}, z) * quat::axisAngle({1, 0, 0}, x);
}

// ------------------------------------------------------------------ model loading

HumanModel* HumanModel::get(const std::string& name) {
    static std::map<std::string, std::unique_ptr<HumanModel>> cache;
    auto it = cache.find(name);
    if (it != cache.end()) return it->second.get();
    auto m = std::make_unique<HumanModel>();
    if (!m->load("humans/" + name + ".bin")) {
        std::fprintf(stderr, "human: missing %s.bin\n", name.c_str());
        cache[name] = nullptr;
        return nullptr;
    }
    HumanModel* raw = m.get();
    cache[name] = std::move(m);
    return raw;
}

bool HumanModel::load(const std::string& rel) {
    std::vector<uint8_t> d;
    if (!Assets::read(rel, d) || d.size() < 16 || std::memcmp(d.data(), "NLHM", 4) != 0) return false;
    uint32_t hlen;
    std::memcpy(&hlen, d.data() + 4, 4);
    auto js = nlohmann::json::parse(d.begin() + 8, d.begin() + 8 + hlen);
    if (!js.contains("parents") || js["parents"].is_null()) return false;   // needs the full skeleton
    size_t n = js["vertexCount"];
    sections = js["sections"].get<std::vector<std::string>>();
    auto counts = js["sectionCounts"].get<std::vector<size_t>>();
    auto bones = js["bones"].get<std::vector<std::string>>();
    auto parents = js["parents"].get<std::vector<std::string>>();
    size_t nMorph = js.value("morphs", nlohmann::json::array()).size();
    female = js.value("female", false);
    for (auto& [k, v] : js["joints"].items()) joints[k] = vec3(v[0], v[1], v[2]);
    size_t off = 8 + hlen;
    auto fl = [&](size_t i) { float f; std::memcpy(&f, d.data() + off + i * 4, 4); return f; };
    auto v3block = [&](std::vector<vec3>& out) {
        out.resize(n);
        for (size_t i = 0; i < n; i++) out[i] = vec3(fl(i * 3), fl(i * 3 + 1), fl(i * 3 + 2));
        off += n * 12;
    };
    verts.resize(n);
    std::vector<vec3> tmp;
    v3block(tmp);
    for (size_t i = 0; i < n; i++) verts[i].p = tmp[i];
    v3block(tmp);
    for (size_t i = 0; i < n; i++) verts[i].n = tmp[i];
    for (size_t i = 0; i < n; i++) verts[i].uv = vec2(fl(i * 2), fl(i * 2 + 1));
    off += n * 8;
    for (size_t i = 0; i < n; i++) verts[i].c = vec4(fl(i * 4), fl(i * 4 + 1), fl(i * 4 + 2), fl(i * 4 + 3));
    off += n * 16;
    boneIdx.resize(n);
    boneW.resize(n);
    for (size_t i = 0; i < n; i++) {
        uint16_t b[4];
        std::memcpy(b, d.data() + off + i * 8, 8);
        boneIdx[i] = vec4(b[0], b[1], b[2], b[3]);
    }
    off += n * 8;
    for (size_t i = 0; i < n; i++) boneW[i] = vec4(fl(i * 4), fl(i * 4 + 1), fl(i * 4 + 2), fl(i * 4 + 3));
    off += n * 16;
    for (size_t k = 0; k < counts.size(); k++) {
        SubMesh s;
        s.first = uint32_t(indices.size());
        s.count = uint32_t(counts[k]);
        size_t base = indices.size();
        indices.resize(base + counts[k]);
        std::memcpy(indices.data() + base, d.data() + off, counts[k] * 4);
        off += counts[k] * 4;
        if (k < sections.size()) subs[sections[k]] = s;
    }
    morphPos.resize(nMorph);
    morphNrm.resize(nMorph);
    for (size_t k = 0; k < nMorph; k++) {
        v3block(morphPos[k]);
        v3block(morphNrm[k]);
    }
    if (off > d.size()) return false;
    morphIdx.resize(nMorph);
    for (size_t k = 0; k < nMorph; k++)
        for (size_t i = 0; i < n; i++)
            if (length(morphPos[k][i]) > 1e-7f || length(morphNrm[k][i]) > 1e-5f) morphIdx[k].push_back(uint32_t(i));

    // ---- skeleton in the bind pose (arms hanging down, legs straight)
    Skeleton& S = skel;
    S.count = int(bones.size());
    S.names = bones;
    for (int b = 0; b < S.count; b++) {
        S.parent[b] = parents[size_t(b)].empty() ? -1 : S.find(parents[size_t(b)].c_str());
        S.rest[b] = mat4();
    }
    auto j = [&](const std::string& k) { auto it = joints.find(k); return it == joints.end() ? vec3() : it->second; };
    auto setP = [&](const std::string& bone, vec3 p) { int b = S.find(bone.c_str()); if (b >= 0) S.pivot[b] = p; };
    auto setR = [&](const std::string& bone, const mat4& r) { int b = S.find(bone.c_str()); if (b >= 0) S.rest[b] = r; };
    setP("hips", j("pelvis"));
    setP("spine", j("spine4"));
    setP("chest", j("spine2"));
    setP("neck", j("neck"));
    setP("head", j("head"));
    setP("jaw", j("head") + vec3(0.006f, -0.012f, 0));
    setP("breastL", j("breastL"));
    setP("breastR", j("breastR"));
    for (const char* p : {"pony1", "pony2", "pony3"}) setP(p, j(p));
    setP("eyeL", j("eyeL"));
    setP("eyeR", j("eyeR"));
    for (int side = 0; side < 2; side++) {
        std::string s = side ? "R" : "L";
        float sg = side ? 1.0f : -1.0f;
        vec3 sh = j("shoulder" + s), el = j("elbow" + s), hand = j("hand" + s), fing = j("fingers" + s);
        vec3 down(0.0f, -1.0f, 0.12f * sg);
        mat4 mArm = about(sh, alignDir(el - sh, down));
        vec3 el2 = mArm.point(el), hand2 = mArm.point(hand);
        mat4 mFore = about(el2, alignDir(hand2 - el2, down)) * mArm;
        setP("clav" + s, j("clavicle" + s));
        setP("arm" + s, sh);
        setP("forearm" + s, el2);
        setP("hand" + s, mFore.point(hand));
        setP("fingers" + s, mFore.point(fing));
        setR("arm" + s, mArm);
        setR("forearm" + s, mFore);
        setR("hand" + s, mFore);
        setR("fingers" + s, mFore);
        vec3 hp = j("hip" + s), kn = j("knee" + s), an = j("ankle" + s), toe = j("toe" + s);
        mat4 mLeg = about(hp, alignDir(kn - hp, vec3(0.0f, -1.0f, 0.025f * sg)));
        vec3 kn2 = mLeg.point(kn), an2 = mLeg.point(an);
        mat4 mShin = about(kn2, alignDir(an2 - kn2, vec3(0, -1, 0))) * mLeg;
        setP("thigh" + s, hp);
        setP("shin" + s, kn2);
        setP("foot" + s, mShin.point(an));
        setP("toe" + s, mShin.point(toe));
        setR("thigh" + s, mLeg);
        setR("shin" + s, mShin);
        setR("foot" + s, mShin);
        setR("toe" + s, mShin);
    }
    std::fprintf(stderr, "human: %s %zu verts, %d bones, %zu morphs\n", rel.c_str(), n, S.count, nMorph);
    return true;
}

// ------------------------------------------------------------------ looks

static vec3 jitter(Rng& r, vec3 c, float a) {
    float k = r.range(1.0f - a, 1.0f + a);
    return vec3(c.x * k, c.y * k, c.z * k);
}

Look Look::hero(int which) {
    Look l;
    if (which == 0) {
        // Ethan: 32, 1.83 m, athletic; olive skin, short dark brown hair, square jaw, defined brow
        l.female = false;
        l.skin = {0.80f, 0.60f, 0.46f};
        l.hair = {0.07f, 0.05f, 0.035f};
        l.eye = 0;
        l.height = 1.83f; l.muscle = 0.65f; l.width = 1.04f;
        float f[8] = {-0.18f, -0.3f, 0.36f, 0.12f, 0.75f, 0.45f, 0.15f, 0.55f};
        for (int k = 0; k < 8; k++) l.face[k] = f[k];
        l.top = {0.92f, 0.92f, 0.9f}; l.bottom = {0.16f, 0.22f, 0.36f}; l.shoes = {0.12f, 0.1f, 0.09f};
        l.shortSleeves = true; l.shorts = false;
        l.rig = "characters/hero.glb";   // CC-BY model, see characters/CREDITS.md
    } else {
        // Sofia: 28, 1.68 m, slim and fit; light-tan skin, long dark hair, high cheekbones, fine nose, hazel eyes
        l.female = true;
        l.skin = {0.90f, 0.70f, 0.56f};
        l.hair = {0.10f, 0.065f, 0.045f};
        l.eye = 1;
        l.height = 1.68f; l.thin = 0.35f; l.muscle = 0.15f; l.width = 0.98f;
        float f[8] = {-0.1f, -0.2f, 0.3f, 0.05f, -0.35f, 0.8f, -0.5f, -0.1f};
        for (int k = 0; k < 8; k++) l.face[k] = f[k];
        l.top = {0.55f, 0.08f, 0.1f}; l.bottom = {0.08f, 0.08f, 0.1f}; l.shoes = {0.9f, 0.9f, 0.88f};
        l.shortSleeves = true; l.shorts = false;
        l.rig = "characters/heroine.glb";   // CC-BY model, see CREDITS.md
    }
    l.outfit = Outfit::Street;
    return l;
}

void Look::applyBody(Rng& r, Look& l, int type) {
    bool female = l.female;
    l.thin = l.heavy = l.muscle = 0; l.width = 1.0f;
    switch (type < 0 ? int(r.next() % 8) : type) {
        case 0: l.thin = r.range(0.75f, 1.0f); l.width = r.range(0.93f, 0.97f); break;                          // very thin
        case 1: l.thin = r.range(0.3f, 0.6f); l.width = r.range(0.96f, 1.0f); break;                            // slim
        case 2: l.thin = r.range(0.0f, 0.15f); l.heavy = r.range(0.0f, 0.2f); break;                            // average
        case 3: l.muscle = r.range(0.5f, 1.0f) * (female ? 0.6f : 1.0f); l.width = r.range(1.01f, 1.06f); break;   // athletic
        case 4: l.heavy = r.range(0.4f, 0.65f); l.width = r.range(1.01f, 1.05f); break;                         // heavy
        case 5: l.heavy = r.range(0.75f, 1.0f); l.width = r.range(1.03f, 1.08f); break;                         // very heavy
        case 6: l.thin = r.range(0.5f, 0.9f); l.height += r.range(0.1f, 0.18f); l.width = r.range(0.93f, 0.97f); break;   // tall, lanky
        default: l.heavy = r.range(0.3f, 0.6f); l.muscle = r.range(0.2f, 0.5f); l.height -= r.range(0.08f, 0.15f); l.width = r.range(1.03f, 1.07f); break;   // short, stocky
    }
}

Look Look::random(Rng& r, bool female, Outfit o) {
    static const vec3 skins[] = {{0.95f, 0.81f, 0.73f}, {0.91f, 0.74f, 0.63f}, {0.83f, 0.65f, 0.52f}, {0.71f, 0.53f, 0.41f},
                                 {0.55f, 0.39f, 0.30f}, {0.41f, 0.28f, 0.21f}, {0.30f, 0.20f, 0.15f}};
    static const vec3 hairs[] = {{0.05f, 0.035f, 0.025f}, {0.09f, 0.06f, 0.04f}, {0.20f, 0.12f, 0.06f}, {0.38f, 0.24f, 0.12f},
                                 {0.62f, 0.46f, 0.26f}, {0.02f, 0.02f, 0.02f}, {0.35f, 0.33f, 0.31f}};
    static const vec3 tees[] = {{0.92f, 0.92f, 0.9f}, {0.08f, 0.08f, 0.09f}, {0.16f, 0.26f, 0.45f}, {0.55f, 0.12f, 0.12f},
                                {0.85f, 0.66f, 0.2f}, {0.3f, 0.5f, 0.32f}, {0.6f, 0.62f, 0.66f}, {0.88f, 0.55f, 0.6f}};
    static const vec3 pants[] = {{0.12f, 0.17f, 0.3f}, {0.2f, 0.27f, 0.42f}, {0.1f, 0.1f, 0.11f}, {0.55f, 0.48f, 0.36f}, {0.3f, 0.32f, 0.3f}};
    static const vec3 swim[] = {{0.9f, 0.2f, 0.25f}, {0.1f, 0.35f, 0.75f}, {0.05f, 0.05f, 0.06f}, {0.95f, 0.55f, 0.15f},
                                {0.1f, 0.6f, 0.55f}, {0.9f, 0.9f, 0.88f}, {0.85f, 0.35f, 0.6f}, {0.95f, 0.85f, 0.25f}};
    Look l;
    l.female = female;
    l.outfit = o;
    int skinIdx = int(r.next() % 7);
    l.skin = jitter(r, skins[skinIdx], 0.04f);
    // face shape follows ancestry (Miami mix: Latino, Black, white, some Asian), plus individual features
    {
        float afr = clampf((float(skinIdx) - 2.5f) / 3.0f + r.range(-0.15f, 0.15f), 0.0f, 1.0f);
        float asn = (skinIdx <= 3 && r.chance(0.12f)) ? r.range(0.5f, 0.9f) : 0.0f;
        float cau = std::max(0.0f, 1.0f - afr - asn);
        // weights are relative to the base (an even 1/3 mix), so subtract that mix
        l.face[0] = afr - 1.0f / 3.0f;
        l.face[1] = asn - 1.0f / 3.0f;
        l.face[2] = cau - 1.0f / 3.0f;
        // individual features, spread wide so no two faces read the same: age, jaw, cheekbones, nose, brow
        l.face[3] = r.chance(0.4f) ? r.range(0.2f, 0.75f) : r.range(0.0f, 0.15f);       // age (some clearly older)
        l.face[4] = r.range(-0.9f, 1.1f) * (female ? 0.55f : 1.0f);                     // jaw: narrow .. square
        l.face[5] = r.range(-0.7f, 1.1f);                                                // cheekbones: soft .. high
        l.face[6] = r.range(-1.0f, 1.2f);                                                // nose: small .. large
        l.face[7] = r.range(-0.8f, 1.1f) * (female ? 0.5f : 1.0f);                      // brow ridge
        for (int k = 0; k < 3; k++) l.face[k] += r.range(-0.12f, 0.12f);               // ancestry is a blend
    }
    l.hair = hairs[r.next() % 7];
    if (l.face[3] > 0.55f && r.chance(0.6f)) l.hair = lerp(l.hair, vec3(0.55f, 0.54f, 0.52f), r.range(0.4f, 0.9f));   // greying
    l.eye = int(r.next() % 3);
    // body types: very thin, slim, average, athletic, heavy, very heavy, tall and lanky, short and stocky
    float hMid = female ? 1.64f : 1.77f;
    l.height = hMid + (r.uniform() + r.uniform() + r.uniform() - 1.5f) * 0.12f;        // bell curve around the mean
    applyBody(r, l, -1);
    l.height = clampf(l.height, female ? 1.5f : 1.58f, female ? 1.85f : 2.0f);
    if (o == Outfit::Street) {
        l.top = jitter(r, tees[r.next() % 8], 0.08f);
        l.bottom = jitter(r, pants[r.next() % 5], 0.08f);
        l.shortSleeves = r.uniform() < 0.8f;
        l.shorts = r.uniform() < 0.35f;
        l.shoes = r.uniform() < 0.5f ? vec3(0.92f, 0.92f, 0.9f) : vec3(0.12f, 0.1f, 0.09f);
        // prints and weaves: stripes, gingham, tropical (a Miami favourite), pinstripe, camo
        static const vec3 accents[] = {{0.95f, 0.95f, 0.93f}, {0.08f, 0.1f, 0.2f}, {0.9f, 0.3f, 0.25f}, {0.95f, 0.8f, 0.3f},
                                       {0.2f, 0.55f, 0.45f}, {0.98f, 0.6f, 0.65f}};
        // plain 34%, stripes, check, tropical, pinstripe, camo, polka dots, tartan, florals, sports band, tie-dye
        static const float pcum[] = {0.34f, 0.44f, 0.51f, 0.61f, 0.66f, 0.71f, 0.77f, 0.84f, 0.9f, 0.96f, 1.0f};
        float pr = r.uniform();
        l.pattern = 0;
        while (l.pattern < 10 && pr > pcum[l.pattern]) l.pattern++;
        if (l.pattern == 6 && !female && r.chance(0.6f)) l.pattern = 1;       // dots mostly on women's tops
        if (l.pattern == 8 && !female && r.chance(0.5f)) l.pattern = 3;
        l.top2 = accents[r.next() % 6];
        if (length(l.top2 - l.top) < 0.3f) l.top2 = vec3(1.0f) - l.top * 0.8f;
        if (l.pattern == 3) { l.shortSleeves = true; l.top = jitter(r, accents[r.next() % 6], 0.1f) * 0.85f; l.top2 = jitter(r, accents[r.next() % 6], 0.1f); }
        if (l.pattern == 5) { l.top = vec3(0.32f, 0.36f, 0.24f); l.top2 = vec3(0.18f, 0.2f, 0.14f); }
        if (l.pattern == 7) { l.shortSleeves = r.chance(0.3f); static const vec3 tart[] = {{0.55f, 0.1f, 0.12f}, {0.1f, 0.2f, 0.4f}, {0.15f, 0.35f, 0.2f}}; l.top = tart[r.next() % 3]; l.top2 = r.chance(0.5f) ? vec3(0.08f) : vec3(0.85f, 0.75f, 0.4f); }
        if (l.pattern == 9) l.shortSleeves = true;
        if (l.pattern == 10) { l.top2 = accents[2 + r.next() % 4]; l.top = jitter(r, accents[2 + r.next() % 4], 0.1f); }
        l.sleeves2 = (l.pattern == 0 || l.pattern == 9) && r.chance(0.22f);
        if (l.sleeves2 && length(l.top2 - l.top) < 0.3f) l.top2 = vec3(1.0f) - l.top * 0.8f;
        // trousers: chinos, black, white, khaki join the denims; some camo cargos, tartan or pinstripe
        static const vec3 more[] = {{0.85f, 0.83f, 0.78f}, {0.62f, 0.55f, 0.4f}, {0.35f, 0.25f, 0.18f}, {0.25f, 0.3f, 0.22f}, {0.55f, 0.15f, 0.15f}};
        if (r.chance(0.35f)) l.bottom = jitter(r, more[r.next() % 5], 0.06f);
        float pb = r.uniform();
        if (pb < 0.08f) { l.patternB = 5; l.bottom = vec3(0.34f, 0.36f, 0.26f); l.bottom2 = vec3(0.2f, 0.21f, 0.15f); }
        else if (pb < 0.12f && !l.shorts) { l.patternB = 4; l.bottom = vec3(0.12f, 0.13f, 0.16f); l.bottom2 = vec3(0.6f); }
        else if (pb < 0.16f) { l.patternB = 7; l.bottom = vec3(0.45f, 0.1f, 0.12f); l.bottom2 = vec3(0.08f); }
        // jewellery
        l.chain = !female ? r.chance(0.16f) : r.chance(0.1f);
        l.watch = r.chance(0.35f);
        l.earrings = female && r.chance(0.55f);
        // accessories
        static const vec3 hats[] = {{0.08f, 0.1f, 0.2f}, {0.08f, 0.08f, 0.08f}, {0.75f, 0.12f, 0.12f}, {0.92f, 0.92f, 0.9f}, {0.3f, 0.45f, 0.3f}};
        float hr = r.uniform();
        if (female) l.hat = hr < 0.12f ? 2 : hr < 0.19f ? 1 : hr < 0.25f ? 3 : hr < 0.29f ? 4 : 0;
        else l.hat = hr < 0.22f ? 1 : hr < 0.26f ? 2 : hr < 0.33f ? 3 : hr < 0.38f ? 4 : 0;
        l.hatColor = l.hat == 2 || (l.hat == 4 && r.chance(0.5f)) ? jitter(r, vec3(0.86f, 0.76f, 0.56f), 0.05f) : hats[r.next() % 5];
        l.glasses = r.chance(0.3f);
        float br = r.uniform();
        l.bag = br < 0.14f ? 1 : (br < (female ? 0.4f : 0.2f) ? 2 : 0);
        static const vec3 bags[] = {{0.1f, 0.1f, 0.11f}, {0.35f, 0.2f, 0.1f}, {0.12f, 0.2f, 0.4f}, {0.55f, 0.35f, 0.2f}, {0.6f, 0.15f, 0.2f}};
        l.bagColor = bags[r.next() % 5];
    } else {
        l.top = swim[r.next() % 8];
        l.bottom = r.uniform() < 0.7f ? l.top : swim[r.next() % 8];
    }
    return l;
}

void Human::setLook(const Look& l, bool hero) {
    look = l;
    rig = l.rig.empty() ? nullptr : RigModel::get(l.rig);
    if (rig) {
        model = nullptr; accSub[0].count = accSub[1].count = 0; rigFall = 0;
        rigMats = rig->mats;
        hairRig = nullptr; hairMats.clear(); ownHairHidden = false;
        if (!l.hairRig.empty()) {
            RigModel* h = RigModel::get(l.hairRig);
            // the graft needs the same kept bones, in the same order (same body and rig settings when generated)
            bool same = h && h->joints.size() == rig->joints.size();
            for (size_t j = 0; same && j < rig->joints.size(); j++)
                same = h->nodes[size_t(h->joints[j])].name == rig->nodes[size_t(rig->joints[j])].name;
            if (same) { h->layFacialHairOn(*rig); hairRig = h; hairMats = h->mats; ownHairHidden = true; }
            else std::fprintf(stderr, "hair %s does not fit %s\n", l.hairRig.c_str(), l.rig.c_str());
        }
        if (l.outfitColor.x >= 0)
            for (size_t i = 0; i < rigMats.size() && i < rig->matNames.size(); i++) {
                const std::string& n = rig->matNames[i];
                if (n.find("outfit") == std::string::npos && n.find("suit") == std::string::npos && n.find("uniform") == std::string::npos) continue;
                // the dark fabric texels take the new colour (shirt, tie and buttons keep theirs)
                vec3 c(std::pow(l.outfitColor.x, 2.2f), std::pow(l.outfitColor.y, 2.2f), std::pow(l.outfitColor.z, 2.2f));
                rigMats[i].paint = vec4(c, 0.0f);
            }
        return;
    }
    auto lin = [](vec3 c) { return vec3(std::pow(c.x, 2.2f), std::pow(c.y, 2.2f), std::pow(c.z, 2.2f)); };
    Look L = l;
    // measured skin albedo is darker than the authored swatches
    L.skin = lin(l.skin) * 0.86f;
    {   // the grade boosts saturation: keep skin a little greyer and rosier than the swatch so it doesn't read orange
        float lum = 0.2126f * L.skin.x + 0.7152f * L.skin.y + 0.0722f * L.skin.z;
        L.skin = lerp(vec3(lum), L.skin, 0.72f) * vec3(1.02f, 0.98f, 1.0f);
    } L.hair = lin(l.hair); L.top = lin(l.top); L.bottom = lin(l.bottom); L.shoes = lin(l.shoes);
    std::string base = l.female ? "human_female" : "human_male";
    bool swim = l.outfit != Outfit::Street;
    model = nullptr;
    if (swim) model = HumanModel::get(base + "_swim");
    else if (hero) model = HumanModel::get(base + "_hero");
    if (!model) { model = HumanModel::get(base); swim = false; }
    mats.clear();
    draws.clear();
    hairCardsDraw = -1;
    hairShellDraw = -1;
    if (!model) return;
    const Skeleton& S = model->skel;
    auto B = [&](const std::string& n) { return S.find(n.c_str()); };
    bHips = B("hips"); bSpine = B("spine"); bChest = B("chest"); bNeck = B("neck"); bHead = B("head"); bJaw = B("jaw");
    for (int s = 0; s < 2; s++) {
        std::string x = s ? "R" : "L";
        bClav[s] = B("clav" + x); bArm[s] = B("arm" + x); bFore[s] = B("forearm" + x);
        bHand[s] = B("hand" + x); bFing[s] = B("fingers" + x);
        bThigh[s] = B("thigh" + x); bShin[s] = B("shin" + x);
        bFoot[s] = B("foot" + x); bToe[s] = B("toe" + x);
        bBreast[s] = B("breast" + x);
        bEye[s] = B("eye" + x);
    }
    for (int k = 0; k < 3; k++) bPony[k] = B("pony" + std::to_string(k + 1));
    mats.reserve(16);
    auto skinMat = [&]() {
        Material m;
        // baked anatomical skin atlas (tools/bake_skin.py) in the MakeHuman UV layout + tiling micro pores
        std::string sx = l.female ? "female" : "male";
        m.albedo = TextureCache::load("textures/skin_" + sx + "_albedo.png", true);
        m.tintB = L.hair * 0.45f + vec3(0.006f, 0.004f, 0.003f);   // eyebrow / stubble hair colour (a little darker than the hair)
        m.normal = TextureCache::load("textures/skin_" + sx + "_normal.png", false);
        m.rough = TextureCache::load("textures/skin_" + sx + "_rough.jpg", false);
        m.detail = TextureCache::load("textures/skin_pores_nrm.png", false);
        m.detailScale = 70.0f;
        m.wrinkle = TextureCache::load("textures/skin_" + sx + "_wrinkle.png", false);
        m.tint = L.skin * 1.2f;          // the albedo map stores its multiplier / 1.2
        m.normalScale = 1.0f;
        m.roughness = 0.64f * 1.6f;      // the roughness map stores its multiplier / 1.6
        m.specular = 0.32f;
        m.shading = Shading::Skin;
        return m;
    };
    auto cloth = [&](vec3 c, const char* nrm, float scale, float rough) {
        Material m;
        m.tint = c;
        m.normal = TextureCache::load(std::string("textures/") + nrm, false);
        m.normalScale = 0.7f;
        m.uvScale = vec2(scale, scale);
        m.uvMode = 4;                    // fabric coordinates around the body (the mesh uv is the skin atlas)
        m.roughness = rough;
        m.specular = 0.35f;
        m.shading = Shading::Cloth;
        return m;
    };
    for (auto& sec : model->sections) {
        auto it = model->subs.find(sec);
        if (it == model->subs.end() || it->second.count < 3) continue;
        Material m;
        if (sec == "skin") m = skinMat();
        else if (swim && sec == "shirt") m = cloth(L.top, "ph_jersey_nrm.jpg", 14.0f, 0.42f);
        else if (swim && sec == "pants") m = l.female ? cloth(L.bottom, "ph_jersey_nrm.jpg", 14.0f, 0.42f)
                                                    : cloth(L.bottom, "ph_jersey_nrm.jpg", 7.0f, 0.75f);
        else if (sec == "shirt" || sec == "sleeve" || ((sec == "upperArmLow" || sec == "forearm") && !l.shortSleeves)) {
            bool contrast = l.sleeves2 && sec != "shirt";
            bool woven = l.pattern == 2 || l.pattern == 4 || l.pattern == 7;
            m = cloth(contrast ? lin(l.top2) : L.top, woven ? "ph_denim_nrm.jpg" : "ph_jersey_nrm.jpg", 6.0f, 0.9f);
            if (l.pattern > 0 && !contrast) { m.patch = float(l.pattern); m.tintB = lin(l.top2); }
        }
        else if (sec == "upperArmLow" || sec == "forearm") m = skinMat();
        else if (sec == "pants" || ((sec == "thighLow" || sec == "shin") && !l.shorts)) {
            m = cloth(L.bottom, "ph_denim_nrm.jpg", 5.0f, 0.92f);
            if (l.patternB > 0) { m.patch = float(l.patternB); m.tintB = lin(l.bottom2); }
        }
        else if (sec == "thighLow" || sec == "shin") m = skinMat();
        else if (sec == "shoes") { m.tint = L.shoes; m.roughness = 0.5f; m.uvMode = 4; }
        else if (sec == "eyes") {
            static const char* iris[] = {"textures/iris_brown.png", "textures/iris_hazel.png", "textures/iris_blue.png"};
            m.albedo = TextureCache::load(iris[l.eye % 3], true);
            m.roughness = 0.08f;
            m.specular = 0.6f;
            m.shading = Shading::Eye;
            m.castShadow = false;
        } else if (sec == "hair") {
            m.albedo = TextureCache::load("textures/hair_strands.png", true);
            m.normal = TextureCache::load("textures/hair_strands_nrm.png", false);
            m.tint = L.hair;
            m.uvScale = vec2(5, 3);
            m.normalScale = 0.8f;
            m.roughness = 0.55f;
            m.shading = Shading::Hair;
        } else if (sec == "hairCards") {
            // alpha-tested strand ribbons over the cap: anisotropic highlights along the card direction
            m.albedo = TextureCache::load("textures/hair_cards.png", true);
            m.tint = L.hair;
            m.roughness = 0.5f;
            m.shading = Shading::Hair;
            m.uvMode = 3;
            m.alphaTest = true;
            m.softEdge = true;
            m.twoSided = true;
        } else if (sec == "hairShell") {
            m.albedo = TextureCache::load("textures/hair_shell.png", false);
            m.tint = L.hair;
            m.uvScale = vec2(15.0f, 15.0f);   // tuft spacing ~0.4 mm on the scalp (mesh units are height-normalised)
            m.roughness = 0.5f;
            m.shading = Shading::Hair;
            m.uvMode = 5;
            m.alphaTest = true;
            m.twoSided = true;
            m.castShadow = false;
        } else if (sec == "teeth") { m.tint = vec3(0.55f, 0.52f, 0.48f); m.roughness = 0.3f; m.castShadow = false; }   // in the mouth's shadow
        else if (sec == "lashes") { m.tint = L.hair * 0.4f + vec3(0.01f, 0.008f, 0.007f); m.twoSided = true; m.roughness = 0.6f; m.castShadow = false; }
        else m = skinMat();
        mats.push_back(m);
        if (sec == "hairCards") hairCardsDraw = int(draws.size());
        if (sec == "hairShell") hairShellDraw = int(draws.size());
        draws.push_back({it->second, int(mats.size() - 1)});
    }
    {
        std::vector<std::string> cs = {"shirt", "sleeve", "pants"};
        if (!swim) {
            if (!l.shortSleeves) { cs.push_back("upperArmLow"); cs.push_back("forearm"); }
            if (!l.shorts) { cs.push_back("thighLow"); cs.push_back("shin"); }
        }
        buildClothTopo(cs);
    }
    shape[0] = -1;   // force a blend
    setBodyShape(l.heavy, l.thin, l.muscle);
    pose.reset();
    pose.solve(S);
    pose.skin(S, skinMats);
    ponyInit = false;
    buildAccessories();
}

// ------------------------------------------------------------------ rigged characters

mat4 Human::rigMatrix() const {
    float h = std::max(rig->bmax.y - rig->bmin.y, 1e-4f);
    float sc = look.height / h;
    mat4 m = mat4::translate(pos) * mat4::rotateY(yaw) * mat4::translate(rigSitOff);
    if (rigFall > 0) m = m * mat4::rotate(quat::axisAngle(vec3(1, 0, 0), -rigFall * PI * 0.5f)) * mat4::translate(vec3(0, 0.12f * rigFall, 0));
    return m * mat4::scale(vec3(sc)) * mat4::translate(vec3(0, -rig->bmin.y, 0));
}


// ------------------------------------------------------------------ speech: visemes, blinks, gestures

namespace {
// the 15 mouth shapes of speech (index 0 = silence: lips together, relaxed)
const char* kVisemeNames[15] = {"", "viseme_PP", "viseme_FF", "viseme_TH", "viseme_DD", "viseme_kk", "viseme_CH",
                                "viseme_SS", "viseme_nn", "viseme_RR", "viseme_aa", "viseme_E", "viseme_I", "viseme_O", "viseme_U"};
enum Vis : uint8_t { SIL, PP, FF, TH, DD, KK, CH, SS, NN, RR, AA, EE, II, OO, UU };

std::vector<uint32_t> codepoints(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        uint8_t c = uint8_t(s[i]);
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k < n && i + size_t(k) < s.size(); k++) cp = (cp << 6) | (uint8_t(s[i + size_t(k)]) & 0x3F);
        out.push_back(cp);
        i += size_t(n);
    }
    return out;
}

// letters to mouth shapes. Arabic is written without most short vowels, so a consonant not followed by a long
// vowel gets a short open vowel after it, the way it is spoken
std::vector<uint8_t> textVisemes(const std::string& text) {
    std::vector<uint8_t> v;
    auto cps = codepoints(text);
    static const uint8_t shortV[4] = {AA, EE, AA, OO};
    int sv = 0;
    for (size_t i = 0; i < cps.size(); i++) {
        uint32_t c = cps[i];
        if (c < 0x80) c = uint32_t(std::tolower(int(c)));
        uint32_t nx = i + 1 < cps.size() ? cps[i + 1] : 0;
        if (nx < 0x80) nx = uint32_t(std::tolower(int(nx)));
        if (c >= 0x0600 && c <= 0x06FF) {
            uint8_t m;
            switch (c) {
                case 0x0627: case 0x0622: case 0x0623: case 0x0625: case 0x0649: case 0x0639: case 0x062D: m = AA; break;
                case 0x0629: case 0x0647: m = EE; break;
                case 0x0648: m = UU; break;
                case 0x064A: m = II; break;
                case 0x0628: case 0x0645: m = PP; break;
                case 0x0641: m = FF; break;
                case 0x062B: case 0x0630: case 0x0638: m = TH; break;
                case 0x062A: case 0x062F: case 0x0637: case 0x0636: case 0x0644: m = DD; break;
                case 0x0643: case 0x0642: case 0x063A: case 0x062E: m = KK; break;
                case 0x062C: case 0x0634: m = CH; break;
                case 0x0633: case 0x0635: case 0x0632: m = SS; break;
                case 0x0646: m = NN; break;
                case 0x0631: m = RR; break;
                default: continue;   // marks and punctuation
            }
            v.push_back(m);
            bool vowel = m == AA || m == EE || m == UU || m == II;
            bool nextLong = nx == 0x0627 || nx == 0x0648 || nx == 0x064A || nx == 0x0649;
            if (!vowel && !nextLong) v.push_back(shortV[sv++ & 3]);
            continue;
        }
        uint8_t m;
        if (c == 't' && nx == 'h') { m = TH; i++; }
        else if ((c == 'c' || c == 's') && nx == 'h') { m = CH; i++; }
        else switch (c) {
            case 'a': m = AA; break; case 'e': m = EE; break; case 'i': case 'y': m = II; break;
            case 'o': m = OO; break; case 'u': case 'w': m = UU; break;
            case 'p': case 'b': case 'm': m = PP; break; case 'f': case 'v': m = FF; break;
            case 't': case 'd': case 'l': m = DD; break; case 'k': case 'g': case 'q': case 'c': case 'x': m = KK; break;
            case 'j': m = CH; break; case 's': case 'z': m = SS; break; case 'n': m = NN; break; case 'r': m = RR; break;
            case 'h': m = EE; break;
            case ' ': case ',': case '.': case '!': case '?': case ';': case ':': case 0x2014:
                if (v.empty() || v.back() != SIL) v.push_back(SIL);
                continue;
            default: continue;
        }
        if (v.empty() || v.back() != m) v.push_back(m);   // doubled letters are one sound
    }
    while (!v.empty() && v.back() == SIL) v.pop_back();
    return v;
}
}  // namespace

void Human::say(const std::string& text, float seconds) {
    visemes = textVisemes(text);
    visemeAmp.assign(visemes.size(), 1.0f);
    // words come out with different stress: one amplitude per word
    float amp = 0.85f;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < visemes.size(); i++) {
        if (visemes[i] == SIL || i == 0) { h = (h ^ uint32_t(i)) * 16777619u; amp = 0.72f + 0.28f * float(h % 1000) / 1000.0f; }
        visemeAmp[i] = amp;
    }
    talkT = 0;
    talkLen = visemes.empty() ? 0.0f : std::max(seconds, 0.4f);
}

void Human::rigFace(float dt) {
    if (!faceAnim || !rig || rig->morphs.empty() || lod >= 2) return;
    size_t nm = rig->morphs.size();
    if (!morphReady) {
        morphMesh.upload(rig->restVerts, rig->restIdx);
        morphMesh.setSkin(rig->restBones, rig->restWeights);
        morphMesh.subs = rig->subs;
        morphVerts = rig->restVerts;
        morphW.assign(nm, 0.0f);
        morphShown.assign(nm, -1.0f);
        uint32_t lo = ~0u, hi = 0;
        std::vector<bool> seen(morphVerts.size(), false);
        for (auto& mo : rig->morphs)
            for (uint32_t v : mo.v) if (v < seen.size() && !seen[v]) { seen[v] = true; morphTouched.push_back(v); lo = std::min(lo, v); hi = std::max(hi, v); }
        morphLo = lo == ~0u ? 0 : lo; morphHi = hi;
        morphReady = true;
    }
    std::vector<float> goal(nm, 0.0f);
    auto set = [&](const char* name, float w) { int k = rig->morph(name); if (k >= 0) goal[size_t(k)] = std::max(goal[size_t(k)], w); };
    // blinking: every 2-5 s, a quick close and a slower open
    rigBlinkTimer -= dt;
    if (rigBlinkTimer <= 0 && rigBlinkT < 0) { rigBlinkT = 0; rigBlinkTimer = 2.0f + float(std::rand() % 1000) / 1000.0f * 3.0f; }
    float blink = 0;
    if (rigBlinkT >= 0) {
        rigBlinkT += dt;
        blink = rigBlinkT < 0.07f ? rigBlinkT / 0.07f : clampf(1.0f - (rigBlinkT - 0.07f) / 0.13f, 0.0f, 1.0f);
        if (rigBlinkT > 0.2f) rigBlinkT = -1;
    }
    set("eyeBlinkLeft", blink);
    set("eyeBlinkRight", blink);
    // speech: the current mouth shape, blending into the next one through the last part of its slot
    talkClock += dt;
    float speaking = 0;
    if (talkT < talkLen && !visemes.empty()) {
        talkT += dt;
        float u = clampf(talkT / talkLen, 0.0f, 0.9999f) * float(visemes.size());
        size_t i = size_t(u);
        float f = u - float(i);
        auto put = [&](size_t k, float w) {
            if (k >= visemes.size() || visemes[k] == SIL) return;
            float a = w * visemeAmp[k];
            set(kVisemeNames[visemes[k]], a);
            uint8_t m = visemes[k];
            if (m == AA || m == EE || m == OO) set("jawOpen", 0.25f * a);   // open vowels drop the jaw a little more
        };
        float into = smoothstep(0.55f, 1.0f, f);
        put(i, 0.9f * (1.0f - 0.6f * into));
        put(i + 1, 0.9f * into);
        speaking = 1;
        // the brows lift on stressed words
        if (i < visemeAmp.size() && visemeAmp[i] > 0.9f) set("browInnerUp", 0.25f), set("browOuterUpLeft", 0.15f), set("browOuterUpRight", 0.15f);
    }
    talkAmt += (speaking - talkAmt) * std::min(1.0f, dt * 5.0f);
    // ease toward the goal (lips move fast, the face settles) and rebuild the morphed vertices when anything moved
    bool changed = false;
    for (size_t k = 0; k < nm; k++) {
        float rate = rig->morphNames[k].rfind("viseme", 0) == 0 || rig->morphNames[k] == "jawOpen" ? 22.0f : 30.0f;
        morphW[k] += (goal[k] - morphW[k]) * std::min(1.0f, dt * rate);
        if (morphW[k] < 0.002f && goal[k] == 0) morphW[k] = 0;
        if (std::fabs(morphW[k] - morphShown[k]) > 0.004f) changed = true;
    }
    if (!changed) return;
    for (uint32_t v : morphTouched) morphVerts[v].p = rig->restVerts[v].p;
    for (size_t k = 0; k < nm; k++) {
        float w = morphW[k];
        morphShown[k] = w;
        if (w <= 0) continue;
        const auto& mo = rig->morphs[k];
        for (size_t j = 0; j < mo.v.size(); j++) morphVerts[mo.v[j]].p += mo.d[j] * w;
    }
    morphMesh.updateRange(morphVerts.data(), morphLo, size_t(morphHi - morphLo + 1));
}

// talking: the head nods and turns with the phrasing, the chest breathes with it, one hand comes up to make the point
void Human::rigGestures(float dt) {
    (void)dt;
    if (talkAmt < 0.01f || seated || sit > 0.1f || dead || speed > 0.5f || rigGlobal.empty()) return;
    auto P = [&](int n) { const mat4& G = rigGlobal[size_t(n)]; return vec3(G.m[12], G.m[13], G.m[14]); };
    auto turn = [&](int root, vec3 pivot, quat q) {
        mat4 R = mat4::translate(pivot) * mat4::rotate(q) * mat4::translate(pivot * -1.0f);
        for (size_t n = 0; n < rig->nodes.size() && n < rigGlobal.size(); n++)
            for (int a = int(n); a >= 0; a = rig->nodes[size_t(a)].parent)
                if (a == root) { rigGlobal[n] = R * rigGlobal[n]; break; }
    };
    float t = talkClock, a = talkAmt;
    int hd = rig->node("Head"), nk = rig->node("Neck");
    if (nk >= 0) {
        float nod = (0.05f * std::sin(t * 3.1f) + 0.03f * std::sin(t * 5.3f + 1.0f)) * a;
        float yawH = 0.07f * std::sin(t * 0.9f + 0.4f) * a, tilt = 0.035f * std::sin(t * 1.3f) * a;
        turn(nk, P(nk), quat::axisAngle(vec3(0, 1, 0), yawH) * quat::axisAngle(vec3(1, 0, 0), nod) * quat::axisAngle(vec3(0, 0, 1), tilt));
    } else if (hd >= 0) {
        turn(hd, P(hd), quat::axisAngle(vec3(1, 0, 0), 0.05f * std::sin(t * 3.1f) * a));
    }
    // the right forearm comes up and forward from the elbow, the hand opens and turns with the beat of the words
    for (int s = 0; s < 2; s++) {
        const char* fa = s ? "RightForeArm" : "LeftForeArm";
        const char* ua = s ? "RightArm" : "LeftArm";
        int F = rig->node(fa), U = rig->node(ua);
        if (F < 0 || U < 0) continue;
        float beat = 0.5f + 0.5f * std::sin(t * (s ? 2.3f : 1.7f) + (s ? 0.0f : 2.0f));
        float lift = (s ? 0.85f : 0.35f) * a * (0.65f + 0.35f * beat);
        float side = s ? -1.0f : 1.0f;
        // upper arm a little forward and out, elbow bent: the forearm swings forward about the model's x axis
        turn(U, P(U), quat::axisAngle(vec3(1, 0, 0), -0.18f * lift) * quat::axisAngle(vec3(0, 0, 1), side * 0.06f * lift));
        turn(F, P(F), quat::axisAngle(vec3(1, 0, 0), -1.05f * lift) * quat::axisAngle(vec3(0, 1, 0), side * 0.25f * lift));
        int H = rig->node(s ? "RightHand" : "LeftHand");
        if (H >= 0) turn(H, P(H), quat::axisAngle(vec3(0, 0, 1), side * (0.35f * beat - 0.1f) * lift));
    }
}

// car seat: from the chair pose, thighs raised and knees opened toward the pedals (radians, bone-local x)
static const float kSeatThigh = 0.32f, kSeatKnee = 0.65f;

void Human::rigUpdate(float dt) {
    if (dead) rigFall = std::min(1.0f, rigFall + dt * 2.4f);
    if (lod >= 2) {
        rigAcc += dt;
        if (rigAcc < 0.1f && !rigGlobal.empty()) return;
        dt = rigAcc;
    }
    rigAcc = 0;
    float sp = dead ? 0.0f : speed;
    float moving = clampf(sp / 1.1f, 0.0f, 1.0f), run = clampf((sp - 2.2f) / 2.3f, 0.0f, 1.0f);
    int ci[4] = {rig->clip("Idle"), rig->clip("Walk"), rig->clip("Run"), rig->clip("Sit idle (chair)")};
    if (ci[3] < 0) ci[3] = rig->clip("Sit idle");
    float w[4] = {1.0f - moving, moving * (1.0f - run), moving * run, 0.0f};
    if (ci[2] < 0) { w[1] += w[2]; w[2] = 0; }
    if (ci[1] < 0) { w[0] += w[1]; w[1] = 0; }
    // seated (in a car, on a boat) or getting in: the sitting clip takes over
    float sk = seated ? 1.0f : clampf(sit, 0.0f, 1.0f);
    if (ci[3] >= 0 && sk > 0 && !dead) {
        for (int k = 0; k < 3; k++) w[k] *= 1.0f - sk;
        w[3] = sk;
        rigT[3] += dt;
    }
    // play the gait at the pace of the body's speed (clips are authored at about 1.35 and 3.6 m/s)
    rigT[0] += dt;
    rigT[1] += dt * clampf(sp / 1.35f, 0.55f, 1.8f);
    rigT[2] += dt * clampf(sp / 3.6f, 0.7f, 1.6f);
    if (dead) w[0] = 1, w[1] = w[2] = w[3] = 0;
    // a car seat is low: from the chair pose, lift the thighs and stretch the knees toward the pedals
    std::vector<std::pair<int, quat>> extra;
    if (w[3] > 0 && seated) {
        static const char* thighs[2] = {"LeftUpLeg", "RightUpLeg"};
        static const char* shins[2] = {"LeftLeg", "RightLeg"};
        for (int s = 0; s < 2; s++) {
            int a = rig->node(thighs[s]), b = rig->node(shins[s]);
            if (a >= 0) extra.push_back({a, quat::axisAngle(vec3(1, 0, 0), kSeatThigh * w[3])});
            if (b >= 0) extra.push_back({b, quat::axisAngle(vec3(1, 0, 0), kSeatKnee * w[3])});
        }
    }
    rig->evaluate(ci, rigT, w, ci[3] >= 0 ? 4 : 3, rigGlobal, extra.empty() ? nullptr : &extra);
    // put the seated hips where the seat expects them: 0.56 x height above the body origin, over it (as the
    // procedural sitting pose of the built-in body)
    rigSitOff = vec3();
    if (w[3] > 0 && rig->hips >= 0 && size_t(rig->hips) < rigGlobal.size()) {
        float hgt = std::max(rig->bmax.y - rig->bmin.y, 1e-4f), sc = look.height / hgt;
        const mat4& H = rigGlobal[size_t(rig->hips)];
        vec3 hp((H.m[12]) * sc, (H.m[13] - rig->bmin.y) * sc, (H.m[14]) * sc);
        rigSitOff = vec3(-hp.x, 0.56f * look.height - hp.y, -hp.z) * w[3];
    }
    rigGestures(dt);
    rigReachIK();
    rig->skin(rigGlobal, rigSkin);
    rigFace(dt);
}

/// hands on a target (the steering wheel): two-bone IK on the rig's arm chains, done on the global transforms
/// (the arm's whole subtree turns about the shoulder, then the forearm's about the elbow, so fingers follow)
void Human::rigReachIK() {
    eyeShift = vec3();
    if (!hasReach[0] && !hasReach[1]) return;
    mat4 Minv = rigMatrix().inverse();
    static const char* arms[2][3] = {{"LeftArm", "LeftForeArm", "LeftHand"}, {"RightArm", "RightForeArm", "RightHand"}};
    auto P = [&](int n) { const mat4& G = rigGlobal[size_t(n)]; return vec3(G.m[12], G.m[13], G.m[14]); };
    auto turn = [&](int root, vec3 pivot, quat q) {
        mat4 R = mat4::translate(pivot) * mat4::rotate(q) * mat4::translate(pivot * -1.0f);
        for (size_t n = 0; n < rig->nodes.size() && n < rigGlobal.size(); n++)
            for (int a = int(n); a >= 0; a = rig->nodes[size_t(a)].parent)
                if (a == root) { rigGlobal[n] = R * rigGlobal[n]; break; }
    };
    // a driver sits close enough to hold the rim with bent elbows: if the wheel is beyond a relaxed reach, lean the
    // torso forward from the lower spine (up to ~14 degrees) and slide the body the rest of the way
    int hdN = rig->node("Head");
    vec3 head0 = hdN >= 0 ? P(hdN) : vec3();
    {
        float need = 0;
        vec3 fwd(0, 0, 0);
        for (int s = 0; s < 2; s++) {
            if (!hasReach[s]) continue;
            int A = rig->node(arms[s][0]), F = rig->node(arms[s][1]), H = rig->node(arms[s][2]);
            if (A < 0 || F < 0 || H < 0) continue;
            vec3 sh = P(A), tg = Minv.point(reachTarget[s]);
            float reach = (length(P(F) - sh) + length(P(H) - P(F))) * 0.84f;
            need = std::max(need, length(tg - sh) - reach);
            fwd = fwd + vec3(tg.x - sh.x, 0, tg.z - sh.z);
        }
        int sp = rig->node("Spine");
        if (need > 0.005f && length(fwd) > 1e-4f) {
            fwd = normalize(fwd);
            if (sp >= 0) {
                int nk = rig->node("Neck");
                float lever = nk >= 0 ? std::max(0.2f, P(nk).y - P(sp).y) : 0.45f;
                float ang = std::min(0.25f, need / lever);
                vec3 before = nk >= 0 ? P(nk) : P(sp);
                turn(sp, P(sp), quat::axisAngle(normalize(cross(vec3(0, 1, 0), fwd)), ang));
                vec3 after = nk >= 0 ? P(nk) : P(sp);
                need -= std::max(0.0f, dot(after - before, fwd));
            }
            if (need > 0.005f) {
                mat4 T = mat4::translate(fwd * need);
                for (auto& G : rigGlobal) G = T * G;
            }
        }
    }
    {   // the eyes go where the head went (the cockpit camera follows the lean)
        mat4 M = rigMatrix();
        eyeShift = hdN >= 0 ? M.point(P(hdN)) - M.point(head0) : vec3();
    }
    for (int s = 0; s < 2; s++) {
        if (!hasReach[s]) continue;
        int A = rig->node(arms[s][0]), F = rig->node(arms[s][1]), H = rig->node(arms[s][2]);
        if (A < 0 || F < 0 || H < 0) continue;
        vec3 sh = P(A), el = P(F), wr = P(H), tg = Minv.point(reachTarget[s]);
        float a = length(el - sh), b = length(wr - el);
        if (a < 1e-5f || b < 1e-5f) continue;
        vec3 to = tg - sh;
        float d = clampf(length(to), std::fabs(a - b) + 1e-4f, (a + b) * 0.999f);
        vec3 dir = normalize(to);
        // elbows hang down and a little out to the side, as a driver's do
        vec3 side = s == 0 ? vec3(1, 0, 0) : vec3(-1, 0, 0);
        vec3 pole = vec3(0, -1, 0) + side * 0.6f;
        vec3 pn = pole - dir * dot(pole, dir);
        if (length(pn) < 1e-4f) pn = vec3(0, 0, 1);
        pn = normalize(pn);
        float ca = clampf((a * a + d * d - b * b) / (2 * a * d), -1.0f, 1.0f);
        vec3 elNew = sh + dir * (a * ca) + pn * (a * std::sqrt(std::max(0.0f, 1 - ca * ca)));
        turn(A, sh, quat::fromTo(el - sh, elNew - sh));
        vec3 wr1 = P(H), el1 = P(F);
        turn(F, el1, quat::fromTo(wr1 - el1, sh + dir * d - el1));
        if (gripOn[s]) rigGrip(s, Minv);
        if (getenv("NL_GRIPDBG")) { vec3 w2 = P(H); std::fprintf(stderr, "grip %d: target %.3f %.3f %.3f  wrist %.3f %.3f %.3f  shoulder %.3f %.3f %.3f  arm %.3f+%.3f\n", s, tg.x, tg.y, tg.z, w2.x, w2.y, w2.z, sh.x, sh.y, sh.z, a, b); }
    }
}

/// a closed hand round a bar: the palm turned onto it (knuckles along the bar), fingers curled over it, thumb under
void Human::rigGrip(int s, const mat4& Minv) {
    const char* side = s ? "Right" : "Left";
    auto N = [&](const char* b) { return rig->node((std::string(side) + b).c_str()); };
    auto P = [&](int n) { const mat4& G = rigGlobal[size_t(n)]; return vec3(G.m[12], G.m[13], G.m[14]); };
    auto turn = [&](int root, vec3 pivot, quat q) {
        mat4 R = mat4::translate(pivot) * mat4::rotate(q) * mat4::translate(pivot * -1.0f);
        for (size_t n = 0; n < rig->nodes.size() && n < rigGlobal.size(); n++)
            for (int a = int(n); a >= 0; a = rig->nodes[size_t(a)].parent)
                if (a == root) { rigGlobal[n] = R * rigGlobal[n]; break; }
    };
    int H = N("Hand"), I1 = N("HandIndex1"), M1 = N("HandMiddle1"), P1 = N("HandPinky1"), T1 = N("HandThumb1");
    if (H < 0 || I1 < 0 || M1 < 0 || P1 < 0) return;
    // the bar's directions in the rig's space
    vec3 along = normalize(Minv.point(reachTarget[s] + gripAlong[s]) - Minv.point(reachTarget[s]));
    vec3 out = normalize(Minv.point(reachTarget[s] + gripOut[s]) - Minv.point(reachTarget[s]));
    // 1. turn the hand: fingers point the way they wrap
    vec3 hp = P(H);
    vec3 f = normalize(P(M1) - hp);
    turn(H, hp, quat::fromTo(f, out));
    auto palmNow = [&]() {
        vec3 ff = normalize(P(M1) - hp), kk = normalize(P(P1) - P(I1));
        vec3 pl = normalize(cross(ff, kk));
        bool flip = T1 >= 0 && dot(P(T1) - hp, pl) < 0;
        if (getenv("NL_GRIPDBG")) std::fprintf(stderr, "palm hand %d flip %d\n", s, int(flip));
        if (flip) pl = pl * -1.0f;   // the thumb is on the palm side
        return pl;
    };
    vec3 palm;
    if (length(gripPalm[s]) > 0.1f) {
        // 2. roll the hand about its length until the palm faces the bar
        vec3 want = Minv.point(reachTarget[s] + gripPalm[s]) - Minv.point(reachTarget[s]);
        want = want - out * dot(want, out);
        vec3 now = palmNow();
        now = now - out * dot(now, out);
        if (length(want) > 1e-4f && length(now) > 1e-4f) {
            want = normalize(want); now = normalize(now);
            float ang = std::atan2(dot(cross(now, want), out), dot(now, want));
            turn(H, hp, quat::axisAngle(out, ang));
        }
        f = normalize(P(M1) - hp);
        palm = palmNow();
    } else {
        vec3 k = P(P1) - P(I1);
        k = normalize(k - out * dot(k, out));
        vec3 a2 = along - out * dot(along, out);
        if (length(a2) > 1e-4f) {
            a2 = normalize(a2);
            if (dot(k, a2) < 0) a2 = a2 * -1.0f;   // either way along the bar: keep the smaller twist
            turn(H, hp, quat::fromTo(k, a2));
        }
        f = normalize(P(M1) - hp);
        palm = palmNow();
    }
    vec3 curlAxis = normalize(cross(f, palm));   // turning f toward the palm
    // 3. fingers close round the bar, joint by joint (each finger's own chain)
    static const char* fing[4] = {"Index", "Middle", "Ring", "Pinky"};
    static const float bend[3] = {1.05f, 1.35f, 0.9f};
    for (int fi = 0; fi < 4; fi++)
        for (int j = 1; j <= 3; j++) {
            int n = N((std::string("Hand") + fing[fi] + std::to_string(j)).c_str());
            if (n < 0) continue;
            turn(n, P(n), quat::axisAngle(curlAxis, bend[j - 1] * (fi == 0 ? 0.9f : 1.0f)));
        }
    // 4. the thumb folds across, under the bar
    if (T1 >= 0) {
        int T2 = N("HandThumb2");
        vec3 tf = normalize((T2 >= 0 ? P(T2) : P(T1) + f) - P(T1));
        vec3 tax = normalize(cross(tf, palm));
        turn(T1, P(T1), quat::axisAngle(tax, 0.45f));
        if (T2 >= 0) turn(T2, P(T2), quat::axisAngle(tax, 0.6f));
    }
}

void Human::rigSubmit(Renderer& r) {
    if (rigGlobal.empty()) rigUpdate(0.0f);
    if ((seated || sit > 0.5f) && rig->clip("Sit idle (chair)") < 0 && rig->clip("Sit idle") < 0) return;   // no seated clip: hidden
    mat4 m = rigMatrix();
    float hgt = look.height;
    // first person: fold the head (and everything hanging from it) into a point at the head joint
    const mat4* skin = rigSkin;
    static mat4 fp[32];
    int head = hideHead ? (rig->node("Neck") >= 0 ? rig->node("Neck") : rig->node("Head")) : -1;
    if (head >= 0 && size_t(head) < rigGlobal.size()) {
        const mat4& H = rigGlobal[size_t(head)];
        vec3 hp(H.m[12], H.m[13], H.m[14]);
        mat4 fold = mat4::translate(hp) * mat4::scale(vec3(0.001f, 0.001f, 0.001f)) * mat4::translate(hp * -1.0f);
        for (size_t k = 0; k < rig->joints.size() && k < 32; k++) {
            bool under = false;
            for (int n = rig->joints[k]; n >= 0; n = rig->nodes[size_t(n)].parent) if (n == head) { under = true; break; }
            fp[k] = under ? fold * rigSkin[k] : rigSkin[k];
        }
        skin = fp;
    }
    for (const auto& sm : rig->subs) {
        // a grafted cut brings its own hair and beard (none: clean-shaven)
        if (ownHairHidden && (rig->matNames[size_t(sm.material)] == "hair" || rig->matNames[size_t(sm.material)] == "beard")) continue;
        DrawItem d;
        d.hasBounds = true;
        d.bmin = pos - vec3(hgt, 0.3f, hgt);
        d.bmax = pos + vec3(hgt, hgt + 0.3f, hgt);
        d.mesh = morphReady ? &morphMesh : &rig->mesh;
        d.sub = sm;
        d.mat = &rigMats[size_t(sm.material)];
        d.model = m;
        d.bones = skin;
        d.boneCount = int(rig->joints.size());
        d.skinned = true;
        r.submit(d);
    }
    if (hairRig && head < 0)
        for (const auto& sm : hairRig->subs) {
            DrawItem d;
            d.hasBounds = true;
            d.bmin = pos - vec3(hgt, 0.3f, hgt);
            d.bmax = pos + vec3(hgt, hgt + 0.3f, hgt);
            d.mesh = &hairRig->mesh;
            d.sub = sm;
            d.mat = &hairMats[size_t(sm.material)];
            d.model = m;
            d.bones = skin;
            d.boneCount = int(rig->joints.size());
            d.skinned = true;
            r.submit(d);
        }
}

// ------------------------------------------------------------------ accessories

void Human::buildAccessories() {
    accSub[0].count = accSub[1].count = 0;
    if (!model || shapedVerts.empty() || look.outfit != Outfit::Street ||
        (!look.hat && !look.bag && !look.glasses && !look.chain && !look.watch && !look.earrings)) return;
    const auto& bi = model->boneIdx;
    const auto& bw = model->boneW;
    auto weightOf = [&](size_t i, int b) {
        float w = 0;
        for (int k = 0; k < 4; k++) if (int(bi[i][k] + 0.5f) == b) w += bw[i][k];
        return w;
    };
    // measure from the body surface only (hair cards and the ponytail would inflate the head)
    std::vector<char> onSkin(shapedVerts.size(), 0);
    for (auto it = model->subs.begin(); it != model->subs.end(); ++it) {
        if (it->first.rfind("hair", 0) == 0 || it->first == "lashes" || it->first == "teeth") continue;
        for (uint32_t k = 0; k < it->second.count; k++) {
            uint32_t vi = model->indices[it->second.first + k];
            if (vi < onSkin.size()) onSkin[vi] = 1;
        }
    }
    auto weightOfAll = weightOf;
    auto weightOfSkin = [&](size_t i, int b) { return onSkin[i] ? weightOfAll(i, b) : 0.0f; };
    // measure the head and the eyes from the shaped bind-pose vertices
    vec3 eyeSum[2]; int eyeN[2] = {0, 0};
    vec3 headSum; int headN = 0;
    for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++) {
        for (int s = 0; s < 2; s++) if (bEye[s] >= 0 && weightOf(i, bEye[s]) > 0.5f) { eyeSum[s] = eyeSum[s] + shapedVerts[i].p; eyeN[s]++; }
        if (weightOfSkin(i, bHead) > 0.8f) { headSum = headSum + shapedVerts[i].p; headN++; }
    }
    if (!eyeN[0] || !eyeN[1] || !headN) return;
    vec3 e0 = eyeSum[0] / float(eyeN[0]), e1 = eyeSum[1] / float(eyeN[1]);
    vec3 eyeMid = (e0 + e1) * 0.5f;
    vec3 headC = headSum / float(headN);
    vec3 up(0, 1, 0);
    vec3 fwd = eyeMid - headC; fwd.y = 0;
    if (length(fwd) < 1e-5f) return;
    fwd = normalize(fwd);
    vec3 rt = normalize(cross(up, fwd));
    // head extents in the head's own frame
    float rMin = 1e9f, rMax = -1e9f, fMin = 1e9f, fMax = -1e9f, top = -1e9f;
    for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++) {
        if (weightOfSkin(i, bHead) < 0.8f) continue;
        vec3 p = shapedVerts[i].p;
        float r = dot(p - headC, rt), f = dot(p - headC, fwd);
        rMin = std::min(rMin, r); rMax = std::max(rMax, r); fMin = std::min(fMin, f); fMax = std::max(fMax, f);
        top = std::max(top, p.y);
    }
    float W = rMax - rMin, D = fMax - fMin;
    vec3 hc = headC + rt * ((rMin + rMax) * 0.5f) + fwd * ((fMin + fMax) * 0.5f);
    MeshBuilder fab, gls;
    std::vector<vec4> boneA, boneB;   // per-vertex bone of the fabric / glossy builders
    auto lin = [](vec3 c) { return vec3(std::pow(c.x, 2.2f), std::pow(c.y, 2.2f), std::pow(c.z, 2.2f)); };
    auto tag = [&](MeshBuilder& mb, std::vector<vec4>& bv, int bone) { while (bv.size() < mb.v.size()) bv.push_back(vec4(float(bone), 0, 0, 0)); };
    // an ellipsoid cap above y0: radii along right / up / forward, rings x segments
    auto dome = [&](vec3 c, float rr, float ry, float rf, float droop) {
        const int RINGS = 7, SEG = 20;
        uint32_t base = uint32_t(fab.v.size());
        for (int a = 0; a <= RINGS; a++) {
            float th = float(a) / RINGS * 1.5707963f;
            for (int b = 0; b <= SEG; b++) {
                float ph = float(b) / SEG * 6.2831853f;
                vec3 dir = rt * (std::cos(ph) * std::cos(th)) + fwd * (std::sin(ph) * std::cos(th)) + up * std::sin(th);
                vec3 p = c + rt * (std::cos(ph) * std::cos(th) * rr) + fwd * (std::sin(ph) * std::cos(th) * rf) + up * (std::sin(th) * ry);
                // the back sits a little lower than the front so the crown follows the skull
                if (a == 0) p.y -= droop * std::max(0.0f, -std::sin(ph));
                fab.add(p, normalize(dir), vec2(float(b) / SEG, float(a) / RINGS));
            }
        }
        for (int a = 0; a < RINGS; a++)
            for (int b = 0; b < SEG; b++) {
                uint32_t i0 = base + uint32_t(a * (SEG + 1) + b), i1 = i0 + 1, i2 = i0 + SEG + 1, i3 = i2 + 1;
                vec3 n = fab.v[i0].n;
                fab.tri(i0, i1, i3, n); fab.tri(i0, i3, i2, n);
            }
    };
    // a brim ring around the crown edge: width(phi) outward, sagging by `sag` at the rim
    auto brim = [&](vec3 c, float rr, float rf, float (*width)(float), float scale, float sag) {
        const int SEG = 28;
        uint32_t base = uint32_t(fab.v.size());
        for (int b = 0; b <= SEG; b++) {
            float ph = float(b) / SEG * 6.2831853f;
            vec3 dir = rt * std::cos(ph) + fwd * std::sin(ph);
            vec3 in = c + rt * (std::cos(ph) * rr * 0.98f) + fwd * (std::sin(ph) * rf * 0.98f);
            float w = width(ph) * scale;
            vec3 out = in + dir * w - up * (sag * w);
            fab.add(in, up, vec2(0, 0));
            fab.add(out, up, vec2(1, 0));
        }
        for (int b = 0; b < SEG; b++) {
            uint32_t i0 = base + uint32_t(b * 2), i1 = i0 + 1, i2 = i0 + 2, i3 = i0 + 3;
            fab.tri(i0, i2, i3, up); fab.tri(i0, i3, i1, up);
        }
    };
    float eyeY = eyeMid.y;
    if (look.hat == 1) {
        fab.color = vec4(lin(look.hatColor), 1);
        vec3 c = hc; c.y = eyeY + 0.30f * W;
        float ry = top - c.y + 0.05f * W;
        dome(c, W * 0.56f, ry, D * 0.56f, 0.12f * W);
        // the peak: front only, stiffer and a little lower at its tip
        brim(c, W * 0.56f, D * 0.56f, [](float ph) { return std::max(0.0f, std::sin(ph)) * std::max(0.0f, std::sin(ph)); }, 0.62f * W, 0.18f);
        tag(fab, boneA, bHead);
    } else if (look.hat == 2) {
        fab.color = vec4(lin(look.hatColor), 1);
        vec3 c = hc; c.y = eyeY + 0.33f * W;
        float ry = top - c.y + 0.08f * W;
        dome(c, W * 0.58f, ry, D * 0.58f, 0.0f);
        brim(c, W * 0.58f, D * 0.58f, [](float) { return 1.0f; }, 0.62f * W, 0.22f);
        tag(fab, boneA, bHead);
    } else if (look.hat == 3) {
        // knitted beanie: a taller, snug crown pulled down to the brows, with a folded cuff
        fab.color = vec4(lin(look.hatColor), 1);
        vec3 c = hc; c.y = eyeY + 0.2f * W;
        float ry = top - c.y + 0.1f * W;
        dome(c, W * 0.55f, ry, D * 0.55f, 0.1f * W);
        brim(c, W * 0.555f, D * 0.555f, [](float) { return 1.0f; }, 0.05f * W, -3.2f);
        tag(fab, boneA, bHead);
    } else if (look.hat == 4) {
        // bucket hat: rounded crown, a soft brim angled down all round
        fab.color = vec4(lin(look.hatColor), 1);
        vec3 c = hc; c.y = eyeY + 0.3f * W;
        float ry = top - c.y + 0.07f * W;
        dome(c, W * 0.575f, ry, D * 0.575f, 0.0f);
        brim(c, W * 0.575f, D * 0.575f, [](float) { return 1.0f; }, 0.3f * W, 0.75f);
        tag(fab, boneA, bHead);
    }
    const vec3 gold(0.98f, 0.72f, 0.3f);
    // a closed loop of small boxes through the given points (chains, straps)
    auto loop = [&](MeshBuilder& mb, const std::vector<vec3>& pts, float t, vec3 nrm) {
        for (size_t k = 0; k < pts.size(); k++) {
            vec3 a = pts[k], b = pts[(k + 1) % pts.size()];
            vec3 d = b - a; float len = length(d);
            if (len < 1e-6f) continue;
            vec3 ax = d / len, sd = normalize(cross(nrm, ax));
            mb.box((a + b) * 0.5f, ax * (len * 0.5f + t * 0.5f), sd * t, normalize(cross(ax, sd)) * t);
        }
    };
    if (look.chain && bNeck >= 0) {
        // a gold chain resting on the base of the neck and dipping onto the chest
        vec3 nc; int nn = 0; float nlow = 1e9f;
        for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++)
            if (weightOfSkin(i, bNeck) > 0.6f) { nc = nc + shapedVerts[i].p; nn++; nlow = std::min(nlow, shapedVerts[i].p.y); }
        if (nn) {
            nc = nc / float(nn);
            float rad = 0;
            int rn = 0;
            for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++)
                if (weightOfSkin(i, bNeck) > 0.6f && shapedVerts[i].p.y < nlow + 0.15f * W) {
                    vec3 d = shapedVerts[i].p - nc; d.y = 0; rad += length(d); rn++;
                }
            rad = rn ? rad / float(rn) * 1.25f : 0.45f * W;
            std::vector<vec3> pts;
            const int N = 22;
            for (int k = 0; k < N; k++) {
                float a = float(k) / N * 6.2831853f;
                float fr = std::sin(a);    // +1 at the front
                vec3 p = nc + rt * (std::cos(a) * rad * 1.05f) + fwd * (fr * rad * (fr > 0 ? 1.15f : 0.95f));
                p.y = nlow + 0.02f * W - std::max(0.0f, fr) * std::max(0.0f, fr) * 0.55f * W + std::max(0.0f, -fr) * 0.12f * W;
                pts.push_back(p);
            }
            gls.color = vec4(lin(gold), 1);
            loop(gls, pts, 0.022f * W, up);
            tag(gls, boneB, bChest);
        }
    }
    if (look.watch && bFore[0] >= 0 && bHand[0] >= 0) {
        // a watch on the left wrist: the end of the forearm next to the hand
        vec3 fc, hcen; int fn = 0, hn = 0;
        for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++) {
            if (weightOfSkin(i, bFore[0]) > 0.7f) { fc = fc + shapedVerts[i].p; fn++; }
            if (weightOfSkin(i, bHand[0]) > 0.7f) { hcen = hcen + shapedVerts[i].p; hn++; }
        }
        if (fn && hn) {
            fc = fc / float(fn); hcen = hcen / float(hn);
            vec3 ax = normalize(hcen - fc);
            float tmax = -1e9f;
            for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++)
                if (weightOfSkin(i, bFore[0]) > 0.7f) tmax = std::max(tmax, dot(shapedVerts[i].p - fc, ax));
            float tw = tmax - 0.12f * W;
            vec3 wc = fc + ax * tw;
            float rad = 0; int rn = 0;
            for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++) {
                if (weightOfSkin(i, bFore[0]) < 0.4f) continue;
                vec3 d = shapedVerts[i].p - fc;
                if (std::fabs(dot(d, ax) - tw) > 0.06f * W) continue;
                d = d - ax * dot(d, ax); rad += length(d); rn++;
            }
            if (rn) {
                rad = rad / float(rn) * 1.12f;
                vec3 e1 = normalize(cross(ax, std::fabs(ax.y) < 0.9f ? up : fwd)), e2 = normalize(cross(ax, e1));
                std::vector<vec3> pts;
                for (int k = 0; k < 14; k++) { float a = float(k) / 14 * 6.2831853f; pts.push_back(wc + (e1 * std::cos(a) + e2 * std::sin(a)) * rad); }
                float hsh = std::sin(look.hatColor.x * 91.7f + look.bagColor.y * 47.3f + look.height * 13.1f) * 43758.5f;
                bool goldW = hsh - std::floor(hsh) < 0.35f;
                gls.color = vec4(goldW ? lin(gold) : vec3(0.55f, 0.56f, 0.58f), 1);
                loop(gls, pts, 0.05f * W, ax);
                // the case on the back of the wrist (outward = away from the body's centre line)
                vec3 out = wc - headC; out = out - ax * dot(out, ax); out.y = 0;
                vec3 dir = length(out) > 1e-5f ? normalize(out) : e1;
                dir = normalize(dir - ax * dot(dir, ax));
                vec3 side = normalize(cross(ax, dir));
                gls.box(wc + dir * (rad + 0.03f * W), ax * (0.11f * W), side * (0.1f * W), dir * (0.035f * W));
                gls.color = vec4(0.02f, 0.02f, 0.025f, 1);
                gls.box(wc + dir * (rad + 0.066f * W), ax * (0.085f * W), side * (0.078f * W), dir * (0.004f * W));
                tag(gls, boneB, bFore[0]);
            }
        }
    }
    if (look.earrings) {
        // small gold hoops at the ear lobes: the head's widest points a little below the eyes
        for (int s = 0; s < 2; s++) {
            float side = s ? 1.0f : -1.0f, best = -1e9f;
            vec3 lobe;
            for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++) {
                if (weightOfSkin(i, bHead) < 0.8f) continue;
                vec3 p = shapedVerts[i].p;
                if (p.y > eyeY - 0.12f * W || p.y < eyeY - 0.42f * W) continue;
                float r = dot(p - hc, rt) * side - std::fabs(dot(p - hc, fwd) + 0.05f * D) * 0.3f;
                if (r > best) { best = r; lobe = p; }
            }
            if (best < -1e8f) continue;
            vec3 c = lobe + rt * (side * 0.01f * W) - up * (0.1f * W);
            std::vector<vec3> pts;
            for (int k = 0; k < 10; k++) { float a = float(k) / 10 * 6.2831853f; pts.push_back(c + (fwd * std::cos(a) + up * std::sin(a)) * (0.07f * W)); }
            gls.color = vec4(lin(gold), 1);
            loop(gls, pts, 0.014f * W, rt);
            tag(gls, boneB, bHead);
        }
    }
    if (look.glasses) {
        gls.color = vec4(0.012f, 0.012f, 0.014f, 1);
        float lensRX = 0.17f * W, lensRY = 0.12f * W;
        vec3 ctr[2];
        for (int s = 0; s < 2; s++) {
            vec3 e = s ? e1 : e0;
            ctr[s] = e + fwd * (0.2f * W) + up * (0.01f * W);
            // the lens curves back toward the temple
            float side = dot(e - eyeMid, rt) > 0 ? 1.0f : -1.0f;
            uint32_t c0 = gls.add(ctr[s], fwd, vec2(0.5f, 0.5f));
            const int SEG = 16;
            for (int k = 0; k <= SEG; k++) {
                float a = float(k) / SEG * 6.2831853f;
                float cx = std::cos(a), cy = std::sin(a);
                vec3 p = ctr[s] + rt * (cx * lensRX) + up * (cy * lensRY * (cy < 0 ? 0.85f : 1.0f)) - fwd * (std::max(0.0f, cx * side) * 0.05f * W);
                gls.add(p, normalize(fwd + rt * (cx * side * 0.25f)), vec2(0.5f + cx * 0.5f, 0.5f + cy * 0.5f));
            }
            for (int k = 0; k < SEG; k++) gls.tri(c0, c0 + 1 + uint32_t(k), c0 + 2 + uint32_t(k), fwd);
        }
        // bridge and temple arms
        float t = 0.022f * W;
        vec3 br = (ctr[0] + ctr[1]) * 0.5f + up * (0.05f * W);
        gls.box(br, rt * (length(ctr[1] - ctr[0]) * 0.5f - lensRX * 0.9f), up * t, fwd * t);
        for (int s = 0; s < 2; s++) {
            float side = dot(ctr[s] - eyeMid, rt) > 0 ? 1.0f : -1.0f;
            vec3 a = ctr[s] + rt * (side * lensRX) + up * (0.04f * W) - fwd * (0.04f * W);
            vec3 b = hc + rt * (side * W * 0.53f) + up * (a.y - hc.y) - fwd * (D * 0.12f);
            b.y = a.y;
            vec3 mid = (a + b) * 0.5f, d = b - a;
            vec3 ax = normalize(d);
            vec3 sideN = normalize(cross(up, ax));
            gls.box(mid, ax * (length(d) * 0.5f), up * t, sideN * t);
        }
        tag(gls, boneB, bHead);
    }
    if (look.bag) {
        // measure the torso around the chest bone
        float tr0 = 1e9f, tr1 = -1e9f, tf0 = 1e9f, ty1 = -1e9f, ty0 = 1e9f;
        vec3 tc; int tn = 0;
        for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++) {
            if (weightOfSkin(i, bChest) < 0.6f) continue;
            vec3 p = shapedVerts[i].p;
            tc = tc + p; tn++;
        }
        if (tn) {
            tc = tc / float(tn);
            for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++) {
                if (weightOfSkin(i, bChest) < 0.6f) continue;
                vec3 p = shapedVerts[i].p;
                float r = dot(p - tc, rt), f = dot(p - tc, fwd);
                tr0 = std::min(tr0, r); tr1 = std::max(tr1, r); tf0 = std::min(tf0, f);
                ty0 = std::min(ty0, p.y); ty1 = std::max(ty1, p.y);
            }
            fab.color = vec4(lin(look.bagColor), 1);
            size_t start = fab.v.size();
            if (look.bag == 1) {
                // backpack on the shoulder blades, two straps over the shoulders
                float bw = 1.9f * W, bh = 2.6f * W, bd = 0.85f * W;
                vec3 c = tc + rt * ((tr0 + tr1) * 0.5f) + fwd * (tf0 - bd * 0.5f - 0.03f * W);
                c.y = ty1 - 0.35f * W - bh * 0.5f;
                fab.box(c, rt * (bw * 0.5f), up * (bh * 0.5f), fwd * (bd * 0.5f));
                fab.box(c + up * (bh * 0.15f) - fwd * (bd * 0.55f), rt * (bw * 0.4f), up * (bh * 0.25f), fwd * (0.12f * W));   // front pocket
                for (int s = 0; s < 2; s++) {
                    float x = (s ? 1.0f : -1.0f) * bw * 0.3f;
                    vec3 a = c + rt * x + up * (bh * 0.5f) + fwd * (bd * 0.2f);
                    fab.box(a + fwd * (0.25f * W) + up * (0.12f * W), rt * (0.1f * W), up * (0.04f * W), fwd * (0.35f * W));
                }
            } else {
                // a small shoulder bag at the hip, strap across the chest
                float side = 1.0f;
                vec3 c = tc + rt * (tr1 + 0.32f * W * side) + fwd * (0.05f * W);
                c.y = ty0 - 1.3f * W;
                fab.box(c, fwd * (0.75f * W), up * (0.55f * W), rt * (0.22f * W));
                vec3 a = tc + rt * (tr0 * 0.6f) + up * (ty1 - tc.y - 0.2f * W) + fwd * (dot(vec3(0), fwd));
                vec3 b = c + up * (0.5f * W);
                vec3 d = b - a, ax = normalize(d);
                // the strap rides just off the chest surface
                float fFront = -1e9f;
                for (size_t i = 0; i < shapedVerts.size() && i < bi.size(); i++)
                    if (weightOf(i, bChest) > 0.6f) fFront = std::max(fFront, dot(shapedVerts[i].p - tc, fwd));
                vec3 off = fwd * (fFront + 0.04f * W);
                fab.box((a + b) * 0.5f + off, ax * (length(d) * 0.5f), normalize(cross(fwd, ax)) * (0.13f * W), fwd * (0.02f * W));
            }
            (void)start;
            tag(fab, boneA, bChest);
        }
    }
    // one mesh: fabric first, then the glossy part
    std::vector<Vertex> v = fab.v;
    std::vector<uint32_t> idx = fab.idx;
    std::vector<vec4> bones = boneA;
    uint32_t off = uint32_t(v.size());
    for (auto& x : gls.v) v.push_back(x);
    for (auto i : gls.idx) idx.push_back(i + off);
    for (auto& b : boneB) bones.push_back(b);
    if (idx.empty()) return;
    std::vector<vec4> weights(bones.size(), vec4(1, 0, 0, 0));
    accMesh.upload(v, idx);
    accMesh.setSkin(bones, weights);
    accSub[0] = {0, uint32_t(fab.idx.size()), 0};
    accSub[1] = {uint32_t(fab.idx.size()), uint32_t(gls.idx.size()), 1};
    accMat[0] = Material();
    accMat[0].roughness = 0.85f; accMat[0].specular = 0.3f; accMat[0].shading = Shading::Cloth; accMat[0].twoSided = true;
    accMat[1] = Material();
    accMat[1].tint = vec3(1.0f); accMat[1].metallic = 0.7f; accMat[1].roughness = 0.12f; accMat[1].specular = 0.9f; accMat[1].twoSided = true;
}

// ------------------------------------------------------------------ blend shapes

void Human::setBodyShape(float heavy, float thin, float muscle) {
    if (!model) return;
    float w[3] = {clampf(heavy, 0, 1), clampf(thin, 0, 1), clampf(muscle, 0, 1)};
    if (std::fabs(w[0] - shape[0]) + std::fabs(w[1] - shape[1]) + std::fabs(w[2] - shape[2]) < 1e-3f) return;
    for (int k = 0; k < 3; k++) shape[k] = w[k];
    look.heavy = w[0]; look.thin = w[1]; look.muscle = w[2];
    blendMesh();
}

void Human::buildClothTopo(const std::vector<std::string>& sections) {
    static std::map<std::string, ClothTopo> cache;
    std::string key = std::to_string(reinterpret_cast<uintptr_t>(model));
    for (auto& c : sections) key += "|" + c;
    auto it = cache.find(key);
    if (it != cache.end()) { cloth = &it->second; return; }
    ClothTopo& T = cache[key];
    const auto& V = model->verts;
    // weld vertices that share a position (uv seams split them)
    T.canon.assign(V.size(), 0);
    std::map<std::tuple<long, long, long>, int> weld;
    for (size_t i = 0; i < V.size(); i++) {
        auto k = std::make_tuple(std::lround(V[i].p.x * 20000.0), std::lround(V[i].p.y * 20000.0), std::lround(V[i].p.z * 20000.0));
        auto w = weld.find(k);
        if (w == weld.end()) { weld[k] = int(i); T.canon[i] = int(i); } else T.canon[i] = w->second;
    }
    auto isCloth = [&](const std::string& n) { for (auto& c : sections) if (c == n) return true; return false; };
    std::vector<char> inCloth(V.size(), 0), fixed(V.size(), 0);
    for (auto& [name, sub] : model->subs) {
        bool c = isCloth(name);
        for (uint32_t k = 0; k < sub.count; k++) {
            int cv = T.canon[model->indices[sub.first + k]];
            if (c) inCloth[size_t(cv)] = 1; else fixed[size_t(cv)] = 1;
        }
        if (c) for (uint32_t k = 0; k < sub.count; k++) T.tris.push_back(model->indices[sub.first + k]);
    }
    std::vector<std::vector<int>> adj(V.size());
    for (size_t t = 0; t + 2 < T.tris.size(); t += 3)
        for (int e = 0; e < 3; e++) {
            int a = T.canon[T.tris[t + size_t(e)]], b = T.canon[T.tris[t + size_t((e + 1) % 3)]];
            adj[size_t(a)].push_back(b); adj[size_t(b)].push_back(a);
        }
    // a denser mesh needs more passes to smooth the same anatomy away (diffusion: passes ~ density^2)
    { auto sh = model->subs.find("shirt"); float dens = sh != model->subs.end() ? float(sh->second.count) / 3363.0f : 1.0f;
      T.iterations = std::min(40, int(std::lround(8.0f * dens))); }
    T.nbrStart.push_back(0);
    size_t nCloth = 0, nFixed = 0; for (size_t i = 0; i < V.size(); i++) if (inCloth[i] && T.canon[i] == int(i)) { nCloth++; if (fixed[i]) nFixed++; }
    std::fprintf(stderr, "cloth topo %s: %zu cloth verts, %zu fixed, %d passes\n", key.c_str(), nCloth, nFixed, T.iterations);
    for (size_t i = 0; i < V.size(); i++) {
        if (!inCloth[i] || fixed[i] || T.canon[i] != int(i)) continue;
        auto& a = adj[i];
        std::sort(a.begin(), a.end());
        a.erase(std::unique(a.begin(), a.end()), a.end());
        T.movable.push_back(int(i));
        for (int n : a) T.nbr.push_back(n);
        T.nbrStart.push_back(int(T.nbr.size()));
    }
}

void Human::blendMesh() {
    std::vector<Vertex> v = model->verts;
    // MakeHuman's macro targets are mild: scale them to the full adult range (heavy, thin, muscular)
    static const float gain[3] = {2.6f, 1.7f, 1.6f};
    for (size_t k = 0; k < model->morphPos.size(); k++) {
        // 0..2 body shape, 3.. face shape (ethnicity, age, jaw, cheekbones, nose, brow; may be negative)
        float w = k < 3 ? shape[k] * gain[k] : (k < size_t(EXPR_FIRST_MORPH) ? look.face[k - 3] : 0.0f);   // expressions: applyExpressions()
        if (std::fabs(w) < 1e-4f) continue;
        const auto& dp = model->morphPos[k];
        const auto& dn = model->morphNrm[k];
        for (size_t i = 0; i < v.size(); i++) {
            v[i].p = v[i].p + dp[i] * w;
            v[i].n = v[i].n + dn[i] * w;
        }
    }
    for (auto& x : v) x.n = normalize(x.n);
    float bodyHeight = 0;
    { float y0 = 1e9f, y1 = -1e9f; for (auto& x : v) { y0 = std::min(y0, x.p.y); y1 = std::max(y1, x.p.y); } bodyHeight = y1 - y0; }
    if (cloth && !cloth->movable.empty()) {
        // drape: Laplacian smoothing of the garment surface (anatomy detail goes, the overall shape stays), then lift it
        // off the skin by about half an edge so the fabric has thickness, and recompute the garment's normals
        const auto& T = *cloth;
        std::vector<vec3> P(v.size());
        for (size_t i = 0; i < v.size(); i++) P[i] = v[size_t(T.canon[i])].p;
        std::vector<vec3> Q = P;
        // drape: fabric spans the hollows of the body (between and under the pecs, the navel, the small of the back)
        // but never sinks into it: each pass moves a vertex outward toward its neighbours' average, never inward,
        // plus a little tangential relaxation so the mesh stays even
        for (int it = 0; it < T.iterations * 2; it++) {
            for (size_t m = 0; m < T.movable.size(); m++) {
                int i = T.movable[m];
                int n0 = T.nbrStart[m], n1 = T.nbrStart[m + 1];
                if (n1 <= n0) continue;
                vec3 avg;
                for (int kk = n0; kk < n1; kk++) avg = avg + P[size_t(T.nbr[size_t(kk)])];
                avg = avg / float(n1 - n0);
                vec3 n = v[size_t(i)].n, d = avg - P[size_t(i)];
                float out = dot(d, n);
                vec3 tang = d - n * out;
                Q[size_t(i)] = P[size_t(i)] + n * (std::max(0.0f, out) * 0.9f) + tang * 0.25f;
            }
            P.swap(Q);
            Q = P;
        }
        // lift off the body by ~1.2 cm (relative to body height); the skin under the garment is not drawn
        float lift = 0.004f * bodyHeight;
        for (size_t m = 0; m < T.movable.size(); m++) {
            int i = T.movable[m];
            P[size_t(i)] = P[size_t(i)] + v[size_t(i)].n * lift;
        }
        std::vector<vec3> N(v.size(), vec3());
        std::vector<char> mov(v.size(), 0);
        for (int i : T.movable) mov[size_t(i)] = 1;
        for (size_t t = 0; t + 2 < T.tris.size(); t += 3) {
            int a = T.canon[T.tris[t]], b = T.canon[T.tris[t + 1]], c = T.canon[T.tris[t + 2]];
            vec3 fn = cross(P[size_t(b)] - P[size_t(a)], P[size_t(c)] - P[size_t(a)]);
            N[size_t(a)] = N[size_t(a)] + fn; N[size_t(b)] = N[size_t(b)] + fn; N[size_t(c)] = N[size_t(c)] + fn;
        }
        for (size_t i = 0; i < v.size(); i++) {
            int c = T.canon[i];
            if (!mov[size_t(c)]) continue;
            v[i].p = P[size_t(c)];
            if (length(N[size_t(c)]) > 1e-12f) {
                vec3 nn = normalize(N[size_t(c)]);
                v[i].n = dot(nn, v[i].n) < 0 ? nn * -1.0f : nn;
            }
        }
    }
    shapedVerts = v;
    for (int e = 0; e < EXPR_COUNT; e++) exprShown[e] = 0.0f;
    mesh.upload(v, model->indices);
    mesh.setSkin(model->boneIdx, model->boneW);
    applyExpressions();
}

// ------------------------------------------------------------------ face

void Human::setMood(Mood m) {
    static const float presets[6][EXPR_COUNT] = {
        // blinkL blinkR smile browUp browInner frown mouthOpen sad squint
        {0, 0, 0, 0, 0, 0, 0, 0, 0},
        {0, 0, 0.8f, 0.15f, 0, 0, 0.1f, 0, 0.3f},
        {0, 0, 0, 0.1f, 0.8f, 0, 0.05f, 0.4f, 0},
        {0, 0, 0, 0, 0, 0.9f, 0, 0.2f, 0.4f},
        {0, 0, 0, 0.9f, 0.7f, 0, 0.55f, 0.2f, 0},
        {0, 0, 0, 0, 0.6f, 0.1f, 0, 0.8f, 0.1f}};
    for (int e = 2; e < EXPR_COUNT; e++) exprGoal[e] = presets[int(m)][e];
}

void Human::applyExpressions() {
    if (!model || shapedVerts.empty() || model->morphPos.size() < size_t(EXPR_FIRST_MORPH + EXPR_COUNT)) return;
    bool changed = false;
    for (int e = 0; e < EXPR_COUNT; e++) changed |= std::fabs(expr[e] - exprShown[e]) > 0.01f;
    if (!changed) return;
    // only the face moves: start from the shaped mesh, add the sparse expression deltas, upload once
    std::vector<Vertex> v = shapedVerts;
    std::vector<uint8_t> touched(v.size(), 0);
    for (int e = 0; e < EXPR_COUNT; e++) {
        float w = expr[e];
        exprShown[e] = w;
        if (w < 1e-3f) continue;
        size_t k = size_t(EXPR_FIRST_MORPH + e);
        const auto& dp = model->morphPos[k];
        const auto& dn = model->morphNrm[k];
        for (uint32_t i : model->morphIdx[k]) {
            v[i].p = v[i].p + dp[i] * w;
            v[i].n = v[i].n + dn[i] * w;
            touched[i] = 1;
        }
    }
    for (size_t i = 0; i < v.size(); i++)
        if (touched[i]) v[i].n = normalize(v[i].n);
    mesh.updateVertices(v);
}

void Human::facial(float dt) {
    if (dead) {
        // eyes half closed, jaw slack
        for (int e = 0; e < EXPR_COUNT; e++) exprGoal[e] = 0.0f;
        exprGoal[int(Expr::BlinkL)] = exprGoal[int(Expr::BlinkR)] = 0.7f;
        exprGoal[int(Expr::MouthOpen)] = 0.35f;
    } else {
        // blinks every 2-6 s (closing fast, opening slower), sometimes a double blink
        blinkTimer -= dt;
        if (blinkTimer <= 0 && blinkT < 0) {
            blinkT = 0;
            blinkTimer = (std::fmod(timeAcc * 7.31f, 1.0f) < 0.15f) ? 0.35f : 2.0f + std::fmod(timeAcc * 3.17f + pos.x, 4.0f);
        }
        float b = 0;
        if (blinkT >= 0) {
            blinkT += dt;
            b = blinkT < 0.06f ? blinkT / 0.06f : clampf(1.0f - (blinkT - 0.08f) / 0.14f, 0.0f, 1.0f);
            if (blinkT > 0.24f) blinkT = -1.0f;
        }
        expr[int(Expr::BlinkL)] = expr[int(Expr::BlinkR)] = std::max(b, exprGoal[int(Expr::BlinkL)]);
        expr[int(Expr::BlinkR)] = std::max(b, exprGoal[int(Expr::BlinkR)]);
        // small saccades of the idle gaze
        saccadeTimer -= dt;
        if (saccadeTimer <= 0) {
            float r1 = std::fmod(timeAcc * 12.9898f + pos.z * 78.233f, 1.0f), r2 = std::fmod(timeAcc * 39.346f + pos.x, 1.0f);
            saccade = vec2((r1 - 0.5f) * 0.25f, (r2 - 0.5f) * 0.12f);
            saccadeTimer = 0.4f + 1.8f * r2;
        }
    }
    // expressions ease toward their goals (facial muscles take ~0.15-0.3 s)
    float k = 1.0f - std::exp(-dt * 9.0f);
    // Sofia at rest: a faint, warm smile instead of a stern face (her neutral mood leaves every muscle at zero)
    float smileFloor = (!dead && look.rig.rfind("characters/sofia", 0) == 0) ? 0.22f : 0.0f;
    for (int e = 2; e < EXPR_COUNT; e++) {
        float g = e == int(Expr::Smile) ? std::max(exprGoal[e], smileFloor) : exprGoal[e];
        expr[e] += (g - expr[e]) * k;
    }
    if (dead) { expr[0] += (exprGoal[0] - expr[0]) * k; expr[1] += (exprGoal[1] - expr[1]) * k; }
    // eyes: aim at the gaze / look target (vergence included), else straight ahead plus saccades
    if (bEye[0] >= 0 && !dead) {
        const Skeleton& S = model->skel;
        mat4 Minv = modelMatrix().inverse();
        bool aim = hasGaze || hasLook;
        vec3 tgt = aim ? Minv.point(hasGaze ? gazeTarget : lookTarget) : vec3();
        for (int s = 0; s < 2; s++) {
            int bi = bEye[s];
            vec3 eye = pose.gp[bi];
            vec3 fwd = pose.gq[bi].rotate(vec3(1, 0, 0));
            vec3 want = aim ? normalize(tgt - eye) : fwd;
            // saccade offsets in the head frame: yaw about up, pitch about the side axis
            vec3 up = pose.gq[bHead].rotate(vec3(0, 1, 0)), side = pose.gq[bHead].rotate(vec3(0, 0, 1));
            want = normalize(want - side * saccade.x + up * saccade.y);
            float a = std::acos(clampf(dot(fwd, want), -1.0f, 1.0f));
            quat q = quat::fromTo(fwd, want);
            const float lim = 0.6f;
            if (a > lim) q = quat::nlerp(quat(), q, lim / a);
            pose.rotateModel(S, bi, q);
        }
    }
    if (lod == 0) applyExpressions();
}

// ------------------------------------------------------------------ animation

void Human::animate(float dt) {
    const Skeleton& S = model->skel;
    float s = speed;
    float walk = clampf(s / 1.4f, 0.0f, 1.0f);
    float run = clampf((s - 2.2f) / 2.8f, 0.0f, 1.0f);
    float cadence = s < 0.05f ? 0.0f : clampf(0.62f + 0.2f * s, 0.62f, 1.45f);
    phase = wrapAngle(phase + dt * cadence * 2.0f * PI);
    float p = phase;
    float idle = 1.0f - walk;
    float breath = std::sin(timeAcc * 1.6f);
    float legA = walk * lerpf(0.42f, 0.8f, run);
    float kneeA = walk * lerpf(0.75f, 1.5f, run);
    pose.reset();
    for (int side = 0; side < 2; side++) {
        float ph = p + (side ? PI : 0.0f);
        float sg = side ? 1.0f : -1.0f;
        float swing = std::sin(ph) * legA;
        float knee = -(0.06f + kneeA * std::pow(std::max(0.0f, std::sin(ph + 1.25f)), 1.6f) + 0.12f * walk * std::max(0.0f, std::cos(ph)));
        pose.rot[bThigh[side]] = euler(sg * 0.02f, 0, swing - 0.08f * run);
        pose.rot[bShin[side]] = euler(0, 0, knee);
        pose.rot[bFoot[side]] = euler(0, 0, -(swing + knee) * 0.55f + 0.12f * walk * std::sin(ph - 0.6f));
        pose.rot[bToe[side]] = euler(0, 0, 0.35f * walk * std::max(0.0f, -std::sin(ph + 0.4f)));   // push-off
        float armSwing = -std::sin(ph) * lerpf(0.3f, 0.7f, run) * walk;
        pose.rot[bClav[side]] = euler(0, 0, armSwing * 0.15f + idle * breath * 0.01f);
        pose.rot[bArm[side]] = euler(sg * (0.06f + 0.12f * run), 0, armSwing + 0.02f + idle * breath * 0.01f);
        pose.rot[bFore[side]] = euler(0, -sg * 0.3f, 0.18f + walk * 0.12f + run * 1.2f + std::max(0.0f, -armSwing) * 0.35f);
        pose.rot[bHand[side]] = euler(-sg * 0.15f, 0, 0.1f);
        pose.rot[bFing[side]] = euler(0, 0, 0.35f + run * 0.6f);   // relaxed curl, fist when running
    }
    float twist = std::sin(p) * 0.12f * walk;
    pose.rot[bHips] = euler(std::sin(p) * 0.04f * walk, -twist * 0.8f, 0);
    pose.rot[bSpine] = euler(0, twist * 0.5f, -(0.02f + 0.1f * run) + idle * breath * 0.004f);
    pose.rot[bChest] = euler(0, twist * 0.6f, -(0.015f + 0.02f * walk + 0.1f * run) + idle * breath * 0.008f);
    pose.rot[bNeck] = euler(0, -twist * 0.4f, 0.02f + 0.05f * run);
    float glance = idle * std::sin(timeAcc * 0.31f) * 0.25f;
    pose.rot[bHead] = euler(0, -twist * 0.5f + glance, 0.03f * run);
    if (bJaw >= 0) pose.rot[bJaw] = euler(0, 0, -0.02f - 0.03f * run * (0.5f + 0.5f * breath));
    hipDrop = -(0.006f + 0.012f * run) * walk * std::cos(2.0f * p) - 0.03f * run;
    pose.root = vec3(0, hipDrop + pelvisIK, 0);
    // sitting: `seated` snaps to the seat; `sit` (0..1) blends from the walk pose for getting in and out of a car,
    // `duck` bends the back and head down to clear the door frame, `legsIn` swings the legs from the sill to the pedals
    float sk = seated ? 1.0f : clampf(sit, 0.0f, 1.0f);
    if (sk > 0.0f) {
        Pose walk = pose;
        for (int side = 0; side < 2; side++) {
            float sg = side ? 1.0f : -1.0f;
            // outside leg leads: while the legs are still out, the thighs open towards the door
            float out = (1.0f - legsIn) * (side ? 0.15f : 0.55f);
            pose.rot[bThigh[side]] = euler(sg * 0.12f - out * 0.6f, -out, 1.45f);
            pose.rot[bShin[side]] = euler(0, 0, -1.5f + 0.25f * (1.0f - legsIn));
            pose.rot[bFoot[side]] = euler(0, 0, 0.25f);
            pose.rot[bClav[side]] = euler(0, 0, 0.08f);
            pose.rot[bArm[side]] = euler(sg * 0.18f, 0, 0.62f);
            pose.rot[bFore[side]] = euler(0, -sg * 0.35f, 0.75f);
            pose.rot[bHand[side]] = euler(-sg * 0.25f, 0, 0.1f);
            pose.rot[bFing[side]] = euler(0, 0, 1.05f);   // grip
        }
        // slightly reclined into the seat back, head level to look out of the windscreen
        pose.rot[bHips] = euler(0, 0, 0);
        pose.rot[bSpine] = euler(0, 0, 0.14f - 0.55f * duck);
        pose.rot[bChest] = euler(0, 0, 0.05f - 0.25f * duck);
        pose.rot[bNeck] = euler(0, 0, -0.1f - 0.2f * duck);
        pose.rot[bHead] = euler(0, 0, -0.08f - 0.15f * duck);
        pose.root = vec3(0, 0, 0);
        if (sk < 1.0f) {
            float e = sk * sk * (3.0f - 2.0f * sk);
            for (int i = 0; i < MAX_BONES; i++) pose.rot[i] = quat::nlerp(walk.rot[i], pose.rot[i], e);
            pose.root = lerp(walk.root, pose.root, e);
        }
    }
    if (swim > 0.01f) swimPose(dt);
    else tilt = std::max(0.0f, tilt - dt * 2.0f);
    pose.solve(S);
}

void Human::swimPose(float dt) {
    // breaststroke when moving (body nearly flat, head up), treading water when still (upright, sculling hands)
    float mv = clampf(speed / 1.0f, 0.0f, 1.0f);
    tilt += (lerpf(0.12f, 1.2f, mv) - tilt) * damp(3.0f, dt);
    float rate = lerpf(0.9f, 1.25f, mv);
    swimPh = std::fmod(swimPh + dt * rate, 1.0f);
    float c = swimPh;   // 0..1 stroke cycle
    for (int side = 0; side < 2; side++) {
        float sg = side ? 1.0f : -1.0f;
        // stroke: glide with arms ahead (0-0.25), sweep out (0.25-0.5), pull under the chest (0.5-0.7), shoot forward
        float reach, out, bend;
        if (c < 0.25f) { reach = 2.75f; out = 0.15f; bend = 0.1f; }
        else if (c < 0.5f) { float k = (c - 0.25f) / 0.25f; reach = lerpf(2.75f, 1.9f, k); out = lerpf(0.15f, 1.05f, k); bend = lerpf(0.1f, 0.5f, k); }
        else if (c < 0.7f) { float k = (c - 0.5f) / 0.2f; reach = lerpf(1.9f, 1.2f, k); out = lerpf(1.05f, 0.35f, k); bend = lerpf(0.5f, 1.9f, k); }
        else { float k = (c - 0.7f) / 0.3f; k = k * k * (3 - 2 * k); reach = lerpf(1.2f, 2.75f, k); out = lerpf(0.35f, 0.15f, k); bend = lerpf(1.9f, 0.1f, k); }
        // treading: forearms scull in small circles at chest height
        float sc = std::sin(timeAcc * 3.2f + side * PI);
        float tReach = 0.55f + 0.15f * sc, tOut = 0.75f + 0.25f * sc, tBend = 1.0f;
        pose.rot[bClav[side]] = euler(0, 0, lerpf(0.05f, 0.25f, mv));
        pose.rot[bArm[side]] = euler(sg * lerpf(tOut, out, mv), 0, lerpf(tReach, reach, mv));
        pose.rot[bFore[side]] = euler(0, -sg * 0.4f, lerpf(tBend, bend, mv));
        pose.rot[bHand[side]] = euler(-sg * 0.3f, 0, 0.2f);
        pose.rot[bFing[side]] = euler(0, 0, 0.1f);
        // frog kick: knees draw up and out during the pull, legs snap together in the glide; slow cycling when treading
        float kick = c < 0.5f ? 0.0f : (c < 0.75f ? (c - 0.5f) / 0.25f : 1.0f - (c - 0.75f) / 0.25f);
        float tc = std::sin(timeAcc * 2.4f + side * PI);
        pose.rot[bThigh[side]] = euler(sg * lerpf(0.15f, 0.45f * kick, mv), 0, lerpf(0.35f + 0.3f * tc, 0.9f * kick, mv));
        pose.rot[bShin[side]] = euler(0, 0, -lerpf(0.6f + 0.4f * tc, 1.9f * kick, mv));
        pose.rot[bFoot[side]] = euler(0, 0, lerpf(0.2f, -0.9f, mv));
    }
    pose.rot[bHips] = euler(0, 0, 0);
    pose.rot[bSpine] = euler(0, 0, 0.12f * mv);                    // arch the back to keep the head up
    pose.rot[bChest] = euler(0, 0, 0.1f * mv);
    pose.rot[bNeck] = euler(0, 0, 0.45f * mv);
    pose.rot[bHead] = euler(0, 0, 0.35f * mv);
    pose.root = vec3(0, 0, 0);
}

mat4 Human::rigid() const {
    mat4 m = mat4::translate(pos) * mat4::rotateY(yaw - PI * 0.5f);
    if (tilt == 0.0f) return m;
    // swimming: the body pitches forward about the chest (model x is forward, z the right side)
    vec3 pivot(0, look.height * 0.72f, 0);
    return m * mat4::translate(pivot) * mat4::rotate(quat::axisAngle(vec3(0, 0, 1), -tilt)) * mat4::translate(pivot * -1.0f);
}
mat4 Human::modelMatrix() const { return rigid() * mat4::scale(vec3(look.height * look.width, look.height, look.height * look.width)); }

void Human::footIK(float dt) {
    if (!ground) return;
    const Skeleton& S = model->skel;
    mat4 M = modelMatrix();
    mat4 Minv = M.inverse();
    float H = look.height;
    vec3 target[2], nrm[2];
    float diff[2];
    for (int s = 0; s < 2; s++) {
        vec3 aw = M.point(pose.gp[bFoot[s]]);
        float g = ground(aw.x, aw.z, &nrm[s]);
        diff[s] = g - pos.y;
        target[s] = aw + vec3(0, diff[s], 0);
    }
    // drop the pelvis so the lower foot can reach (smoothly)
    float want = std::min(0.0f, std::min(diff[0], diff[1])) / H;
    pelvisIK += (want - pelvisIK) * damp(12.0f, dt);
    pose.root.y = hipDrop + pelvisIK;
    pose.solve(S);
    quat rInv = quatFromMat(rigid()).inverse();
    for (int s = 0; s < 2; s++) {
        twoBoneIK(S, pose, bThigh[s], bShin[s], bFoot[s], Minv.point(target[s]), vec3(0, 0, -1));
        // tilt the foot onto the slope while it carries weight
        float lift = (target[s].y - pos.y - diff[s]) / H - (S.pivot[bFoot[s]].y);
        float stance = clampf(1.0f - lift / 0.03f, 0.0f, 1.0f);
        quat tilt = quat::nlerp(quat(), quat::fromTo(vec3(0, 1, 0), rInv.rotate(nrm[s])), stance);
        pose.rotateModel(S, bFoot[s], tilt);
    }
}

void Human::armIK() {
    const Skeleton& S = model->skel;
    mat4 Minv = modelMatrix().inverse();
    for (int s = 0; s < 2; s++) {
        if (!hasReach[s]) continue;
        twoBoneIK(S, pose, bArm[s], bFore[s], bHand[s], Minv.point(reachTarget[s]), vec3(0, 1, 0));
    }
    if (hasLook) {
        vec3 t = Minv.point(lookTarget);
        const float lim = 1.1f;
        for (int pass = 0; pass < 2; pass++) {
            int b = pass == 0 ? bNeck : bHead;
            vec3 eye = pose.gp[bHead] + pose.gq[bHead].rotate(vec3(0.05f, 0.03f, 0));
            vec3 fwd = pose.gq[bHead].rotate(vec3(1, 0, 0));
            vec3 want = normalize(t - eye);
            float a = std::acos(clampf(dot(fwd, want), -1.0f, 1.0f));
            quat q = quat::fromTo(fwd, want);
            if (a > lim) q = quat::nlerp(quat(), q, lim / a);
            pose.rotateModel(S, b, pass == 0 ? quat::nlerp(quat(), q, 0.4f) : q);
        }
    }
}

void Human::reach(int hand, const vec3* t) {
    hasReach[hand & 1] = t != nullptr;
    if (!t) gripOn[hand & 1] = false;
    if (t) reachTarget[hand & 1] = *t;
}

// ------------------------------------------------------------------ secondary motion (soft body + hair)

void Human::secondary(float dt) {
    if (dt <= 0) return;
    const Skeleton& S = model->skel;
    mat4 M = modelMatrix();
    vec3 cw = M.point(pose.gp[bChest]);
    vec3 vel = (cw - prevChestW) / dt;
    vec3 acc = (vel - chestVel) / dt;
    if (length(prevChestW) == 0.0f) { acc = vec3(); vel = vec3(); }
    prevChestW = cw;
    chestVel = vel;
    // breasts: damped springs driven by the chest acceleration (soft-body jiggle), stiffer for males
    quat toLocal = (quatFromMat(rigid()) * pose.gq[bChest]).inverse();
    vec3 aL = toLocal.rotate(acc);
    float k = look.female ? 140.0f : 600.0f, c = look.female ? 7.0f : 30.0f;
    float mass = 1.0f + look.heavy * 0.8f;
    for (int s = 0; s < 2; s++) {
        if (bBreast[s] < 0) continue;
        vec3 f = breastD[s] * -k - breastV[s] * c - aL * (1.0f / mass);
        breastV[s] = breastV[s] + f * dt;
        breastD[s] = breastD[s] + breastV[s] * dt;
        breastD[s] = vec3(clampf(breastD[s].x, -0.03f, 0.03f), clampf(breastD[s].y, -0.03f, 0.03f), clampf(breastD[s].z, -0.03f, 0.03f));
        float g = look.female ? 9.0f : 3.0f;
        pose.rot[bBreast[s]] = euler(breastD[s].z * g * 0.4f, -breastD[s].z * g, breastD[s].y * g);
    }
    pose.solve(S);
}

void Human::ponytail(float dt) {
    if (bPony[0] < 0 || dt <= 0) return;
    const Skeleton& S = model->skel;
    mat4 M = modelMatrix();
    float H = look.height;
    auto tipModel = [&]() { return pose.gp[bPony[2]] + (pose.gp[bPony[2]] - pose.gp[bPony[1]]) * 0.9f; };
    vec3 rest[4];
    for (int i = 0; i < 3; i++) rest[i] = M.point(pose.gp[bPony[i]]);
    rest[3] = M.point(tipModel());
    if (!ponyInit) {
        for (int i = 0; i < 4; i++) pony[i] = ponyPrev[i] = rest[i];
        ponyInit = true;
    }
    float len[3];
    for (int i = 0; i < 3; i++) len[i] = length(rest[i + 1] - rest[i]);
    // Verlet: gravity, gusting wind, damping and a weak pull toward the styled shape
    float t = timeAcc;
    vec3 gust = wind * (0.6f + 0.4f * std::sin(t * 1.7f) * std::sin(t * 0.63f));
    for (int i = 1; i < 4; i++) {
        vec3 v = (pony[i] - ponyPrev[i]) * 0.96f;
        ponyPrev[i] = pony[i];
        vec3 a = vec3(0, -9.81f, 0) + gust * 0.6f + (rest[i] - pony[i]) * 30.0f;
        pony[i] = pony[i] + v + a * (dt * dt);
    }
    pony[0] = rest[0];
    vec3 sph[3] = {M.point(pose.gp[bHead] + pose.gq[bHead].rotate(vec3(0.0f, 0.04f, 0))), M.point(pose.gp[bNeck]),
                   M.point(pose.gp[bChest] + pose.gq[bChest].rotate(vec3(-0.02f, 0.06f, 0)))};
    float rad[3] = {0.075f * H, 0.045f * H, 0.085f * H};
    for (int it = 0; it < 4; it++) {
        for (int i = 0; i < 3; i++) {
            vec3 d = pony[i + 1] - pony[i];
            float l = length(d);
            if (l < 1e-6f) continue;
            vec3 corr = d * ((l - len[i]) / l);
            if (i == 0) pony[1] = pony[1] - corr;
            else { pony[i] = pony[i] + corr * 0.5f; pony[i + 1] = pony[i + 1] - corr * 0.5f; }
        }
        for (int i = 1; i < 4; i++)
            for (int k = 0; k < 3; k++) {
                vec3 d = pony[i] - sph[k];
                float l = length(d);
                if (l < rad[k] && l > 1e-6f) pony[i] = sph[k] + d * (rad[k] / l);
            }
    }
    mat4 Minv = M.inverse();
    for (int i = 0; i < 3; i++) {
        vec3 b = Minv.point(pony[i + 1]);
        vec3 cur = (i < 2 ? pose.gp[bPony[i + 1]] : tipModel()) - pose.gp[bPony[i]];
        pose.rotateModel(S, bPony[i], quat::fromTo(cur, b - pose.gp[bPony[i]]));
    }
}

// ------------------------------------------------------------------ physics reactions

void Human::hit(vec3 point, vec3 imp, bool lethal) {
    if (rig) { (void)point; (void)imp; if (lethal) dead = true; return; }
    if (!phys || !model) return;
    if (!ragdoll.built()) ragdoll.build(*phys, model->skel, pose, rigid(), look.height, 72.0f * (1.0f + 0.35f * look.heavy - 0.15f * look.thin));
    ragdoll.follow(pose, rigid(), 0);
    ragdoll.mode = lethal ? Ragdoll::Mode::Limp : Ragdoll::Mode::Active;
    ragdoll.impulse(point, imp);
    if (lethal) { dead = true; deadTimer = 0; }
    hitTimer = 0;
}

bool Human::reeling() const { return dead || (ragdoll.built() && ragdoll.mode != Ragdoll::Mode::Animated); }

void Human::update(float dt) {
    if (rig) { rigUpdate(dt); return; }
    if (!model) return;
    const Skeleton& S = model->skel;
    bool physicsActive = phys && ragdoll.built() && ragdoll.mode != Ragdoll::Mode::Animated;
    if (lod >= 2 && !physicsActive) {
        // far away: pose at ~10 Hz, nobody can tell
        lodAcc += dt;
        if (lodAcc < 0.1f) return;
        dt = lodAcc;
        lodAcc = 0;
    }
    timeAcc += dt;
    if (dead) speed = 0;
    animate(dt);
    if (!dead) {
        if (lod == 0 && swim < 0.01f && !seated && sit < 0.3f) footIK(dt);
        armIK();
    } else {
        // brace: arms come forward to protect the head as the body goes down
        for (int s = 0; s < 2; s++) {
            pose.rot[bArm[s]] = euler(0, 0, 0.9f);
            pose.rot[bFore[s]] = euler(0, 0, 1.2f);
        }
        pose.solve(S);
    }
    if (phys && ragdoll.built()) {
        mat4 R = rigid();
        if (ragdoll.mode == Ragdoll::Mode::Animated) {
            ragdoll.follow(pose, R, dt);
            physBlend = std::max(0.0f, physBlend - dt * 3.0f);
        } else if (ragdoll.mode == Ragdoll::Mode::Active) {
            hitTimer += dt;
            // stagger: motors weaken right after the hit, then recover; the pelvis stays roughly balanced
            float strength = clampf(0.25f + hitTimer * 1.2f, 0.0f, 1.0f);
            ragdoll.drive(pose, R, dt, strength, 0.55f);
            physBlend = clampf(1.0f - (hitTimer - 0.6f) * 2.0f, 0.0f, 1.0f);
            if (hitTimer > 1.1f) ragdoll.mode = Ragdoll::Mode::Animated;
        } else {
            deadTimer += dt;
            // dying: some muscle tone at first (bracing), then fully limp
            ragdoll.drive(pose, R, dt, clampf(0.45f - deadTimer * 0.35f, 0.0f, 1.0f), 0.0f);
            physBlend = 1.0f;
        }
        if (physBlend > 0) ragdoll.readBack(pose, R, physBlend);
    }
    if (lod == 0 || physicsActive) {
        secondary(dt);
        ponytail(dt);
    }
    if (lod <= 1) facial(dt);
    pose.skin(S, skinMats);
}

mat4 Human::boneWorld(const char* bone) const {
    if (rig) return rigMatrix();
    if (!model) return mat4();
    int b = model->skel.find(bone);
    return b < 0 ? modelMatrix() : modelMatrix() * pose.global(b);
}

vec3 Human::headWorld() const {
    if (rig) return pos + vec3(0, look.height * 0.94f, 0);
    if (!model) return pos;
    return modelMatrix().point(pose.gp[bHead] + vec3(0.03f, 0.04f, 0));
}

void Human::submit(Renderer& r) {
    r.setOwner(this);
    struct Clear { Renderer& r; ~Clear() { r.setOwner(nullptr); } } clearOwner{r};
    if (rig) { rigSubmit(r); return; }
    if (!model) return;
    // expression wrinkles follow the facial muscles
    vec3 ww(expr[int(Expr::BrowUp)] + 0.6f * expr[int(Expr::BrowInner)],
            expr[int(Expr::Frown)] + 0.5f * expr[int(Expr::BrowInner)] + 0.3f * expr[int(Expr::Squint)],
            0.9f * expr[int(Expr::Smile)] + expr[int(Expr::Squint)]);
    for (auto& mt : mats) if (mt.wrinkle) mt.wrinkleW = ww;
    mat4 m = modelMatrix();
    // conservative world bounds (any pose, ragdoll included) so the renderer can cull people off screen
    float hgt = look.height;
    vec3 c = dead ? boneWorld("hips").point(vec3()) : pos;
    for (size_t i = 0; i < draws.size(); i++) {
        auto& [sub, mi] = draws[i];
        if ((int(i) == hairCardsDraw || int(i) == hairShellDraw) && lod >= 2) continue;
        if (int(i) == hairCardsDraw && look.hat && accSub[0].count) continue;   // hair tucked under the hat   // distant: the cap alone reads as hair
        DrawItem d;
        d.hasBounds = true;
        d.bmin = c - vec3(hgt, 0.3f, hgt);
        d.bmax = c + vec3(hgt, hgt + 0.3f, hgt);
        d.mesh = &mesh;
        d.sub = sub;
        d.mat = &mats[size_t(mi)];
        d.model = m;
        d.bones = skinMats;
        d.boneCount = model->skel.count;
        d.skinned = true;
        r.submit(d);
    }
    if (lod < 2)
        for (int k = 0; k < 2; k++) {
            if (!accSub[k].count) continue;
            DrawItem d;
            d.hasBounds = true;
            d.bmin = c - vec3(hgt, 0.3f, hgt);
            d.bmax = c + vec3(hgt, hgt + 0.3f, hgt);
            d.mesh = &accMesh;
            d.sub = accSub[k];
            d.mat = &accMat[k];
            d.model = m;
            d.bones = skinMats;
            d.boneCount = model->skel.count;
            d.skinned = true;
            r.submit(d);
        }
}

}  // namespace nl
