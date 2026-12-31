// ios_smoke (plan F13 Task 10): the engine in an app for iPhone and iPad, through the public facade only.
//   ios_smoke [--no-validation]
//
// It draws the bundled model (BoxTextured) into a CAMetalLayer and reads frames back: 10 frames at the size of the window, then
// after a rotation that it asks the system for, then with the view as large as an iPad gives it: landscape, portrait and a third
// of the width. Every size reaches the renderer the way a real one does, through layoutSubviews. Lines on stdout:
//   ios_smoke: <step> size <w>x<h> pixel=(r,g,b)
//   ios_smoke: PASS adapter='<name>' pixel=(r,g,b)      or   ios_smoke: FAIL <reason>
// With the audio library (plan F17 Task 12) first: ios_smoke: audio <version> state=<state> ... It opens no device, asks for nothing and
// plays nothing.
// Exit codes as the other programs: 0 ok, 2 usage / IO / wrong pixels, 3 no backend, 4 validation, 5 device lost.
#include "InstallPaths.h"
#include "MetalValidation.h"

#include <engine/Renderer.h>
#if defined(ENG_SMOKE_AUDIO)
#include <engine/audio/Audio.h>
#include <engine/audio/Version.h>
#endif

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

namespace {

bool gValidation = true;

using Rgb = std::array<int, 3>;

// The front of the box fills the middle square of the image: (x, y) in parts of the shorter side, from the centre, y down. The
// colours are those of the Vulkan backend (RTX 3070 Ti, r.IBL.Environment builtin), equal at 603 x 1311, 1311 x 603, 437 x 603
// and 1024 x 1366 up to 1 of 255. So upright, textured, and with the right aspect ratio. The headless images have gamma 2.2; the
// values here are converted to the sRGB curve, with which the layer (BGRA8_SRGB) encodes.
struct Probe {
    double x, y;
    Rgb want;
};
constexpr std::array<Probe, 6> kProbes{{
    {0.0, -0.15, {52, 118, 183}},
    {0.0, 0.15, {52, 94, 12}},
    {-0.3, -0.3, {145, 155, 180}},
    {0.3, -0.3, {145, 155, 180}},
    {-0.3, 0.3, {145, 155, 180}},
    {0.3, 0.3, {145, 155, 180}},
}};
constexpr int kTolerance = 6;

Rgb pixelAt(const eng::Image& image, double x, double y) {
    const double side = std::min(image.width, image.height);
    const auto px = static_cast<size_t>(image.width / 2.0 + x * side), py = static_cast<size_t>(image.height / 2.0 + y * side);
    const uint8_t* p = image.rgba8.data() + (py * image.width + px) * 4;
    return {p[0], p[1], p[2]};
}

bool isNear(const Rgb& a, const Rgb& b) {
    return std::abs(a[0] - b[0]) <= kTolerance && std::abs(a[1] - b[1]) <= kTolerance && std::abs(a[2] - b[2]) <= kTolerance;
}

std::string text(const Rgb& c) {
    return "(" + std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]) + ")";
}

// Empty when the image is the model in this size.
std::string wrongIn(const eng::Image& image, uint32_t width, uint32_t height) {
    if (image.width != width || image.height != height) {
        return "the frame has " + std::to_string(image.width) + "x" + std::to_string(image.height);
    }
    std::string all;
    bool good = true;
    for (const Probe& probe : kProbes) {
        const Rgb got = pixelAt(image, probe.x, probe.y);
        good = good && isNear(got, probe.want);
        all += " " + text(got) + "/" + text(probe.want);
    }
    if (!good) {
        return "pixels got/expected" + all;
    }
    if (const Rgb outside = pixelAt(image, 0.4, 0.3); isNear(outside, kProbes[5].want)) {
        return "no edge of the box, pixel " + text(outside);
    }
    return {};
}

enum class Step { Window, Rotation, Landscape, Portrait, Third, Done };

const char* name(Step s) {
    switch (s) {
    case Step::Window: return "window";
    case Step::Rotation: return "rotation";
    case Step::Landscape: return "landscape";
    case Step::Portrait: return "portrait";
    case Step::Third: return "third";
    case Step::Done: break;
    }
    return "done";
}

[[noreturn]] void leave(int code, const std::string& line) {
    std::printf("ios_smoke: %s\n", line.c_str());
    std::fflush(stdout);
    [NSThread sleepForTimeInterval:2]; // `simctl launch --console` has to pass the line on before the app is gone
    std::exit(code);
}

#if defined(ENG_SMOKE_AUDIO)
// The library with its real devices is linked, and the app starts with it. The variable is set here, not by who starts the app: so no
// run of it, also by hand on an iPhone, gets past the refusal to a device or to the audio session. What is asked is a silent engine.
void checkAudio() {
    using namespace eng::audio;
    setenv("ENG_AUDIO_NO_HARDWARE", "1", 1);
    const auto real = Audio::create({});
    if (real) {
        leave(3, "FAIL audio: ENG_AUDIO_NO_HARDWARE did not stop it");
    }
    const auto silent = Audio::create({.output = Output::Null});
    if (!silent) {
        leave(silent.error().exitCode, "FAIL audio: " + silent.error().message);
    }
    (*silent)->update(0.01);
    if ((*silent)->state() != DeviceState::Running || (*silent)->clock() == 0) {
        leave(3, "FAIL audio: state " + std::to_string(static_cast<int>((*silent)->state())) + ", clock " +
                     std::to_string((*silent)->clock()));
    }
    std::printf("ios_smoke: audio %s state=Running clock=%llu; real devices: %s\n", std::string(versionString()).c_str(),
                static_cast<unsigned long long>((*silent)->clock()), real.error().message.c_str());
}
#endif

} // namespace

// The view that a host gives the engine: its layer is the CAMetalLayer, and every new size is passed on in pixels. Rotation, Split
// View and Stage Manager all end in layoutSubviews.
@interface EngineView : UIView
@property(nonatomic, copy) void (^sizeChanged)(uint32_t width, uint32_t height);
@end

@implementation EngineView
+ (Class)layerClass {
    return [CAMetalLayer class];
}
- (void)layoutSubviews {
    [super layoutSubviews];
    const CGFloat scale = self.traitCollection.displayScale;
    if (!self.window || scale <= 0) {
        return;
    }
    self.contentScaleFactor = scale; // the layer's contentsScale
    self.sizeChanged(static_cast<uint32_t>(std::lround(self.bounds.size.width * scale)),
                     static_cast<uint32_t>(std::lround(self.bounds.size.height * scale)));
}
@end

@interface SmokeController : UIViewController
- (void)setPaused:(BOOL)paused; // no GPU work in the background: the system ends an app that does it
@end

@implementation SmokeController {
    EngineView* _view;
    CADisplayLink* _link;
    std::unique_ptr<eng::Renderer> _renderer;
    eng::SceneHandle _scene;
    uint32_t _width, _height;
    Step _step;
    int _frames;  // drawn in this step
    int _missed;  // captures without an image
    CFTimeInterval _stepStart;
    BOOL _wasLandscape;
    std::string _pixel;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    _view = [[EngineView alloc] initWithFrame:self.view.bounds];
    __weak SmokeController* weak = self;
    _view.sizeChanged = ^(uint32_t width, uint32_t height) {
        [weak resizeTo:width height:height];
    };
    [self.view addSubview:_view];
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    _view.frame = [self frameOf:_step];
}

- (void)viewDidAppear:(BOOL)animated {
    [super viewDidAppear:animated];
    if (!_link) {
        _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick)];
        [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    }
}

- (void)setPaused:(BOOL)paused {
    _link.paused = paused;
}

- (CGRect)frameOf:(Step)step {
    const CGSize window = self.view.bounds.size;
    const CGFloat longSide = std::max(window.width, window.height), shortSide = std::min(window.width, window.height);
    switch (step) {
    case Step::Landscape: return CGRectMake(0, 0, longSide, shortSide);
    case Step::Portrait: return CGRectMake(0, 0, shortSide, longSide);
    case Step::Third: return CGRectMake(0, 0, std::floor(longSide / 3), shortSide);
    default: return self.view.bounds;
    }
}

- (void)resizeTo:(uint32_t)width height:(uint32_t)height {
    _width = width;
    _height = height;
    if (_renderer) {
        _renderer->resize(width, height);
    }
}

- (void)end:(int)code line:(const std::string&)line {
    [_link invalidate];
    if (_renderer) { // waits for the GPU
        if (auto r = _renderer->finish(); !r && code == 0) {
            leave(r.error().exitCode, "FAIL finish: " + r.error().message);
        }
        _renderer.reset();
    }
    leave(code, line);
}

- (void)fail:(const eng::Error&)error {
    [self end:error.exitCode line:"FAIL " + error.message];
}

- (BOOL)start {
    const std::filesystem::path bundle = NSBundle.mainBundle.resourcePath.UTF8String;
    eng::Settings settings;
    eng::app::useBuiltinEnvironment(settings, bundle);
    eng::RendererDesc desc;
    desc.backend = eng::rhi::Backend::Metal;
    desc.validation = gValidation;
    desc.window = {(__bridge void*)_view.layer, nullptr, eng::rhi::WindowSystem::MetalLayer};
    desc.width = _width;
    desc.height = _height;
    desc.shaderDir = bundle;
    desc.assetDir = bundle;
    auto renderer = eng::Renderer::create(desc);
    if (!renderer) {
        [self fail:renderer.error()];
        return NO;
    }
    _renderer = std::move(*renderer);
    std::printf("ios_smoke: adapter='%s' %s\n", _renderer->caps().adapterName.c_str(), _renderer->caps().apiVersion.c_str());
    const auto asset = _renderer->loadAsset(bundle / "scene.glb");
    if (!asset) {
        [self fail:asset.error()];
        return NO;
    }
    const auto scene = _renderer->instantiate(*asset);
    if (!scene) {
        [self fail:scene.error()];
        return NO;
    }
    _scene = *scene;
    std::printf("ios_smoke: scene loaded\n");
    return YES;
}

- (void)enter:(Step)step {
    _step = step;
    _frames = 0;
    _missed = 0;
    _stepStart = CACurrentMediaTime();
    if (step == Step::Rotation) {
        const CGSize size = self.view.bounds.size;
        _wasLandscape = size.width > size.height;
        [self setNeedsUpdateOfSupportedInterfaceOrientations];
        UIWindowSceneGeometryPreferencesIOS* wish = [[UIWindowSceneGeometryPreferencesIOS alloc]
            initWithInterfaceOrientations:_wasLandscape ? UIInterfaceOrientationMaskPortrait : UIInterfaceOrientationMaskLandscapeRight];
        [self.view.window.windowScene requestGeometryUpdateWithPreferences:wish
                                                              errorHandler:^(NSError* error) {
                                                                  std::printf("ios_smoke: rotation refused: %s\n",
                                                                              error.localizedDescription.UTF8String);
                                                              }];
    }
    [self.view setNeedsLayout];
    [self.view layoutIfNeeded];
    [_view layoutIfNeeded];
}

- (void)tick {
    if (_width == 0 || _height == 0 || (!_renderer && ![self start])) {
        return;
    }
    if (_step == Step::Rotation) { // the window keeps its size until the system has turned it
        const CGSize size = self.view.bounds.size;
        if ((size.width > size.height) == bool(_wasLandscape)) {
            if (CACurrentMediaTime() - _stepStart > 10) { // reported, not a failure of the engine
                std::printf("ios_smoke: rotation NOT RUN: the system did not turn the window\n");
                [self enter:Step::Landscape];
                return;
            }
            _frames = 0;
        }
    }
    _renderer->setCamera(_renderer->fitCamera(_scene, static_cast<float>(_width) / static_cast<float>(_height)));
    const bool capture = ++_frames >= (_step == Step::Window ? 10 : 4);
    if (capture) {
        _renderer->requestCapture();
    }
    if (auto r = _renderer->renderFrame(); !r) {
        [self fail:r.error()];
        return;
    }
    if (!capture) {
        return;
    }
    const auto image = _renderer->readback();
    if (!image) { // the layer had no free drawable
        if (++_missed >= 30) {
            [self fail:image.error()];
        }
        return;
    }
    const std::string size = std::string(name(_step)) + " size " + std::to_string(_width) + "x" + std::to_string(_height);
    if (const std::string wrong = wrongIn(*image, _width, _height); !wrong.empty()) {
        [self end:2 line:"FAIL " + size + ": " + wrong];
        return;
    }
    _pixel = text(pixelAt(*image, kProbes[0].x, kProbes[0].y));
    std::printf("ios_smoke: %s pixel=%s\n", size.c_str(), _pixel.c_str());
    const Step next = static_cast<Step>(static_cast<int>(_step) + 1);
    if (next == Step::Done) {
        [self end:0 line:"PASS adapter='" + _renderer->caps().adapterName + "' pixel=" + _pixel];
        return;
    }
    [self enter:next];
}
@end

@interface SmokeSceneDelegate : UIResponder <UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow* window;
@end

@implementation SmokeSceneDelegate
- (void)scene:(UIScene*)scene willConnectToSession:(UISceneSession*)session options:(UISceneConnectionOptions*)options {
    (void)session;
    (void)options;
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)scene];
    self.window.rootViewController = [[SmokeController alloc] init];
    [self.window makeKeyAndVisible];
}
- (void)sceneDidEnterBackground:(UIScene*)scene {
    (void)scene;
    [(SmokeController*)self.window.rootViewController setPaused:YES];
}
- (void)sceneWillEnterForeground:(UIScene*)scene {
    (void)scene;
    [(SmokeController*)self.window.rootViewController setPaused:NO];
}
@end

@interface SmokeAppDelegate : UIResponder <UIApplicationDelegate>
@end

@implementation SmokeAppDelegate
@end

int main(int argc, char** argv) {
    @autoreleasepool {
        std::setvbuf(stdout, nullptr, _IOLBF, 0); // a pipe under `simctl launch --console`
        for (int i = 1; i < argc; ++i) {
            if (std::string(argv[i]) == "--no-validation") {
                gValidation = false;
            }
        }
        eng::app::prepareMetalValidation(gValidation); // before the first MTLDevice
#if defined(ENG_SMOKE_AUDIO)
        checkAudio();
#endif
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([SmokeAppDelegate class]));
    }
}
