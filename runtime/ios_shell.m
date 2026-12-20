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
#include <errno.h>
#include <signal.h>
#include <os/proc.h>
#include <sys/utsname.h>
#include "ios_practice.h"
#include "ios_loading.h"
#include "ios_content.h"
#include "ios_device_profile.h"

extern int rt_wzm_main(int argc, char **argv);
#include "rt_input.h"
extern void rt_ios_on_drawable_resize(int dw, int dh, int hz);
extern void rt_pcache_save(void);
extern int rt_setting_int(const char *, const char *, int);
extern int rt_ios_quality_preset(void);
extern int rt_ios_native_resolution(void);
extern void rt_ios_request_quality(int,int);
extern void rt_ios_request_frame_options(int,int);
extern int rt_overlay_enabled(void);
static int g_boot_preset, g_boot_native;
static int g_boot_fallback;
static IOSDeviceProfile g_device_profile;
int rt_ios_low_memory(void) { return g_device_profile == IOS_PROFILE_LOW_MEMORY; }
int rt_ios_startup_compat(void) { return g_device_profile == IOS_PROFILE_STARTUP_COMPAT; }
static const char *iosEdition(void) {
    return rt_ios_startup_compat() ? "startup-compat" : rt_ios_low_memory() ? "low-memory" : "standard";
}
static NSString *iosPortVersion(void) {
    NSBundle *app = NSBundle.mainBundle;
    return [app objectForInfoDictionaryKey:@"WZMPortVersion"] ?:
           [app objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @"?";
}
static BOOL g_native_map_recovery, g_native_map_pending;
static void nativeMapPending(BOOL pending) {
    if (g_native_map_pending == pending) return;
    g_native_map_pending = pending;
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    if (pending) [prefs setInteger:g_boot_preset+1 forKey:@"nativeMapPending"];
    else [prefs removeObjectForKey:@"nativeMapPending"];
}
static double g_boot_time;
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

/* The on-screen trace consumes only counters. Keep raw lines in the
 * local log and never pass device paths or network traffic to UIKit. */
static int g_boot_stage, g_boot_error;
static FILE *g_log_file = NULL;

static void *stderr_tee_thread(void *arg) {
    int rfd = (int)(intptr_t)arg;
    char buf[4096];
    char line[512];
    size_t lpos = 0;
    for (;;) {
        ssize_t n = read(rfd, buf, sizeof(buf));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        if (g_log_file) {
            fwrite(buf, 1, (size_t)n, g_log_file);
            fflush(g_log_file);
        }
        if (rt_vk_frames_total() >= 10) continue;  /* no HUD parsing after boot */
        for (ssize_t i = 0; i < n; i++) {
            char ch = buf[i];
            if (ch == '\n' || lpos >= sizeof(line) - 1) {
                line[lpos] = '\0';
                int stage;
                if (sscanf(line,"[boot] stage %2d",&stage)==1 && stage>=1 && stage<=4)
                    __atomic_store_n(&g_boot_stage,stage,__ATOMIC_RELAXED);
                if (strstr(line,"FATAL") || strstr(line,"[crash]"))
                    __atomic_store_n(&g_boot_error,1,__ATOMIC_RELAXED);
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
        pthread_t th;
        if (pthread_create(&th, NULL, stderr_tee_thread, (void *)(intptr_t)pfd[0]) != 0) {
            close(pfd[0]);
            close(pfd[1]);
            return;
        }
        pthread_detach(th);
        dup2(pfd[1], STDERR_FILENO);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        setvbuf(stderr, NULL, _IOLBF, 0);
        setvbuf(stdout, NULL, _IOLBF, 0);
    }
}

#include "ios_diagnostic_summary.h"
#include "ios_diagnostics.inc"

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
    diagnosticsBegin();

    NSString *logPath = [docs stringByAppendingPathComponent:@"wzm_log.txt"];
    setup_logging_pipe([logPath UTF8String]);
    fprintf(stderr,"[ios] WZM v%s build %s (%s)\n",iosPortVersion().UTF8String,
            [[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] UTF8String],
            iosEdition());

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
        /* Identical ARM64 APKs are stored once. Keep the Documents alias
         * for the engine and still accept bundles with a distinct original. */
        if ([name isEqualToString:@"lab_original_split.apk"] && ![fm fileExistsAtPath:src])
            src = [bundleData stringByAppendingPathComponent:@"apks/split_config.arm64_v8a.apk"];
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

    /* Keep large, reproducible download data out of iCloud backups. An
     * optional pack can be provisioned separately or shipped in the bundle. */
    NSString *pack = [docs stringByAppendingPathComponent:@"wzm_streams.pack"];
    symlink_if_missing([bundleData stringByAppendingPathComponent:@"wzm_streams.pack"], pack);
    if ([[fm attributesOfItemAtPath:pack error:NULL].fileType isEqualToString:NSFileTypeRegular])
        [[NSURL fileURLWithPath:pack] setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:NULL];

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

    /* The four immutable bootstrap files are served directly from the
     * bundle. Player data and mutable download caches remain in Documents. */
    NSString *bootstrap = [bundleData stringByAppendingPathComponent:@"bootstrap"];
    BOOL seeded = [fm isReadableFileAtPath:[bootstrap stringByAppendingPathComponent:@"abb52c86.decoded"]];
    if (seeded) setenv("WZM_IOS_BOOT_FILES", bootstrap.fileSystemRepresentation, 1);
    BOOL local = seeded || ([fm fileExistsAtPath:pack] && [fm fileExistsAtPath:@"abb52c86.decoded"]);
    setenv("WZM_OFFLINE", rt_setting_int("launcher", "offline", local) ? "1" : "0", 0);
    fprintf(stderr,"[ios] content indexes=%d local=%s\n",seeded,getenv("WZM_OFFLINE"));
    if (rt_ios_low_memory()) {
        setenv("MVK_CONFIG_SHOULD_MAXIMIZE_CONCURRENT_COMPILATION", "0", 1);
        /* Seed new installs only. Updating to the universal IPA must not
         * reset an existing player's quality and frame rate choices. */
        if (rt_setting_int("graphics", "ios_quality", -1) < 0 &&
            rt_setting_int("graphics", "fps_limit", -1) < 0) {
            rt_ios_quality_preset(); /* seed before queuing the first profile */
            rt_ios_request_quality(0, 0);
            rt_ios_request_frame_options(30, -1);
        }
        fprintf(stderr, "[ios] low-memory mode, serialized pipeline compilation\n");
    }
    g_boot_preset = rt_ios_quality_preset();
    g_boot_native = rt_ios_native_resolution();
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    int mode = 1 + g_boot_preset + (g_boot_native ? 4 : 0);
    if ((g_boot_native || g_boot_preset == 2) && [prefs integerForKey:@"displayPending"] == mode) {
        g_boot_fallback = 1;
        g_boot_preset = 0;
        g_boot_native = 0;
        rt_ios_request_quality(0, 0);
        fprintf(stderr, "[ios] interrupted high-resolution startup, recovering at low resolution\n");
    } else if (g_boot_native && [prefs integerForKey:@"nativeMapPending"] == g_boot_preset+1) {
        /* A native surface can survive the lobby but fail as map assets
         * arrive. Keep the selected quality tier and the user's FPS cap. */
        g_native_map_recovery = YES;
        g_boot_fallback = 1;
        g_boot_native = 0;
        mode = 1 + g_boot_preset;
        rt_ios_request_quality(g_boot_preset, 0);
        fprintf(stderr, "[ios] interrupted map start, disabling native resolution\n");
    }
    [prefs removeObjectForKey:@"nativeMapPending"];
    if (g_boot_native || g_boot_preset == 2) [prefs setInteger:mode forKey:@"displayPending"];
    else [prefs removeObjectForKey:@"displayPending"];
    g_boot_time = CACurrentMediaTime();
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

        /* Metal's LZ4 mode prioritizes latency
         * when adding a new shader to the game's large pipeline cache. */
        { "MVK_CONFIG_SHADER_COMPRESSION_ALGORITHM", "3" },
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
@interface WZMGameView : UIView {
    UITouch *_slots[RT_MAX_PTR];
    CGPoint _lastPoint[RT_MAX_PTR];
}
@property (nonatomic, readonly) CAMetalLayer *metalLayer;
- (void)cancelAllTouches;
- (void)recoverMotion:(UIEvent *)event;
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
        self.exclusiveTouch = NO;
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

    /* Establish the physical surface just once per launch. Limit pixels
     * as well as the long edge so 4:3 iPads do not overshoot the budget. */
    const char *he = getenv("WZM_HIDPI");
    BOOL native = (he && *he) ? atoi(he) != 0 : g_boot_native;
    int limit = rt_setting_int("graphics", "ios_max_edge", 0);
    BOOL custom = limit >= 960 && limit <= 4096 && !g_boot_fallback;
    uint64_t ram = NSProcessInfo.processInfo.physicalMemory >> 20;
    if (!custom) limit = g_boot_preset == 0 ? (ram < 4800 ? 960 : 1152) :
                        g_boot_preset == 2 ? 2048 : 1664;
    CGFloat scale = nativeScale;
    if (!native) {
        scale = MIN(scale, (CGFloat)limit / MAX(sz.width,sz.height));
        if (!custom) {
            CGFloat pixels = g_boot_preset == 0 ? 720000 : g_boot_preset == 2 ? 2500000 : 1450000;
            scale = MIN(scale, sqrt(pixels / (sz.width * sz.height)));
        }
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
    int changed = (dw != g_ios_draw_w || dh != g_ios_draw_h || hz != g_ios_hz);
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
    for (int i = 0; i < RT_MAX_PTR; i++) {
        if (_slots[i] == t) return i;
    }
    if (!alloc) return -1;
    for (int i = 0; i < RT_MAX_PTR; i++) {
        if (_slots[i] == nil) { _slots[i] = t; return i; }
    }
    return -1;
}

- (void)sendTouches:(NSSet<UITouch *> *)touches action:(int)action event:(UIEvent *)event {
    CGSize bs = self.bounds.size;
    double sx = bs.width > 0 ? g_ios_draw_w / bs.width : 0;
    double sy = bs.height > 0 ? g_ios_draw_h / bs.height : 0;
    double age = CACurrentMediaTime() - event.timestamp;
    RtInputEv e = { .type = RT_IN_TOUCH, .action = action };
    for (UITouch *t in touches) {
        if (action==0 && t.view!=self) continue;  /* floating controls never own a game slot */
        int slot = [self slotForTouch:t allocate:(action == 0)];
        if (slot < 0) continue;
        CGPoint p = [t locationInView:self];
        CGPoint prev = _lastPoint[slot];
        if (action==1 && rt_ios_moved(p.x,p.y,prev.x,prev.y)) {
            /* A short drag can end before UIKit sends touchesMoved. */
            RtInputEv last={.type=RT_IN_TOUCH,.action=2,.id=slot,.moved=1u<<slot};
            last.move_x[slot]=(float)(p.x*sx);
            last.move_y[slot]=(float)(p.y*sy);
            rt_ios_count_touch(IOS_TOUCH_REPAIRED);
            rt_ios_push_touch(&last,age);
        }
        _lastPoint[slot]=p;
        e.id = slot;
        e.x = (float)(p.x * sx);
        e.y = (float)(p.y * sy);
        if (action == 2) {
            e.moved |= 1u << slot;
            e.move_x[slot] = e.x;
            e.move_y[slot] = e.y;
        } else {
            rt_ios_push_touch(&e, age);
            if (action == 1 || action == 3) _slots[slot] = nil;
        }
    }
    if (e.moved) rt_ios_push_touch(&e, age);
}

/* After normal dispatch, recover only movement not already forwarded for
 * an existing game finger. Never start a gesture here or take input from
 * the menu, a system gesture or a share sheet. */
- (void)recoverMotion:(UIEvent *)event {
    for (int slot=0;slot<RT_MAX_PTR;slot++) {
        UITouch *t=_slots[slot];
        if (!t || t.phase!=UITouchPhaseMoved || t.view!=self) continue;
        CGPoint p=[t locationInView:self], prev=_lastPoint[slot];
        if (!rt_ios_moved(p.x,p.y,prev.x,prev.y)) continue;
        rt_ios_count_touch(IOS_TOUCH_REPAIRED);
        [self sendTouches:[NSSet setWithObject:t] action:2 event:event];
    }
}

- (void)cancelAllTouches {
    for (int i = 0; i < RT_MAX_PTR; ++i) _slots[i] = nil;
    rt_ios_cancel_input();
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    /* Reconcile interrupted gestures before allocating another slot. */
    for (int i=0;i<RT_MAX_PTR;i++) {
        UITouch *old=_slots[i];
        if (old && (old.phase==UITouchPhaseCancelled || old.phase==UITouchPhaseEnded ||
                    [touches containsObject:old])) {
            [self sendTouches:[NSSet setWithObject:old] action:3 event:event];
        }
    }
    [self sendTouches:touches action:0 event:event];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [self sendTouches:touches action:2 event:event];
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    [self sendTouches:touches action:1 event:event];
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event {
    /* Android CANCEL ends the entire gesture. A system edge gesture may
     * take just one finger while the other thumb is still steering. */
    BOOL cancelled = NO;
    for (int i = 0; i < RT_MAX_PTR; ++i) {
        if (!_slots[i]) continue;
        if (![touches containsObject:_slots[i]]) {
            [self sendTouches:touches action:3 event:event];
            return;
        }
        cancelled = YES;
    }
    if (cancelled) [self cancelAllTouches];
}
@end

#include "ios_practice_ui.inc"

@interface WZMInputWindow : UIWindow
@end
@implementation WZMInputWindow
- (void)sendEvent:(UIEvent *)event {
    [super sendEvent:event];
    if (event.type!=UIEventTypeTouches || self.rootViewController.presentedViewController) return;
    UIView *view=self.rootViewController.viewIfLoaded;
    if ([view isKindOfClass:WZMGameView.class]) [(WZMGameView *)view recoverMotion:event];
}
@end

/* ---------------- ViewController & AppDelegate ---------------- */
@interface WZMViewController : UIViewController
@property (nonatomic, strong) WZMGameView *gameView;
@property (nonatomic, strong) NSTimer *hudTimer;
@property (nonatomic, strong) WZMPracticeMenu *practiceMenu;
@end

@implementation WZMViewController
- (void)loadView {
    self.gameView = [[WZMGameView alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.view = self.gameView;
}

- (void)viewDidLoad {
    [super viewDidLoad];
    UILabel *lbl = [[UILabel alloc] initWithFrame:self.view.bounds];
    lbl.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    lbl.userInteractionEnabled = NO;
    lbl.numberOfLines = 0;
    BOOL zh = diagChinese();
    lbl.textColor = UIColor.whiteColor;
    lbl.textAlignment = NSTextAlignmentCenter;
    lbl.font = [UIFont systemFontOfSize:15 weight:UIFontWeightMedium];
    lbl.text = zh ? @"正在启动游戏…" : @"Starting game…";
    [self.view addSubview:lbl];
    g_boot_label = lbl;
    self.practiceMenu = [[WZMPracticeMenu alloc] initWithHost:self.view];

    self.hudTimer = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer * _Nonnull t) {
        long long frames = rt_vk_frames_total();
        if (frames >= 10) {
            g_boot_label.hidden = YES;
            [NSUserDefaults.standardUserDefaults removeObjectForKey:@"displayPending"];
            [t invalidate];
            return;
        }
        long long pipelines = 0;
        g_boot_label.hidden = rt_ios_shader_progress(&pipelines)!=IOS_SHADER_IDLE;
        if (!g_boot_label.hidden) {
            int elapsed = (int)(CACurrentMediaTime() - g_boot_time);
            if (elapsed >= 5)
                g_boot_label.text = [NSString stringWithFormat:zh ?
                    @"正在启动游戏 · %d 秒\n首次启动可能需要几分钟，请勿退出。\n若意外退出，重开游戏可分享上次日志。" :
                    @"Starting game · %d s\nFirst launch may take a few minutes. Keep the app open.\nIf loading is interrupted, reopen to share the report.", elapsed];
            if (__atomic_load_n(&g_boot_error,__ATOMIC_RELAXED))
                g_boot_label.text = zh ? @"启动失败，请查看 wzm_log.txt" : @"Startup failed. See wzm_log.txt";
        }
    }];
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    [self.practiceMenu layout];
}
- (void)dealloc { [_practiceMenu stop]; }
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

/* AudioQueue objects are owned by the AAudio worker threads. A new session
 * generation tells each worker to discard queues invalidated during suspension. */
static unsigned g_audio_generation;
static int g_audio_interrupted;

unsigned rt_ios_audio_session(void) {
    if (__atomic_load_n(&g_ios_background, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&g_audio_interrupted, __ATOMIC_ACQUIRE)) return 0;
    return __atomic_load_n(&g_audio_generation, __ATOMIC_ACQUIRE);
}

static void activate_audio_session(unsigned retry) {
    AVAudioSession *session = AVAudioSession.sharedInstance;
    NSError *error = nil;
    if (![session setCategory:AVAudioSessionCategoryPlayback
                  withOptions:AVAudioSessionCategoryOptionMixWithOthers error:&error]) {
        fprintf(stderr, "[audio] session category failed: %s\n", error.localizedDescription.UTF8String);
    }
    if (![session setPreferredIOBufferDuration:256.0 / 48000.0 error:&error])
        fprintf(stderr, "[audio] preferred I/O duration rejected: %s\n", error.localizedDescription.UTF8String);
    if (![session setActive:YES error:&error]) {
        fprintf(stderr, "[audio] session activation failed: %s\n", error.localizedDescription.UTF8String);
        __atomic_store_n(&g_audio_interrupted, 1, __ATOMIC_RELEASE);
        unsigned generation = __atomic_load_n(&g_audio_generation, __ATOMIC_ACQUIRE);
        if (retry < 3) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC),
                                     dispatch_get_main_queue(), ^{
            if (!__atomic_load_n(&g_ios_background, __ATOMIC_ACQUIRE) &&
                generation == __atomic_load_n(&g_audio_generation, __ATOMIC_ACQUIRE))
                activate_audio_session(retry + 1);
        });
        return;
    }
    fprintf(stderr, "[audio] session active: %s, %.0f Hz, system volume %.2f, I/O %.2f ms\n",
            session.currentRoute.outputs.firstObject.portType.UTF8String ?: "no output",
            session.sampleRate, session.outputVolume, session.IOBufferDuration * 1000);
    __atomic_add_fetch(&g_audio_generation, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&g_audio_interrupted, 0, __ATOMIC_RELEASE);
}

@interface WZMAppDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@property (nonatomic) BOOL started;
@end

@implementation WZMAppDelegate
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions {
    (void)launchOptions;
    signal(SIGPIPE, SIG_IGN);
    struct utsname model = {0};
    uname(&model);
    g_device_profile = iosDeviceProfile(model.machine, NSProcessInfo.processInfo.physicalMemory,
        [[NSBundle.mainBundle objectForInfoDictionaryKey:@"WZMXRTest"] boolValue],
        [[NSBundle.mainBundle objectForInfoDictionaryKey:@"WZMStartupTest"] boolValue]);
    self.window = [[WZMInputWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
#ifndef WZM_RELEASE
    if (getenv("WZM_AIR_VALIDATE")) { [self startGame]; return YES; }
#endif
    if ([NSUserDefaults.standardUserDefaults boolForKey:@"unfinishedLoad"] && diagHasReport(NO)) {
        WZMRecovery *recovery = [[WZMRecovery alloc] init];
        __weak WZMAppDelegate *owner=self;
        recovery.resume = ^{ [owner startGame]; };
        self.window.rootViewController = recovery;
        [self.window makeKeyAndVisible];
    } else [self startGame];
    return YES;
}
- (void)startGame {
    if (self.started) return;
    self.started = YES;
    UIApplication *application = UIApplication.sharedApplication;
    application.idleTimerDisabled = YES;
    setup_ios_sandbox_and_env();

    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    [center addObserver:self selector:@selector(audioSessionChanged:)
                   name:AVAudioSessionInterruptionNotification object:nil];
    [center addObserver:self selector:@selector(audioSessionChanged:)
                   name:AVAudioSessionMediaServicesWereResetNotification object:nil];

    self.window.rootViewController = [[WZMViewController alloc] init];
    [self.window makeKeyAndVisible];
    if (application.applicationState == UIApplicationStateActive) activate_audio_session(0);
    diagSample(CACurrentMediaTime(),"start");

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
}

- (void)audioSessionChanged:(NSNotification *)note {
    if ([note.name isEqualToString:AVAudioSessionInterruptionNotification] &&
        [note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeBegan) {
        __atomic_store_n(&g_audio_interrupted, 1, __ATOMIC_RELEASE);
        __atomic_add_fetch(&g_audio_generation, 1, __ATOMIC_RELEASE); /* cancel pending activation retries */
    } else if (!__atomic_load_n(&g_ios_background, __ATOMIC_ACQUIRE)) {
        activate_audio_session(0);
    }
}

- (void)applicationWillResignActive:(UIApplication *)application {
    (void)application;
    if (!self.started) return;
    nativeMapPending(NO);
    [(WZMGameView *)self.window.rootViewController.view cancelAllTouches];
    __atomic_store_n(&g_ios_background, 1, __ATOMIC_RELEASE);
}
- (void)applicationDidEnterBackground:(UIApplication *)application {
    (void)application;
    if (!self.started) return;
    __atomic_store_n(&g_ios_background, 1, __ATOMIC_RELEASE);
    diagSample(CACurrentMediaTime(),"background");
    rt_pcache_save();
    rt_log_flush();
}
- (void)applicationDidBecomeActive:(UIApplication *)application {
    (void)application;
    if (!self.started) return;
    activate_audio_session(0);
    [self.window.rootViewController.view setNeedsLayout];
    __atomic_store_n(&g_ios_background, 0, __ATOMIC_RELEASE);
}
- (void)applicationWillTerminate:(UIApplication *)application {
    (void)application;
    if (!self.started) return;
    rt_pcache_save();
    rt_log_flush();
}
- (void)applicationDidReceiveMemoryWarning:(UIApplication *)application {
    (void)application;
    if (self.started) diagSample(CACurrentMediaTime(),"memory-warning");
}
@end

int main(int argc, char **argv) {
    g_saved_argc = argc;
    g_saved_argv = argv;
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([WZMAppDelegate class]));
    }
}

/* ---------------- C Bridge API for the runtime ---------------- */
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
    /* Called on a long-lived C thread without UIKit's run-loop pool. */
    @autoreleasepool {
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
}

/* ---------------- Native NSURLSession HTTP helpers (replaces posix_spawn curl/wget) ---------------- */
static long long ios_received;
static int ios_content_error;
long long rt_ios_content_bytes(void) { return __atomic_load_n(&ios_received,__ATOMIC_RELAXED); }
int rt_ios_content_error(void) { return __atomic_load_n(&ios_content_error,__ATOMIC_RELAXED); }
static void contentReceived(long long bytes, int error) {
    if (bytes>0) __atomic_fetch_add(&ios_received,bytes,__ATOMIC_RELAXED);
    __atomic_store_n(&ios_content_error,error,__ATOMIC_RELAXED);
    if (error) {
        static int attempts;
        if (__atomic_fetch_add(&attempts,1,__ATOMIC_RELAXED)<24)
            fprintf(stderr,"[content] transfer failed code=%d received=%lld\n",error,rt_ios_content_bytes());
    }
}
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
        if (respErr || !respData || statusCode!=200) {
            contentReceived(0,(int)(respErr ? respErr.code : statusCode ?: -1));
            return statusCode>=400 ? 0 : -1;
        }
        NSString *dstPath = [NSString stringWithUTF8String:dest];
        NSString *parent = [dstPath stringByDeletingLastPathComponent];
        [[NSFileManager defaultManager] createDirectoryAtPath:parent withIntermediateDirectories:YES attributes:nil error:nil];
        if (![respData writeToFile:dstPath atomically:YES]) { contentReceived(0,-3003); return -1; }
        contentReceived((long long)respData.length,0);
        if (out_bytes) *out_bytes = (long long)respData.length;
        return 1;
    }
}

long long rt_ios_http_range(const char *host, const char *path, long long from, long long to,
                            int (*sink)(void *, const uint8_t *, size_t), void *ud, int *out_http_code) {
    @autoreleasepool {
        /* One request can span an entire 140 MB aggregate. Only hand the
         * installer verified ranges, and never retain several packs in RAM. */
        if (from<0 || to<from) return 0;
        if (to-from >= 4*1024*1024) to=from+4*1024*1024-1;
        NSString *urlStr = [NSString stringWithFormat:@"https://%s%s", host, path];
        NSURL *url = [NSURL URLWithString:urlStr];
        if (!url) return 0;
        NSMutableURLRequest *req = [NSMutableURLRequest requestWithURL:url
                                                           cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                                       timeoutInterval:20.0];
        [req setValue:@"Dalvik/2.1.0" forHTTPHeaderField:@"User-Agent"];
        [req setValue:[NSString stringWithFormat:@"bytes=%lld-%lld", from, to] forHTTPHeaderField:@"Range"];
        dispatch_semaphore_t sem = dispatch_semaphore_create(0);
        [req setValue:@"identity" forHTTPHeaderField:@"Accept-Encoding"];
        __block NSData *respData = nil;
        __block int statusCode = 0, failure = 0;
        NSURLSessionDownloadTask *task = [[NSURLSession sharedSession]
            downloadTaskWithRequest:req
              completionHandler:^(NSURL *location, NSURLResponse *response, NSError *error) {
                  NSHTTPURLResponse *http=[response isKindOfClass:NSHTTPURLResponse.class] ? (id)response : nil;
                  statusCode=(int)http.statusCode;
                  NSString *range=[http valueForHTTPHeaderField:@"Content-Range"];
                  NSNumber *size=nil;
                  if (!error && [location getResourceValue:&size forKey:NSURLFileSizeKey error:nil] &&
                      ios_valid_range(statusCode,range.UTF8String,from,to,size.unsignedLongLongValue)) {
                      respData=[NSData dataWithContentsOfURL:location options:NSDataReadingMappedIfSafe error:nil];
                      if (respData.length!=size.unsignedLongLongValue) respData=nil;
                  }
                  if (!respData) failure=(int)(error ? error.code : statusCode>=400 ? statusCode : -1011);
                  dispatch_semaphore_signal(sem);
              }];
        [task resume];
        if (dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,60*NSEC_PER_SEC))) {
            [task cancel]; contentReceived(0,-1001); return 0;
        }
        if (out_http_code) *out_http_code = (int)statusCode;
        if (failure || !respData) { contentReceived(0,failure); return 0; }
        contentReceived((long long)respData.length,0);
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
