// Windows platform layer: Win32 window + WGL OpenGL 3.3 core context, keyboard / mouse / XInput gamepad, borderless
// fullscreen, graphics settings from settings.ini (quality presets, render scale, temporal upscaling) and mods
// (every folder in mods/ is searched before the game's own assets, so a mod replaces any file by giving its path).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#include "../core/i18n.h"
#include "app.h"
#include "../core/gl.h"
#include "../render/gpu.h"
#include "../render/renderer.h"
#include "../render/taa_upscaler.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
#define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
#define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
#define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001
typedef HGLRC(WINAPI* PFNCREATECTX)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFNSWAPINTERVAL)(int);
typedef DWORD(WINAPI* PFNXINPUTGETSTATE)(DWORD, XINPUT_STATE*);

static HMODULE gGL;
static void* getProc(const char* n) {
    void* p = (void*)wglGetProcAddress(n);
    if (p == nullptr || p == (void*)1 || p == (void*)2 || p == (void*)3 || p == (void*)-1) p = (void*)GetProcAddress(gGL, n);
    return p;
}

static bool gKeys[256];
static bool gRunning = true, gCaptured = false, gResized = false;
static float gLookX = 0, gLookY = 0;
static int gW = 1600, gH = 900;
static HWND gWnd;
static WINDOWPLACEMENT gPrevPlace = {sizeof(WINDOWPLACEMENT)};

static void capture(bool on) {
    gCaptured = on;
    ShowCursor(on ? FALSE : TRUE);
    if (on) {
        RECT r; GetClientRect(gWnd, &r);
        POINT a{r.left, r.top}, b{r.right, r.bottom};
        ClientToScreen(gWnd, &a); ClientToScreen(gWnd, &b);
        RECT c{a.x, a.y, b.x, b.y};
        ClipCursor(&c);
    } else ClipCursor(nullptr);
}

static void toggleFullscreen() {
    DWORD style = GetWindowLong(gWnd, GWL_STYLE);
    if (style & WS_OVERLAPPEDWINDOW) {   // to borderless fullscreen on the window's monitor
        MONITORINFO mi = {sizeof(mi)};
        if (GetWindowPlacement(gWnd, &gPrevPlace) && GetMonitorInfo(MonitorFromWindow(gWnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
            SetWindowLong(gWnd, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(gWnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
    } else {
        SetWindowLong(gWnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(gWnd, &gPrevPlace);
        SetWindowPos(gWnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
}

static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CLOSE: gRunning = false; return 0;
        case WM_SIZE: gW = LOWORD(lp); gH = HIWORD(lp); gResized = true; return 0;
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            if (wp == VK_F11 || (wp == VK_RETURN && (GetKeyState(VK_MENU) & 0x8000))) { toggleFullscreen(); return 0; }
            if (wp == VK_ESCAPE) { if (gCaptured) capture(false); return 0; }
            gKeys[wp & 255] = true;
            return 0;
        case WM_KEYUP: case WM_SYSKEYUP: gKeys[wp & 255] = false; return 0;
        case WM_LBUTTONDOWN: if (!gCaptured) capture(true); else gKeys[VK_LBUTTON] = true; return 0;
        case WM_LBUTTONUP: gKeys[VK_LBUTTON] = false; return 0;
        case WM_RBUTTONDOWN: gKeys[VK_RBUTTON] = true; return 0;
        case WM_RBUTTONUP: gKeys[VK_RBUTTON] = false; return 0;
        case WM_KILLFOCUS: if (gCaptured) capture(false); std::memset(gKeys, 0, sizeof gKeys); return 0;
        case WM_INPUT: {
            RAWINPUT ri; UINT sz = sizeof(ri);
            if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &ri, &sz, sizeof(RAWINPUTHEADER)) != UINT(-1) &&
                ri.header.dwType == RIM_TYPEMOUSE && gCaptured) {
                gLookX += float(ri.data.mouse.lLastX);
                gLookY += float(ri.data.mouse.lLastY);
            }
            break;
        }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// settings.ini next to the game: key = value lines
static std::map<std::string, std::string> readSettings(const std::string& path) {
    std::map<std::string, std::string> kv;
    std::ifstream f(path);
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        size_t e = line.find('=');
        if (e == std::string::npos) continue;
        auto trim = [](std::string s) { size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r"); return a == std::string::npos ? std::string() : s.substr(a, b - a + 1); };
        kv[trim(line.substr(0, e))] = trim(line.substr(e + 1));
    }
    return kv;
}

static void writeDefaultSettings(const std::string& path) {
    std::ofstream f(path);
    f << "# NEON LEGACY graphics settings\n"
         "# quality: low, medium, high, ultra, max (max renders above your screen resolution)\n"
         "quality = high\n"
         "# upscaler: off (native + FXAA), taau (temporal upscaling, any GPU), dlss (NVIDIA RTX: uses TAAU until the DLSS backend ships)\n"
         "upscaler = taau\n"
         "# render scale with an upscaler: 0.5 performance .. 0.67 balanced .. 0.77 quality .. 1.0 native AA\n"
         "scale = 0.77\n"
         "# shadows: 1024 .. 4096 (overrides the preset), ssao / ssr / sunshafts: on / off\n"
         "# shadows = 4096\n# ssao = on\n# ssr = on\n# sunshafts = on\n"
         "sharpen = 1.0\n"
         "# textures: 8k (strong GPUs, 8 GB+ VRAM), 4k, 2k\ntextures = 8k\n"
         "fullscreen = on\nvsync = on\nwidth = 1600\nheight = 900\n"
         "# language: en / ar\nlanguage = en\n"
         "# subtitles of the story scenes: on / off\nsubtitles = on\n"
         "# mods: put each mod in its own folder under mods\\ (same paths as the game's assets folder)\n";
}

int main(int argc, char** argv) {
    // work from the game's own folder (double-clicked or started from anywhere)
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    std::string dir = exe;
    dir = dir.substr(0, dir.find_last_of("\\/"));
    SetCurrentDirectoryA(dir.c_str());
    SetProcessDPIAware();

    std::string ini = "settings.ini";
    if (GetFileAttributesA(ini.c_str()) == INVALID_FILE_ATTRIBUTES) writeDefaultSettings(ini);
    auto S = readSettings(ini);
    auto on = [&](const char* k, bool def) { auto it = S.find(k); return it == S.end() ? def : (it->second == "on" || it->second == "1" || it->second == "true"); };
    nl::loadLanguage();
    if (S["language"] == "ar") nl::language() = nl::Lang::AR;
    if (S.count("subtitles")) nl::subtitles() = S["subtitles"] != "off";
    nl::GraphicsQuality& Q = nl::graphicsQuality();
    std::string q = S.count("quality") ? S["quality"] : "high";
    Q.applyPreset(q == "low" ? 0 : q == "medium" ? 1 : q == "ultra" ? 3 : q == "max" ? 4 : 2);
    if (S.count("shadows")) Q.shadowRes = std::max(512, std::min(8192, std::atoi(S["shadows"].c_str())));
    Q.ssao = on("ssao", Q.ssao); Q.ssr = on("ssr", Q.ssr); Q.shafts = on("sunshafts", Q.shafts);
    if (S.count("sharpen")) Q.sharpen = float(std::atof(S["sharpen"].c_str()));
    std::string up = S.count("upscaler") ? S["upscaler"] : "taau";
    Q.upscaler = up == "off" ? 0 : up == "dlss" ? 2 : 1;
    std::string tex = S["textures"];
    nl::TextureCache::maxSize() = tex == "4k" ? 4096 : tex == "2k" ? 2048 : tex == "1k" ? 1024 : 8192;   // full 8K unless lowered
    if (S.count("width")) gW = std::max(640, std::atoi(S["width"].c_str()));
    if (S.count("height")) gH = std::max(360, std::atoi(S["height"].c_str()));

    // mods first (a mod's file wins), then the game's assets
    WIN32_FIND_DATAA fd;
    HANDLE fh = FindFirstFileA("mods\\*", &fd);
    if (fh != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != '.') {
                nl::Assets::roots().push_back(std::string("mods/") + fd.cFileName);
                std::fprintf(stderr, "mod: %s\n", fd.cFileName);
            }
        } while (FindNextFileA(fh, &fd));
        FindClose(fh);
    }
    // packaged layout (assets beside the exe) or the repository layout (exe in windows/)
    for (const char* r : {"assets", "web_assets", "godot_assets", "Resources",
                          "../cpp/assets", "../web/assets", "../godot/assets", "../NeonLegacy/Resources"})
        nl::Assets::roots().push_back(r);
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--lang=ar") nl::language() = nl::Lang::AR;
        else if (a.rfind("--hero=", 0) == 0) nl::options().hero = a.find("sofia") != std::string::npos ? 1 : 0;
    }

    HINSTANCE inst = GetModuleHandle(nullptr);
    WNDCLASSEXW wc = {sizeof(wc)};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1));
    wc.lpszClassName = L"NeonLegacy";
    RegisterClassExW(&wc);
    RECT r{0, 0, gW, gH};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    gWnd = CreateWindowExW(0, L"NeonLegacy", L"NEON LEGACY", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    HDC dc = GetDC(gWnd);
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    pfd.cDepthBits = 24; pfd.cStencilBits = 8; pfd.iLayerType = PFD_MAIN_PLANE;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    gGL = LoadLibraryA("opengl32.dll");
    HGLRC tmp = wglCreateContext(dc);
    wglMakeCurrent(dc, tmp);
    auto createCtx = (PFNCREATECTX)wglGetProcAddress("wglCreateContextAttribsARB");
    int attr[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 3, WGL_CONTEXT_MINOR_VERSION_ARB, 3, WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
    HGLRC ctx = createCtx ? createCtx(dc, nullptr, attr) : nullptr;
    if (!ctx) {
        MessageBoxA(nullptr, "OpenGL 3.3 is required. Please update your graphics driver.", "NEON LEGACY", MB_ICONERROR);
        return 1;
    }
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(tmp);
    wglMakeCurrent(dc, ctx);
    nl::glLoadWith(getProc);
    if (auto swapInterval = (PFNSWAPINTERVAL)wglGetProcAddress("wglSwapIntervalEXT")) swapInterval(on("vsync", true) ? 1 : 0);
    std::fprintf(stderr, "GL: %s | %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));
    ShowWindow(gWnd, SW_SHOW);
    if (on("fullscreen", true)) toggleFullscreen();
    RAWINPUTDEVICE rid = {0x01, 0x02, 0, gWnd};   // mouse: raw deltas for the camera
    RegisterRawInputDevices(&rid, 1, sizeof(rid));
    {   // the real client size after fullscreen
        RECT c; GetClientRect(gWnd, &c); gW = c.right - c.left; gH = c.bottom - c.top;
    }

    // temporal upscaling: the scene renders below the screen's resolution with jitter and is rebuilt at full size
    static nl::TaaUpscaler taau;
    if (Q.upscaler >= 1) {
        nl::platformUpscaler() = &taau;
        if (Q.upscaler == 2) std::fprintf(stderr, "DLSS backend not available (OpenGL renderer): using TAAU\n");
    }
    HMODULE xi = LoadLibraryA("xinput1_4.dll");
    if (!xi) xi = LoadLibraryA("xinput9_1_0.dll");
    auto xinputGetState = xi ? (PFNXINPUTGETSTATE)GetProcAddress(xi, "XInputGetState") : nullptr;

    // render scale: the game reads NL_SCALE after its renderer starts; a fixed choice turns off dynamic resolution
    std::string sc = S.count("scale") ? S["scale"] : "0.77";
    if (Q.upscaler == 0) sc = Q.maxScale > 1.0f ? std::to_string(Q.maxScale) : "1.0";
    if (sc != "auto") { _putenv(("NL_SCALE=" + sc).c_str()); _putenv("NL_FIXEDRES=1"); }
    nl::App* app = nl::createApp();
    if (!app->init(gW, gH)) { MessageBoxA(nullptr, "The game failed to start (assets missing?)", "NEON LEGACY", MB_ICONERROR); return 1; }

    nl::Input in;
    auto t0 = std::chrono::steady_clock::now();
    while (gRunning) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (!gRunning) break;
        if (gResized && gW > 0 && gH > 0) { app->resize(gW, gH); gResized = false; if (gCaptured) capture(true); }
        in = nl::Input();
        auto K = [](int vk) { return gKeys[vk & 255]; };
        in.move = {float(K('D') || K(VK_RIGHT)) - float(K('A') || K(VK_LEFT)), float(K('W') || K(VK_UP)) - float(K('S') || K(VK_DOWN))};
        in.look = {gLookX, gLookY};
        if (!gCaptured && K(VK_RBUTTON)) {}   // right-drag look handled by raw input only when captured
        gLookX = gLookY = 0;
        in.sprint = K(VK_SHIFT);
        in.jump = K(VK_SPACE);
        in.action = K(VK_LBUTTON) || K(VK_CONTROL);
        in.enter = K('F');
        in.switchHero = K('C');
        in.travel = K('T');
        in.camera = K('V');
        in.use = K('E');
        in.phone = K(VK_TAB) || K('P');
        in.pause = K(VK_ESCAPE);
        if (xinputGetState) {
            XINPUT_STATE st;
            if (xinputGetState(0, &st) == ERROR_SUCCESS) {
                auto stick = [](SHORT v) { float f = float(v) / 32767.0f; return std::fabs(f) < 0.18f ? 0.0f : f; };
                const XINPUT_GAMEPAD& g = st.Gamepad;
                float lx = stick(g.sThumbLX), ly = stick(g.sThumbLY);
                if (lx != 0 || ly != 0) in.move = {lx, ly};
                in.look.x += stick(g.sThumbRX) * 14.0f;
                in.look.y -= stick(g.sThumbRY) * 10.0f;
                WORD b = g.wButtons;
                in.jump |= (b & XINPUT_GAMEPAD_A) != 0;
                in.use |= (b & XINPUT_GAMEPAD_X) != 0;
                in.enter |= (b & XINPUT_GAMEPAD_Y) != 0;
                in.sprint |= (b & XINPUT_GAMEPAD_B) != 0 || g.bLeftTrigger > 120;
                in.action |= g.bRightTrigger > 120;
                in.switchHero |= (b & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
                in.camera |= (b & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
                in.phone |= (b & XINPUT_GAMEPAD_BACK) != 0;
                in.pause |= (b & XINPUT_GAMEPAD_START) != 0;
            }
        }
        auto t1 = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(t1 - t0).count();
        t0 = t1;
        app->frame(dt > 0.1f ? 0.1f : dt, in, 0);
        SwapBuffers(dc);
        if (app->wantsRestart()) {
            delete app;
            app = nl::createApp();
            if (!app->init(gW, gH)) return 1;
            std::memset(gKeys, 0, sizeof gKeys);
        }
    }
    return 0;
}
