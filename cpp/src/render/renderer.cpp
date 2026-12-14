#include <algorithm>
#include "renderer.h"
#include "shaders.h"
#include <cstdio>
#include <cmath>

namespace nl {


void Frustum::fromMatrix(const mat4& m) {
    auto row = [&](int r) { return vec4(m(r, 0), m(r, 1), m(r, 2), m(r, 3)); };
    vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
    pl[0] = r3 + r0; pl[1] = r3 - r0; pl[2] = r3 + r1; pl[3] = r3 - r1; pl[4] = r3 + r2; pl[5] = r3 - r2;
}

bool Frustum::visible(vec3 mn, vec3 mx) const {
    for (auto& p : pl) {
        // the AABB corner furthest along the plane normal
        vec3 c(p.x >= 0 ? mx.x : mn.x, p.y >= 0 ? mx.y : mn.y, p.z >= 0 ? mx.z : mn.z);
        if (p.x * c.x + p.y * c.y + p.z * c.z + p.w < 0) return false;
    }
    return true;
}

bool Renderer::init(int w, int h) {
    using namespace shaders;
    bool ok = true;
    for (int v = 0; v < 16; v++) {
        std::string def;
        if (v & 1) def += "#define SKINNED 1\n";
        if (v & 2) def += "#define INSTANCED 1\n";
        if (v & 4) def += "#define ALPHA_TEST 1\n";
        if (v & 8) def += "#define WIND 1\n";
        ok &= mainVariants[v].build(kMainVS, std::string(kCommonFS) + kMainFS, def, "main");
        ok &= depthVariants[v].build(kMainVS, kDepthFS, def, "depth");
    }
    ok &= sky.build(kSkyVS, std::string(kCommonFS) + kSkyFS, "", "sky");
    ok &= bright.build(kPostVS, kBrightFS, "", "bright");
    ok &= blur.build(kPostVS, kBlurFS, "", "blur");
    ok &= tone.build(kPostVS, kToneFS, "", "tone");
    ok &= fxaa.build(kPostVS, kFxaaFS, "", "fxaa");
    ok &= copyS.build(kPostVS, kCopyFS, "", "copy");
    ok &= motionS.build(kPostVS, kMotionFS, "", "motion");
    ok &= sharpenS.build(kPostVS, kSharpenFS, "", "sharpen");
    for (int v = 0; v < 4; v++) {
        std::string def = "#define MOTION 1\n";
        if (v & 1) def += "#define SKINNED 1\n";
        if (v & 2) def += "#define ALPHA_TEST 1\n";
        ok &= motionObj[v].build(kMainVS, kMotionObjFS, def, "motionobj");
    }
    ok &= ssao.build(kPostVS, kSsaoFS, "", "ssao");
    ok &= aoBlur.build(kPostVS, kAoBlurFS, "", "aoBlur");
    ok &= ssrS.build(kPostVS, std::string(kCommonFS) + "layout(location = 0) out vec4 fragColor;\n" + kSsrFS, "", "ssr");
    ok &= shaftS.build(kPostVS, kShaftsFS, "", "shafts");
    shadowRes = graphicsQuality().shadowRes;
    shadow.create(shadowRes * 3, shadowRes, 0, true, false);
    ok &= rainS.build(kRainVS, kRainFS, "", "rain");
    {
        // rain streaks: one quad per drop, random seed in the position, corner / side / rank in the normal
        Rng r(99);
        std::vector<Vertex> v;
        std::vector<uint32_t> idx;
        const int N = 9000;
        for (int i = 0; i < N; i++) {
            vec3 seed(r.uniform(), r.uniform(), r.uniform());
            float rank = r.uniform();
            uint32_t b = uint32_t(v.size());
            for (int c = 0; c < 4; c++) {
                Vertex q;
                q.p = seed;
                q.n = vec3(float(c >> 1), (c & 1) ? 1.0f : -1.0f, rank);
                v.push_back(q);
            }
            idx.insert(idx.end(), {b, b + 1, b + 3, b, b + 3, b + 2});
        }
        rainMesh.upload(v, idx);
    }
    if (platformUpscaler()) scale = 0.7f;   // MetalFX output at full native resolution: start the scene below it
    resize(w, h);
    return ok;
}

void Renderer::resize(int w, int h) {
    OW = w; OH = h;
    allocate(std::max(16, int(float(w) * scale + 0.5f)), std::max(16, int(float(h) * scale + 0.5f)));
}

void Renderer::setRenderScale(float s) {
    s = std::round(clampf(s, 0.5f, std::max(1.0f, graphicsQuality().maxScale)) * 20.0f) / 20.0f;   // 5 % steps: targets are only rebuilt on a real change
    if (s == scale) return;
    scale = s;
    if (OW > 0) resize(OW, OH);
}

void Renderer::allocate(int w, int h) {
    if (w == W && h == H) return;
    W = w;
    H = h;
    hdr.create(w, h, GL_RGBA16F, true, false);
    // the scene depth is read back by SSAO as a plain texture: no comparison, point sampling (GLES3 float depth)
    glBindTexture(GL_TEXTURE_2D, hdr.depth);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    // MRT: surface info for screen-space reflections
    if (infoTex) glDeleteTextures(1, &infoTex);
    glGenTextures(1, &infoTex);
    glBindTexture(GL_TEXTURE_2D, infoTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, hdr.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + 1, GL_TEXTURE_2D, infoTex, 0);
    {
        GLenum bufs[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1};
        glDrawBuffers(2, bufs);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    lit.create(w, h, GL_RGBA16F, false, false);
    shaftRT.create(w / 2, h / 2, GL_RGBA16F, false, false);
    ao1.create(w / 2, h / 2, GL_R8, false, false);
    ao2.create(w / 2, h / 2, GL_R8, false, false);
    half1.create(w / 2, h / 2, GL_RGBA16F, false, false);
    half2.create(w / 2, h / 2, GL_RGBA16F, false, false);
    quarter1.create(w / 4, h / 4, GL_RGBA16F, false, false);
    quarter2.create(w / 4, h / 4, GL_RGBA16F, false, false);
    ldr.create(w, h, GL_RGBA8, false, false);
    aaRT.create(w, h, GL_RGBA8, false, false);
}

void Renderer::begin() { items.clear(); }

Shader& Renderer::variant(Shader* set, const DrawItem& d) {
    int v = (d.skinned ? 1 : 0) | (d.mesh->instanceCount > 0 ? 2 : 0) | (d.mat->alphaTest ? 4 : 0) | (d.mat->wind.x > 0 ? 8 : 0);
    return set[v];
}

void Renderer::buildShadowMatrices(const Camera& cam, const Environment& env) {
    vec3 fwd = normalize(cam.target - cam.pos);
    vec3 l = env.sunDir;
    vec3 up = std::fabs(l.y) > 0.95f ? vec3(1, 0, 0) : vec3(0, 1, 0);
    float start = 0.0f;
    for (int c = 0; c < 3; c++) {
        float end = cascadeEnds[c];
        // bounding sphere of the frustum slice, centred along the view direction
        float mid = (start + end) * 0.5f;
        float halfW = std::tan(cam.fov * 0.5f) * end * 1.8f;
        float radius = std::sqrt((end - mid) * (end - mid) + halfW * halfW);
        radius = std::ceil(radius);
        vec3 centre = cam.pos + fwd * mid;
        mat4 lv = mat4::lookAt(centre + l * 400.0f, centre, up);
        // snap the centre to texels so shadows don't shimmer while moving
        float texel = 2.0f * radius / float(shadowRes);
        vec3 lc = lv.point(centre);
        float sx = std::floor(lc.x / texel) * texel - lc.x;
        float sy = std::floor(lc.y / texel) * texel - lc.y;
        mat4 lp = mat4::ortho(-radius + sx, radius + sx, -radius + sy, radius + sy, 1.0f, 900.0f);
        shadowMats[c] = lp * lv;
        start = end;
    }
}

void Renderer::bindMaterial(Shader& s, const Material& m) {
    (m.albedo ? m.albedo : TextureCache::white())->bind(0);
    (m.normal ? m.normal : TextureCache::flatNormal())->bind(1);
    (m.rough ? m.rough : TextureCache::white())->bind(2);
    (m.emissive ? m.emissive : TextureCache::solid(0, 0, 0))->bind(3);
    (m.metalMap ? m.metalMap : TextureCache::white())->bind(6);
    (m.detail ? m.detail : TextureCache::flatNormal())->bind(7);
    s.set("uDetailScale", m.detail ? m.detailScale : 0.0f);
    (m.wrinkle ? m.wrinkle : TextureCache::flatNormal())->bind(8);
    s.set("uWrinkleW", m.wrinkle ? m.wrinkleW : vec3(0, 0, 0));
    s.set("uTint", m.tint);
    s.set("uTintB", m.tintB);
    s.set("uPaint", m.paint);
    s.set("uPatch", m.patch);
    s.set("uRoad", m.roadDetail ? 1 : 0);
    s.set("uOpacity", m.opacity);
    s.set("uRoughness", m.roughness);
    s.set("uMetallic", m.metallic);
    s.set("uSpecular", m.specular);
    s.set("uNormalScale", m.normalScale);
    s.set("uUVScale", m.uvScale);
    s.set("uUVMode", m.uvMode);
    s.set("uShading", int(m.shading));
    s.set("uEmission", m.emission);
    s.set("uWind", m.wind);
}

void Renderer::setCommon(Shader& s, const Camera& cam, const Environment& env, float time, const mat4& vp) {
    s.set("uViewProj", vp);
    s.set("uCamPos", cam.pos);
    s.set("uSunDir", env.sunDir);
    s.set("uSunColor", env.sunColor);
    s.set("uAmbient", env.ambient);
    float lod = env.sky ? std::floor(std::log2(float(std::max(env.sky->w, env.sky->h)))) : 0.0f;
    s.set("uSkyLod", lod);
    s.set("uFogColor", env.fogColor);
    s.set("uFogDensity", env.fogDensity);
    s.set("uTime", time);
    s.setMats("uShadowMats", shadowMats, 3);
    s.set("uCascadeEnds", vec3(cascadeEnds[0], cascadeEnds[1], cascadeEnds[2]));
    s.set("uAlbedo", 0);
    s.set("uNormalMap", 1);
    s.set("uRoughMap", 2);
    s.set("uEmissive", 3);
    s.set("uShadow", 4);
    s.set("uSky", 5);
    s.set("uMetalMap", 6);
    s.set("uDetail", 7);
    s.set("uWrinkle", 8);
    s.set("uWetness", env.wetness);
    s.set("uPuddles", env.puddles);
    s.set("uRain", env.rain);
    s.set("uWindScale", env.windScale);
    s.set("uLightCount", lightCount);
    if (lightCount) {
        s.setVec4s("uLightPos", lightPos, lightCount);
        s.setVec4s("uLightCol", lightCol, lightCount);
        s.setVec4s("uLightDir", lightDir, lightCount);
    }
}

void Renderer::selectLights(const Camera& cam, const Environment& env, const Frustum& fr) {
    lightCount = 0;
    if (!env.lights || env.lightScale <= 0.001f) return;
    // nearest visible lights (by distance to the camera, lights whose sphere touches the frustum). Car beams
    // and street lamps share the slots: at most half go to beams (a queue of cars would otherwise take them all
    // and leave the street unlit), the rest to the nearest lamps, any spare back to beams
    std::pair<float, int> best[MAX_LIGHTS];
    int n = 0;
    const auto& L = *env.lights;
    std::vector<std::pair<float, int>> beams, lamps;
    for (int i = 0; i < int(L.size()); i++) {
        const PointLight& l = L[size_t(i)];
        vec3 d = l.pos - cam.pos;
        float d2 = dot(d, d);
        if (d2 > 160.0f * 160.0f) continue;
        vec3 r(l.radius);
        if (!fr.visible(l.pos - r, l.pos + r)) continue;
        (l.spot > 0.0f ? beams : lamps).push_back({d2, i});
    }
    std::sort(beams.begin(), beams.end());
    std::sort(lamps.begin(), lamps.end());
    size_t nb = std::min(beams.size(), size_t(MAX_LIGHTS / 2));
    size_t nl = std::min(lamps.size(), size_t(MAX_LIGHTS) - nb);
    nb = std::min(beams.size(), size_t(MAX_LIGHTS) - nl);
    for (size_t k = 0; k < nb; k++) best[n++] = beams[k];
    for (size_t k = 0; k < nl; k++) best[n++] = lamps[k];
    for (int k = 0; k < n; k++) {
        const PointLight& l = L[size_t(best[k].second)];
        lightPos[k] = vec4(l.pos.x, l.pos.y, l.pos.z, l.radius);
        lightCol[k] = vec4(l.color.x * env.lightScale, l.color.y * env.lightScale, l.color.z * env.lightScale, l.downward);
        lightDir[k] = vec4(l.dir.x, l.dir.y, l.dir.z, l.spot);
    }
    lightCount = n;
}

void Renderer::render(const Camera& cam, const Environment& env, float time, GLuint outFbo) {
    // a quality change from the settings applies at once: the shadow map follows the preset
    if (shadowRes != graphicsQuality().shadowRes) {
        shadowRes = graphicsQuality().shadowRes;
        shadow.create(shadowRes * 3, shadowRes, 0, true, false);
    }
    float aspect = float(W) / float(H);
    mat4 proj = mat4::perspective(cam.fov, aspect, cam.nearZ, cam.farZ);
    mat4 view = cam.view();
    const mat4 vpNoJitter = proj * view;
    // temporal upscaling: each frame samples a different sub-pixel position (Halton 2,3 over 8 frames)
    Upscaler* up = upscaler ? upscaler : platformUpscaler();
    const bool scaled = W < OW || H < OH;
    const bool temporalUp = up && scaled && up->temporal();
    vec2 jitter(0.0f, 0.0f);
    if (temporalUp) {
        auto halton = [](uint32_t i, uint32_t b) { float f = 1.0f, r = 0.0f; while (i > 0) { f /= float(b); r += f * float(i % b); i /= b; } return r; };
        uint32_t k = (jitterFrame++ % 8u) + 1u;
        jitter = vec2(halton(k, 2) - 0.5f, halton(k, 3) - 0.5f);
        proj = mat4::translate(vec3(2.0f * jitter.x / float(W), 2.0f * jitter.y / float(H), 0.0f)) * proj;
    }
    mat4 vp = proj * view;
    buildShadowMatrices(cam, env);

    // ---- shadow cascades
    shadow.bind();
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.0f);
    for (int c = 0; c < 3; c++) {
        glViewport(c * shadowRes, 0, shadowRes, shadowRes);
        Frustum sf;
        sf.fromMatrix(shadowMats[c]);
        for (auto& d : items) {
            if (!d.mat->castShadow || d.mat->hidden) continue;
            if (d.hasBounds && !sf.visible(d.bmin, d.bmax)) continue;
            if (d.mat->twoSided || d.mat->alphaTest) glDisable(GL_CULL_FACE); else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
            Shader& s = variant(depthVariants, d);
            s.use();
            s.set("uViewProj", shadowMats[c]);
            s.set("uModel", d.model);
            s.set("uTime", time);
            s.set("uWind", d.mat->wind);
            s.set("uWindScale", env.windScale);
            s.set("uUVMode", d.mat->uvMode);
            s.set("uUVScale", d.mat->uvScale);
            s.set("uAlbedo", 0);
            if (d.bones) s.setMats("uBones", d.bones, d.boneCount);
            (d.mat->albedo ? d.mat->albedo : TextureCache::white())->bind(0);
            d.mesh->draw(d.sub);
        }
    }
    glDisable(GL_POLYGON_OFFSET_FILL);

    // ---- main HDR pass
    hdr.bind();
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glActiveTexture(GL_TEXTURE0 + 4);
    glBindTexture(GL_TEXTURE_2D, shadow.depth);
    if (env.sky) env.sky->bind(5);
    glFrontFace(GL_CCW);
    Frustum fr;
    fr.fromMatrix(vp);
    selectLights(cam, env, fr);
    drawnLast = culledLast = 0;
    std::vector<const DrawItem*> glassItems, fringeItems;
    for (auto& d : items) {
        if (d.mat->hidden) continue;
        if (d.hasBounds && !fr.visible(d.bmin, d.bmax)) { culledLast++; continue; }
        if (d.mat->opacity < 0.999f) { glassItems.push_back(&d); continue; }
        if (d.mat->alphaTest && d.mat->softEdge) fringeItems.push_back(&d);
        drawnLast++;
        if (d.mat->twoSided || d.mat->alphaTest) glDisable(GL_CULL_FACE); else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
        Shader& s = variant(mainVariants, d);
        s.use();
        setCommon(s, cam, env, time, vp);
        s.set("uModel", d.model);
        if (d.bones) s.setMats("uBones", d.bones, d.boneCount);
        bindMaterial(s, *d.mat);
        if (d.mat->depthBias > 0.0f) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(d.mat->depthBias, d.mat->depthBias * 4.0f); }
        d.mesh->draw(d.sub);
        if (d.mat->depthBias > 0.0f) glDisable(GL_POLYGON_OFFSET_FILL);
    }
    // sky behind everything
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    sky.use();
    setCommon(sky, cam, env, time, vp);
    sky.set("uInvViewProj", vp.inverse());
    sky.set("uSkyIntensity", env.skyIntensity);
    sky.set("uNight", clampf(env.lightScale, 0.0f, 1.0f));
    Fullscreen::draw();
    glDepthMask(GL_TRUE);
    // ---- transparent glass, back to front, blended over the scene (colour only: the SSR surface info and the
    // depth stay those of what is behind, so reflections and fog of the interior remain right)
    if (!glassItems.empty() || !fringeItems.empty()) {
        std::sort(glassItems.begin(), glassItems.end(), [&](const DrawItem* a, const DrawItem* b) {
            vec3 pa(a->model.m[12], a->model.m[13], a->model.m[14]), pb(b->model.m[12], b->model.m[13], b->model.m[14]);
            return length(pa - cam.pos) > length(pb - cam.pos);
        });
        GLenum one[2] = {GL_COLOR_ATTACHMENT0, GL_NONE};
        glDrawBuffers(2, one);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        // soft hair tips first: the semi-transparent fringe the alpha test cut away, blended over what is behind
        for (const DrawItem* d : fringeItems) {
            Shader& s = variant(mainVariants, *d);
            s.use();
            setCommon(s, cam, env, time, vp);
            s.set("uFringe", 1);
            s.set("uModel", d->model);
            if (d->bones) s.setMats("uBones", d->bones, d->boneCount);
            bindMaterial(s, *d->mat);
            d->mesh->draw(d->sub);
            s.set("uFringe", 0);
        }
        for (const DrawItem* d : glassItems) {
            Shader& s = variant(mainVariants, *d);
            s.use();
            setCommon(s, cam, env, time, vp);
            s.set("uModel", d->model);
            if (d->bones) s.setMats("uBones", d->bones, d->boneCount);
            bindMaterial(s, *d->mat);
            d->mesh->draw(d->sub);
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        GLenum two[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1};
        glDrawBuffers(2, two);
    }
    if (env.rain > 0.001f) drawRain(cam, env, time, vp);
    glDisable(GL_DEPTH_TEST);

    // ---- SSAO (half resolution) + 4x4 blur
    if (env.aoStrength > 0.0f && graphicsQuality().ssao) {
        ao1.bind();
        ssao.use();
        ssao.set("uDepth", 0);
        ssao.set("uProj", proj);
        ssao.set("uInvProj", proj.inverse());
        ssao.set("uTexel", vec2(1.0f / W, 1.0f / H));
        ssao.set("uRadius", env.aoRadius);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, hdr.depth);
        Fullscreen::draw();
        ao2.bind();
        aoBlur.use();
        aoBlur.set("uSrc", 0);
        aoBlur.set("uTexel", vec2(1.0f / ao1.w, 1.0f / ao1.h));
        glBindTexture(GL_TEXTURE_2D, ao1.color);
        Fullscreen::draw();
    }

    // ---- screen-space reflections (hdr -> lit)
    GLuint sceneTex = hdr.color;
    if (env.ssr && graphicsQuality().ssr && !getenv("NL_NOSSR")) {
        lit.bind();
        ssrS.use();
        setCommon(ssrS, cam, env, time, vp);
        ssrS.set("uSrc", 0);
        ssrS.set("uDepth", 1);
        ssrS.set("uInfo", 2);
        ssrS.set("uSky", 5);
        ssrS.set("uVP", vp);
        ssrS.set("uInvVP", vp.inverse());
        ssrS.set("uNearFar", vec2(cam.nearZ, cam.farZ));
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, hdr.color);
        glActiveTexture(GL_TEXTURE0 + 1); glBindTexture(GL_TEXTURE_2D, hdr.depth);
        glActiveTexture(GL_TEXTURE0 + 2); glBindTexture(GL_TEXTURE_2D, infoTex);
        if (env.sky) env.sky->bind(5);
        Fullscreen::draw();
        sceneTex = lit.color;
    }
    // ---- sun shafts (half resolution)
    vec3 shaftColor(0.0f);
    {
        vec4 sp = vp * vec4(cam.pos + env.sunDir * 1000.0f, 1.0f);
        float vis = 0.0f;
        vec2 suv(0.5f, 0.5f);
        if (sp.w > 0.0f && env.shafts > 0.0f && graphicsQuality().shafts) {
            suv = vec2(sp.x / sp.w * 0.5f + 0.5f, sp.y / sp.w * 0.5f + 0.5f);
            float off = std::max(std::max(-suv.x, suv.x - 1.0f), std::max(-suv.y, suv.y - 1.0f));
            vis = std::max(0.0f, 1.0f - std::max(off, 0.0f) / 0.6f) * std::min(1.0f, env.sunDir.y * 6.0f + 0.2f);
        }
        shaftRT.bind();
        shaftS.use();
        shaftS.set("uDepth", 0);
        shaftS.set("uSunUV", suv);
        shaftS.set("uSunVisible", vis);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, hdr.depth);
        Fullscreen::draw();
        shaftColor = env.sunColor * env.shafts;
    }

    // ---- bloom
    half1.bind();
    bright.use();
    bright.set("uSrc", 0);
    bright.set("uTexel", vec2(1.0f / W, 1.0f / H));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex);
    Fullscreen::draw();
    auto blurPass = [&](RenderTarget& src, RenderTarget& dst, vec2 dir) {
        dst.bind();
        blur.use();
        blur.set("uSrc", 0);
        blur.set("uDir", dir);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, src.color);
        Fullscreen::draw();
    };
    blurPass(half1, quarter1, vec2(1.0f / half1.w, 0));
    blurPass(quarter1, quarter2, vec2(0, 1.0f / quarter1.h));
    blurPass(quarter2, quarter1, vec2(2.0f / quarter1.w, 0));
    blurPass(quarter1, quarter2, vec2(0, 2.0f / quarter1.h));

    // ---- tonemap + grading into LDR (luma in alpha for FXAA)
    ldr.bind();
    tone.use();
    tone.set("uHdr", 0);
    tone.set("uBloom", 1);
    tone.set("uAO", 2);
    tone.set("uAOStrength", getenv("NL_NOAO") || !graphicsQuality().ssao ? 0.0f : env.aoStrength);
    tone.set("uShafts", 3);
    tone.set("uShaftColor", shaftColor);
    glActiveTexture(GL_TEXTURE0 + 3);
    glBindTexture(GL_TEXTURE_2D, shaftRT.color);
    glActiveTexture(GL_TEXTURE0 + 2);
    glBindTexture(GL_TEXTURE_2D, env.aoStrength > 0.0f && graphicsQuality().ssao ? ao2.color : TextureCache::white()->id);
    tone.set("uExposure", env.exposure);
    tone.set("uTime", time);
    tone.set("uGrain", temporalUp ? 0.0f : 1.0f);
    tone.set("uLift", env.lift);
    tone.set("uGain", env.gain);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex);
    glActiveTexture(GL_TEXTURE0 + 1);
    glBindTexture(GL_TEXTURE_2D, quarter2.color);
    Fullscreen::draw();

    // ---- FXAA to the output; below screen size a hardware upscaler (MetalFX) takes the anti-aliased frame to
    // the screen's resolution with edge-aware reconstruction instead of a plain bilinear stretch
    auto fxaaTo = [&](GLuint fb, int vw, int vh) {
        glBindFramebuffer(GL_FRAMEBUFFER, fb);
        glViewport(0, 0, vw, vh);
        fxaa.use();
        fxaa.set("uSrc", 0);
        fxaa.set("uTexel", vec2(1.0f / W, 1.0f / H));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, ldr.color);
        Fullscreen::draw();
    };
    GLuint upTex = 0;
    if (temporalUp) {
        GLuint cf = up->begin(W, H, OW, OH);
        GLuint mf = cf ? up->motionTarget() : 0;
        if (cf && mf) {
            // previous placement of each moving object's parts (matched by owner and order of submission)
            std::unordered_map<const void*, std::vector<mat4>> cur;
            for (auto& d : items) {
                if (!d.owner) continue;
                auto& list = cur[d.owner];
                auto it = prevModels.find(d.owner);
                d.prevModel = (it != prevModels.end() && list.size() < it->second.size()) ? it->second[list.size()] : d.model;
                list.push_back(d.model);
            }
            prevModels.swap(cur);
            Frustum motionFr;
            motionFr.fromMatrix(vp);
            // motion + depth for the scaler
            glBindFramebuffer(GL_FRAMEBUFFER, mf);
            glViewport(0, 0, W, H);
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_ALWAYS);
            glDepthMask(GL_TRUE);
            motionS.use();
            motionS.set("uDepth", 0);
            motionS.set("uInvViewProj", vp.inverse());
            motionS.set("uCurViewProj", vpNoJitter);
            motionS.set("uPrevViewProj", havePrev ? prevVP : vpNoJitter);
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, hdr.depth);
            Fullscreen::draw();
            // moving objects over the camera-only field: their own previous placement, where they won the depth test
            glDepthFunc(GL_LEQUAL);
            glDepthMask(GL_FALSE);
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(-1.0f, -4.0f);
            glDisable(GL_CULL_FACE);
            for (auto& d : items) {
                if (!d.owner || d.mat->hidden || d.mat->opacity < 0.999f || d.mesh->instanceCount > 0) continue;
                if (d.hasBounds && !motionFr.visible(d.bmin, d.bmax)) continue;
                Shader& s = motionObj[(d.skinned ? 1 : 0) | (d.mat->alphaTest ? 2 : 0)];
                s.use();
                s.set("uViewProj", vp);
                s.set("uCurNoJitter", vpNoJitter);
                s.set("uPrevViewProj", havePrev ? prevVP : vpNoJitter);
                s.set("uModel", d.model);
                s.set("uPrevModel", d.prevModel);
                s.set("uUVMode", d.mat->uvMode);
                s.set("uUVScale", d.mat->uvScale);
                s.set("uAlbedo", 0);
                if (d.bones) s.setMats("uBones", d.bones, d.boneCount);
                (d.mat->albedo ? d.mat->albedo : TextureCache::white())->bind(0);
                d.mesh->draw(d.sub);
            }
            glDisable(GL_POLYGON_OFFSET_FILL);
            glDepthMask(GL_TRUE);
            glDisable(GL_DEPTH_TEST);
            // the colour as rendered (no FXAA: the temporal scaler anti-aliases from the jittered frames)
            glBindFramebuffer(GL_FRAMEBUFFER, cf);
            glViewport(0, 0, W, H);
            copyS.use();
            copyS.set("uSrc", 0);
            glBindTexture(GL_TEXTURE_2D, ldr.color);
            Fullscreen::draw();
            UpscaleFrame f;
            f.w = W; f.h = H; f.ow = OW; f.oh = OH;
            f.jitterX = jitter.x; f.jitterY = jitter.y;
            f.reset = !havePrev || W != prevW || H != prevH || length(cam.pos - prevCamPos) > 6.0f;
            upTex = up->finish(f);
        }
    } else if (up && scaled) {
        if (GLuint upFbo = up->begin(W, H, OW, OH)) {
            fxaaTo(upFbo, W, H);
            UpscaleFrame f;
            f.w = W; f.h = H; f.ow = OW; f.oh = OH;
            upTex = up->finish(f);
        }
    }
    prevVP = vpNoJitter; prevCamPos = cam.pos; prevW = W; prevH = H; havePrev = true;
    // final pass to the screen: sharpen (the anti-aliasing and any upscale soften the frame); a scene rendered below
    // the screen's resolution without a hardware scaler is stretched here and gets the strongest sharpening
    auto sharpenTo = [&](GLuint src, int sw, int sh, float amount) {
        glBindFramebuffer(GL_FRAMEBUFFER, outFbo);
        glViewport(0, 0, OW, OH);
        sharpenS.use();
        sharpenS.set("uSrc", 0);
        sharpenS.set("uTexel", vec2(1.0f / sw, 1.0f / sh));
        sharpenS.set("uSharp", std::min(1.0f, amount * graphicsQuality().sharpen));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, src);
        Fullscreen::draw();
    };
    if (upTex) {
        sharpenTo(upTex, OW, OH, temporalUp ? 0.7f : 0.45f);
    } else {
        fxaaTo(aaRT.fbo, W, H);
        sharpenTo(aaRT.color, W, H, scaled ? 1.0f : 0.6f);
    }
    glEnable(GL_DEPTH_TEST);
}

void Renderer::drawRain(const Camera& cam, const Environment& env, float time, const mat4& vp) {
    // only the colour attachment: rain must not touch the SSR surface info
    GLenum one[2] = {GL_COLOR_ATTACHMENT0, GL_NONE};
    glDrawBuffers(2, one);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    rainS.use();
    rainS.set("uViewProj", vp);
    rainS.set("uCamPos", cam.pos);
    rainS.set("uTime", time);
    rainS.set("uRain", env.rain);
    vec3 fall = vec3(env.windDir.x, 0.0f, env.windDir.z) * (2.5f * env.windScale) + vec3(0.0f, -9.0f, 0.0f);
    rainS.set("uFall", fall);
    float lum = 0.35f * env.ambient * env.skyIntensity;
    rainS.set("uRainColor", env.fogColor * lum + vec3(0.04f) + vec3(0.12f) * env.lightScale);
    rainMesh.draw(rainMesh.subs[0]);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    GLenum two[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1};
    glDrawBuffers(2, two);
}

}  // namespace nl
