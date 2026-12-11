// GPU resources: shaders (with #define variants), textures, meshes, render targets.
#pragma once
#include "../core/gl.h"
#include "../core/math.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>

namespace nl {

/// Asset search roots (set by the platform layer); files are looked up in order.
struct Assets {
    static std::vector<std::string>& roots();
    /// a platform's own file source tried before the folders (Android: the files packed inside the APK)
    using Reader = bool (*)(const std::string& rel, std::vector<uint8_t>& out);
    static Reader& platformReader();
    static std::string find(const std::string& rel);          // empty if missing
    static bool read(const std::string& rel, std::vector<uint8_t>& out);
    static std::string readText(const std::string& rel);
};

struct Shader {
    GLuint prog = 0;
    std::unordered_map<std::string, GLint> locs;
    bool build(const std::string& vs, const std::string& fs, const std::string& defines, const char* name);
    GLint loc(const char* n);
    void use() const { glUseProgram(prog); }
    void set(const char* n, int v) { glUniform1i(loc(n), v); }
    void set(const char* n, float v) { glUniform1f(loc(n), v); }
    void set(const char* n, vec2 v) { glUniform2f(loc(n), v.x, v.y); }
    void set(const char* n, vec3 v) { glUniform3f(loc(n), v.x, v.y, v.z); }
    void set(const char* n, vec4 v) { glUniform4f(loc(n), v.x, v.y, v.z, v.w); }
    void set(const char* n, const mat4& m) { glUniformMatrix4fv(loc(n), 1, GL_FALSE, m.m); }
    void setVec4s(const char* n, const vec4* v, int count) { glUniform4fv(loc(n), count, &v[0].x); }
    void setMats(const char* n, const mat4* m, int count) { glUniformMatrix4fv(loc(n), count, GL_FALSE, m[0].m); }
};

struct Texture {
    GLuint id = 0;
    int w = 0, h = 0;
    bool hasAlpha = false;
    void bind(int unit) const { glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(GL_TEXTURE_2D, id); }
};

/// Texture cache: load("textures/ph_road_diff.jpg", srgb) -> shared texture (1x1 fallback when missing).
struct TextureCache {
    /// texture quality by device: the largest side loaded (2048, 4096 or 8192). Bigger images are halved down to it;
    /// `name_4k.jpg` / `name_8k.jpg` next to `name.jpg` are used when the device can take them.
    static int& maxSize();
    static Texture* load(const std::string& rel, bool srgb, bool repeat = true);
    static Texture* solid(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255);
    static Texture* flatNormal() { return solid(128, 128, 255); }
    static Texture* white() { return solid(255, 255, 255); }
    /// decode an encoded image (png / jpg) held in memory; channel >= 0 copies that channel to rgb (glTF packed maps)
    /// upload raw rgba8 pixels under a cache key
    static Texture* fromPixels(const std::string& key, int w, int h, const uint8_t* rgba, bool srgb);
    static Texture* fromMemory(const std::string& key, const uint8_t* data, size_t n, bool srgb, int channel = -1);
};

/// Standard vertex: position, normal, uv, colour (linear multiplier, alpha = AO / wind weight).
struct Vertex {
    vec3 p;
    vec3 n;
    vec2 uv;
    vec4 c{1, 1, 1, 1};
};

struct SubMesh {
    uint32_t first = 0, count = 0;
    int material = 0;
};

struct Mesh {
    GLuint vao = 0, vbo = 0, ibo = 0, instVbo = 0, skinVbo = 0;
    uint32_t indexCount = 0;
    int instanceCount = 0;
    std::vector<SubMesh> subs;
    vec3 boundsMin{1e9f}, boundsMax{-1e9f};
    void upload(const std::vector<Vertex>& v, const std::vector<uint32_t>& idx);
    /// replace the vertex data in place (same count), e.g. animated blend shapes
    void updateVertices(const std::vector<Vertex>& v);
    /// replace vertices [first, first + count) only
    void updateRange(const Vertex* v, size_t first, size_t count);
    /// per-vertex bone indices (as floats) and weights, 4 each, attributes 4 and 5
    void setSkin(const std::vector<vec4>& bones, const std::vector<vec4>& weights);
    void setInstances(const std::vector<mat4>& m);
    void draw(const SubMesh& s) const;
};

struct RenderTarget {
    GLuint fbo = 0, color = 0, depth = 0, rbo = 0;
    int w = 0, h = 0;
    /// colorFormat 0 = none, else internal format (GL_RGBA16F, GL_RGBA8 ...); depthTex creates a sampleable depth texture
    void create(int w, int h, GLenum colorFormat, bool depthTex, bool depthBuffer);   // frees what it held before
    void release();
    void bind() const;
};

/// Fullscreen triangle helper.
struct Fullscreen {
    static void draw();
};

}  // namespace nl
