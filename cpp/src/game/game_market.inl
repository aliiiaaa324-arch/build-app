// The supermarket (included inside class Game): the 24/7 convenience stores open into a walk-in market, built away
// from the city like the hotel rooms. Aisles of shelves, open fridges along the back wall, a fresh produce case, a
// checkout by the door. Walk up to a section and press E to buy from it; the door takes you back to the street.
// Models: Sketchfab, CC BY (assets/props/market/CREDITS.md); floor, ceiling, walls: ambientCG, CC0.

struct PropModel { std::vector<Mesh> meshes; std::vector<uint32_t> counts; std::vector<Material> mats; vec3 bmin, bmax; bool ok = false; };
struct PropInst { int model; mat4 X; vec3 bmin, bmax; };
std::vector<std::unique_ptr<PropModel>> marketModels;
std::vector<PropInst> marketProps;
std::vector<HomePart> marketParts;
std::vector<std::unique_ptr<Material>> marketMats;
std::vector<PointLight> marketLamps;
struct MarketSpot { vec3 p; int kind; };   // 0 leave, 1 checkout, 2 drinks fridge, 3 fresh produce, 4 groceries shelf
std::vector<MarketSpot> marketSpots;
bool inMarket = false, marketBuilt = false;
int marketStore = -1;
vec3 marketOrigin{20400.0f, 0.0f, 20600.0f};
static constexpr float kMkW = 8.0f, kMkD = 11.0f, kMkH = 3.8f;   // half width (x), half depth (z), height

int loadProp(const char* id) {
    marketModels.emplace_back(new PropModel());
    PropModel& M = *marketModels.back();
    GltfModel G = GltfModel::load(std::string("props/market/") + id + ".glb");
    if (!G.ok) { std::fprintf(stderr, "prop %s: not found\n", id); return int(marketModels.size()) - 1; }
    for (auto& g : G.materials) {
        Material mt;
        mt.albedo = g.albedo; mt.normal = g.normal; mt.rough = g.rough; mt.metalMap = g.metal; mt.emissive = g.emissive;
        mt.tint = vec3(g.baseColor.x, g.baseColor.y, g.baseColor.z);
        mt.roughness = g.roughness; mt.metallic = g.metal ? g.metallic : std::min(g.metallic, 0.6f);
        mt.twoSided = g.doubleSided; mt.alphaTest = g.mask;
        // whole models exported as "blend" (fridges, produce stands) draw as ghosts: with a texture, cut its holes
        // instead (alpha test); only untextured see-through parts (bottle glass) stay blended
        if (g.blend && g.albedo) { mt.alphaTest = true; mt.twoSided = true; }
        else if (g.blend) { mt.opacity = std::max(0.08f, g.baseColor.w); mt.twoSided = true; mt.castShadow = false; }
        M.mats.push_back(mt);
    }
    if (M.mats.empty()) M.mats.push_back(Material());
    M.bmin = G.bmin; M.bmax = G.bmax;
    for (auto& part : G.parts) {
        M.meshes.emplace_back();
        M.meshes.back().upload(part.verts, part.idx);
        M.counts.push_back(uint32_t(part.idx.size()));
        SubMesh sm; sm.first = 0; sm.count = uint32_t(part.idx.size()); sm.material = part.material < 0 ? 0 : part.material;
        M.meshes.back().subs.assign(1, sm);   // upload() already adds a default sub (material 0)
    }
    M.ok = true;
    return int(marketModels.size()) - 1;
}

Material* marketMat(vec3 c, float rough, float metal = 0, float emission = 0) {
    marketMats.emplace_back(new Material());
    Material* m = marketMats.back().get();
    m->tint = lin(c); m->roughness = rough; m->metallic = metal;
    if (emission > 0) { m->emissive = TextureCache::solid(255, 255, 255); m->emission = emission; m->castShadow = false; }
    return m;
}

void buildMarket() {
    if (marketBuilt) return;
    marketBuilt = true;
    const vec3 O = marketOrigin;
    const float W = kMkW, D = kMkD, H = kMkH;
    enum { SHELF, FRIDGE, PRODUCE, PROPS, BAG };
    for (const char* id : {"mk_shelves", "mk_fridge", "mk_produce", "mk_props", "mk_bag"}) loadProp(id);
    // materials: scanned tiles, office ceiling, painted plaster, brushed steel
    Material* floor = marketMat({1, 1, 1}, 0.4f);
    soft::texture(floor, "mk_floor", 0.6f, false); floor->roughness = 0.5f;
    Material* ceil = marketMat({1, 1, 1}, 0.9f);
    soft::texture(ceil, "mk_ceiling", 1.2f, false);
    Material* wall = marketMat({0.93f, 0.93f, 0.9f}, 0.9f);
    soft::texture(wall, "mk_wall", 2.0f, false); wall->normalScale = 0.5f;
    Material* band = marketMat({0.05f, 0.5f, 0.22f}, 0.6f);   // the chain's green band along the walls
    soft::texture(band, "mk_wall", 2.0f, false); band->normalScale = 0.4f;
    Material* steel = marketMat({0.8f, 0.8f, 0.82f}, 0.35f, 1.0f);
    soft::texture(steel, "mk_steel", 1.0f, false); steel->metallic = 1.0f;
    Material* counter = marketMat({0.12f, 0.13f, 0.14f}, 0.4f);
    Material* belt = marketMat({0.03f, 0.03f, 0.03f}, 0.7f);
    Material* panel = marketMat({1.0f, 0.98f, 0.94f}, 0.5f, 0, 2.6f);   // ceiling light panels
    Material* glassDoor = marketMat({0.25f, 0.3f, 0.32f}, 0.05f);
    glassDoor->opacity = 0.25f; glassDoor->twoSided = true; glassDoor->castShadow = false;
    Material* street = marketMat({0.75f, 0.82f, 0.88f}, 0.5f, 0, 0.9f);   // daylight through the door
    Material* sign = marketMat({0.95f, 0.85f, 0.2f}, 0.5f, 0, 1.2f);
    Material* screen = marketMat({0.1f, 0.2f, 0.35f}, 0.2f, 0, 0.8f);
    std::map<Material*, MeshBuilder> b;
    auto box = [&](Material* m, vec3 c, vec3 h, bool solid = false) {
        size_t from = b[m].v.size();
        b[m].box(O + c, vec3(h.x, 0, 0), vec3(0, h.y, 0), vec3(0, 0, h.z));
        soft::metricUV(b[m], from);
        if (solid) phys.addStaticBox(O + c, h);
    };
    // shell: floor, ceiling, four walls (the front one with the glass doors), a coloured band at eye level
    box(floor, {0, -0.1f, 0}, {W, 0.1f, D}, true);
    box(ceil, {0, H + 0.1f, 0}, {W, 0.1f, D});
    box(wall, {0, H * 0.5f, D + 0.15f}, {W + 0.3f, H * 0.5f + 0.2f, 0.15f}, true);
    box(wall, {-W - 0.15f, H * 0.5f, 0}, {0.15f, H * 0.5f + 0.2f, D}, true);
    box(wall, {W + 0.15f, H * 0.5f, 0}, {0.15f, H * 0.5f + 0.2f, D}, true);
    box(wall, {-W * 0.5f - 1.0f, H * 0.5f, -D - 0.15f}, {W * 0.5f - 1.0f, H * 0.5f + 0.2f, 0.15f}, true);
    box(wall, {W * 0.5f + 1.0f, H * 0.5f, -D - 0.15f}, {W * 0.5f - 1.0f, H * 0.5f + 0.2f, 0.15f}, true);
    box(wall, {0, H - 0.5f, -D - 0.15f}, {2.0f, 0.5f, 0.15f});
    box(street, {0, 1.15f, -D - 0.35f}, {2.0f, 1.2f, 0.02f});                    // outside, seen through the doors
    box(glassDoor, {-1.0f, 1.15f, -D - 0.1f}, {0.98f, 1.15f, 0.02f}, true);
    box(glassDoor, {1.0f, 1.15f, -D - 0.1f}, {0.98f, 1.15f, 0.02f}, true);
    for (float x : {-2.0f, 0.0f, 2.0f}) box(steel, {x, 1.15f, -D - 0.1f}, {0.04f, 1.15f, 0.04f});
    for (float z : {-D + 0.02f, D - 0.02f}) box(band, {0, 2.55f, z}, {W, 0.18f, 0.02f});
    for (float x : {-W + 0.02f, W - 0.02f}) box(band, {x, 2.55f, 0}, {0.02f, 0.18f, D});
    box(steel, {0, 0.05f, -D + 0.03f}, {W, 0.05f, 0.03f});
    box(sign, {0, 3.2f, D - 0.05f}, {2.2f, 0.25f, 0.03f});                       // "fresh" sign over the fridges
    // ceiling light panels in rows over the aisles, and the lamps they stand for
    for (float x = -W + 2.0f; x < W - 1.0f; x += 4.0f)
        for (float z = -D + 2.5f; z < D - 1.0f; z += 4.0f) {
            box(panel, {x, H - 0.02f, z}, {0.6f, 0.01f, 0.3f});
            if (marketLamps.size() < 12) {
                PointLight pl; pl.pos = O + vec3(x, H - 0.4f, z); pl.radius = 9.0f; pl.color = vec3(20.0f, 19.5f, 18.0f);
                marketLamps.push_back(pl);
            }
        }
    // checkout by the door: a counter with a belt, the till's screen, a stool behind
    vec3 ck(W - 3.0f, 0, -D + 3.2f);
    box(counter, ck + vec3(0, 0.45f, 0), {0.45f, 0.45f, 1.4f}, true);
    box(belt, ck + vec3(0, 0.91f, -0.2f), {0.32f, 0.01f, 1.0f});
    box(steel, ck + vec3(0, 0.92f, 1.15f), {0.4f, 0.02f, 0.22f});
    box(screen, ck + vec3(0.25f, 1.2f, 1.0f), {0.02f, 0.14f, 0.2f});
    box(counter, ck + vec3(0.25f, 1.0f, 1.0f), {0.02f, 0.1f, 0.03f});
    marketSpots.push_back({O + vec3(0, 0, -D + 1.0f), 0});
    marketSpots.push_back({O + ck + vec3(-0.9f, 0, 0), 1});
    for (auto& [m, mb] : b) {
        HomePart p; p.mesh = mb.build(); p.mat = m; p.n = uint32_t(mb.idx.size());
        marketParts.push_back(std::move(p));
    }
    // the furniture: shelves in back-to-back pairs down the middle, fridges along the back wall, produce on the left
    auto place = [&](int model, vec3 at, float yaw, bool solid = true, float sc = 1.0f) {
        if (!marketModels[size_t(model)]->ok) return;
        const PropModel& M = *marketModels[size_t(model)];
        PropInst pi; pi.model = model;
        pi.X = mat4::translate(O + at) * mat4::rotateY(yaw) * mat4::scale(vec3(sc));
        vec3 h = (M.bmax - M.bmin) * (0.5f * sc), c = (M.bmax + M.bmin) * (0.5f * sc);
        bool turned = std::fabs(std::sin(yaw)) > 0.7f;
        vec3 hw = turned ? vec3(h.z, h.y, h.x) : h;
        vec3 cw = O + at + vec3(0, c.y, 0);
        pi.bmin = cw - hw; pi.bmax = cw + hw;
        marketProps.push_back(pi);
        if (solid) phys.addStaticBox(cw, hw);
    };
    const PropModel& S = *marketModels[SHELF];
    float sw = S.ok ? (S.bmax.x - S.bmin.x) : 1.65f, sd = S.ok ? (S.bmax.z - S.bmin.z) : 0.43f;
    for (float ax : {-3.6f, 0.0f, 3.6f}) {
        if (ax > 2.0f) continue;   // the right side stays open for the checkout
        for (int k = 0; k < 4; k++) {
            float z = -D + 6.0f + k * (sw + 0.02f) + sw * 0.5f;
            if (z > D - 3.2f) break;
            place(SHELF, {ax - sd * 0.5f - 0.01f, 0, z}, -PI * 0.5f);   // facing -x
            place(SHELF, {ax + sd * 0.5f + 0.01f, 0, z}, PI * 0.5f);    // facing +x
        }
        marketSpots.push_back({O + vec3(ax - sd - 0.6f, 0, -D + 8.0f), 4});
        marketSpots.push_back({O + vec3(ax + sd + 0.6f, 0, -D + 8.0f), 4});
    }
    const PropModel& F = *marketModels[FRIDGE];
    float fw = F.ok ? (F.bmax.x - F.bmin.x) : 2.4f, fd = F.ok ? (F.bmax.z - F.bmin.z) : 0.67f;
    for (float x = -W + 0.6f + fw * 0.5f; x + fw * 0.5f < W - 0.4f; x += fw + 0.05f) {
        place(FRIDGE, {x, 0, D - fd * 0.5f - 0.05f}, PI);   // the model opens toward +z: turn it to face the aisles
        // stock it: rows of jars, fruit and bottles on its three shelves (the still life at 60 %)
        for (float sy : {0.55f, 0.95f, 1.42f})
            for (float dx : {-0.84f, -0.28f, 0.28f, 0.84f})
                place(PROPS, {x + dx, sy, D - fd * 0.5f - 0.02f}, PI * 0.5f, false, 0.6f);
        marketSpots.push_back({O + vec3(x, 0, D - fd - 0.8f), 2});
    }
    const PropModel& P = *marketModels[PRODUCE];
    float pd = P.ok ? (P.bmax.z - P.bmin.z) : 1.3f, pw = P.ok ? (P.bmax.x - P.bmin.x) : 0.7f;
    for (int k = 0; k < 4; k++) {
        float z = -D + 4.0f + k * (pd + 0.05f);
        place(PRODUCE, {-W + pw * 0.5f + 0.05f, 0, z}, 0);
        // stock the stand: the groceries still life on two of its shelves, at each end
        for (float sy : {0.52f, 1.22f})
            for (float dz : {-0.32f, 0.32f}) place(PROPS, {-W + pw * 0.45f + 0.05f, sy, z + dz}, PI * 0.5f, false);
        if (k == 1) marketSpots.push_back({O + vec3(-W + pw + 0.8f, 0, z), 3});
    }
    // the bag of shopping and the fruit stand on the checkout counter's end, a paper bag by the till
    place(PROPS, ck + vec3(-0.05f, 0.9f, 0.95f), PI * 0.5f, false);
    place(BAG, ck + vec3(0.0f, 0.92f, -1.15f), 0.4f, false);
    std::fprintf(stderr, "market: %zu props, %zu spots\n", marketProps.size(), marketSpots.size());
}

void enterMarket(int store) {
    buildMarket();
    marketStore = store;
    inMarket = true;
    player.body.pos = marketOrigin + vec3(0, 0.05f, -kMkD + 1.6f);
    player.body.yaw = 0;
    rig.yaw = 0;
    notify(std::string(L("Welcome to ", "هلا فيك في ")) + L(stores.list[size_t(store)].name.c_str(), stores.list[size_t(store)].nameAr.c_str()), 3.5f);
}

void leaveMarket() {
    inMarket = false;
    if (marketStore >= 0 && marketStore < int(stores.list.size())) {
        const Store& s = stores.list[size_t(marketStore)];
        player.body.pos = s.door + s.front * 1.4f + vec3(0, 0.1f, 0);
    }
    storeCooldown = 1.0f;
}

void marketUse(int kind) {
    auto buy = [&](int price, float food, float heal, const char* en, const char* ar) {
        if (money < price) { notify(L("Not enough money", "لا يوجد مال كافٍ"), 3.0f); return; }
        money -= price;
        life.eat(food);
        hp = std::min(100.0f, hp + heal);
        notify(std::string(L(en, ar)) + "  -$" + std::to_string(price), 3.5f);
    };
    switch (kind) {
        case 0: leaveMarket(); break;
        case 1: buy(12, 0.35f, 20.0f, "Checkout: a sandwich and a coffee", "الكاشير: ساندويتش وقهوة"); break;
        case 2: buy(4, 0.1f, 10.0f, "A cold drink from the fridge", "مشروب بارد من الثلاجة"); break;
        case 3: buy(6, 0.2f, 15.0f, "Fresh fruit", "فواكه طازجة"); break;
        case 4: buy(9, 0.3f, 12.0f, "Groceries from the shelf", "أغراض من الرف"); break;
    }
}

const char* marketHint(int kind) {
    static const char* en[5] = {"E  Leave the store", "E  Checkout - sandwich and coffee ($12)", "E  Cold drink ($4)", "E  Fresh fruit ($6)", "E  Groceries ($9)"};
    static const char* ar[5] = {"E  اطلع من المحل", "E  الكاشير - ساندويتش وقهوة ($12)", "E  مشروب بارد ($4)", "E  فواكه طازجة ($6)", "E  أغراض ($9)"};
    return L(en[kind], ar[kind]);
}

void marketSubmit() {
    if (!marketBuilt || length(cam.pos - marketOrigin) > 80.0f) return;
    for (auto& p : marketParts) {
        DrawItem d;
        d.mesh = &p.mesh; d.sub = {0, p.n, 0}; d.mat = p.mat; d.model = mat4();
        R.submit(d);
    }
    for (auto& pi : marketProps) {
        PropModel& M = *marketModels[size_t(pi.model)];
        for (size_t k = 0; k < M.meshes.size(); k++) {
            DrawItem d;
            d.mesh = &M.meshes[k]; d.sub = M.meshes[k].subs[0];
            d.mat = &M.mats[size_t(std::min<int>(d.sub.material, int(M.mats.size()) - 1))];
            d.sub.material = 0;
            d.model = pi.X;
            d.hasBounds = true; d.bmin = pi.bmin - vec3(0.2f); d.bmax = pi.bmax + vec3(0.2f);
            R.submit(d);
        }
    }
}
