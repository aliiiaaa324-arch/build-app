#pragma once
#include "../core/gl.h"
#include "gpu.h"
#include "renderer.h"
#include "shaders.h"
#include <cstdio>

namespace nl {

// Temporal upscaling (TAAU) on any GL 3.3 GPU: the PC's upscaler, and on Linux the stand-in for MetalFX's temporal
// scaler. Jittered low-resolution frames + motion + depth accumulate into a full-resolution image: history
// reprojected by the motion, clamped to the current frame's neighbourhood (no ghosting), blended
struct TaaUpscaler : Upscaler {
    GLuint colFbo = 0, colTex = 0, motFbo = 0, motTex = 0, depTex = 0, histFbo[2] = {0, 0}, hist[2] = {0, 0};
    int w = 0, h = 0, ow = 0, oh = 0, cur = 0, calls = 0;
    Shader sh;
    static void tex(GLuint& t, int tw, int th, GLenum ifmt, GLenum fmt, GLenum type, GLenum filt) {
        if (!t) glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, ifmt, tw, th, 0, fmt, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    bool temporal() const override { return true; }
    GLuint begin(int iw, int ih, int ow_, int oh_) override {
        if (!sh.prog) {
            static const char* fs = R"GLSL(
in vec2 vUV;
out vec4 fragColor;
uniform sampler2D uCur, uHist, uMotion;
uniform vec2 uInTexel, uJitter;   // jitter in input pixels
uniform float uReset;
void main() {
    vec2 uv = vUV + uJitter * uInTexel;      // where this point landed in the jittered frame
    vec3 c = texture(uCur, uv).rgb, lo = c, hi = c;
    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {
        vec3 n = texture(uCur, uv + vec2(x, y) * uInTexel).rgb; lo = min(lo, n); hi = max(hi, n);
    }
    vec2 mv = texture(uMotion, vUV).rg;
    vec2 pu = vUV + mv;
    vec3 hcol = clamp(texture(uHist, pu).rgb, lo, hi);
    float k = (uReset > 0.5 || any(lessThan(pu, vec2(0.0))) || any(greaterThan(pu, vec2(1.0)))) ? 1.0 : 0.1;
    fragColor = vec4(mix(hcol, c, k), 1.0);
}
)GLSL";
            sh.build(shaders::kPostVS, fs, "", "taa-standin");
        }
        if (iw != w || ih != h || ow_ != ow || oh_ != oh) {
            w = iw; h = ih; ow = ow_; oh = oh_;
            tex(colTex, w, h, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
            tex(motTex, w, h, GL_RG16F, GL_RG, GL_HALF_FLOAT, GL_NEAREST);
            tex(depTex, w, h, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, GL_NEAREST);
            for (int i = 0; i < 2; i++) tex(hist[i], ow, oh, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_LINEAR);
            if (!colFbo) { glGenFramebuffers(1, &colFbo); glGenFramebuffers(1, &motFbo); glGenFramebuffers(2, histFbo); }
            glBindFramebuffer(GL_FRAMEBUFFER, colFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colTex, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, motFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, motTex, 0);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depTex, 0);
            for (int i = 0; i < 2; i++) {
                glBindFramebuffer(GL_FRAMEBUFFER, histFbo[i]);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hist[i], 0);
            }
        }
        return colFbo;
    }
    GLuint motionTarget() override { return motFbo; }
    GLuint finish(const UpscaleFrame& f) override {
        int nx = 1 - cur;
        glBindFramebuffer(GL_FRAMEBUFFER, histFbo[nx]);
        glViewport(0, 0, ow, oh);
        sh.use();
        sh.set("uCur", 0); sh.set("uHist", 1); sh.set("uMotion", 2);
        sh.set("uInTexel", vec2(1.0f / float(w), 1.0f / float(h)));
        sh.set("uJitter", vec2(f.jitterX, f.jitterY));
        sh.set("uReset", f.reset ? 1.0f : 0.0f);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, colTex);
        glActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, hist[cur]);
        glActiveTexture(GL_TEXTURE0 + 2); glBindTexture(GL_TEXTURE_2D, motTex);
        Fullscreen::draw();
        glActiveTexture(GL_TEXTURE0);
        cur = nx;
        if (calls++ == 0) std::fprintf(stderr, "test temporal upscaler in use\n");
        return hist[cur];
    }
};


}  // namespace nl
