/* ios_shell.m - Native iOS UIKit + Metal + Multi-Touch + GameController + AudioQueue + Sandbox shell.
 *
 * Replaces SDL2 on iOS builds (WZM_IOS=1) with zero external UI/audio dependencies:
 *  - Owns UIApplicationMain on OS thread 0 (required by UIKit and CAMetalLayer).
 *  - Launches rt_wzm_main() on a dedicated worker pthread (16 MB stack).
 *  - Sets cwd to Documents/ and symlinks read-only bundle assets (.so, .apk, cacerts) into Documents/.
 *  - Renders via a full-screen landscape CAMetalLayer handed to MoltenVK's vkCreateMetalSurfaceEXT.
 *  - Forwards up to 8 simultaneous UITouch fingers straight into the game's Android MotionEvent queue.
 *  - Polls MFi / Xbox / PlayStation Bluetooth controllers via GameController.framework.
 *  - Plays AAudio streams via AVAudioSession + AudioToolbox AudioQueue.
 *  - Pauses GPU submissions while backgrounded so iOS does not kill the process for background Metal use.
 *  - Displays a non-interactive boot-status overlay until the first frames are presented, so progress and
 *    any startup errors are visible directly on screen and in Documents/wzm_log.txt. */

#import <UIKit/UIKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <GameController/GameController.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AVFoundation/AVFoundation.h>

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>

extern int rt_wzm_main(int argc, char **argv);
extern void rt_ios_push_touch(int action, int finger, float x, float y);
extern void rt_ios_on_drawable_resize(int dw, int dh, int hz);
extern void rt_pcache_save(void);
extern void rt_log_flush(void);
extern long long rt_vk_frames_total(void);
extern void *vkGetInstanceProcAddr(void *instance, const char *pName);

/* ---------------- Vulkan Metal surface struct (matches vulkan_metal.h) ---------------- */
typedef int32_t VkResult;
typedef struct {
    int32_t sType;
    const void *pNext;
    uint32_t flags;
    const void *pLayer;
} WzmVkMetalSurfaceCreateInfoEXT;
#define WZM_VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT 1000217000

/* ---------------- Shared state between UIKit main thread and game worker thread ---------------- */
static pthread_mutex_t g_ios_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_ios_cv = PTHREAD_COND_INITIALIZER;
static volatile int    g_ios_win_ready = 0;
static volatile int    g_ios_background = 0;
static int             g_ios_draw_w = 1280;
static int             g_ios_draw_h = 720;
static int             g_ios_hz = 60;
static __strong CAMetalLayer *g_metal_layer = nil;
static __strong UILabel *g_boot_label = nil;
static int             g_saved_argc = 0;
static char          **g_saved_argv = NULL;

/* Ring of recent log lines shown on the translucent boot overlay until rendering starts */
#define LOG_RING_N 16
static pthread_mutex_t g_log_mu = PTHREAD_MUTEX_INITIALIZER;
static char g_log_lines[LOG_RING_N][160];
static int  g_log_head = 0;
static int  g_log_dirty = 0;
static FILE *g_log_file = NULL;

static void boot_log_append_line(const char *line) {
    if (!line || !*line) return;
    pthread_mutex_lock(&g_log_mu);
    snprintf(g_log_lines[g_log_head], sizeof(g_log_lines[0]), "%s", line);
    g_log_head = (g_log_head + 1) % LOG_RING_N;
    g_log_dirty = 1;
    pthread_mutex_unlock(&g_log_mu);
}

static void *stderr_tee_thread(void *arg) {
    int rfd = (int)(intptr_t)arg;
    char buf[4096];
    char line[512];
    size_t lpos = 0;
    for (;;) {
        ssize_t n = read(rfd, buf, sizeof(buf));
        if (n <= 0) break;
        if (g_log_file) {
            fwrite(buf, 1, (size_t)n, g_log_file);
            fflush(g_log_file);
        }
        for (ssize_t i = 0; i < n; i++) {
            char ch = buf[i];
            if (ch == '\n' || lpos >= sizeof(line) - 1) {
                line[lpos] = '\0';
                if (lpos > 0 && !strstr(line, "JsBridge.nativeQuery") &&
                    !strstr(line, "[boot] ->") && !strstr(line, "[boot] <-") &&
                    !strstr(line, "[boot] constructors") && !strstr(line, ".apk:")) {
                    if (strstr(line, "[boot]") || strstr(line, "[vk]") || strstr(line, "[crash]") ||
                        strstr(line, "[device]") || strstr(line, "[window]") || strstr(line, "[mem]") ||
                        strstr(line, "[audio]") || strstr(line, "[mvk") || strstr(line, "[ios]") ||
                        strstr(line, "DEV ERROR") || strstr(line, "fatal") || strstr(line, "[asset]") ||
                        strstr(line, "[rt]") || strstr(line, "[thread") || strstr(line, "[pcache]") ||
                        strstr(line, "[gfx]") || strstr(line, "[lab]") || strstr(line, "[dl]") ||
                        strstr(line, "[net]") || strstr(line, "[enc]") || strstr(line, "  #") ||
                        strstr(line, "tid=") || strstr(line, "waiting") || strstr(line, "[mm]") ||
                        strstr(line, "[pmem]") || strstr(line, "ERROR") || strstr(line, "Error")) {
                        boot_log_append_line(line);
                    }
                }
                lpos = 0;
            } else if (ch != '\r') {
                line[lpos++] = ch;
            }
        }
    }
    close(rfd);
    return NULL;
}

static void setup_logging_pipe(const char *log_path) {
    g_log_file = fopen(log_path, "wb");
    int pfd[2];
    if (pipe(pfd) == 0) {
        dup2(pfd[1], STDERR_FILENO);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        setvbuf(stderr, NULL, _IOLBF, 0);
        setvbuf(stdout, NULL, _IOLBF, 0);
        pthread_t th;
        if (pthread_create(&th, NULL, stderr_tee_thread, (void *)(intptr_t)pfd[0]) == 0) {
            pthread_detach(th);
        }
    }
}

/* ---------------- Sandbox & Asset Bootstrap ---------------- */
static void symlink_if_missing(NSString *src, NSString *dst) {
    NSFileManager *fm = [NSFileManager defaultManager];
    if (![fm fileExistsAtPath:src]) return;
    NSDictionary *attr = [fm attributesOfItemAtPath:dst error:nil];
    if (attr) {
        /* If it's an existing symlink, refresh it in case the bundle container UUID changed on reinstall */
        if ([[attr fileType] isEqualToString:NSFileTypeSymbolicLink]) {
            [fm removeItemAtPath:dst error:nil];
        } else {
            return; /* User placed a real file/dir in Documents: keep it */
        }
    }
    [fm createSymbolicLinkAtPath:dst withDestinationPath:src error:nil];
}

static void setup_ios_sandbox_and_env(void) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *docs = [NSHomeDirectory() stringByAppendingPathComponent:@"Documents"];
    [fm createDirectoryAtPath:docs withIntermediateDirectories:YES attributes:nil error:nil];
    chdir([docs UTF8String]);

    NSString *logPath = [docs stringByAppendingPathComponent:@"wzm_log.txt"];
    setup_logging_pipe([logPath UTF8String]);

    NSString *resRoot = NSBundle.mainBundle.resourcePath;
    NSString *bundleData = [resRoot stringByAppendingPathComponent:@"wzm_data"];
    if (![fm fileExistsAtPath:bundleData]) bundleData = resRoot;

    fprintf(stderr, "[ios] Documents: %s\n", [docs UTF8String]);
    fprintf(stderr, "[ios] BundleData: %s\n", [bundleData UTF8String]);

    /* Symlink read-only binaries & split APKs from bundle into Documents */
    NSArray<NSString *> *topFiles = @[
        @"libgame.so", @"libzgslppm.so", @"libvmpc.so", @"lab_original_split.apk"
    ];
    for (NSString *name in topFiles) {
        NSString *src = [bundleData stringByAppendingPathComponent:name];
        NSString *dst = [docs stringByAppendingPathComponent:name];
        symlink_if_missing(src, dst);
    }

    /* Install CA certificates into Documents/fs/system/etc/security/cacerts if bundled */
    NSString *bundleCerts = [bundleData stringByAppendingPathComponent:@"cacerts"];
    if ([fm fileExistsAtPath:bundleCerts]) {
        NSString *dstSec = [docs stringByAppendingPathComponent:@"fs/system/etc/security"];
        [fm createDirectoryAtPath:dstSec withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *dstCerts = [dstSec stringByAppendingPathComponent:@"cacerts"];
        symlink_if_missing(bundleCerts, dstCerts);
    }

    /* Seed default menu_bg if bundled */
    NSString *bundleBg = [bundleData stringByAppendingPathComponent:@"ui/menu_bg.rgba"];
    if ([fm fileExistsAtPath:bundleBg]) {
        NSString *dstUi = [docs stringByAppendingPathComponent:@"ui"];
        [fm createDirectoryAtPath:dstUi withIntermediateDirectories:YES attributes:nil error:nil];
        symlink_if_missing(bundleBg, [dstUi stringByAppendingPathComponent:@"menu_bg.rgba"]);
    }

    /* Generate apk_paths.txt from Documents/apks/ (if user provided) or Bundle/wzm_data/apks/ */
    NSMutableArray<NSString *> *apks = [NSMutableArray array];
    NSArray<NSString *> *apkDirs = @[
        [docs stringByAppendingPathComponent:@"apks"],
        [bundleData stringByAppendingPathComponent:@"apks"]
    ];
    for (NSString *dir in apkDirs) {
        NSArray<NSString *> *items = [[fm contentsOfDirectoryAtPath:dir error:nil]
                                      sortedArrayUsingSelector:@selector(compare:)];
        if (items.count > 0) {
            for (NSString *f in items) {
                if ([[f pathExtension].lowercaseString isEqualToString:@"apk"]) {
                    [apks addObject:[dir stringByAppendingPathComponent:f]];
                }
            }
            if (apks.count > 0) break;
        }
    }
    if (apks.count > 0) {
        NSString *joined = [[apks componentsJoinedByString:@"\n"] stringByAppendingString:@"\n"];
        [joined writeToFile:[docs stringByAppendingPathComponent:@"apk_paths.txt"]
                 atomically:YES encoding:NSUTF8StringEncoding error:nil];
        fprintf(stderr, "[ios] apk_paths.txt generated with %lu APK(s)\n", (unsigned long)apks.count);
    } else {
        fprintf(stderr, "[ios] WARNING: no APKs found in Documents/apks or Bundle/wzm_data/apks\n");
    }

    /* Default runtime environment for standalone iOS app */
    static const char *const env_defs[][2] = {
        { "WZM_RUN_SECONDS", "100000000" },
        { "WZM_ZONE_SURVIVE", "1" },
        { "WZM_NET_BLOCK", "codefusion" },
        { "WZM_APP_TASKS", "1" },
        { "WZM_NO_EXIT", "1" },
        { "WZM_UNKNOWN_CALL", "skip" },
        { "WZM_DUMP_INDEX", "0" },
        { "WZM_CONSOLE", "0" },
        { "WZM_OFFLINE", "0" },
        { "WZM_OVERLAY", "1" },
        { "MVK_CONFIG_SHOULD_MAXIMIZE_CONCURRENT_COMPILATION", "1" },
        { "MVK_CONFIG_LOG_LEVEL", "1" },
        { NULL, NULL }
    };
    for (int i = 0; env_defs[i][0]; i++) {
        setenv(env_defs[i][0], env_defs[i][1], 0);
    }
    fflush(stderr);
}

/* ---------------- Multi-Touch Metal View ---------------- */
#define IOS_MAX_TOUCH 8

@interface WZMGameView : UIView {
    UITouch *_slots[IOS_MAX_TOUCH];
}
@property (nonatomic, readonly) CAMetalLayer *metalLayer;
@end

@implementation WZMGameView

+ (Class)layerClass {
    return [CAMetalLayer class];
}

- (CAMetalLayer *)metalLayer {
    return (CAMetalLayer *)self.layer;
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (self) {
        self.backgroundColor = [UIColor blackColor];
        self.multipleTouchEnabled = YES;
        self.exclusiveTouch = YES;
        self.userInteractionEnabled = YES;
        CAMetalLayer *ml = self.metalLayer;
        ml.device = MTLCreateSystemDefaultDevice();
        ml.pixelFormat = MTLPixelFormatBGRA8Unorm;
        ml.framebufferOnly = NO;
        ml.opaque = YES;
        [self updateDrawableMetrics];
    }
    return self;
}

- (void)updateDrawableMetrics {
    CGSize sz = self.bounds.size;
    if (sz.width < 100 || sz.height < 100) return;
    CGFloat nativeScale = self.window.screen.nativeScale ?: UIScreen.mainScreen.nativeScale;
    if (nativeScale < 1.0) nativeScale = 2.0;

    /* Cap long edge at 1280 px by default to keep iOS VRAM/footprint well inside free-tier Jetsam budget
     * (WZM_HIDPI=1 enables full native Retina resolution). */
    const char *he = getenv("WZM_HIDPI");
    int hidpi = (he && *he) ? (atoi(he) != 0) : 0;
    CGFloat maxLong = hidpi ? 4096.0 : 1280.0;
    CGFloat longPt = sz.width > sz.height ? sz.width : sz.height;
    CGFloat scale = nativeScale;
    if (longPt * scale > maxLong) {
        scale = maxLong / longPt;
        if (scale < 1.0) scale = 1.0;
    }

    int dw = ((int)(sz.width * scale + 0.5)) & ~1;
    int dh = ((int)(sz.height * scale + 0.5)) & ~1;
    if (dw < 320) dw = 320;
    if (dh < 200) dh = 200;

    CAMetalLayer *ml = self.metalLayer;
    ml.contentsScale = scale;
    ml.drawableSize = CGSizeMake(dw, dh);

    NSInteger maxFps = self.window.screen.maximumFramesPerSecond ?: UIScreen.mainScreen.maximumFramesPerSecond;
    int hz = (maxFps >= 30 && maxFps <= 240) ? (int)maxFps : 60;

    pthread_mutex_lock(&g_ios_mu);
    g_metal_layer = ml;
    int changed = (dw != g_ios_draw_w || dh != g_ios_draw_h);
    g_ios_draw_w = dw;
    g_ios_draw_h = dh;
    g_ios_hz = hz;
    if (!g_ios_win_ready) {
        g_ios_win_ready = 1;
        pthread_cond_broadcast(&g_ios_cv);
    }
    pthread_mutex_unlock(&g_ios_mu);

    if (changed) {
        fprintf(stderr, "[ios] Metal drawable %dx%d (bounds %.0fx%.0f @%.2fx, %d Hz)\n",
                dw, dh, sz.width, sz.height, scale, hz);
        rt_ios_on_drawable_resize(dw, dh, hz);
    }
}

- (void)layoutSubviews {
    [super layoutSubviews];
    [self updateDrawableMetrics];
}

- (int)slotForTouch:(UITouch *)t allocate:(BOOL)alloc {
    for (int i = 0; i < IOS_MAX_TOUCH; i++) {
        if (_slots[i] == t) return i;
    }
    if (!alloc) return -1;
    for (int i = 0; i < IOS_MAX_TOUCH; i++) {
        if (_slots[i] == nil) { _slots[i] = t; return i; }
    }
    return -1;
}

- (void)sendTouch:(UITouch *)t action:(int)action {
    int slot = [self slotForTouch:t allocate:(action == 0)];
    if (slot < 0) return;
    CGPoint p = [t locationInView:self];
    CGSize bs = self.bounds.size;
    float px = (bs.width > 0) ? (float)(p.x * (double)g_ios_draw_w / bs.width) : 0.0f;
    float py = (bs.height > 0) ? (float)(p.y * (double)g_ios_draw_h / bs.height) : 0.0f;
    rt_ios_push_touch(action, slot, px, py);
    if (action == 1 || action == 3) {
        _slots[slot] = nil;
    }
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (UITouch *t in touches) [self sendTouch:t action:0];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (UITouch *t in touches) [self sendTouch:t action:2];
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (UITouch *t in touches) [self sendTouch:t action:1];
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    for (UITouch *t in touches) [self sendTouch:t action:3];
}
@end

/* ---------------- ViewController & AppDelegate ---------------- */
@interface WZMViewController : UIViewController
@property (nonatomic, strong) WZMGameView *gameView;
@property (nonatomic, strong) NSTimer *hudTimer;
@end

@implementation WZMViewController
- (void)loadView {
    self.gameView = [[WZMGameView alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.view = self.gameView;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    UILabel *lbl = [[UILabel alloc] initWithFrame:CGRectMake(12, 12, 560, 260)];
    lbl.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    lbl.userInteractionEnabled = NO;
    lbl.numberOfLines = 0;
    lbl.textColor = [UIColor colorWithRed:0.75 green:1.0 blue:0.75 alpha:0.92];
    lbl.backgroundColor = [UIColor colorWithWhite:0.0 alpha:0.45];
    lbl.font = [UIFont monospacedSystemFontOfSize:10.5 weight:UIFontWeightRegular];
    lbl.text = @"WZM-iOS booting...";
    [self.view addSubview:lbl];
    g_boot_label = lbl;

    self.hudTimer = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer * _Nonnull t) {
        long long frames = rt_vk_frames_total();
        if (frames >= 10) {
            if (!g_boot_label.hidden) g_boot_label.hidden = YES;
            return;
        }
        pthread_mutex_lock(&g_log_mu);
        if (!g_log_dirty) { pthread_mutex_unlock(&g_log_mu); return; }
        g_log_dirty = 0;
        NSMutableString *s = [NSMutableString string];
        for (int i = 0; i < LOG_RING_N; i++) {
            int idx = (g_log_head + i) % LOG_RING_N;
            if (g_log_lines[idx][0]) {
                [s appendFormat:@"%s\n", g_log_lines[idx]];
            }
        }
        pthread_mutex_unlock(&g_log_mu);
        if (s.length > 0) {
            g_boot_label.text = s;
            CGSize fit = [g_boot_label sizeThatFits:CGSizeMake(self.view.bounds.size.width - 24, self.view.bounds.size.height - 24)];
            g_boot_label.frame = CGRectMake(12, 12, MIN(self.view.bounds.size.width - 24, fit.width + 12),
                                            MIN(self.view.bounds.size.height - 24, fit.height + 8));
        }
    }];
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
@end

static void *ios_worker_thread(void *arg) {
    (void)arg;
    /* Wait until UIKit has laid out the landscape Metal view */
    pthread_mutex_lock(&g_ios_mu);
    while (!g_ios_win_ready) pthread_cond_wait(&g_ios_cv, &g_ios_mu);
    pthread_mutex_unlock(&g_ios_mu);

    char *argv_buf[2] = { (char *)"wzm", (char *)"libgame.so" };
    int rc = rt_wzm_main(2, argv_buf);
    fprintf(stderr, "[ios] rt_wzm_main exited with code %d\n", rc);
    rt_pcache_save();
    rt_log_flush();
    return NULL;
}

@interface WZMAppDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation WZMAppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions {
    (void)launchOptions;
    signal(SIGPIPE, SIG_IGN);
    application.idleTimerDisabled = YES;

    setup_ios_sandbox_and_env();

    /* Configure iOS audio session for game playback */
    AVAudioSession *as = [AVAudioSession sharedInstance];
    NSError *err = nil;
    [as setCategory:AVAudioSessionCategoryPlayback withOptions:AVAudioSessionCategoryOptionMixWithOthers error:&err];
    [as setActive:YES error:&err];

    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.window.rootViewController = [[WZMViewController alloc] init];
    [self.window makeKeyAndVisible];

    /* Start game worker thread with 16 MB stack (recompiled frames are larger than native ARM64) */
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 16ull << 20);
    if (pthread_create(&th, &at, ios_worker_thread, NULL) == 0) {
        pthread_detach(th);
    } else {
        fprintf(stderr, "[ios] FATAL: failed to start game worker thread\n");
    }
    pthread_attr_destroy(&at);
    return YES;
}

- (void)applicationWillResignActive:(UIApplication *)application {
    (void)application;
    __atomic_store_n(&g_ios_background, 1, __ATOMIC_RELEASE);
}
- (void)applicationDidEnterBackground:(UIApplication *)application {
    (void)application;
    __atomic_store_n(&g_ios_background, 1, __ATOMIC_RELEASE);
    rt_pcache_save();
    rt_log_flush();
}
- (void)applicationDidBecomeActive:(UIApplication *)application {
    (void)application;
    __atomic_store_n(&g_ios_background, 0, __ATOMIC_RELEASE);
    [[AVAudioSession sharedInstance] setActive:YES error:nil];
}
- (void)applicationWillTerminate:(UIApplication *)application {
    (void)application;
    rt_pcache_save();
    rt_log_flush();
}
@end

int main(int argc, char **argv) {
    g_saved_argc = argc;
    g_saved_argv = argv;
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([WZMAppDelegate class]));
    }
}

/* ---------------- C Bridge API for runtime/*.c ---------------- */
void rt_ios_get_display(int *w, int *h, int *hz) {
    pthread_mutex_lock(&g_ios_mu);
    while (!g_ios_win_ready) pthread_cond_wait(&g_ios_cv, &g_ios_mu);
    if (w) *w = g_ios_draw_w;
    if (h) *h = g_ios_draw_h;
    if (hz) *hz = g_ios_hz;
    pthread_mutex_unlock(&g_ios_mu);
}

void *rt_ios_metal_layer(void) {
    pthread_mutex_lock(&g_ios_mu);
    while (!g_ios_win_ready) pthread_cond_wait(&g_ios_cv, &g_ios_mu);
    void *p = (__bridge void *)g_metal_layer;
    pthread_mutex_unlock(&g_ios_mu);
    return p;
}

int rt_ios_is_background(void) {
    return __atomic_load_n(&g_ios_background, __ATOMIC_ACQUIRE);
}

int rt_ios_preferred_lang_is_zh(void) {
    @autoreleasepool {
        NSString *lang = NSLocale.preferredLanguages.firstObject;
        return (lang && [lang.lowercaseString hasPrefix:@"zh"]) ? 1 : 0;
    }
}

int rt_ios_vk_surface(void *instance, uint64_t *surface) {
    typedef VkResult (*PFN_CMS)(void *, const WzmVkMetalSurfaceCreateInfoEXT *, const void *, uint64_t *);
    PFN_CMS fn = (PFN_CMS)vkGetInstanceProcAddr(instance, "vkCreateMetalSurfaceEXT");
    void *layer = rt_ios_metal_layer();
    if (!fn || !layer) {
        fprintf(stderr, "[vk] rt_ios_vk_surface failed (fn=%p layer=%p)\n", (void *)fn, layer);
        return 0;
    }
    WzmVkMetalSurfaceCreateInfoEXT ci;
    memset(&ci, 0, sizeof ci);
    ci.sType = WZM_VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT;
    ci.pLayer = layer;
    uint64_t s = 0;
    VkResult r = fn(instance, &ci, NULL, &s);
    if (r != 0 || !s) {
        fprintf(stderr, "[vk] vkCreateMetalSurfaceEXT failed: %d\n", (int)r);
        return 0;
    }
    *surface = s;
    return 1;
}

/* MFi / Bluetooth game controller polling (maps GCExtendedGamepad to XInput bitmask used by main.c) */
int rt_ios_pad_read(int slot, uint16_t *buttons, float axes[6]) {
    if (slot < 0 || slot > 3) return 0;
    NSArray<GCController *> *ctrls = [GCController controllers];
    if ((NSUInteger)slot >= ctrls.count) return 0;
    GCExtendedGamepad *gp = ctrls[(NSUInteger)slot].extendedGamepad;
    if (!gp) return 0;
    uint16_t b = 0;
    if (gp.dpad.up.pressed)            b |= 0x0001;
    if (gp.dpad.down.pressed)          b |= 0x0002;
    if (gp.dpad.left.pressed)          b |= 0x0004;
    if (gp.dpad.right.pressed)         b |= 0x0008;
    if (gp.buttonMenu.pressed)         b |= 0x0010;
    if (gp.buttonOptions.pressed)      b |= 0x0020;
    if (gp.leftThumbstickButton.pressed)  b |= 0x0040;
    if (gp.rightThumbstickButton.pressed) b |= 0x0080;
    if (gp.leftShoulder.pressed)       b |= 0x0100;
    if (gp.rightShoulder.pressed)      b |= 0x0200;
    if (gp.buttonA.pressed)            b |= 0x1000;
    if (gp.buttonB.pressed)            b |= 0x2000;
    if (gp.buttonX.pressed)            b |= 0x4000;
    if (gp.buttonY.pressed)            b |= 0x8000;
    *buttons = b;
    axes[0] = gp.leftThumbstick.xAxis.value;
    axes[1] = -gp.leftThumbstick.yAxis.value;   /* iOS GCController Y is up-positive; Android is down-positive */
    axes[2] = gp.rightThumbstick.xAxis.value;
    axes[3] = -gp.rightThumbstick.yAxis.value;
    axes[4] = gp.leftTrigger.value;
    axes[5] = gp.rightTrigger.value;
    return 1;
}

/* ---------------- Native NSURLSession HTTP helpers (replaces posix_spawn curl/wget) ---------------- */
int rt_ios_http_get_file(const char *host, const char *path, const char *dest, int *out_http_code, long long *out_bytes) {
    @autoreleasepool {
        NSString *urlStr = [NSString stringWithFormat:@"https://%s%s", host, path];
        NSURL *url = [NSURL URLWithString:urlStr];
        if (!url) return -1;
        NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:30.0];
        [req setValue:@"Dalvik/2.1.0" forHTTPHeaderField:@"User-Agent"];
        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block NSData *respData = nil;
        __block NSInteger statusCode = 0;
        __block NSError *respErr = nil;
        NSURLSessionDataTask *task = [[NSURLSession sharedSession]
            dataTaskWithRequest:req
              completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                  respData = data;
                  respErr = error;
                  if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
                      statusCode = ((NSHTTPURLResponse *)response).statusCode;
                  }
                  dispatch_semaphore_signal(sem);
              }];
        [task resume];
        dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
        if (out_http_code) *out_http_code = (int)statusCode;
        if (respErr || !respData) return -1;
        if (statusCode >= 400) return 0;
        NSString *dstPath = [NSString stringWithUTF8String:dest];
        NSString *parent = [dstPath stringByDeletingLastPathComponent];
        [[NSFileManager defaultManager] createDirectoryAtPath:parent withIntermediateDirectories:YES attributes:nil error:nil];
        if (![respData writeToFile:dstPath atomically:YES]) return -1;
        if (out_bytes) *out_bytes = (long long)respData.length;
        return 1;
    }
}

long long rt_ios_http_range(const char *host, const char *path, long long from, long long to,
                            int (*sink)(void *, const uint8_t *, size_t), void *ud, int *out_http_code) {
    @autoreleasepool {
        NSString *urlStr = [NSString stringWithFormat:@"https://%s%s", host, path];
        NSURL *url = [NSURL URLWithString:urlStr];
        if (!url) return 0;
        NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:20.0];
        [req setValue:@"Dalvik/2.1.0" forHTTPHeaderField:@"User-Agent"];
        [req setValue:[NSString stringWithFormat:@"bytes=%lld-%lld", from, to] forHTTPHeaderField:@"Range"];
        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        __block NSData *respData = nil;
        __block NSInteger statusCode = 0;
        __block NSError *respErr = nil;
        NSURLSessionDataTask *task = [[NSURLSession sharedSession]
            dataTaskWithRequest:req
              completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
                  respData = data;
                  respErr = error;
                  if ([response isKindOfClass:[NSHTTPURLResponse class]]) {
                      statusCode = ((NSHTTPURLResponse *)response).statusCode;
                  }
                  dispatch_semaphore_signal(sem);
              }];
        [task resume];
        dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
        if (out_http_code) *out_http_code = (int)statusCode;
        if (respErr || !respData || statusCode >= 400) return 0;
        const uint8_t *bytes = (const uint8_t *)respData.bytes;
        size_t len = respData.length;
        size_t off = 0;
        while (off < len) {
            size_t chunk = (len - off > 16384) ? 16384 : (len - off);
            if (!sink(ud, bytes + off, chunk)) break;
            off += chunk;
        }
        return (long long)off;
    }
}

/* ---------------- Native AudioQueue backend (replaces SDL2 audio on iOS) ---------------- */
#define AQ_NBUFS 4
typedef struct {
    AudioQueueRef queue;
    AudioQueueBufferRef bufs[AQ_NBUFS];
    int free_idx[AQ_NBUFS];
    int nfree;
    int32_t frame_bytes;
    int32_t queued_frames;
    int started;
    pthread_mutex_t mu;
    pthread_cond_t cv;
} IosAudioDev;

static void aq_callback(void *ud, AudioQueueRef aq, AudioQueueBufferRef buf) {
    (void)aq;
    IosAudioDev *d = (IosAudioDev *)ud;
    int frames = (int)(buf->mAudioDataByteSize / (UInt32)d->frame_bytes);
    pthread_mutex_lock(&d->mu);
    d->queued_frames -= frames;
    if (d->queued_frames < 0) d->queued_frames = 0;
    for (int i = 0; i < AQ_NBUFS; i++) {
        if (d->bufs[i] == buf) {
            if (d->nfree < AQ_NBUFS) d->free_idx[d->nfree++] = i;
            break;
        }
    }
    pthread_cond_signal(&d->cv);
    pthread_mutex_unlock(&d->mu);
}

void *rt_ios_audio_open(int rate, int ch, int is_float, int burst_frames) {
    IosAudioDev *d = (IosAudioDev *)calloc(1, sizeof *d);
    if (!d) return NULL;
    d->frame_bytes = ch * (is_float ? 4 : 2);
    pthread_mutex_init(&d->mu, NULL);
    pthread_cond_init(&d->cv, NULL);

    AudioStreamBasicDescription fmt;
    memset(&fmt, 0, sizeof fmt);
    fmt.mSampleRate = (Float64)rate;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = (is_float ? kAudioFormatFlagIsFloat : kAudioFormatFlagIsSignedInteger) | kAudioFormatFlagIsPacked;
    fmt.mBytesPerPacket = (UInt32)d->frame_bytes;
    fmt.mFramesPerPacket = 1;
    fmt.mBytesPerFrame = (UInt32)d->frame_bytes;
    fmt.mChannelsPerFrame = (UInt32)ch;
    fmt.mBitsPerChannel = is_float ? 32 : 16;

    OSStatus st = AudioQueueNewOutput(&fmt, aq_callback, d, NULL, NULL, 0, &d->queue);
    if (st != noErr || !d->queue) {
        fprintf(stderr, "[audio] AudioQueueNewOutput failed: %d\n", (int)st);
        pthread_mutex_destroy(&d->mu);
        pthread_cond_destroy(&d->cv);
        free(d);
        return NULL;
    }
    UInt32 bsz = (UInt32)((burst_frames < 512 ? 512 : burst_frames) * d->frame_bytes);
    for (int i = 0; i < AQ_NBUFS; i++) {
        if (AudioQueueAllocateBuffer(d->queue, bsz, &d->bufs[i]) != noErr) {
            AudioQueueDispose(d->queue, true);
            pthread_mutex_destroy(&d->mu);
            pthread_cond_destroy(&d->cv);
            free(d);
            return NULL;
        }
        d->free_idx[d->nfree++] = i;
    }
    return d;
}

void rt_ios_audio_start(void *h) {
    IosAudioDev *d = (IosAudioDev *)h;
    if (!d) return;
    if (!d->started) { AudioQueueStart(d->queue, NULL); d->started = 1; }
}

void rt_ios_audio_stop(void *h) {
    IosAudioDev *d = (IosAudioDev *)h;
    if (!d) return;
    if (d->started) {
        AudioQueueStop(d->queue, true);
        d->started = 0;
        pthread_mutex_lock(&d->mu);
        d->queued_frames = 0;
        d->nfree = 0;
        for (int i = 0; i < AQ_NBUFS; i++) d->free_idx[d->nfree++] = i;
        pthread_mutex_unlock(&d->mu);
    }
}

int rt_ios_audio_queued_frames(void *h) {
    IosAudioDev *d = (IosAudioDev *)h;
    if (!d) return 0;
    pthread_mutex_lock(&d->mu);
    int q = d->queued_frames;
    pthread_mutex_unlock(&d->mu);
    return q;
}

int rt_ios_audio_enqueue(void *h, const void *pcm, int frames) {
    IosAudioDev *d = (IosAudioDev *)h;
    if (!d || frames <= 0) return 0;
    UInt32 nbytes = (UInt32)(frames * d->frame_bytes);
    pthread_mutex_lock(&d->mu);
    while (d->nfree == 0) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 50 * 1000000;
        if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
        if (pthread_cond_timedwait(&d->cv, &d->mu, &ts) != 0) {
            pthread_mutex_unlock(&d->mu);
            return 0; /* drop gracefully rather than hang */
        }
    }
    int idx = d->free_idx[--d->nfree];
    AudioQueueBufferRef buf = d->bufs[idx];
    if (nbytes > buf->mAudioDataBytesCapacity) nbytes = buf->mAudioDataBytesCapacity;
    memcpy(buf->mAudioData, pcm, nbytes);
    buf->mAudioDataByteSize = nbytes;
    d->queued_frames += (int)(nbytes / (UInt32)d->frame_bytes);
    pthread_mutex_unlock(&d->mu);
    return AudioQueueEnqueueBuffer(d->queue, buf, 0, NULL) == noErr ? 0 : -1;
}

void rt_ios_audio_close(void *h) {
    IosAudioDev *d = (IosAudioDev *)h;
    if (!d) return;
    AudioQueueDispose(d->queue, true);
    pthread_mutex_destroy(&d->mu);
    pthread_cond_destroy(&d->cv);
    free(d);
}
