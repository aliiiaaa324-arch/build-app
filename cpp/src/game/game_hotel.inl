// Hotels (included inside class Game): the art-deco hotel buildings of Miami have a reception at their street
// entrance. Walk up and press E for the desk: rent a standard room or an ocean-view suite for the night, or buy the
// penthouse suite outright (then it is yours: free stays). A room is its own space (built away from the city like the
// apartment): sleep (heals, passes the night, saves; the police give up), shower, minibar, room service, change
// clothes, and the balcony window over the sea. The suite is larger with a lounge, a bath and a better view.

struct Hotel { vec3 door; vec3 out; int name; };
std::vector<Hotel> hotels;
int hotelNear = -1, hotelIdx = -1, hotelMenu = -1;
bool inHotel = false;
int hotelTier = 0;                 // 0 standard room, 1 ocean suite, 2 penthouse (owned)
int builtTier = -1;
vec3 hotelOrigin{20400.0f, 0.0f, 20000.0f};
struct HotelSpot { vec3 p; int kind; };   // 0 check out, 1 bed, 2 shower / bath, 3 minibar, 4 room service, 5 wardrobe
std::vector<HotelSpot> hotelSpots;
std::vector<HomePart> hotelParts;
std::vector<std::unique_ptr<Material>> hotelMats;
std::vector<PointLight> hotelLamps;
bool hotelSolid[2] = {false, false};   // collision for the two room layouts (each at its own spot)
vec3 roomOrigin() const { return hotelOrigin + vec3(hotelTier >= 1 ? 120.0f : 0.0f, 0, 0); }
Material hotelMarkMat;

static const char* hotelName(int i, bool ar) {
    static const char* en[8] = {"Hotel Coral Dawn", "The Palmetto", "Seabreeze Deco", "Hotel Pastel Moon",
                                "The Sandpiper", "Hotel Azure Row", "The Mangrove", "Hotel Neon Tide"};
    static const char* arN[8] = {"فندق فجر المرجان", "ذا بالميتو", "سي بريز ديكو", "فندق القمر الوردي",
                                 "ذا ساندبايبر", "فندق أزور رو", "ذا مانغروف", "فندق نيون تايد"};
    return (ar ? arN : en)[i % 8];
}
static int roomPrice(int tier) { return tier == 0 ? 120 : 450; }
static constexpr int kPenthousePrice = 185000;

void hotelsInit() {
    hotels.clear();
    for (size_t i = 0; i < city.hotelDoors.size(); i++) {
        auto [d, f] = city.hotelDoors[i];
        Hotel h;
        h.door = vec3(d.x, phys.groundHeight(d.x, d.y, 30.0f), d.y);
        h.out = vec3(f.x, 0, f.y);
        h.name = int((uint32_t(d.x * 7.0f) ^ uint32_t(d.y * 13.0f)) % 8u);
        hotels.push_back(h);
    }
    hotelMarkMat.tint = vec3(1.0f, 0.78f, 0.3f);
    hotelMarkMat.emissive = TextureCache::solid(255, 200, 80);
    hotelMarkMat.emission = 2.0f;
    hotelMarkMat.castShadow = false;
    std::fprintf(stderr, "hotels: %zu receptions\n", hotels.size());
}

Material* hotelMat(vec3 c, float rough, float metal = 0, float opacity = 1, float emission = 0) {
    hotelMats.emplace_back(new Material());
    Material* m = hotelMats.back().get();
    m->tint = lin(c); m->roughness = rough; m->metallic = metal; m->opacity = opacity;
    if (emission > 0) { m->emissive = TextureCache::solid(255, 255, 255); m->emission = emission; m->castShadow = false; }
    if (opacity < 1) { m->twoSided = true; m->castShadow = false; }
    return m;
}

void buildHotelRoom(int tier) {
    if (builtTier == tier) return;
    hotelParts.clear();
    hotelMats.clear();
    hotelSpots.clear();
    hotelLamps.clear();
    builtTier = tier;
    bool lux = tier >= 1, pent = tier == 2;
    Material* wall = hotelMat(pent ? vec3(0.9f, 0.88f, 0.84f) : (lux ? vec3(0.93f, 0.89f, 0.82f) : vec3(0.86f, 0.84f, 0.78f)), 0.85f);
    Material* accentW = hotelMat(pent ? vec3(0.16f, 0.3f, 0.32f) : vec3(0.45f, 0.72f, 0.7f), 0.8f);   // deco teal feature wall
    Material* floor = hotelMat(lux ? vec3(0.9f, 0.89f, 0.86f) : vec3(0.5f, 0.36f, 0.24f), lux ? 0.12f : 0.4f);   // marble / oak
    Material* carpet = hotelMat(pent ? vec3(0.62f, 0.55f, 0.46f) : vec3(0.55f, 0.32f, 0.3f), 1.0f);
    Material* ceil = hotelMat({0.97f, 0.97f, 0.96f}, 0.95f);
    Material* wood = hotelMat(lux ? vec3(0.22f, 0.13f, 0.08f) : vec3(0.58f, 0.43f, 0.28f), 0.45f);
    Material* linen = hotelMat({0.96f, 0.96f, 0.94f}, 0.85f);
    Material* throwM = hotelMat(pent ? vec3(0.75f, 0.6f, 0.3f) : vec3(0.85f, 0.45f, 0.5f), 0.9f);
    Material* fabric = hotelMat(pent ? vec3(0.85f, 0.82f, 0.75f) : vec3(0.3f, 0.55f, 0.58f), 0.95f);
    Material* brass = hotelMat({0.83f, 0.66f, 0.36f}, 0.28f, 1.0f);
    Material* chrome = hotelMat({0.8f, 0.8f, 0.82f}, 0.15f, 1.0f);
    Material* white = hotelMat({0.94f, 0.94f, 0.93f}, 0.2f);
    Material* black = hotelMat({0.03f, 0.03f, 0.035f}, 0.35f);
    Material* glass = hotelMat({0.12f, 0.14f, 0.15f}, 0.02f, 0, 0.06f);   // clear: the view shows through
    bool night = tod.hour < 6.5f || tod.hour > 19.0f;
    Material* sea = hotelMat(night ? vec3(0.04f, 0.06f, 0.16f) : vec3(0.55f, 0.74f, 0.92f), 0.2f, 0, 1, night ? 0.25f : 0.2f);   // sky
    Material* seaLow = hotelMat(night ? vec3(0.02f, 0.04f, 0.08f) : vec3(0.04f, 0.36f, 0.5f), 0.2f, 0, 1, night ? 0.2f : 0.16f);   // sea
    Material* lamp = hotelMat({1.0f, 0.9f, 0.75f}, 0.5f, 0, 1, 3.5f);
    Material* plant = hotelMat({0.13f, 0.4f, 0.15f}, 0.8f);
    Material* screen = hotelMat({0.06f, 0.1f, 0.2f}, 0.2f, 0, 1, 0.4f);
    Material* fruit = hotelMat({0.9f, 0.5f, 0.1f}, 0.6f);
    // real fabric, carpet and wood (scanned textures) instead of flat plastic colours
    soft::texture(linen, "fab_linen", 0.35f, true);
    soft::texture(fabric, "fab_uphol", 0.4f, true);
    soft::texture(throwM, "fab_knit", 0.22f, true);
    soft::texture(carpet, "fab_carpet", 0.6f, true);
    soft::texture(wood, "wood_dark", 0.9f, false);
    wood->tint = lux ? vec3(0.9f, 0.85f, 0.8f) : vec3(1.0f, 1.0f, 1.0f);
    wood->roughness = 0.8f;
    // plaster walls and ceiling (painted: the tint is the paint), oak planks or marble underfoot, tiled bathroom
    soft::texture(wall, "wall_plaster", 1.2f, false); wall->roughness = 0.95f; wall->normalScale = 0.6f;
    soft::texture(accentW, "wall_plaster", 1.2f, false); accentW->roughness = 0.95f; accentW->normalScale = 0.6f;
    soft::texture(ceil, "wall_plaster", 1.5f, false); ceil->normalScale = 0.4f;
    soft::texture(floor, lux ? "floor_marble" : "floor_oak", lux ? 1.6f : 2.4f, false);
    floor->tint = vec3(1, 1, 1);
    floor->roughness = lux ? 0.35f : 0.55f;
    Material* tiles = hotelMat({1, 1, 1}, 0.4f);
    soft::texture(tiles, "tiles_bath", 0.8f, false);
    Material* oak = hotelMat({1, 1, 1}, 0.7f);
    soft::texture(oak, "wood_light", 0.9f, false);
    Material* shade = hotelMat({1.0f, 0.93f, 0.8f}, 0.9f, 0, 1, 1.6f);   // lit fabric lamp shade
    soft::texture(shade, "fab_linen", 0.2f, true);
    shade->emissive = TextureCache::solid(255, 230, 190);
    Material* curtainM = hotelMat(pent ? vec3(0.82f, 0.76f, 0.66f) : vec3(0.9f, 0.88f, 0.82f), 0.95f);
    soft::texture(curtainM, "fab_linen", 0.3f, true);
    curtainM->twoSided = true;
    Material* leaf = hotelMat({0.12f, 0.32f, 0.12f}, 0.6f);
    leaf->shading = Shading::Foliage;
    Material* pot = hotelMat({0.9f, 0.88f, 0.84f}, 0.5f);
    Material* art = hotelMat({1, 1, 1}, 0.6f);
    {   // an abstract Miami seascape for the walls (generated: sky, sun, sea bands, palm silhouettes)
        const int AW = 384, AH = 256;
        std::vector<uint8_t> px(size_t(AW * AH * 4));
        for (int y = 0; y < AH; y++)
            for (int x = 0; x < AW; x++) {
                float fy = float(y) / AH, fx = float(x) / AW;
                vec3 c = fy < 0.55f ? lerp(vec3(0.98f, 0.55f, 0.45f), vec3(0.98f, 0.82f, 0.55f), fy / 0.55f)
                                    : lerp(vec3(0.1f, 0.45f, 0.55f), vec3(0.05f, 0.22f, 0.35f), (fy - 0.55f) / 0.45f);
                float sd = length(vec2(fx - 0.62f, (fy - 0.47f) * 0.66f));
                if (sd < 0.09f && fy < 0.55f) c = lerp(c, vec3(1.0f, 0.9f, 0.6f), 0.9f);
                if (fy > 0.55f && std::fmod(fy * 40.0f + std::sin(fx * 18.0f) * 0.6f, 1.0f) < 0.18f) c = c + vec3(0.08f, 0.1f, 0.1f);
                for (float px0 : {0.18f, 0.27f}) {   // palm trunks and fronds
                    float tx = px0 + (0.55f - fy) * 0.08f;
                    if (fy > 0.22f && fy < 0.6f && std::fabs(fx - tx) < 0.008f) c = vec3(0.12f, 0.08f, 0.1f);
                    float fd = length(vec2(fx - (px0 + 0.027f), (fy - 0.22f) * 1.4f));
                    if (fd < 0.09f && std::fabs(std::sin(std::atan2(fy - 0.22f, fx - px0 - 0.027f) * 5.0f)) > 0.6f && fy < 0.3f) c = vec3(0.12f, 0.08f, 0.1f);
                }
                uint8_t* q = &px[size_t((y * AW + x) * 4)];
                q[0] = uint8_t(255 * clampf(c.x, 0, 1)); q[1] = uint8_t(255 * clampf(c.y, 0, 1)); q[2] = uint8_t(255 * clampf(c.z, 0, 1)); q[3] = 255;
            }
        art->albedo = TextureCache::fromPixels("hotel_art_seascape", AW, AH, px.data(), true);
    }
    std::map<Material*, MeshBuilder> b;
    vec3 O = hotelOrigin + vec3(lux ? 120.0f : 0.0f, 0, 0);
    bool addSolid = !hotelSolid[lux ? 1 : 0];
    hotelSolid[lux ? 1 : 0] = true;
    auto box = [&](Material* m, vec3 c, vec3 h, bool solid = false) {
        size_t from = b[m].v.size();
        b[m].box(O + c, vec3(h.x, 0, 0), vec3(0, h.y, 0), vec3(0, 0, h.z));
        soft::metricUV(b[m], from);
        if (solid && addSolid) phys.addStaticBox(O + c, h);
    };
    const float W = lux ? 8.5f : 5.5f, D = lux ? 6.0f : 4.5f, H = lux ? 3.6f : 3.1f;
    // shell
    box(floor, {0, -0.1f, 0}, {W, 0.1f, D}, true);
    box(ceil, {0, H + 0.1f, 0}, {W, 0.1f, D});
    box(wall, {0, H * 0.5f, -D - 0.15f}, {W + 0.3f, H * 0.5f + 0.2f, 0.15f}, true);
    box(accentW, {-W - 0.15f, H * 0.5f, 0}, {0.15f, H * 0.5f + 0.2f, D}, true);
    box(wall, {W + 0.15f, H * 0.5f, 0}, {0.15f, H * 0.5f + 0.2f, D}, true);
    // the window wall over the sea: sill, frames, glass, and the view (sea to the horizon under the sky)
    box(wall, {0, 0.35f, D + 0.15f}, {W + 0.3f, 0.35f, 0.15f}, true);
    box(wall, {0, H - 0.2f, D + 0.15f}, {W + 0.3f, 0.3f, 0.15f}, true);
    box(wall, {0, H * 0.5f, D + 0.2f}, {W, H * 0.5f, 0.05f}, true);   // invisible behind the view: keeps you in
    box(seaLow, {0, 1.0f, D + 0.12f}, {W, 0.32f, 0.01f});
    box(sea, {0, 1.32f + (H - 1.82f) * 0.5f, D + 0.12f}, {W, (H - 1.82f) * 0.5f, 0.01f});
    box(glass, {0, H * 0.5f + 0.2f, D - 0.02f}, {W, H * 0.5f - 0.3f, 0.01f});
    for (float x = -W; x <= W + 0.01f; x += (lux ? W / 3.0f : W)) box(white, {x, H * 0.5f + 0.2f, D - 0.04f}, {0.04f, H * 0.5f - 0.3f, 0.04f});
    // sheer curtains gathered at the sides
    for (float x : {-W + 0.1f, W - 1.0f})   // full-height curtains gathered at each side, in soft folds
        soft::curtain(b[curtainM], mat4::translate(O + vec3(x, H - 0.05f, D - 0.25f)), 0.9f, H - 0.08f, 3.5f, 0.12f, x);
    box(chrome, {0, H - 0.06f, D - 0.25f}, {W - 0.05f, 0.015f, 0.015f});   // curtain rail
    // oak skirting round the room
    box(oak, {0, 0.06f, -D + 0.02f}, {W, 0.06f, 0.02f});
    box(oak, {-W + 0.02f, 0.06f, 0}, {0.02f, 0.06f, D});
    box(oak, {W - 0.02f, 0.06f, 0}, {0.02f, 0.06f, D});
    // door (check out)
    box(wood, {W - 1.4f, 1.05f, -D + 0.05f}, {0.5f, 1.05f, 0.05f});
    box(brass, {W - 1.05f, 1.0f, -D + 0.12f}, {0.05f, 0.02f, 0.05f});
    hotelSpots.push_back({O + vec3(W - 1.4f, 0, -D + 1.0f), 0});
    // bed against the feature wall: upholstered headboard, mattress, duvet, throw, four pillows; night stands, lamps
    float bw = lux ? 1.15f : 0.95f, bx = -W + 1.2f + 1.05f, bz = lux ? 0.4f : 0.6f;
    {   // a soft bed (curved mattress, draped duvet with folds, plump pillows, tufted headboard): soft::bed
        Material* duvetM = hotelMat({0.95f, 0.95f, 0.93f}, 0.92f);
        Material* pillowM = hotelMat({0.97f, 0.97f, 0.96f}, 0.9f);
        soft::texture(duvetM, "fab_linen", 0.35f, true);
        soft::texture(pillowM, "fab_linen", 0.3f, true);
        Material* buttonM = hotelMat(pent ? vec3(0.6f, 0.5f, 0.3f) : vec3(0.2f, 0.4f, 0.42f), 0.5f, pent ? 0.8f : 0.0f);
        soft::BedMats bm{&b[fabric], &b[linen], &b[linen], &b[duvetM], &b[pillowM], &b[throwM], &b[fabric], &b[buttonM], &b[lux ? brass : wood]};
        soft::bed(bm, mat4::translate(O + vec3(-W + 0.14f, 0, bz)), 1.05f, bw, float(tier) * 1.3f + 0.4f);
        if (addSolid) phys.addStaticBox(O + vec3(bx, 0.3f, bz), vec3(1.05f, 0.3f, bw));
    }
    for (float s : {-1.0f, 1.0f}) {
        vec3 ns(-W + 0.45f, 0.3f, bz + s * (bw + 0.5f));
        box(wood, ns, {0.3f, 0.3f, 0.25f}, true);
        box(black, ns + vec3(0.301f, 0.02f, 0), {0.002f, 0.006f, 0.23f});   // drawer gap
        soft::blob(b[brass], mat4::translate(O + ns + vec3(0.31f, 0.14f, 0)), {0.012f, 0.012f, 0.03f}, 0.6f, 0, 8, 10);   // pull
        soft::blob(b[brass], mat4::translate(O + ns + vec3(0, 0.39f, 0)), {0.07f, 0.09f, 0.07f}, 0.9f, 0, 12, 16);     // lamp: ceramic base
        soft::cylinder(b[brass], mat4::translate(O + ns + vec3(0, 0.55f, 0)), 0.008f, 0.08f, 8);
        soft::cylinder(b[shade], mat4::translate(O + ns + vec3(0, 0.7f, 0)), 0.15f, 0.11f);
        PointLight pl; pl.pos = O + ns + vec3(0.3f, 0.9f, 0); pl.radius = 4.0f; pl.color = vec3(9.0f, 7.0f, 4.5f);
        hotelLamps.push_back(pl);
    }
    box(carpet, {bx + 0.6f, 0.005f, bz}, {1.7f, 0.005f, bw + 0.9f});
    hotelSpots.push_back({O + vec3(bx + 1.6f, 0, bz), 1});
    // bathroom corner behind a glass screen: shower (or a freestanding bath in the suite), vanity with a mirror
    vec3 bath(W - 1.2f, 0, -D + (lux ? 3.6f : 2.6f));
    if (lux) {
        box(white, bath + vec3(0, 0.3f, 0), {0.85f, 0.3f, 0.45f}, true);
        box(seaLow, bath + vec3(0, 0.55f, 0), {0.75f, 0.02f, 0.36f});   // water
        box(chrome, bath + vec3(0.8f, 0.85f, 0), {0.03f, 0.25f, 0.03f});
    } else {
        box(white, bath + vec3(0, 0.04f, 0), {0.55f, 0.04f, 0.55f});
        box(chrome, bath + vec3(0.35f, 2.15f, 0), {0.12f, 0.02f, 0.12f});
    }
    box(glass, bath + vec3(-(lux ? 1.1f : 0.62f), 1.05f, 0), {0.02f, 1.05f, lux ? 0.75f : 0.6f});
    {   // a slim chrome frame so the screen reads as glass: top rail, both edges and a floor channel
        float sx = -(lux ? 1.1f : 0.62f), sz = lux ? 0.75f : 0.6f;
        box(chrome, bath + vec3(sx, 2.1f, 0), {0.018f, 0.012f, sz});
        box(chrome, bath + vec3(sx, 0.012f, 0), {0.022f, 0.012f, sz});
        for (float e : {-sz, sz}) box(chrome, bath + vec3(sx, 1.05f, e), {0.018f, 1.05f, 0.012f});
    }
    box(tiles, bath + vec3(0.9f, 1.2f, 0), {0.02f, 1.2f, lux ? 1.0f : 0.8f});   // tiled wall behind
    box(tiles, bath + vec3(0, 0.003f, 0), {lux ? 1.1f : 0.65f, 0.003f, lux ? 1.0f : 0.8f});   // tiled floor
    box(white, {W - 0.35f, 0.82f, -D + 0.9f}, {0.3f, 0.06f, 0.45f}, true);    // vanity
    box(wood, {W - 0.35f, 0.42f, -D + 0.9f}, {0.28f, 0.34f, 0.43f});
    box(chrome, {W - 0.1f, 1.6f, -D + 0.9f}, {0.02f, 0.45f, 0.4f});          // mirror
    hotelSpots.push_back({O + bath + vec3(lux ? -1.5f : -1.0f, 0, 0), 2});
    // minibar under a console with a TV; a fruit bowl
    box(wood, {0.5f, 0.42f, -D + 0.3f}, {1.3f, 0.42f, 0.26f}, true);
    box(black, {-0.4f, 0.3f, -D + 0.56f}, {0.28f, 0.28f, 0.01f});
    box(screen, {0.5f, 1.55f, -D + 0.06f}, {lux ? 0.9f : 0.65f, lux ? 0.5f : 0.37f, 0.02f});
    box(white, {1.3f, 0.9f, -D + 0.3f}, {0.15f, 0.05f, 0.15f});
    box(fruit, {1.3f, 0.98f, -D + 0.3f}, {0.09f, 0.05f, 0.09f});
    hotelSpots.push_back({O + vec3(-0.4f, 0, -D + 1.3f), 3});
    // framed seascape above the console
    box(oak, {0.5f, 2.25f, -D + 0.03f}, {lux ? 1.0f : 0.75f, lux ? 0.6f : 0.48f, 0.025f});
    box(art, {0.5f, 2.25f, -D + 0.06f}, {lux ? 0.9f : 0.67f, lux ? 0.52f : 0.4f, 0.005f});
    // desk with the room phone (room service)
    box(wood, {-W + 0.5f, 0.75f, -D + 1.2f}, {0.35f, 0.03f, 0.7f}, true);
    for (float z : {-D + 0.6f, -D + 1.8f}) box(brass, {-W + 0.5f, 0.37f, z}, {0.02f, 0.37f, 0.02f});
    box(black, {-W + 0.5f, 0.82f, -D + 0.8f}, {0.08f, 0.04f, 0.1f});
    soft::cylinder(b[brass], mat4::translate(O + vec3(-W + 0.45f, 0.95f, -D + 1.7f)), 0.01f, 0.16f, 8);
    soft::cylinder(b[shade], mat4::translate(O + vec3(-W + 0.45f, 1.18f, -D + 1.7f)), 0.11f, 0.09f);
    soft::blob(b[black], mat4::translate(O + vec3(-W + 1.05f, 0.45f, -D + 1.2f)), {0.24f, 0.05f, 0.24f}, 0.3f);   // desk chair seat
    soft::blob(b[black], mat4::translate(O + vec3(-W + 1.27f, 0.78f, -D + 1.2f)), {0.04f, 0.28f, 0.22f}, 0.3f);   // and back
    for (float dz : {-0.18f, 0.18f}) for (float dx : {-0.18f, 0.18f}) soft::cylinder(b[brass], mat4::translate(O + vec3(-W + 1.05f + dx, 0.2f, -D + 1.2f + dz)), 0.012f, 0.2f, 8);
    hotelSpots.push_back({O + vec3(-W + 1.3f, 0, -D + 1.0f), 4});
    // wardrobe niche
    box(wood, {W - 0.35f, 1.15f, 0.8f}, {0.32f, 1.15f, 0.8f}, true);
    box(brass, {W - 0.68f, 1.1f, 0.75f}, {0.01f, 0.18f, 0.015f});
    box(brass, {W - 0.68f, 1.1f, 0.85f}, {0.01f, 0.18f, 0.015f});
    hotelSpots.push_back({O + vec3(W - 1.3f, 0, 0.8f), 5});
    // armchairs by the window; the suite adds a lounge (sofa, low table, plants) and a bar cart
    auto armchair = [&](vec3 c, float yaw, float wdt) {   // upholstered: seat cushion, back, rolled arms, legs
        mat4 X = mat4::translate(O + c) * mat4::rotateY(yaw);
        soft::blob(b[fabric], X * mat4::translate({0, 0.22f, 0}), {0.42f, 0.12f, wdt}, 0.25f);
        soft::blob(b[fabric], X * mat4::translate({0.02f, 0.4f, 0}), {0.36f, 0.08f, wdt - 0.1f}, 0.3f);   // cushion
        soft::blob(b[fabric], X * mat4::translate({-0.36f, 0.6f, 0}) * mat4::rotate(quat::axisAngle({0, 0, 1}, -0.12f)), {0.09f, 0.34f, wdt}, 0.3f);
        for (float sd : {-1.0f, 1.0f}) soft::blob(b[fabric], X * mat4::translate({0.0f, 0.45f, sd * (wdt - 0.02f)}), {0.4f, 0.13f, 0.07f}, 0.45f);
        for (float lx : {-0.32f, 0.32f}) for (float sd : {-1.0f, 1.0f}) soft::cylinder(b[oak], X * mat4::translate({lx, 0.05f, sd * (wdt - 0.08f)}), 0.025f, 0.05f, 10);
        if (addSolid) phys.addStaticBox(O + c + vec3(0, 0.3f, 0), vec3(0.42f, 0.3f, wdt));
    };
    armchair({W - 1.6f, 0, D - 1.1f}, PI * 0.5f, 0.42f);
    if (lux) {
        armchair({1.0f, 0, 2.15f}, PI * 0.5f, 1.4f);   // sofa
        box(wood, {1.0f, 0.2f, 3.3f}, {0.7f, 0.03f, 0.4f});
        box(carpet, {1.0f, 0.005f, 2.8f}, {2.0f, 0.005f, 1.4f});
        for (vec3 pp : {vec3(-0.9f, 0, D - 0.6f), vec3(3.4f, 0, D - 0.6f)}) {   // potted palms: a ceramic pot, leaves fanning out
            soft::blob(b[pot], mat4::translate(O + pp + vec3(0, 0.25f, 0)), {0.2f, 0.25f, 0.2f}, 0.5f, 0, 14, 20, 1.0f);
            for (int k = 0; k < 9; k++) {
                float a = k * 2.4f, tilt = 0.5f + 0.25f * std::sin(k * 1.7f);
                mat4 L = mat4::translate(O + pp + vec3(0, 0.5f, 0)) * mat4::rotateY(a) * mat4::rotate(quat::axisAngle({0, 0, 1}, -tilt)) * mat4::translate({0, 0.45f, 0});
                soft::blob(b[leaf], L, {0.05f, 0.45f, 0.012f}, 0.6f, 0, 10, 8);
            }
        }
        box(brass, {3.6f, 0.45f, -D + 0.8f}, {0.4f, 0.02f, 0.25f});
        for (int k = 0; k < 4; k++) box(glass, {3.35f + k * 0.17f, 0.56f, -D + 0.8f}, {0.04f, 0.1f, 0.04f});
    }
    if (pent) {
        box(lamp, {0, H - 0.02f, 0}, {W - 0.8f, 0.01f, 0.04f});   // cove light
        for (float x : {-3.0f, 3.0f}) { box(brass, {x, 2.0f, -D + 0.04f}, {0.7f, 0.5f, 0.02f}); box(accentW, {x, 2.0f, -D + 0.06f}, {0.62f, 0.42f, 0.005f}); }
    }
    for (vec3 l : {vec3(-W * 0.4f, H - 0.05f, 0.5f), vec3(W * 0.4f, H - 0.05f, -1.0f)}) {
        soft::cylinder(b[lamp], mat4::translate(O + l), 0.2f, 0.02f);
        PointLight pl; pl.pos = O + l - vec3(0, 0.3f, 0); pl.radius = 10.0f; pl.color = vec3(26.0f, 22.0f, 16.0f);
        hotelLamps.push_back(pl);
    }
    for (auto& [m, mb] : b) {
        HomePart p;
        p.mesh = mb.build();
        p.mat = m;
        p.n = uint32_t(mb.idx.size());
        hotelParts.push_back(std::move(p));
    }
}

void enterHotelRoom(int tier) {
    hotelTier = tier;
    builtTier = -1;   // rebuild: the view follows the time of day
    buildHotelRoom(tier);
    inHotel = true;
    float W = tier >= 1 ? 8.5f : 5.5f, D = tier >= 1 ? 6.0f : 4.5f;
    player.body.pos = roomOrigin() + vec3(W - 1.4f, 0.05f, -D + 1.3f);
    player.body.yaw = 0;
    rig.yaw = 0;
    static const char* en[3] = {"Standard room", "Ocean-view suite", "Your penthouse"};
    static const char* ar[3] = {"غرفة عادية", "جناح بإطلالة على البحر", "البنتهاوس حقك"};
    notify(std::string(L(en[tier], ar[tier])) + " - " + hotelName(hotels[size_t(hotelIdx)].name, arabic()), 4.0f);
}

void leaveHotel() {
    inHotel = false;
    const Hotel& h = hotels[size_t(std::max(hotelIdx, 0))];
    player.body.pos = h.door + h.out * 1.2f + vec3(0, 0.1f, 0);
    notify(L("Checked out", "طلعت من الفندق"), 3.0f);
    lifeSave();
}

void hotelUse(int kind) {
    switch (kind) {
        case 0: leaveHotel(); break;
        case 1:
            life.sleep(8);
            if (hotelTier >= 1) life.energy = 100;
            hp = std::max(hp, 100.0f);
            advanceHours(8);
            if (life.heat.stars > 0) life.heat = Heat();
            builtTier = -1;
            buildHotelRoom(hotelTier);
            lifeSave();
            notify(L("You slept 8 hours - healed, progress saved", "نمت 8 ساعات - صحتك كاملة وتم الحفظ"), 4.0f);
            break;
        case 2: life.shower(); advanceHours(hotelTier >= 1 ? 0.5f : 0.25f); notify(hotelTier >= 1 ? L("A long hot bath", "حمام طويل ودافي") : L("Fresh and clean", "تروشت ونظفت"), 3.0f); break;
        case 3:
            if (money < 15) { notify(L("Not enough money", "لا يوجد مال كافٍ"), 3.0f); break; }
            money -= 15; life.eat(0.3f);
            notify(L("Minibar snack  -$15", "سناك من الميني بار  -$15"), 3.0f);
            break;
        case 4:
            if (money < 45) { notify(L("Not enough money", "لا يوجد مال كافٍ"), 3.0f); break; }
            money -= 45; life.eat(1.0f); advanceHours(0.5f);
            notify(L("Room service: dinner delivered  -$45", "روم سيرفس: وصل العشا  -$45"), 3.5f);
            break;
        case 5: homeUse(3); break;
    }
}

void hotelNav(bool up, bool down, bool select, bool back) {
    if (back || hotelIdx < 0) { hotelMenu = -1; return; }
    if (up) hotelMenu = (hotelMenu + 3) % 4;
    if (down) hotelMenu = (hotelMenu + 1) % 4;
    if (!select) return;
    int row = hotelMenu;
    if (row == 3) { hotelMenu = -1; return; }
    if (row == 2) {
        if (!life.penthouse) {
            if (money < kPenthousePrice) { notify(L("Not enough money for the penthouse", "فلوسك ما تكفي للبنتهاوس"), 3.0f); return; }
            money -= kPenthousePrice;
            life.penthouse = true;
            notify(L("The penthouse is yours - stay free any time", "البنتهاوس صار لك - نوم مجاني متى ما بغيت"), 4.5f);
        }
        hotelMenu = -1;
        enterHotelRoom(2);
        return;
    }
    int price = roomPrice(row);
    if (money < price) { notify(L("Not enough money", "لا يوجد مال كافٍ"), 3.0f); return; }
    money -= price;
    hotelMenu = -1;
    enterHotelRoom(row);
}

void hotelPrompt(vec3 p) {
    hotelNear = -1;
    if (myCar || inHotel) return;
    float best = 2.4f;
    for (size_t i = 0; i < hotels.size(); i++) {
        float d = length(vec2(hotels[i].door.x - p.x, hotels[i].door.z - p.z));
        if (d < best) { best = d; hotelNear = int(i); }
    }
    if (hotelNear >= 0 && hint.empty())
        hint = std::string(L("E  Reception - ", "E  الاستقبال - ")) + hotelName(hotels[size_t(hotelNear)].name, arabic());
}

void drawHotelMenu(float s) {
    if (hotelMenu < 0 || hotelIdx < 0) return;
    std::vector<std::string> rows = {
        std::string(L("Standard room, one night  $", "غرفة عادية، ليلة  $")) + std::to_string(roomPrice(0)),
        std::string(L("Ocean-view suite, one night  $", "جناح على البحر، ليلة  $")) + std::to_string(roomPrice(1)),
        life.penthouse ? std::string(L("Your penthouse  (free)", "البنتهاوس حقك  (مجاني)"))
                       : std::string(L("Buy the penthouse  $", "اشتر البنتهاوس  $")) + std::to_string(kPenthousePrice),
        L("Leave", "مع السلامة")};
    drawSmallMenu(s, hotelName(hotels[size_t(hotelIdx)].name, arabic()), rows, hotelMenu);
}

void hotelSubmit() {
    if (length(cam.pos - roomOrigin()) < 60.0f)
        for (auto& p : hotelParts) {
            DrawItem d;
            d.mesh = &p.mesh; d.sub = {0, p.n, 0}; d.mat = p.mat; d.model = mat4();
            R.submit(d);
        }
    if (inHotel || !shopMarkerCount) return;
    for (auto& h : hotels) {
        if (length(h.door - cam.pos) > 120.0f) continue;
        DrawItem d;
        d.mesh = &shopMarker; d.sub = {0, shopMarkerCount, 0}; d.mat = &hotelMarkMat;
        d.model = mat4::translate(h.door) * mat4::scale(vec3(0.4f));
        d.hasBounds = true; d.bmin = h.door - vec3(2, 1, 2); d.bmax = h.door + vec3(2, 1, 2);
        R.submit(d);
    }
}
