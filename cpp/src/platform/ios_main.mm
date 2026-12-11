// iPhone platform layer: a full-screen OpenGL ES 3 view that drives the game every frame and hands it the fingers on
// the screen. The game draws its own touch controls (joystick and buttons) from Input::touches.
// With NL_METAL (the default for device builds) the GL ES 3 calls run on Apple's Metal through MetalANGLE: the view
// and context come from its MGLKit (same shape as GLKit), so the engine code is unchanged. Without it, the deprecated
// system OpenGL ES (GLKit / EAGL) is used.
#import <UIKit/UIKit.h>
#if NL_METAL
#import <MetalANGLE/MGLKit.h>
#define NLViewControllerBase MGLKViewController
#define NLView MGLKView
#define NLContext MGLContext
#define NL_API_ES3 kMGLRenderingAPIOpenGLES3
#define NL_COLOR_RGBA8 MGLDrawableColorFormatRGBA8888
#define NL_DEPTH24 MGLDrawableDepthFormat24
#else
#import <GLKit/GLKit.h>
#define NLViewControllerBase GLKViewController
#define NLView GLKView
#define NLContext EAGLContext
#define NL_API_ES3 kEAGLRenderingAPIOpenGLES3
#define NL_COLOR_RGBA8 GLKViewDrawableColorFormatRGBA8888
#define NL_DEPTH24 GLKViewDrawableDepthFormat24
#endif
#include "app.h"
#include "../core/i18n.h"
#include "../core/gl.h"
#include "../render/gpu.h"
#include "../render/renderer.h"
#include <string>

#if NL_METAL && __has_include(<MetalFX/MetalFX.h>)
#define NL_METALFX 1
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#include <EGL/egl.h>
#if __has_include(<EGL/eglext.h>)
#include <EGL/eglext.h>
#endif
#if __has_include(<EGL/eglext_angle.h>)
#include <EGL/eglext_angle.h>
#endif
#ifndef EGL_KHR_image_base
typedef void* EGLImageKHR;
#define EGL_NO_IMAGE_KHR ((EGLImageKHR)0)
#endif
#ifndef EGL_EXT_device_base
typedef void* EGLDeviceEXT;
#define EGL_DEVICE_EXT 0x322C
#endif
#ifndef EGL_MTL_TEXTURE_MGL
#define EGL_MTL_TEXTURE_MGL 0x3456      // MetalANGLE: EGLImage from an id<MTLTexture>
#endif
#ifndef EGL_MTL_DEVICE_ANGLE
#define EGL_MTL_DEVICE_ANGLE 0x33A2     // the id<MTLDevice> behind the EGL device
#endif

// MetalFX upscaling (iOS 16+): temporal where the GPU supports it, spatial otherwise. The scene renders below the screen's resolution (dynamic resolution keeps
// 60 fps); its anti-aliased frame is drawn by GL ES (on Metal through MetalANGLE) straight into a Metal texture shared
// as an EGLImage, MetalFX reconstructs it at the screen's full native resolution into a second shared texture, and
// the renderer shows that before the HUD is drawn on top at full resolution. GL work is finished before the Metal pass
// and the pass completes before GL reads its result. Any failure turns it off for good: the plain stretch remains.
typedef EGLBoolean (*NLQueryDisplayAttrib)(EGLDisplay, EGLint, EGLAttrib*);
typedef EGLBoolean (*NLQueryDeviceAttrib)(EGLDeviceEXT, EGLint, EGLAttrib*);
typedef EGLImageKHR (*NLCreateImage)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLint*);
typedef EGLBoolean (*NLDestroyImage)(EGLDisplay, EGLImageKHR);
typedef void (*NLImageTargetTexture)(GLenum, void*);

class MetalFXUpscaler : public nl::Upscaler {
public:
    bool init() {
        if (@available(iOS 16.0, *)) {
            dpy = eglGetCurrentDisplay();   // MetalANGLE's display (the view's context is current)
            createImage = (NLCreateImage)eglGetProcAddress("eglCreateImageKHR");
            destroyImage = (NLDestroyImage)eglGetProcAddress("eglDestroyImageKHR");
            targetTexture = (NLImageTargetTexture)eglGetProcAddress("glEGLImageTargetTexture2DOES");
            if (dpy == EGL_NO_DISPLAY || !createImage || !destroyImage || !targetTexture) return false;
            // the textures must come from the very device MetalANGLE renders with
            auto qDisplay = (NLQueryDisplayAttrib)eglGetProcAddress("eglQueryDisplayAttribEXT");
            auto qDevice = (NLQueryDeviceAttrib)eglGetProcAddress("eglQueryDeviceAttribEXT");
            EGLAttrib devA = 0, mtlA = 0;
            if (qDisplay && qDevice && qDisplay(dpy, EGL_DEVICE_EXT, &devA) && devA &&
                qDevice((EGLDeviceEXT)devA, EGL_MTL_DEVICE_ANGLE, &mtlA) && mtlA)
                device = (__bridge id<MTLDevice>)(void*)mtlA;
            else
                device = MTLCreateSystemDefaultDevice();
            if (!device) return false;
            // the strongest mode the chip has: temporal (accumulates jittered frames: anti-aliasing and real detail
            // reconstruction), else spatial
            useTemporal = [MTLFXTemporalScalerDescriptor supportsDevice:device];
            if (!useTemporal && ![MTLFXSpatialScalerDescriptor supportsDevice:device]) return false;
            queue = [device newCommandQueue];
            return queue != nil;
        }
        return false;
    }

    bool temporal() const override { return useTemporal && !dead; }

    GLuint begin(int iw, int ih, int ow_, int oh_) override {
        if (dead) return 0;
        if (iw != w || ih != h || ow_ != ow || oh_ != oh || !scaler) {
            release();
            w = iw; h = ih; ow = ow_; oh = oh_;
            if (useTemporal && !setupTemporal()) {
                NSLog(@"NeonLegacy: MetalFX temporal unavailable here, using spatial");
                release();
                useTemporal = false;
            }
            if (!useTemporal && !setupSpatial()) return fail("MetalFX spatial");
            NSLog(@"NeonLegacy: MetalFX %s %dx%d -> %dx%d", useTemporal ? "temporal" : "spatial", w, h, ow, oh);
        }
        return colFbo;
    }

    GLuint motionTarget() override { return useTemporal ? motFbo : 0; }

    GLuint finish(const nl::UpscaleFrame& f) override {
        if (dead || !scaler) return 0;
        if (@available(iOS 16.0, *)) {
            glFinish();   // the frame (and depth / motion) are in their textures before Metal reads them
            id<MTLCommandBuffer> cb = [queue commandBuffer];
            if (useTemporal) {
                id<MTLFXTemporalScaler> sc = (id<MTLFXTemporalScaler>)scaler;
                sc.colorTexture = colTex;
                sc.depthTexture = depTex;
                sc.motionTexture = motTex;
                sc.outputTexture = outTex;
                sc.inputContentWidth = (NSUInteger)w;
                sc.inputContentHeight = (NSUInteger)h;
                // GL renders into the textures bottom row first, so in Metal's top-left texture space the frame is
                // mirrored vertically and GL's +y (up) is Metal's +y: jitter and motion keep their signs. Motion is
                // in uv units (previous minus current): scaled to pixels
                sc.jitterOffsetX = f.jitterX;
                sc.jitterOffsetY = f.jitterY;
                sc.motionVectorScaleX = (float)w;
                sc.motionVectorScaleY = (float)h;
                sc.depthReversed = NO;
                sc.reset = f.reset;
                [sc encodeToCommandBuffer:cb];
            } else {
                id<MTLFXSpatialScaler> sc = (id<MTLFXSpatialScaler>)scaler;
                sc.colorTexture = colTex;
                sc.outputTexture = outTex;
                sc.inputContentWidth = (NSUInteger)w;
                sc.inputContentHeight = (NSUInteger)h;
                [sc encodeToCommandBuffer:cb];
            }
            [cb commit];
            [cb waitUntilCompleted];   // and the result is in outTex before GL shows it
            if (cb.status == MTLCommandBufferStatusError) {
                if (useTemporal) {   // try the spatial scaler before giving up
                    NSLog(@"NeonLegacy: MetalFX temporal pass failed, using spatial");
                    release(); useTemporal = false; scaler = nil;
                    return 0;
                }
                return fail("MetalFX pass");
            }
            return outGL;
        }
        return 0;
    }

private:
    EGLDisplay dpy = EGL_NO_DISPLAY;
    NLCreateImage createImage = nullptr;
    NLDestroyImage destroyImage = nullptr;
    NLImageTargetTexture targetTexture = nullptr;
    id<MTLDevice> device = nil;
    id<MTLCommandQueue> queue = nil;
    id scaler = nil;   // id<MTLFXTemporalScaler> or id<MTLFXSpatialScaler> (iOS 16+)
    id<MTLTexture> colTex = nil, depTex = nil, motTex = nil, outTex = nil;
    EGLImageKHR imgs[4] = {EGL_NO_IMAGE_KHR, EGL_NO_IMAGE_KHR, EGL_NO_IMAGE_KHR, EGL_NO_IMAGE_KHR};
    GLuint colGL = 0, depGL = 0, motGL = 0, outGL = 0, colFbo = 0, motFbo = 0;
    int w = 0, h = 0, ow = 0, oh = 0;
    bool dead = false, useTemporal = false;

    bool setupTemporal() {
        if (@available(iOS 16.0, *)) {
            MTLFXTemporalScalerDescriptor* d = [MTLFXTemporalScalerDescriptor new];
            d.inputWidth = (NSUInteger)w; d.inputHeight = (NSUInteger)h;
            d.outputWidth = (NSUInteger)ow; d.outputHeight = (NSUInteger)oh;
            d.colorTextureFormat = MTLPixelFormatRGBA8Unorm;
            d.depthTextureFormat = MTLPixelFormatDepth32Float;
            d.motionTextureFormat = MTLPixelFormatRG16Float;
            d.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
            d.autoExposureEnabled = NO;   // the input is already tone-mapped
            id<MTLFXTemporalScaler> sc = [d newTemporalScalerWithDevice:device];
            if (!sc) return false;
            scaler = sc;
            colTex = texture(w, h, MTLPixelFormatRGBA8Unorm, sc.colorTextureUsage);
            depTex = texture(w, h, MTLPixelFormatDepth32Float, sc.depthTextureUsage);
            motTex = texture(w, h, MTLPixelFormatRG16Float, sc.motionTextureUsage);
            outTex = texture(ow, oh, MTLPixelFormatRGBA8Unorm, sc.outputTextureUsage);
            if (!colTex || !depTex || !motTex || !outTex) return false;
            if (!(colGL = share(colTex, imgs[0])) || !(depGL = share(depTex, imgs[1])) || !(motGL = share(motTex, imgs[2])) ||
                !(outGL = share(outTex, imgs[3])))
                return false;
            colFbo = framebuffer(colGL, 0);
            motFbo = framebuffer(motGL, depGL);
            return colFbo && motFbo;
        }
        return false;
    }
    bool setupSpatial() {
        if (@available(iOS 16.0, *)) {
            MTLFXSpatialScalerDescriptor* d = [MTLFXSpatialScalerDescriptor new];
            d.inputWidth = (NSUInteger)w; d.inputHeight = (NSUInteger)h;
            d.outputWidth = (NSUInteger)ow; d.outputHeight = (NSUInteger)oh;
            d.colorTextureFormat = MTLPixelFormatRGBA8Unorm;
            d.outputTextureFormat = MTLPixelFormatRGBA8Unorm;
            d.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;   // tone-mapped input
            id<MTLFXSpatialScaler> sc = [d newSpatialScalerWithDevice:device];
            if (!sc) return false;
            scaler = sc;
            colTex = texture(w, h, MTLPixelFormatRGBA8Unorm, sc.colorTextureUsage);
            outTex = texture(ow, oh, MTLPixelFormatRGBA8Unorm, sc.outputTextureUsage);
            if (!colTex || !outTex) return false;
            if (!(colGL = share(colTex, imgs[0])) || !(outGL = share(outTex, imgs[3]))) return false;
            colFbo = framebuffer(colGL, 0);
            return colFbo != 0;
        }
        return false;
    }
    id<MTLTexture> texture(int tw, int th, MTLPixelFormat fmt, MTLTextureUsage need) {
        MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt
                                                                                      width:(NSUInteger)tw height:(NSUInteger)th mipmapped:NO];
        td.usage = need | MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget;
        td.storageMode = MTLStorageModePrivate;
        return [device newTextureWithDescriptor:td];
    }
    GLuint share(id<MTLTexture> t, EGLImageKHR& img) {
        const EGLint attrs[] = {EGL_NONE};
        img = createImage(dpy, EGL_NO_CONTEXT, EGL_MTL_TEXTURE_MGL, (__bridge EGLClientBuffer)t, attrs);
        if (img == EGL_NO_IMAGE_KHR) return 0;
        GLuint id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        targetTexture(GL_TEXTURE_2D, (void*)img);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return glGetError() == GL_NO_ERROR ? id : 0;
    }
    static GLuint framebuffer(GLuint color, GLuint depth) {
        GLuint fb = 0;
        glGenFramebuffers(1, &fb);
        glBindFramebuffer(GL_FRAMEBUFFER, fb);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
        if (depth) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
        bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (!ok) glDeleteFramebuffers(1, &fb);
        return ok ? fb : 0;
    }
    void release() {
        if (colFbo) glDeleteFramebuffers(1, &colFbo);
        if (motFbo) glDeleteFramebuffers(1, &motFbo);
        GLuint texs[4] = {colGL, depGL, motGL, outGL};
        for (GLuint t : texs) if (t) glDeleteTextures(1, &t);
        for (auto& im : imgs) { if (im != EGL_NO_IMAGE_KHR) destroyImage(dpy, im); im = EGL_NO_IMAGE_KHR; }
        colFbo = motFbo = colGL = depGL = motGL = outGL = 0;
        colTex = depTex = motTex = outTex = nil;
        scaler = nil;
    }
    GLuint fail(const char* what) {
        NSLog(@"NeonLegacy: MetalFX off (%s failed): plain upscaling", what);
        release();
        dead = true;
        return 0;
    }
};
#endif

@interface NLViewController : NLViewControllerBase
@end

@implementation NLViewController {
    NLContext* _ctx;
    nl::App* _app;
    nl::Input _in;
    NSMutableArray<UITouch*>* _fingers;   // index + 1 is the finger's id while it stays down
    int _ids[8];
    int _nextId;
    int _w, _h;
    BOOL _ready;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    _ctx = [[NLContext alloc] initWithAPI:NL_API_ES3];
#if NL_METAL
    NLView* v = self.glView;
#else
    NLView* v = (NLView*)self.view;
#endif
    v.context = _ctx;
    v.drawableColorFormat = NL_COLOR_RGBA8;
    v.drawableDepthFormat = NL_DEPTH24;
    v.multipleTouchEnabled = YES;
    // the renderer is heavy: without MetalFX draw at 2x at most (3x phones fall back to 2x), 30 fps
    v.contentScaleFactor = MIN(2.0, UIScreen.mainScreen.nativeScale);
    self.preferredFramesPerSecond = 30;
    _fingers = [NSMutableArray array];
    _nextId = 1;
    [NLContext setCurrentContext:_ctx];
#if NL_METALFX
    {
        // MetalFX: the screen's full native resolution (3x phones too) at 60 fps; the scene renders
        // below it (dynamic resolution) and MetalFX reconstructs the detail
        static MetalFXUpscaler* fx = new MetalFXUpscaler();
        if (fx->init()) {
            nl::platformUpscaler() = fx;
            v.contentScaleFactor = UIScreen.mainScreen.nativeScale;
            self.preferredFramesPerSecond = 60;
            NSLog(@"NeonLegacy: MetalFX available");
        }
    }
#endif

    // assets: the folders copied into the app bundle (engine assets first, then the shared web / Godot ones)
    NSString* res = NSBundle.mainBundle.resourcePath;
    for (NSString* sub in @[ @"assets", @"godot_assets", @"web_assets" ])
        nl::Assets::roots().push_back(std::string([[res stringByAppendingPathComponent:sub] UTF8String]));
    // texture quality by the device's memory: 2K up to 4 GB, 4K up to 8 GB, 8K above (iPad Pro / Mac)
    unsigned long long mem = NSProcessInfo.processInfo.physicalMemory;
    nl::TextureCache::maxSize() = mem > 9ull * 1024 * 1024 * 1024 ? 8192 : (mem > 5ull * 1024 * 1024 * 1024 ? 4096 : 2048);
    // strong devices (4K / 8K textures): 60 to 120 fps on ProMotion screens (Info.plist lifts the phone's 60 Hz limit)
    if (nl::TextureCache::maxSize() >= 4096) self.preferredFramesPerSecond = 120;
    nl::loadLanguage();
    // graphics preset by the device until the player picks one in Settings: Low up to 4 GB (older phones),
    // Medium up to 6 GB, Ultra on the strong ones (Pro iPhones, iPads with M chips), as on the strongest Android phones
    if (nl::savedQuality() < 0) {
        const unsigned long long GB = 1024ull * 1024 * 1024;
        nl::graphicsQuality().applyPreset(mem <= 4 * GB ? 0 : mem <= 6 * GB ? 1 : 3);
    }
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }

#if NL_METAL
- (void)mglkView:(MGLKView*)view drawInRect:(CGRect)rect {
#else
- (void)glkView:(GLKView*)view drawInRect:(CGRect)rect {
#endif
    int w = (int)view.drawableWidth, h = (int)view.drawableHeight;
    if (w <= 0 || h <= 0) return;
    if (!_ready) {
        _app = nl::createApp();
        if (!_app->init(w, h)) { NSLog(@"NeonLegacy: init failed"); return; }
        _w = w; _h = h; _ready = YES;
    } else if (w != _w || h != _h) {
        _w = w; _h = h;
        _app->resize(w, h);
    }
    GLint fbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fbo);
    float dt = (float)self.timeSinceLastUpdate;
    if (dt <= 0.0f || dt > 0.1f) dt = 1.0f / 30.0f;
    float s = (float)view.contentScaleFactor;
    _in.touchControls = true;
    _in.touchCount = 0;
    for (NSUInteger i = 0; i < _fingers.count && i < 8; i++) {
        CGPoint p = [_fingers[i] locationInView:view];
        _in.touches[_in.touchCount++] = {_ids[i], nl::vec2((float)p.x * s, (float)p.y * s)};
    }
    _app->frame(dt, _in, (unsigned)fbo);
    if (_app->wantsRestart()) {
        delete _app;
        _app = nl::createApp();
        if (!_app->init(w, h)) _ready = NO;
    }
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    for (UITouch* t in touches)
        if (_fingers.count < 8) { _ids[_fingers.count] = _nextId++; [_fingers addObject:t]; }
}

- (void)dropTouches:(NSSet<UITouch*>*)touches {
    for (UITouch* t in touches) {
        NSUInteger i = [_fingers indexOfObjectIdenticalTo:t];
        if (i == NSNotFound) continue;
        for (NSUInteger k = i; k + 1 < _fingers.count; k++) _ids[k] = _ids[k + 1];
        [_fingers removeObjectAtIndex:i];
    }
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self dropTouches:touches]; }
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event { [self dropTouches:touches]; }
@end

@interface NLAppDelegate : UIResponder <UIApplicationDelegate>
@property(strong, nonatomic) UIWindow* window;
@end

@implementation NLAppDelegate
- (BOOL)application:(UIApplication*)app didFinishLaunchingWithOptions:(NSDictionary*)opts {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[NLViewController alloc] init];
    [self.window makeKeyAndVisible];
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    return YES;
}
@end

int main(int argc, char* argv[]) {
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([NLAppDelegate class]));
    }
}
