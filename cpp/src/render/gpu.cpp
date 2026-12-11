#include "gpu.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR
#define STBI_NO_PSD
#define STBI_NO_GIF
#define STBI_NO_PIC
#define STBI_NO_PNM
#include "../../third_party/stb_image.h"

namespace nl {

std::vector<std::string>& Assets::roots() {
    static std::vector<std::string> r;
    return r;
}

std::string Assets::find(const std::string& rel) {
    for (auto& r : roots()) {
        std::string p = r + "/" + rel;
        std::ifstream f(p, std::ios::binary);
        if (f.good()) return p;
    }
    return "";
}

Assets::Reader& Assets::platformReader() {
    static Reader r = nullptr;
    return r;
}

bool Assets::read(const std::string& rel, std::vector<uint8_t>& out) {
    if (platformReader() && platformReader()(rel, out)) return true;
    std::string p = find(rel);
    if (p.empty()) return false;
    std::ifstream f(p, std::ios::binary);
    f.seekg(0, std::ios::end);
    size_t n = size_t(f.tellg());
    f.seekg(0);
    out.resize(n);
    f.read(reinterpret_cast<char*>(out.data()), std::streamsize(n));
    return true;
}

std::string Assets::readText(const std::string& rel) {
    std::vector<uint8_t> b;
    if (!read(rel, b)) return "";
    return std::string(b.begin(), b.end());
}

// ------------------------------------------------------------------ shaders

static GLuint compile(GLenum type, const std::string& src, const char* name) {
    GLuint s = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof(log), nullptr, log);
        std::fprintf(stderr, "shader %s (%s) failed:\n%s\n", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log);
        // print numbered source around the error for debugging
        std::istringstream ss(src);
        std::string line;
        int n = 1;
        while (std::getline(ss, line)) { if (n < 400) std::fprintf(stderr, "%4d %s\n", n, line.c_str()); n++; }
    }
    return s;
}

bool Shader::build(const std::string& vs, const std::string& fs, const std::string& defines, const char* name) {
#if NL_GLES
    std::string head = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2DShadow;\n#define NL_GLES 1\n";
#else
    std::string head = "#version 330 core\n#define NL_GLES 0\n";
#endif
    head += defines + "\n";
    GLuint v = compile(GL_VERTEX_SHADER, head + vs, name);
    GLuint f = compile(GL_FRAGMENT_SHADER, head + fs, name);
    prog = glCreateProgram();
    glAttachShader(prog, v);
    glAttachShader(prog, f);
    const char* attrs[] = {"aPos", "aNormal", "aUV", "aColor", "aBones", "aWeights", "aInst0", "aInst1", "aInst2", "aInst3"};
    for (int i = 0; i < 10; i++) glBindAttribLocation(prog, GLuint(i), attrs[i]);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    glDeleteShader(v);
    glDeleteShader(f);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::fprintf(stderr, "program %s link failed:\n%s\n", name, log);
        return false;
    }
    return true;
}

GLint Shader::loc(const char* n) {
    auto it = locs.find(n);
    if (it != locs.end()) return it->second;
    GLint l = glGetUniformLocation(prog, n);
    locs[n] = l;
    return l;
}

// ------------------------------------------------------------------ textures

static std::unordered_map<std::string, std::unique_ptr<Texture>>& texCache() {
    static std::unordered_map<std::string, std::unique_ptr<Texture>> c;
    return c;
}

int& TextureCache::maxSize() {
    static int m = 2048;
    return m;
}

static Texture* makeTex(int w, int h, const uint8_t* rgba, bool srgb, bool repeat, bool mips) {
    // over the device's texture budget: halve (2x2 box) until it fits
    std::vector<uint8_t> small;
    GLint hw = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &hw);
    int cap = std::min(TextureCache::maxSize(), hw > 0 ? int(hw) : 4096);
    while (mips && (w > cap || h > cap) && w > 1 && h > 1) {
        int nw = w / 2, nh = h / 2;
        std::vector<uint8_t> o(size_t(nw) * nh * 4);
        for (int y = 0; y < nh; y++)
            for (int x = 0; x < nw; x++)
                for (int c = 0; c < 4; c++) {
                    const uint8_t* s = rgba + (size_t(2 * y) * w + 2 * x) * 4 + c;
                    o[(size_t(y) * nw + x) * 4 + c] = uint8_t((s[0] + s[4] + s[size_t(w) * 4] + s[size_t(w) * 4 + 4] + 2) / 4);
                }
        small.swap(o);
        rgba = small.data();
        w = nw; h = nh;
    }
    auto t = new Texture();
    t->w = w;
    t->h = h;
    glGenTextures(1, &t->id);
    glBindTexture(GL_TEXTURE_2D, t->id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    GLint wrap = repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (mips) {
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8.0f);
        glGetError();   // anisotropy is an extension; ignore if unsupported
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }
    return t;
}

Texture* TextureCache::load(const std::string& rel, bool srgb, bool repeat) {
    std::string key = rel + (srgb ? "#s" : "#l") + (repeat ? "r" : "c");
    auto& c = texCache();
    auto it = c.find(key);
    if (it != c.end()) return it->second.get();
    std::vector<uint8_t> bytes;
    Texture* t = nullptr;
    // the high-resolution variant the device can take, if it ships
    bool found = false;
    size_t dot = rel.rfind('.');
    if (dot != std::string::npos)
        for (int sz : {8192, 4096}) {
            if (maxSize() < sz || found) continue;
            std::string v = rel.substr(0, dot) + (sz == 8192 ? "_8k" : "_4k") + rel.substr(dot);
            found = Assets::read(v, bytes);
        }
    if (found || Assets::read(rel, bytes)) {
        int w, h, n;
        uint8_t* px = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &n, 4);
        if (px) {
            t = makeTex(w, h, px, srgb, repeat, true);
            t->hasAlpha = (n == 4);
            stbi_image_free(px);
        }
    }
    if (!t) {
        std::fprintf(stderr, "texture missing: %s\n", rel.c_str());
        uint8_t px[4] = {255, 0, 255, 255};
        t = makeTex(1, 1, px, false, true, false);
    }
    c[key].reset(t);
    return t;
}

Texture* TextureCache::fromPixels(const std::string& key, int w, int h, const uint8_t* rgba, bool srgb) {
    auto& c = texCache();
    auto it = c.find(key);
    if (it != c.end()) return it->second.get();
    Texture* t = makeTex(w, h, rgba, srgb, true, true);
    t->hasAlpha = true;
    c[key].reset(t);
    return t;
}

Texture* TextureCache::fromMemory(const std::string& key, const uint8_t* data, size_t n, bool srgb, int channel) {
    auto& c = texCache();
    auto it = c.find(key);
    if (it != c.end()) return it->second.get();
    int w, h, k;
    uint8_t* px = stbi_load_from_memory(data, int(n), &w, &h, &k, 4);
    Texture* t;
    if (px) {
        if (channel >= 0)
            for (int i = 0; i < w * h; i++) { uint8_t v = px[i * 4 + channel]; px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = v; px[i * 4 + 3] = 255; }
        t = makeTex(w, h, px, srgb, true, true);
        t->hasAlpha = (k == 4 && channel < 0);
        stbi_image_free(px);
    } else {
        uint8_t q[4] = {255, 0, 255, 255};
        t = makeTex(1, 1, q, false, true, false);
    }
    c[key].reset(t);
    return t;
}

Texture* TextureCache::solid(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    char key[32];
    std::snprintf(key, sizeof(key), "#solid%02x%02x%02x%02x", r, g, b, a);
    auto& c = texCache();
    auto it = c.find(key);
    if (it != c.end()) return it->second.get();
    uint8_t px[4] = {r, g, b, a};
    Texture* t = makeTex(1, 1, px, false, true, false);
    c[key].reset(t);
    return t;
}

// ------------------------------------------------------------------ meshes

void Mesh::updateVertices(const std::vector<Vertex>& v) {
    if (!vbo) return;
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, GLsizeiptr(v.size() * sizeof(Vertex)), v.data());
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Mesh::updateRange(const Vertex* v, size_t first, size_t count) {
    if (!vbo || !count) return;
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferSubData(GL_ARRAY_BUFFER, GLintptr(first * sizeof(Vertex)), GLsizeiptr(count * sizeof(Vertex)), v + first);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void Mesh::upload(const std::vector<Vertex>& v, const std::vector<uint32_t>& idx) {
    if (!vao) glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    if (!vbo) glGenBuffers(1, &vbo);
    if (!ibo) glGenBuffers(1, &ibo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * sizeof(Vertex)), v.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(idx.size() * 4), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, p));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, n));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, uv));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, c));
    glBindVertexArray(0);
    indexCount = uint32_t(idx.size());
    for (auto& x : v) {
        boundsMin = {std::min(boundsMin.x, x.p.x), std::min(boundsMin.y, x.p.y), std::min(boundsMin.z, x.p.z)};
        boundsMax = {std::max(boundsMax.x, x.p.x), std::max(boundsMax.y, x.p.y), std::max(boundsMax.z, x.p.z)};
    }
    if (subs.empty()) subs.push_back({0, indexCount, 0});
}

void Mesh::setSkin(const std::vector<vec4>& bones, const std::vector<vec4>& weights) {
    glBindVertexArray(vao);
    if (!skinVbo) glGenBuffers(1, &skinVbo);
    std::vector<vec4> inter(bones.size() * 2);
    for (size_t i = 0; i < bones.size(); i++) { inter[i * 2] = bones[i]; inter[i * 2 + 1] = weights[i]; }
    glBindBuffer(GL_ARRAY_BUFFER, skinVbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(inter.size() * sizeof(vec4)), inter.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(vec4) * 2, (void*)0);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(vec4) * 2, (void*)sizeof(vec4));
    glBindVertexArray(0);
}

void Mesh::setInstances(const std::vector<mat4>& m) {
    glBindVertexArray(vao);
    if (!instVbo) glGenBuffers(1, &instVbo);
    glBindBuffer(GL_ARRAY_BUFFER, instVbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(m.size() * sizeof(mat4)), m.data(), GL_STATIC_DRAW);
    for (int i = 0; i < 4; i++) {
        glEnableVertexAttribArray(GLuint(6 + i));
        glVertexAttribPointer(GLuint(6 + i), 4, GL_FLOAT, GL_FALSE, sizeof(mat4), (void*)(sizeof(float) * 4 * i));
        glVertexAttribDivisor(GLuint(6 + i), 1);
    }
    glBindVertexArray(0);
    instanceCount = int(m.size());
}

void Mesh::draw(const SubMesh& s) const {
    glBindVertexArray(vao);
    const void* off = (const void*)(uintptr_t(s.first) * 4);
    if (instanceCount > 0)
        glDrawElementsInstanced(GL_TRIANGLES, GLsizei(s.count), GL_UNSIGNED_INT, off, instanceCount);
    else
        glDrawElements(GL_TRIANGLES, GLsizei(s.count), GL_UNSIGNED_INT, off);
}

// ------------------------------------------------------------------ render targets

void RenderTarget::release() {
    if (fbo) glDeleteFramebuffers(1, &fbo);
    if (color) glDeleteTextures(1, &color);
    if (depth) glDeleteTextures(1, &depth);
    if (rbo) glDeleteRenderbuffers(1, &rbo);
    fbo = color = depth = rbo = 0;
}

void RenderTarget::create(int w_, int h_, GLenum colorFormat, bool depthTex, bool depthBuffer) {
    release();
    w = w_;
    h = h_;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    if (colorFormat) {
        glGenTextures(1, &color);
        glBindTexture(GL_TEXTURE_2D, color);
        GLenum fmt = GL_RGBA, type = GL_UNSIGNED_BYTE;
        if (colorFormat == GL_RGBA16F) type = GL_HALF_FLOAT;
        if (colorFormat == GL_R16F) { fmt = GL_RED; type = GL_HALF_FLOAT; }
        if (colorFormat == GL_R8) { fmt = GL_RED; type = GL_UNSIGNED_BYTE; }
        glTexImage2D(GL_TEXTURE_2D, 0, GLint(colorFormat), w, h, 0, fmt, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        GLenum db = GL_COLOR_ATTACHMENT0;
        glDrawBuffers(1, &db);
    } else {
        GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
    }
    if (depthTex) {
        glGenTextures(1, &depth);
        glBindTexture(GL_TEXTURE_2D, depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    } else if (depthBuffer) {
        glGenRenderbuffers(1, &rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, rbo);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rbo);
    }
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) std::fprintf(stderr, "framebuffer incomplete 0x%x (%dx%d)\n", st, w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void RenderTarget::bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
}

void Fullscreen::draw() {
    static GLuint vao = 0;
    if (!vao) glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

}  // namespace nl
