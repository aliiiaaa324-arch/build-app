// Android shell: NativeActivity (android_native_app_glue) + EGL / OpenGL ES 3 context, touch and gamepad input,
// game files read straight out of the APK (AAssetManager), saves in the app's private folder.
#include "../core/i18n.h"
#include "app.h"
#include "../core/gl.h"
#include "../render/gpu.h"
#include "../render/renderer.h"
#include "../render/taa_upscaler.h"
#include <EGL/egl.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <unistd.h>
#include <dlfcn.h>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "NeonLegacy", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "NeonLegacy", __VA_ARGS__)

namespace {

struct Engine {
    android_app* app = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    EGLConfig config = nullptr;
    int w = 0, h = 0;
    nl::App* game = nullptr;
    bool focused = false;
    nl::Input in;
    // fingers down: pointer id -> position (pixels)
    struct Finger { int id; float x, y; };
    std::vector<Finger> fingers;
    bool backDown = false;
    float padLX = 0, padLY = 0, padRX = 0, padRY = 0;
    bool padA = false, padB = false, padX = false, padY = false, padL1 = false, padR1 = false, padStart = false, padSelect = false;
    std::chrono::steady_clock::time_point last;
};

AAssetManager* gAssets = nullptr;

// the APK's assets/ folder holds the three asset trees side by side
bool apkRead(const std::string& rel, std::vector<uint8_t>& out) {
    if (!gAssets) return false;
    for (const char* root : {"assets/", "web_assets/", "godot_assets/", "Resources/"}) {
        std::string p = std::string(root) + rel;
        AAsset* a = AAssetManager_open(gAssets, p.c_str(), AASSET_MODE_STREAMING);
        if (!a) continue;
        off64_t n = AAsset_getLength64(a);
        out.resize(size_t(n));
        int64_t got = 0;
        while (got < n) {
            int r = AAsset_read(a, out.data() + got, size_t(n - got));
            if (r <= 0) break;
            got += r;
        }
        AAsset_close(a);
        if (got == n) return true;
    }
    return false;
}

bool initDisplay(Engine& e) {
    if (e.display == EGL_NO_DISPLAY) {
        e.display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (!eglInitialize(e.display, nullptr, nullptr)) { LOGE("eglInitialize failed"); return false; }
        const EGLint attribs[] = {EGL_RENDERABLE_TYPE, 0x40 /* EGL_OPENGL_ES3_BIT */, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                                  EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                                  EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
        EGLint n = 0;
        if (!eglChooseConfig(e.display, attribs, &e.config, 1, &n) || n < 1) { LOGE("no ES3 config"); return false; }
        const EGLint ctx[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        e.context = eglCreateContext(e.display, e.config, EGL_NO_CONTEXT, ctx);
        if (e.context == EGL_NO_CONTEXT) { LOGE("eglCreateContext failed"); return false; }
    }
    e.surface = eglCreateWindowSurface(e.display, e.config, e.app->window, nullptr);
    if (e.surface == EGL_NO_SURFACE) { LOGE("eglCreateWindowSurface failed"); return false; }
    if (!eglMakeCurrent(e.display, e.surface, e.surface, e.context)) { LOGE("eglMakeCurrent failed"); return false; }
    eglSwapInterval(e.display, 1);
    // strong phones (4K / 8K textures): ask the screen for up to 120 Hz; the others stay at 60
    // (ANativeWindow_setFrameRate is Android 11+, looked up at run time: the app still starts on 8-10)
    using SetFrameRate = int32_t (*)(ANativeWindow*, float, int8_t);
    if (auto setRate = (SetFrameRate)dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate"))
        setRate(e.app->window, nl::TextureCache::maxSize() >= 4096 ? 120.0f : 60.0f, 0);
    eglQuerySurface(e.display, e.surface, EGL_WIDTH, &e.w);
    eglQuerySurface(e.display, e.surface, EGL_HEIGHT, &e.h);
    LOGI("surface %dx%d, GL %s", e.w, e.h, (const char*)glGetString(GL_VERSION));
    if (!e.game) {
        static nl::TaaUpscaler taa;   // temporal upscaling: the scene renders below the screen's resolution
        nl::platformUpscaler() = &taa;
        e.game = nl::createApp();
        if (!e.game->init(e.w, e.h)) { LOGE("game init failed"); delete e.game; e.game = nullptr; return false; }
    } else {
        e.game->resize(e.w, e.h);
    }
    e.last = std::chrono::steady_clock::now();
    return true;
}

void termSurface(Engine& e) {
    if (e.display == EGL_NO_DISPLAY) return;
    eglMakeCurrent(e.display, EGL_NO_SURFACE, EGL_NO_SURFACE, e.context);   // keep the context: textures stay loaded
    if (e.surface != EGL_NO_SURFACE) eglDestroySurface(e.display, e.surface);
    e.surface = EGL_NO_SURFACE;
}

void drawFrame(Engine& e) {
    if (!e.game || e.surface == EGL_NO_SURFACE) return;
    auto now = std::chrono::steady_clock::now();
    float dt = std::chrono::duration<float>(now - e.last).count();
    e.last = now;
    dt = dt > 0.1f ? 0.1f : dt;
    int w = 0, h = 0;
    eglQuerySurface(e.display, e.surface, EGL_WIDTH, &w);
    eglQuerySurface(e.display, e.surface, EGL_HEIGHT, &h);
    if (w != e.w || h != e.h) { e.w = w; e.h = h; e.game->resize(w, h); }

    nl::Input in;
    in.touchControls = true;
    for (auto& f : e.fingers) {
        if (in.touchCount >= 8) break;
        in.touches[in.touchCount++] = {f.id, nl::vec2(f.x, f.y)};
    }
    // a gamepad drives the same fields as the keyboard on PC
    auto dz = [](float v) { return std::fabs(v) < 0.15f ? 0.0f : v; };
    in.move = nl::vec2(dz(e.padLX), -dz(e.padLY));
    in.look = nl::vec2(dz(e.padRX), dz(e.padRY)) * (900.0f * dt);
    in.jump = e.padA;
    in.use = e.padX;
    in.enter = e.padY;
    in.sprint = e.padB;
    in.action = e.padR1;
    in.switchHero = e.padL1;
    in.phone = e.padSelect;
    in.pause = e.padStart || e.backDown;
    e.game->frame(dt, in, 0);
    eglSwapBuffers(e.display, e.surface);
    if (e.game->wantsRestart()) {
        delete e.game;
        e.game = nl::createApp();
        if (!e.game->init(e.w, e.h)) { delete e.game; e.game = nullptr; }
    }
}

int32_t onInput(android_app* app, AInputEvent* ev) {
    Engine& e = *static_cast<Engine*>(app->userData);
    int32_t type = AInputEvent_getType(ev);
    int32_t src = AInputEvent_getSource(ev);
    if (type == AINPUT_EVENT_TYPE_MOTION) {
        if ((src & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
            e.padLX = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_X, 0);
            e.padLY = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Y, 0);
            e.padRX = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_Z, 0);
            e.padRY = AMotionEvent_getAxisValue(ev, AMOTION_EVENT_AXIS_RZ, 0);
            return 1;
        }
        int32_t action = AMotionEvent_getAction(ev);
        int32_t kind = action & AMOTION_EVENT_ACTION_MASK;
        size_t idx = size_t((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
        if (kind == AMOTION_EVENT_ACTION_CANCEL) { e.fingers.clear(); return 1; }
        if (kind == AMOTION_EVENT_ACTION_UP || kind == AMOTION_EVENT_ACTION_POINTER_UP) {
            int id = AMotionEvent_getPointerId(ev, idx);
            for (size_t i = 0; i < e.fingers.size(); i++)
                if (e.fingers[i].id == id) { e.fingers.erase(e.fingers.begin() + long(i)); break; }
            if (kind == AMOTION_EVENT_ACTION_UP) e.fingers.clear();
            return 1;
        }
        // down / move: refresh every pointer the event carries
        size_t n = AMotionEvent_getPointerCount(ev);
        for (size_t i = 0; i < n; i++) {
            int id = AMotionEvent_getPointerId(ev, i);
            float x = AMotionEvent_getX(ev, i), y = AMotionEvent_getY(ev, i);
            bool found = false;
            for (auto& f : e.fingers) if (f.id == id) { f.x = x; f.y = y; found = true; }
            if (!found) e.fingers.push_back({id, x, y});
        }
        return 1;
    }
    if (type == AINPUT_EVENT_TYPE_KEY) {
        int32_t key = AKeyEvent_getKeyCode(ev);
        bool down = AKeyEvent_getAction(ev) == AKEY_EVENT_ACTION_DOWN;
        switch (key) {
            case AKEYCODE_BACK: e.backDown = down; return 1;   // back opens the settings menu instead of quitting
            case AKEYCODE_BUTTON_A: e.padA = down; return 1;
            case AKEYCODE_BUTTON_B: e.padB = down; return 1;
            case AKEYCODE_BUTTON_X: e.padX = down; return 1;
            case AKEYCODE_BUTTON_Y: e.padY = down; return 1;
            case AKEYCODE_BUTTON_L1: e.padL1 = down; return 1;
            case AKEYCODE_BUTTON_R1: e.padR1 = down; return 1;
            case AKEYCODE_BUTTON_START: e.padStart = down; return 1;
            case AKEYCODE_BUTTON_SELECT: e.padSelect = down; return 1;
            default: return 0;
        }
    }
    return 0;
}

void onCmd(android_app* app, int32_t cmd) {
    Engine& e = *static_cast<Engine*>(app->userData);
    switch (cmd) {
        case APP_CMD_INIT_WINDOW:
            if (app->window) initDisplay(e);
            break;
        case APP_CMD_TERM_WINDOW: termSurface(e); break;
        case APP_CMD_GAINED_FOCUS: e.focused = true; e.last = std::chrono::steady_clock::now(); break;
        case APP_CMD_LOST_FOCUS: e.focused = false; break;
        case APP_CMD_SAVE_STATE: nl::saveLanguage(); break;
        default: break;
    }
}

}  // namespace

void android_main(android_app* app) {
    Engine e;
    e.app = app;
    app->userData = &e;
    app->onAppCmd = onCmd;
    app->onInputEvent = onInput;

    gAssets = app->activity->assetManager;
    nl::Assets::platformReader() = apkRead;
    // settings and saves live in the app's private folder
    if (app->activity->internalDataPath) setenv("HOME", app->activity->internalDataPath, 1);
    nl::loadLanguage();
    // texture size and graphics preset by the phone's memory (the player can change the preset in the menu)
    long pages = sysconf(_SC_PHYS_PAGES), page = sysconf(_SC_PAGE_SIZE);
    unsigned long long mem = pages > 0 && page > 0 ? (unsigned long long)pages * (unsigned long long)page : 4ull << 30;
    const unsigned long long GB = 1024ull * 1024 * 1024;
    nl::TextureCache::maxSize() = mem > 11 * GB ? 8192 : mem > 7 * GB ? 4096 : 2048;
    if (nl::savedQuality() < 0) nl::graphicsQuality().applyPreset(mem <= 4 * GB ? 0 : mem <= 6 * GB ? 1 : mem <= 10 * GB ? 2 : 3);
    LOGI("memory %.1f GB, textures up to %d", double(mem) / double(GB), nl::TextureCache::maxSize());

    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        // block while in the background; run flat out (vsync-paced) while the game is visible
        while (ALooper_pollOnce(e.focused && e.game ? 0 : -1, nullptr, &events, reinterpret_cast<void**>(&source)) >= 0) {
            if (source) source->process(app, source);
            if (app->destroyRequested) {
                nl::saveLanguage();
                termSurface(e);
                if (e.display != EGL_NO_DISPLAY) {
                    if (e.context != EGL_NO_CONTEXT) eglDestroyContext(e.display, e.context);
                    eglTerminate(e.display);
                }
                return;
            }
            if (e.focused && e.game) break;
        }
        if (e.focused) drawFrame(e);
    }
}
