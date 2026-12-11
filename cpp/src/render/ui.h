// Screen-space UI for the HUD, phone and menus: coloured rectangles (optionally rounded) and text from a glyph atlas
// (assets/ui/font.png + font.json, tools/make_font.py). Text is UTF-8; Arabic is shaped into its joining forms
// (isolated / initial / medial / final, lam-alef ligatures) and laid out right to left, with numbers and Latin
// runs kept left to right inside it. Coordinates are pixels, origin top-left. Everything queued between begin()
// and end() is drawn in one batch with alpha blending over the finished frame.
#pragma once
#include "gpu.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace nl {

class UI {
public:
    enum Align { Left = -1, Center = 0, Right = 1 };
    bool init();
    void begin(int width, int height);
    void end();
    /// filled rectangle; radius > 0 rounds the corners
    void rect(float x, float y, float w, float h, vec4 color, float radius = 0.0f);
    /// filled triangle and thick line (minimap roads, arrows, joystick)
    void tri(vec2 a, vec2 b, vec2 c, vec4 color);
    void line(vec2 a, vec2 b, float thick, vec4 color);
    /// filled circle / ring (ring: thickness > 0)
    void circle(vec2 c, float r, vec4 color) { rect(c.x - r, c.y - r, 2 * r, 2 * r, color, r); }
    void ring(vec2 c, float r, float thick, vec4 color, int seg = 48);
    /// text whose top-left (Left), top-centre (Center) or top-right (Right) is at x, y; size = line height in px.
    /// Returns the width drawn.
    float text(float x, float y, float size, const std::string& utf8, vec4 color, Align align = Left, bool shadow = true);
    float measure(float size, const std::string& utf8);
    int width() const { return W; }
    int height() const { return H; }

    /// UTF-8 -> code points, Arabic shaping and right-to-left visual order (exposed for tests)
    static std::vector<uint32_t> shape(const std::string& utf8);

private:
    struct Glyph { float u0, v0, u1, v1, l, t, w, h, adv; };
    struct V { float x, y, u, v, r, g, b, a, rx, ry, rw, rh; };
    std::unordered_map<uint32_t, Glyph> glyphs;
    float ascent = 0.8f;
    Texture* atlas = nullptr;
    Shader shader;
    GLuint vao = 0, vbo = 0;
    std::vector<V> verts;
    int W = 1, H = 1;
    bool ready = false;
    void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, vec4 c, vec4 rr);
};

}  // namespace nl
