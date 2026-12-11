// Linux desktop shell: X11 window + GLX 3.3 core context (libGL loaded at runtime), keyboard/mouse input,
// and an offscreen screenshot mode: neon --shot=street,player --out=DIR --size=1280x720
#include "../core/i18n.h"
#include "app.h"
#include "../core/gl.h"
#include "../render/gpu.h"
#include "../render/renderer.h"
#include "../render/shaders.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "../../third_party/stb_image_write.h"

// minimal GLX declarations (no GL/glx.h on this system)
typedef struct __GLXcontextRec* GLXContext;
typedef struct __GLXFBConfigRec* GLXFBConfig;
typedef XID GLXDrawable;
#define GLX_X_RENDERABLE 0x8012
#define GLX_DRAWABLE_TYPE 0x8010
#define GLX_WINDOW_BIT 0x00000001
#define GLX_RENDER_TYPE 0x8011
#define GLX_RGBA_BIT 0x00000001
#define GLX_DOUBLEBUFFER 5
#define GLX_RED_SIZE 8
#define GLX_GREEN_SIZE 9
#define GLX_BLUE_SIZE 10
#define GLX_ALPHA_SIZE 11
#define GLX_DEPTH_SIZE 12
#define GLX_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define GLX_CONTEXT_MINOR_VERSION_ARB 0x2092
#define GLX_CONTEXT_PROFILE_MASK_ARB 0x9126
#define GLX_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

typedef GLXFBConfig* (*PFNCHOOSEFB)(Display*, int, const int*, int*);
typedef XVisualInfo* (*PFNGETVIS)(Display*, GLXFBConfig);
typedef GLXContext (*PFNCREATECTX)(Display*, GLXFBConfig, GLXContext, Bool, const int*);
typedef Bool (*PFNMAKECURRENT)(Display*, GLXDrawable, GLXContext);
typedef void (*PFNSWAP)(Display*, GLXDrawable);
typedef void* (*PFNGETPROC)(const unsigned char*);

static PFNGETPROC gGetProc;
static void* gLib;
static void* getProc(const char* n) {
    void* p = gGetProc ? gGetProc((const unsigned char*)n) : nullptr;
    if (!p) p = dlsym(gLib, n);
    return p;
}

static bool writeShot(const std::string& path, int w, int h) {
    std::vector<uint8_t> px(size_t(w) * h * 4), flip(size_t(w) * h * 3);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            for (int c = 0; c < 3; c++) flip[(size_t(y) * w + x) * 3 + c] = px[(size_t(h - 1 - y) * w + x) * 4 + c];
    return stbi_write_png(path.c_str(), w, h, 3, flip.data(), w * 3) != 0;
}

// --testup: a stand-in for the iPhone's MetalFX upscaler (a GL linear blit) so the upscaled path is exercised here
struct BlitUpscaler : nl::Upscaler {
    GLuint inFbo = 0, inTex = 0, outFbo = 0, outTex = 0;
    int w = 0, h = 0, ow = 0, oh = 0;
    static void tex(GLuint& t, int tw, int th) {
        if (!t) glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    GLuint begin(int iw, int ih, int ow_, int oh_) override {
        if (iw != w || ih != h || ow_ != ow || oh_ != oh) {
            w = iw; h = ih; ow = ow_; oh = oh_;
            tex(inTex, w, h); tex(outTex, ow, oh);
            if (!inFbo) { glGenFramebuffers(1, &inFbo); glGenFramebuffers(1, &outFbo); }
            glBindFramebuffer(GL_FRAMEBUFFER, inFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, inTex, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, outFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outTex, 0);
        }
        return inFbo;
    }
    GLuint finish(const nl::UpscaleFrame&) override {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, inFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, outFbo);
        glBlitFramebuffer(0, 0, w, h, 0, 0, ow, oh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        std::fprintf(stderr, "%s", calls++ == 0 ? "test upscaler in use\n" : "");
        return outTex;
    }
    int calls = 0;
};

#include "../render/taa_upscaler.h"
using TaaUpscaler = nl::TaaUpscaler;

int main(int argc, char** argv) {
    int W = 1280, H = 720;
    std::string shots, outDir = ".";
    int warm = 40;
    bool touchMode = false;   // --touch: the mouse acts as one finger on the iPhone controls
    nl::loadLanguage();   // saved choice first; --lang=ar overrides
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a.rfind("--shot=", 0) == 0) shots = a.substr(7);
        else if (a.rfind("--out=", 0) == 0) outDir = a.substr(6);
        else if (a.rfind("--size=", 0) == 0) std::sscanf(a.c_str() + 7, "%dx%d", &W, &H);
        else if (a == "--touch") touchMode = true;
        else if (a == "--testup") { static BlitUpscaler up; nl::platformUpscaler() = &up; }
        else if (a == "--testtaa") { static TaaUpscaler up; nl::platformUpscaler() = &up; }
        else if (a.rfind("--warm=", 0) == 0) warm = std::atoi(a.c_str() + 7);
        else if (a.rfind("--city=", 0) == 0) nl::options().city = a.find("york") != std::string::npos || a.find("York") != std::string::npos || a.find("ny") != std::string::npos ? "NewYork" : "Miami";
        else if (a.rfind("--hero=", 0) == 0) nl::options().hero = a.find("sofia") != std::string::npos || a.find("1") != std::string::npos ? 1 : 0;
        else if (a == "--lang=ar") nl::language() = nl::Lang::AR;
        else if (a == "--tex=2k" || a == "--tex=4k" || a == "--tex=8k") nl::TextureCache::maxSize() = a[6] == '8' ? 8192 : (a[6] == '4' ? 4096 : 2048);
        else if (a.rfind("--assets=", 0) == 0) nl::Assets::roots().push_back(a.substr(9));
    }
    if (nl::Assets::roots().empty()) {
        // run from the repo: cpp/build/neon
        for (const char* r : {"../assets", "assets", "../../web/assets", "../web/assets", "web/assets", "../../godot/assets", "../../NeonLegacy/Resources", "../godot/assets", "../NeonLegacy/Resources",
                              "godot/assets", "NeonLegacy/Resources"})
            nl::Assets::roots().push_back(r);
    }

    gLib = dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!gLib) { std::fprintf(stderr, "no libGL.so.1\n"); return 1; }
    gGetProc = (PFNGETPROC)dlsym(gLib, "glXGetProcAddressARB");
    auto chooseFB = (PFNCHOOSEFB)dlsym(gLib, "glXChooseFBConfig");
    auto getVis = (PFNGETVIS)dlsym(gLib, "glXGetVisualFromFBConfig");
    auto makeCurrent = (PFNMAKECURRENT)dlsym(gLib, "glXMakeCurrent");
    auto swap = (PFNSWAP)dlsym(gLib, "glXSwapBuffers");
    auto createCtx = (PFNCREATECTX)getProc("glXCreateContextAttribsARB");
    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy || !chooseFB || !createCtx) { std::fprintf(stderr, "no X display / GLX\n"); return 1; }
    int fbAttr[] = {GLX_X_RENDERABLE, True, GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT, GLX_RENDER_TYPE, GLX_RGBA_BIT,
                    GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8, GLX_BLUE_SIZE, 8, GLX_ALPHA_SIZE, 8, GLX_DEPTH_SIZE, 24,
                    GLX_DOUBLEBUFFER, True, None};
    int nfb = 0;
    GLXFBConfig* fbs = chooseFB(dpy, DefaultScreen(dpy), fbAttr, &nfb);
    if (!fbs || nfb == 0) { std::fprintf(stderr, "no fb config\n"); return 1; }
    XVisualInfo* vi = getVis(dpy, fbs[0]);
    XSetWindowAttributes swa{};
    swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vi->screen), vi->visual, AllocNone);
    swa.event_mask = KeyPressMask | KeyReleaseMask | StructureNotifyMask | PointerMotionMask | ButtonPressMask | ButtonReleaseMask;
    Window win = XCreateWindow(dpy, RootWindow(dpy, vi->screen), 0, 0, W, H, 0, vi->depth, InputOutput, vi->visual,
                               CWColormap | CWEventMask, &swa);
    XStoreName(dpy, win, "Neon Legacy");
    Atom wmDelete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wmDelete, 1);
    XMapWindow(dpy, win);
    int ctxAttr[] = {GLX_CONTEXT_MAJOR_VERSION_ARB, 3, GLX_CONTEXT_MINOR_VERSION_ARB, 3, GLX_CONTEXT_PROFILE_MASK_ARB,
                     GLX_CONTEXT_CORE_PROFILE_BIT_ARB, None};
    GLXContext ctx = createCtx(dpy, fbs[0], nullptr, True, ctxAttr);
    if (!ctx || !makeCurrent(dpy, win, ctx)) { std::fprintf(stderr, "GL 3.3 core context failed\n"); return 1; }
    nl::glLoadWith(getProc);
    std::fprintf(stderr, "GL: %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    nl::App* app = nl::createApp();
    if (!app->init(W, H)) { std::fprintf(stderr, "app init failed\n"); return 1; }

    // ---- screenshot mode
    if (!shots.empty()) {
        size_t s = 0;
        while (s <= shots.size()) {
            size_t e = shots.find(',', s);
            if (e == std::string::npos) e = shots.size();
            std::string name = shots.substr(s, e - s);
            s = e + 1;
            if (name.empty()) continue;
            if (!app->setShot(name.c_str())) { std::fprintf(stderr, "unknown shot %s\n", name.c_str()); continue; }
            nl::Input in;
            for (int f = 0; f < warm; f++) app->frame(1.0f / 30.0f, in, 0);
            glFinish();
            std::string path = outDir + "/" + name + ".png";
            std::fprintf(stderr, "%s %s\n", writeShot(path, W, H) ? "wrote" : "FAILED", path.c_str());
        }
        return 0;
    }

    // ---- interactive loop
    bool keys[512] = {};
    bool running = true, drag = false;
    int lastX = 0, lastY = 0;
    nl::Input in;
    auto t0 = std::chrono::steady_clock::now();
    while (running) {
        in.look = {0, 0};
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == ClientMessage && Atom(ev.xclient.data.l[0]) == wmDelete) running = false;
            else if (ev.type == ConfigureNotify && (ev.xconfigure.width != W || ev.xconfigure.height != H)) {
                W = ev.xconfigure.width;
                H = ev.xconfigure.height;
                app->resize(W, H);
            } else if (ev.type == KeyPress || ev.type == KeyRelease) {
                KeySym k = XLookupKeysym(&ev.xkey, 0);
                bool down = ev.type == KeyPress;

                keys[k & 511] = down;
            } else if (ev.type == ButtonPress) { drag = true; lastX = ev.xbutton.x; lastY = ev.xbutton.y; }
            else if (ev.type == ButtonRelease) drag = false;
            else if (ev.type == MotionNotify && drag) {
                in.look.x += float(ev.xmotion.x - lastX);
                in.look.y += float(ev.xmotion.y - lastY);
                lastX = ev.xmotion.x;
                lastY = ev.xmotion.y;
            }
        }
        in.move = {float(keys[XK_d & 511]) - float(keys[XK_a & 511]), float(keys[XK_w & 511]) - float(keys[XK_s & 511])};
        in.sprint = keys[XK_Shift_L & 511];
        in.jump = keys[XK_space & 511];
        in.enter = keys[XK_f & 511];
        in.switchHero = keys[XK_c & 511];
        in.travel = keys[XK_t & 511];
        in.camera = keys[XK_v & 511];
        in.use = keys[XK_e & 511];
        in.phone = keys[XK_Tab & 511] || keys[XK_p & 511];
        in.pause = keys[XK_Escape & 511];
        if (keys[XK_Up & 511]) in.move.y = 1;
        if (keys[XK_Down & 511]) in.move.y = -1;
        in.touchControls = touchMode;
        in.touchCount = 0;
        if (touchMode && drag) { in.touchCount = 1; in.touches[0] = {1, nl::vec2(float(lastX), float(lastY))}; in.look = {0, 0}; }
        auto t1 = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(t1 - t0).count();
        t0 = t1;
        app->frame(dt > 0.1f ? 0.1f : dt, in, 0);
        swap(dpy, win);
        if (app->wantsRestart()) {   // travel: rebuild the world for the other city
            delete app;
            app = nl::createApp();
            if (!app->init(W, H)) return 1;
            for (auto& k : keys) k = false;
        }
    }
    return 0;
}
