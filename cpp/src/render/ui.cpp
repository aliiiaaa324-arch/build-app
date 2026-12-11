#include "ui.h"
#include "../../third_party/json.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace nl {

using json = nlohmann::json;

namespace {

const char* kUIVS = R"GLSL(
layout(location = 0) in vec2 aPos;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aColor;
layout(location = 4) in vec4 aRect;    // rounded rect: centre-relative pos (xy), half size (zw); w < 0 = glyph
uniform vec2 uScreen;
out vec2 vUV;
out vec4 vColor;
out vec4 vRect;
void main() {
    vUV = aUV;
    vColor = aColor;
    vRect = aRect;
    gl_Position = vec4(aPos.x / uScreen.x * 2.0 - 1.0, 1.0 - aPos.y / uScreen.y * 2.0, 0.0, 1.0);
}
)GLSL";

const char* kUIFS = R"GLSL(
in vec2 vUV;
in vec4 vColor;
in vec4 vRect;
out vec4 fragColor;
uniform sampler2D uAtlas;
void main() {
    float a = vColor.a;
    if (vRect.w < 0.0) {
        a *= texture(uAtlas, vUV).a;                          // glyph coverage
    } else if (vRect.z > 0.0) {
        // rounded rectangle: signed distance to the rounded box, 1 px anti-aliased edge
        vec2 q = abs(vRect.xy) - (vec2(vRect.z, vRect.w) - vec2(vUV.x));
        float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - vUV.x;
        a *= clamp(0.5 - d, 0.0, 1.0);
    }
    fragColor = vec4(vColor.rgb * a, a);                      // premultiplied
}
)GLSL";

std::vector<uint32_t> decode(const std::string& s) {
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        uint32_t cp;
        int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; }
        else { cp = c & 0x07; n = 4; }
        for (int k = 1; k < n && i + size_t(k) < s.size(); k++) cp = (cp << 6) | ((unsigned char)s[i + size_t(k)] & 0x3F);
        out.push_back(cp);
        i += size_t(n);
    }
    return out;
}

// Arabic letters 0x0621..0x064A: presentation form base (isolated) and joining type
// 'D' dual (4 forms: iso, fin, ini, med), 'R' right-joining (iso, fin), 'U' none
struct AForm { uint16_t iso; char type; };
const AForm kArabic[] = {
    {0xFE80, 'U'}, {0xFE81, 'R'}, {0xFE83, 'R'}, {0xFE85, 'R'}, {0xFE87, 'R'}, {0xFE89, 'D'}, {0xFE8D, 'R'},
    {0xFE8F, 'D'}, {0xFE93, 'R'}, {0xFE95, 'D'}, {0xFE99, 'D'}, {0xFE9D, 'D'}, {0xFEA1, 'D'}, {0xFEA5, 'D'},
    {0xFEA9, 'R'}, {0xFEAB, 'R'}, {0xFEAD, 'R'}, {0xFEAF, 'R'}, {0xFEB1, 'D'}, {0xFEB5, 'D'}, {0xFEB9, 'D'},
    {0xFEBD, 'D'}, {0xFEC1, 'D'}, {0xFEC5, 'D'}, {0xFEC9, 'D'}, {0xFECD, 'D'},
    {0, 'U'}, {0, 'U'}, {0, 'U'}, {0, 'U'}, {0, 'U'},     // 063B..063F unused
    {0x0640, 'C'},                                         // tatweel
    {0xFED1, 'D'}, {0xFED5, 'D'}, {0xFED9, 'D'}, {0xFEDD, 'D'}, {0xFEE1, 'D'}, {0xFEE5, 'D'}, {0xFEE9, 'D'},
    {0xFEED, 'R'}, {0xFEEF, 'R'}, {0xFEF1, 'D'},
};

char joinType(uint32_t c) {
    if (c >= 0x0621 && c <= 0x064A) return kArabic[c - 0x0621].type;
    if (c >= 0x064B && c <= 0x065F) return 'T';   // harakat: transparent
    return 'X';
}
bool isArabic(uint32_t c) { return (c >= 0x0600 && c <= 0x06FF) || (c >= 0xFE70 && c <= 0xFEFF); }
bool isStrongLTR(uint32_t c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

}  // namespace

std::vector<uint32_t> UI::shape(const std::string& utf8) {
    std::vector<uint32_t> in = decode(utf8);
    // 1. contextual forms + lam-alef ligatures (logical order)
    std::vector<uint32_t> s;
    bool rtl = false;
    auto prevJoining = [&](size_t i) {   // does the letter before i (logically) connect forward to i?
        for (size_t k = i; k-- > 0;) {
            char t = joinType(in[k]);
            if (t == 'T') continue;
            return t == 'D' || t == 'C';
        }
        return false;
    };
    auto nextJoinable = [&](size_t i) {
        for (size_t k = i + 1; k < in.size(); k++) {
            char t = joinType(in[k]);
            if (t == 'T') continue;
            return t == 'D' || t == 'R' || t == 'C';
        }
        return false;
    };
    for (size_t i = 0; i < in.size(); i++) {
        uint32_t c = in[i];
        if (isArabic(c)) rtl = true;
        char t = joinType(c);
        if (t == 'X' || t == 'T') { if (t == 'X') s.push_back(c); continue; }
        if (t == 'C') { s.push_back(c); continue; }
        // lam + alef ligature
        if (c == 0x0644 && i + 1 < in.size() && (in[i + 1] == 0x0627 || in[i + 1] == 0x0622 || in[i + 1] == 0x0623 || in[i + 1] == 0x0625)) {
            uint32_t a = in[i + 1];
            uint32_t base = a == 0x0622 ? 0xFEF5 : (a == 0x0623 ? 0xFEF7 : (a == 0x0625 ? 0xFEF9 : 0xFEFB));
            s.push_back(base + (prevJoining(i) ? 1 : 0));
            i++;
            continue;
        }
        const AForm& f = kArabic[c - 0x0621];
        if (!f.iso) { s.push_back(c); continue; }
        bool p = prevJoining(i), n = t == 'D' && nextJoinable(i);
        int form = 0;   // iso
        if (p && n) form = 3; else if (p) form = 1; else if (n) form = 2;
        if (t == 'R' && form > 1) form = 1;
        if (t == 'U') form = 0;
        s.push_back(uint32_t(f.iso) + uint32_t(form));
    }
    if (!rtl) return s;
    // 2. right-to-left paragraph: reverse, then flip Latin / digit runs back to reading order
    std::vector<uint32_t> v(s.rbegin(), s.rend());
    for (size_t i = 0; i < v.size();) {
        if (!isStrongLTR(v[i])) { i++; continue; }
        size_t j = i;
        while (j < v.size() && (isStrongLTR(v[j]) || ((v[j] == ' ' || v[j] == '.' || v[j] == ',' || v[j] == ':' || v[j] == '$' || v[j] == '/' || v[j] == '-') && j + 1 < v.size() && isStrongLTR(v[j + 1]))))
            j++;
        std::reverse(v.begin() + long(i), v.begin() + long(j));
        i = j;
    }
    // mirrored brackets
    for (auto& c : v) { if (c == '(') c = ')'; else if (c == ')') c = '('; }
    return v;
}

bool UI::init() {
    std::string text = Assets::readText("ui/font.json");
    json d = json::parse(text, nullptr, false);
    if (d.is_discarded()) { std::fprintf(stderr, "ui: missing ui/font.json\n"); return false; }
    float aw = d["w"], ah = d["h"];
    ascent = d["ascent"];
    for (auto& [k, g] : d["glyphs"].items()) {
        Glyph G;
        G.u0 = float(g[0]) / aw; G.v0 = float(g[1]) / ah;
        G.u1 = (float(g[0]) + float(g[2])) / aw; G.v1 = (float(g[1]) + float(g[3])) / ah;
        G.l = g[4]; G.t = g[5]; G.w = g[6]; G.h = g[7]; G.adv = g[8];
        glyphs[uint32_t(std::stoul(k))] = G;
    }
    atlas = TextureCache::load("ui/font.png", false, false);
    if (!shader.build(kUIVS, kUIFS, "", "ui")) return false;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    GLsizei st = sizeof(V);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, st, (void*)offsetof(V, x));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, st, (void*)offsetof(V, u));
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, st, (void*)offsetof(V, r));
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, st, (void*)offsetof(V, rx));
    glBindVertexArray(0);
    ready = true;
    return true;
}

void UI::begin(int w, int h) { W = w; H = h; verts.clear(); }

void UI::quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, vec4 c, vec4 rr) {
    // rr: for rounded rects (cx, cy, halfW, halfH) in px with radius in u; glyphs carry w = -1
    auto vtx = [&](float x, float y, float u, float v) {
        V q{x, y, u, v, c.x, c.y, c.z, c.w, 0, 0, rr.z, rr.w};
        if (rr.w >= 0.0f && rr.z > 0.0f) { q.rx = x - rr.x; q.ry = y - rr.y; }
        verts.push_back(q);
    };
    vtx(x0, y0, u0, v0); vtx(x1, y0, u1, v0); vtx(x1, y1, u1, v1);
    vtx(x0, y0, u0, v0); vtx(x1, y1, u1, v1); vtx(x0, y1, u0, v1);
}

void UI::rect(float x, float y, float w, float h, vec4 color, float radius) {
    if (radius <= 0.0f) { quad(x, y, x + w, y + h, 0, 0, 0, 0, color, vec4(0, 0, 0, 0)); return; }
    radius = std::min(radius, std::min(w, h) * 0.5f);
    quad(x, y, x + w, y + h, radius, 0, radius, 0, color, vec4(x + w * 0.5f, y + h * 0.5f, w * 0.5f, h * 0.5f));
}

void UI::tri(vec2 a, vec2 b, vec2 c, vec4 col) {
    for (vec2 p : {a, b, c}) verts.push_back(V{p.x, p.y, 0, 0, col.x, col.y, col.z, col.w, 0, 0, 0, 0});
}

void UI::line(vec2 a, vec2 b, float th, vec4 col) {
    vec2 d = b - a;
    float L = length(d);
    if (L < 1e-4f) return;
    vec2 n = vec2(-d.y, d.x) * (th * 0.5f / L);
    tri(a - n, b - n, b + n, col);
    tri(a - n, b + n, a + n, col);
}

void UI::ring(vec2 c, float r, float th, vec4 col, int seg) {
    for (int i = 0; i < seg; i++) {
        float a0 = TAU * i / seg, a1 = TAU * (i + 1) / seg;
        vec2 d0(std::cos(a0), std::sin(a0)), d1(std::cos(a1), std::sin(a1));
        vec2 i0 = c + d0 * (r - th * 0.5f), o0 = c + d0 * (r + th * 0.5f), i1 = c + d1 * (r - th * 0.5f), o1 = c + d1 * (r + th * 0.5f);
        tri(i0, o0, o1, col);
        tri(i0, o1, i1, col);
    }
}

float UI::measure(float size, const std::string& utf8) {
    float w = 0;
    for (uint32_t c : shape(utf8)) {
        auto it = glyphs.find(c);
        w += (it != glyphs.end() ? it->second.adv : 0.5f) * size;
    }
    return w;
}

float UI::text(float x, float y, float size, const std::string& utf8, vec4 color, Align align, bool shadow) {
    std::vector<uint32_t> cps = shape(utf8);
    float w = 0;
    for (uint32_t c : cps) { auto it = glyphs.find(c); w += (it != glyphs.end() ? it->second.adv : 0.5f) * size; }
    float pen = align == Left ? x : (align == Center ? x - w * 0.5f : x - w);
    float base = y + ascent * size;
    for (int pass = shadow ? 0 : 1; pass < 2; pass++) {
        float px = pen + (pass == 0 ? size * 0.06f : 0.0f), py = base + (pass == 0 ? size * 0.06f : 0.0f);
        vec4 col = pass == 0 ? vec4(0, 0, 0, color.w * 0.6f) : color;
        for (uint32_t c : cps) {
            auto it = glyphs.find(c);
            if (it == glyphs.end()) { px += 0.5f * size; continue; }
            const Glyph& g = it->second;
            float x0 = px + g.l * size, y0 = py + g.t * size;
            quad(x0, y0, x0 + g.w * size, y0 + g.h * size, g.u0, g.v0, g.u1, g.v1, col, vec4(0, 0, 0, -1));
            px += g.adv * size;
        }
    }
    return w;
}

void UI::end() {
    if (!ready || verts.empty()) return;
    glViewport(0, 0, W, H);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    shader.use();
    shader.set("uScreen", vec2(float(W), float(H)));
    shader.set("uAtlas", 0);
    atlas->bind(0);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(verts.size() * sizeof(V)), verts.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, GLsizei(verts.size()));
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    verts.clear();
}

}  // namespace nl
