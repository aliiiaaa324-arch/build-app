// Forward HDR renderer: cascaded sun shadows, sky image-based lighting, fog, bloom, ACES, FXAA.
#pragma once
#include "gpu.h"
#include <unordered_map>
#include <vector>

namespace nl {

enum class Shading { Standard = 0, Skin = 1, Foliage = 2, Water = 3, Hair = 4, Eye = 5, Cloth = 6, CarPaint = 7, Facade = 8, Particle = 9 };

struct Material {
    Texture* albedo = nullptr;
    Texture* normal = nullptr;
    Texture* rough = nullptr;
    Texture* emissive = nullptr;
    Texture* metalMap = nullptr;      // multiplies `metallic`
    Texture* detail = nullptr;        // tiling detail normal map (skin micro pores) layered over `normal`
    float detailScale = 0.0f;         // detail uv repeat (0 = off)
    Texture* wrinkle = nullptr;       // expression wrinkle map: RG normal xy, B forehead mask, A glabella mask (rest: eyes)
    vec3 wrinkleW{0, 0, 0};           // forehead, glabella, eye-region wrinkle weights (from the face's expressions)
    vec3 tint{1, 1, 1};
    vec3 tintB{1, 1, 1};
    vec4 paint{1, 1, 1, -1};      // car paint: rgb colour, a metallic (a < 0: no repaint)          // second tint for ground variation (uvMode 1)
    float patch = 0.5f;           // ground: patchiness; facades: glass reflectivity; cars (shading 7): clear coat 0..1
    float opacity = 1.0f;         // < 1: transparent (glass), drawn after the opaque scene with blending
    float roughness = 1.0f;       // multiplier on the roughness map
    float metallic = 0.0f;
    float specular = 0.5f;
    float normalScale = 1.0f;
    float emission = 0.0f;
    vec2 uvScale{1, 1};
    int uvMode = 0;               // 0 mesh uv, 1 world xz, 2 procedural grass blade, 3 hair cards, 4 cylindrical (garments over an atlas-mapped body)
    Shading shading = Shading::Standard;
    bool alphaTest = false;
    bool softEdge = false;        // alpha-tested: also draw its semi-transparent edge blended (hair tips)
    bool twoSided = false;
    bool castShadow = true;
    bool hidden = false;
    float depthBias = 0.0f;       // > 0: pushed behind coplanar layers in depth (water under beaches: no z-fighting far away)
    bool roadDetail = false;      // asphalt carriageway: lane wear, patches, cracks, gutters, manholes (band uv)
    vec2 wind{0, 0};              // strength, height where sway starts
};

struct DrawItem {
    const Mesh* mesh = nullptr;
    SubMesh sub;
    Material* mat = nullptr;
    mat4 model;
    const mat4* bones = nullptr;  // skinning matrices (up to 32) or null
    int boneCount = 0;
    bool skinned = false;
    const void* owner = nullptr;  // moving object (car, person): its parts get their own motion vectors
    mat4 prevModel;               // filled by the renderer from the owner's last frame
    bool hasBounds = false;       // world-space AABB for frustum culling
    vec3 bmin, bmax;
};

/// View frustum as 6 planes (ax + by + cz + d >= 0 inside).
struct Frustum {
    vec4 pl[6];
    void fromMatrix(const mat4& vp);
    bool visible(vec3 mn, vec3 mx) const;
};

struct Camera {
    vec3 pos{0, 2, 5};
    vec3 target{0, 1, 0};
    float fov = 1.0f;
    float nearZ = 0.2f, farZ = 3000.0f;
    mat4 view() const { return mat4::lookAt(pos, target, {0, 1, 0}); }
};

/// Local light (street lamp, window, neon): downward-facing cone, smooth range falloff.
struct PointLight {
    vec3 pos;
    float radius = 18.0f;
    vec3 color{1, 0.75f, 0.45f};   // linear radiance at 1 m
    float downward = 1.0f;         // 1 = lamp head shining down, 0 = omni
    vec3 dir{0, -1, 0};            // spot lights (car headlights): beam direction
    float spot = 0.0f;             // > 0: cosine of the beam's half angle (0 = no beam)
};

struct Environment {
    vec3 sunDir = normalize(vec3(-0.5f, 0.42f, -0.35f));   // towards the sun
    vec3 sunColor{3.2f, 2.85f, 2.4f};
    float ambient = 1.0f;
    float skyIntensity = 1.0f;
    vec3 fogColor{0.75f, 0.72f, 0.68f};
    float fogDensity = 0.0012f;
    float exposure = 1.0f;
    vec3 lift{0.012f, 0.02f, 0.03f};
    vec3 gain{1.03f, 1.0f, 0.95f};
    float aoStrength = 0.85f;     // screen-space ambient occlusion (0 = off)
    float aoRadius = 0.55f;       // metres
    // weather (driven by world/weather): 0..1 each
    float wetness = 0.0f;         // surfaces darken and turn glossy; puddles form on the ground
    float puddles = 0.0f;
    float rain = 0.0f;            // falling rain density (streaks + puddle ripples)
    float windScale = 1.0f;       // multiplies vegetation sway
    vec3 windDir{1.0f, 0.0f, 0.35f};
    bool ssr = true;              // screen-space reflections on smooth / wet surfaces and water
    float shafts = 0.35f;         // screen-space sun shafts strength (0 = off)
    Texture* sky = nullptr;
    const std::vector<PointLight>* lights = nullptr;   // local lights (nearest MAX_LIGHTS to the camera are used)
    float lightScale = 0.0f;                           // 0 by day .. 1 at night
};

/// graphics settings (PC menus / settings.ini; phones use the defaults). Presets 0 Low .. 4 Max; any field can be
/// overridden after a preset is applied (custom)
struct GraphicsQuality {
    int preset = 2;
    int shadowRes = 2048;     // per cascade (3 cascades)
    bool ssao = true, ssr = true, shafts = true, bloom = true;
    float maxScale = 1.0f;    // > 1 renders above the screen's resolution and scales down (supersampling)
    float sharpen = 1.0f;     // final sharpening amount multiplier
    int upscaler = 0;         // PC: 0 off (native / FXAA), 1 temporal upscaling (TAAU), 2 DLSS when available
    /// names of the presets for menus (English, Arabic)
    static const char* name(int p, bool ar) {
        static const char* en[5] = {"Low", "Medium", "High", "Ultra", "Max"};
        static const char* a[5] = {"منخفضة", "متوسطة", "عالية", "فائقة", "قصوى"};
        p = p < 0 ? 0 : p > 4 ? 4 : p;
        return ar ? a[p] : en[p];
    }
    /// the lowest scene resolution the frame-time governor may drop to
    float minScale() const { return preset <= 0 ? 0.6f : preset == 1 ? 0.67f : 0.75f; }
    void applyPreset(int p) {
        preset = p;
        static const int shadow[5] = {1024, 1536, 2048, 4096, 4096};
        shadowRes = shadow[p < 0 ? 0 : p > 4 ? 4 : p];
        ssao = p >= 1; ssr = p >= 2; shafts = p >= 2; bloom = p >= 1;
        maxScale = p >= 4 ? 1.5f : 1.0f;
    }
};
inline GraphicsQuality& graphicsQuality() { static GraphicsQuality q; return q; }

/// one frame handed to the upscaler: sizes, the sub-pixel jitter the scene was rendered with (pixels, GL
/// convention: +x right, +y up) and whether history must be dropped (camera cut, size change)
struct UpscaleFrame {
    int w = 0, h = 0, ow = 0, oh = 0;
    float jitterX = 0, jitterY = 0;
    bool reset = true;
};

/// Hardware upscaler for the last step (MetalFX on iPhone). Spatial: the anti-aliased frame at the scene size is
/// drawn into its input and its output (at screen size) is shown instead of a bilinear stretch. Temporal: the scene
/// renders with a sub-pixel jitter, the un-anti-aliased frame plus depth and per-pixel motion go in, and the scaler
/// accumulates frames into a full-resolution, anti-aliased image
struct Upscaler {
    virtual ~Upscaler() = default;
    virtual bool temporal() const { return false; }
    /// framebuffer to draw the w x h colour frame into for an ow x oh output; 0 when the upscaler cannot run
    virtual GLuint begin(int w, int h, int ow, int oh) = 0;
    /// temporal only (valid after begin): framebuffer with the motion target (RG16F, previous minus current
    /// position in uv units) as colour and the scene depth (32F) as depth attachment
    virtual GLuint motionTarget() { return 0; }
    /// upscale what was drawn; returns the ow x oh result as a GL texture (0 on failure)
    virtual GLuint finish(const UpscaleFrame& f) = 0;
};

/// the platform's upscaler (installed before the game starts; null = bilinear stretch)
inline Upscaler*& platformUpscaler() { static Upscaler* u = nullptr; return u; }

class Renderer {
public:
    Upscaler* upscaler = nullptr;    // set by the platform when one is available
    bool init(int w, int h);
    void resize(int w, int h);
    void begin();
    void submit(const DrawItem& d) { items.push_back(d); if (!d.owner) items.back().owner = curOwner; }
    /// everything submitted until the next call belongs to this moving object (null: static scenery)
    void setOwner(const void* o) { curOwner = o; }
    const void* curOwner = nullptr;
    /// render everything submitted to the default framebuffer (or `outFbo`)
    void render(const Camera& cam, const Environment& env, float time, GLuint outFbo = 0);
    int width() const { return OW; }   // output (screen) size; the scene itself renders at renderScale of it
    /// dynamic resolution: the 3D scene renders at this fraction of the screen (0.5..1), upscaled by the last pass
    void setRenderScale(float s);
    float renderScale() const { return scale; }
    int drawnLast = 0, culledLast = 0;   // stats of the last frame (main pass)
    int height() const { return OH; }

private:
    int W = 0, H = 0;             // internal scene size
    // temporal upscaling: jitter sequence, last frame's un-jittered view-projection and camera
    uint32_t jitterFrame = 0;
    mat4 prevVP;
    vec3 prevCamPos;
    int prevW = 0, prevH = 0;
    bool havePrev = false;
    int OW = 0, OH = 0;           // output size
    float scale = 1.0f;
    void allocate(int w, int h);
    std::vector<DrawItem> items;
    // shader variants: index = skinned | instanced<<1 | alpha<<2 | wind<<3
    Shader mainVariants[16];
    Shader depthVariants[16];
    Shader motionObj[4];   // per-object motion: skinned x alpha-test
    std::unordered_map<const void*, std::vector<mat4>> prevModels;
    Shader sharpenS;
    int shadowRes = 2048;
    Shader sky, bright, blur, tone, fxaa, copyS, motionS, ssao, aoBlur, ssrS, shaftS;
    RenderTarget aaRT;   // anti-aliased frame before the final sharpen
    RenderTarget shadow, hdr, half1, half2, quarter1, quarter2, ldr, ao1, ao2, lit, shaftRT;
    GLuint infoTex = 0;           // second hdr attachment: normal / reflectivity / roughness
    mat4 shadowMats[3];
    static constexpr int MAX_LIGHTS = 16;
    vec4 lightPos[MAX_LIGHTS], lightCol[MAX_LIGHTS], lightDir[MAX_LIGHTS];
    int lightCount = 0;
    void selectLights(const Camera& cam, const Environment& env, const Frustum& fr);
    Shader rainS;
    Mesh rainMesh;
    void drawRain(const Camera& cam, const Environment& env, float time, const mat4& vp);
    float cascadeEnds[3] = {14.0f, 50.0f, 170.0f};
    Shader& variant(Shader* set, const DrawItem& d);
    void buildShadowMatrices(const Camera& cam, const Environment& env);
    void bindMaterial(Shader& s, const Material& m);
    void setCommon(Shader& s, const Camera& cam, const Environment& env, float time, const mat4& vp);
};

}  // namespace nl
