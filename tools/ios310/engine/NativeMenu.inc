// Main-thread UIKit controls. Only the isolated application uses these keys.
// Buttons report their state via a fixed, numeric interface to the local UI.
#include "ios_practice.h"
enum { IOS_STARTUP, IOS_LOBBY, IOS_LOADING_MAP, IOS_PLAYING };
static _Atomic unsigned lpReload;
static void reloadOverlay(NSInteger index);
static _Atomic int lpScene, lpTarget, lpPreset, lpNative, lpMonitor;
static _Atomic bool lpUncapped;
static _Atomic bool lpPreset0ManualFps;
static _Atomic int lpPanelRate;
static _Atomic unsigned lpRev;
static void matchTuningPollOnMain(void);
static void matchTuningTick(bool ready);
static void matchTuningStop(void);
#define LP_MATCH_TUNING_POLL() matchTuningPollOnMain()
#define LP_MATCH_TUNING_TICK(ready) matchTuningTick(ready)
#define LP_MATCH_TUNING_STOP() matchTuningStop()
#include "Performance.inc"
#include "DisplaySize.inc"
static _Atomic unsigned lpFlags, lpWalk, lpSupported;
#include "Drills.inc"

static CGRect lastBounds;
static CFTimeInterval bootTime;

static NSString *iosPortVersion(void) { return NSBundle.mainBundle.infoDictionary[@"WZMPortVersion"] ?: @"unknown"; }
#include "VersionLabel.inc"
static _Atomic int lpMapPicker;
const char *rt_game_lang(void) { return "zh"; }
int rt_gfx_fps_limit(void) { return lpUncapped ? lpPanelRate : lpTarget; }
#include "MatchSmooth.inc"
static int rt_ios_native_resolution(void) { return lpNative; }
static int rt_ios_quality_preset(void) { return lpPreset; }
static int rt_overlay_enabled(void) { return lpMonitor; }
unsigned rt_practice_status(void) {
    return (lpFlags & lpSupported) | (lpScene==IOS_PLAYING && hasHost ? PRACTICE_READY:PRACTICE_WAIT);
}
unsigned rt_practice_speed_percent(void) { return lpWalk; }
void rt_practice_speed(unsigned speed) { lpWalk=(speed==150 || speed==200)?speed:125; }
void rt_practice_set(unsigned option,int enabled) {
    if (!option || (option & lpSupported)!=option) return;
    if (enabled) atomic_fetch_or(&lpFlags,option);else atomic_fetch_and(&lpFlags,~option);
}
static int panelHz(void) {
    int maxRate=(int)playWindow().windowScene.screen.maximumFramesPerSecond;
    return maxRate>=60?maxRate:60;
}
static void rt_ios_request_frame_options(int target,int meter) {
    NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
    if (target==-2 || target==0 || target==30 || target==60 || target==90 || target==120) {
        lpPanelRate=panelHz();
        lpUncapped=(target==0);
        if (target>0) {
            lpTarget=MIN(target,lpPanelRate);
            [prefs setInteger:lpTarget forKey:@"lp.target"];
            if (lpPreset==0) lpPreset0ManualFps=true;
        }
        [prefs setBool:lpUncapped forKey:@"lp.uncapped"];
        ++lpRev;
    }
    if (meter==0 || meter==1) {
        lpMonitor=meter;
        [prefs setBool:meter forKey:@"lp.meter"];
    }
}
static void rt_ios_request_quality(int preset,int full) {
    if (preset<0 || preset>2) return;
    NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
    int prevPreset=lpPreset;
    lpPreset=preset;
    [prefs setInteger:preset forKey:@"lp.quality"];
    if (full>=0) {
        // Explicit toggle of the Native Resolution switch.
        lpNative=(preset>0 && full);
        [prefs setBool:lpNative forKey:@"lp.full"];
    } else if (preset==0) {
        // Switching to Ultra Low lowers active output/FPS without wiping the user's
        // saved lp.full / lp.target / lp.uncapped preferences in NSUserDefaults.
        lpNative=0;
        lpTarget=30;
        lpUncapped=false;
        lpPreset0ManualFps=false;
    } else {
        lpNative=[prefs boolForKey:@"lp.full"];
        if (prevPreset==0 && !lpPreset0ManualFps) {
            lpPanelRate=panelHz();
            int saved=(int)[prefs integerForKey:@"lp.target"];
            lpTarget=MIN(saved==30 || saved==60 || saved==90 || saved==120 ? saved : 60, lpPanelRate);
            lpUncapped=[prefs boolForKey:@"lp.uncapped"];
        }
    }
    ++lpRev;
}
static BOOL diagHasReport(BOOL prior) {
    NSString *path=prior?briefPrevious:briefCurrent;
    return path.length && [NSFileManager.defaultManager fileExistsAtPath:path];
}
static void diagSample(CFTimeInterval now,const char *reason) {
    if (!briefCurrent) return;
    double fps,ms,peak,ram;
    lpFrameStats(&fps,&ms,&peak);
    lpMemory(&ram,NULL);
    report("%s %s %.0fs Metal %dx%d %.1f FPS %.1f ms 内存 %.0f MiB 可用 %.0f MiB 画质 %d 目标 %d 无上限 %d",
        reason,[@[@"启动",@"菜单",@"载入地图",@"本地对局"][MIN(3,MAX(0,lpScene))] UTF8String],now-bootTime,
        (int)g_ios_draw_w,(int)g_ios_draw_h,fps,ms,ram,os_proc_available_memory()/1048576.0,(int)lpPreset,rt_gfx_fps_limit(),(int)lpUncapped);
}
#include "ShareReport.inc"
#include "BootStatus.inc"
static void shareReport(UIViewController *vc,BOOL previous,BOOL zh) {
    if (diagHasReport(previous)) presentReport(vc,previous?briefPrevious:briefCurrent,previous);
}
static _Atomic bool battleRoyale;
static BOOL appleLook;
static void rebuildTheme(NSInteger index);
#include "LocalOverlay.h"
#include "FrontEnd.inc"
static WZMPracticeMenu *overlayMenu;
static void overlayAttach(void) {
    UIWindow *host=playWindow();
    if (host) {
        lpPanelRate=panelHz();
        lpTarget=MIN(lpTarget,lpPanelRate);
    }
    showPortVersion(host);
    refreshDisplayTarget();
    if (overlayMenu) return;
    if (!host || lpScene==IOS_STARTUP) return;
    overlayMenu=[[WZMPracticeMenu alloc] initWithHost:host];
    report("menu installed target=%d display=%d",lpTarget,lpPanelRate);
}
static void rebuildTheme(NSInteger index) {
    if (!overlayMenu || !playWindow()) return;
    [overlayMenu detach];
    overlayMenu=nil;
    overlayAttach();
    [overlayMenu reopen:index];
}
static void reloadOverlay(NSInteger index) {
    if (lpScene!=IOS_LOBBY && lpScene!=IOS_PLAYING) return;
    UIWindow *host=playWindow();
    if (!host || !overlayMenu) return;
    [overlayMenu detach];
    overlayMenu=nil;
    overlayAttach();
    [overlayMenu reopen:index];
    unsigned request=atomic_fetch_add(&lpReload,1)+1;
    report("menu rebuilt id=%u scene=%d",request,lpScene);
}
static void startOverlay(void) {
    lpSupported=kPracticeControls;
    showPortVersion(playWindow());
    refreshDisplayTarget();
    bootTime=CACurrentMediaTime();
    NSUserDefaults *d=NSUserDefaults.standardUserDefaults;
    [d registerDefaults:@{@"lp.target":@60,@"lp.meter":@YES,@"lp.quality":@1,@"lp.full":@NO,
                         @"lp.corner":@4,@"practiceRight":@YES,@"practiceY":@0.535}];
    lpPanelRate=panelHz();
    int saved=(int)[d integerForKey:@"lp.target"];
    lpTarget=saved==30 || saved==60 || saved==90 || saved==120 ? saved : 60;
    lpUncapped=[d boolForKey:@"lp.uncapped"];
    lpPreset=MAX(0,MIN(2,(int)[d integerForKey:@"lp.quality"]));
    lpNative=lpPreset>0 && [d boolForKey:@"lp.full"];
    lpRev=1;
    lpMonitor=[d boolForKey:@"lp.meter"];
    CGSize screen=panelPixels();
    report("屏幕 %.0fx%.0f 原生请求=%d",screen.width,screen.height,(int)lpNative);
    diagSample(bootTime,"init");
    watchBootPage();
    for (int i=1;i<=7;i++) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,i*NSEC_PER_SEC/2),dispatch_get_main_queue(),^{
            if (lpScene==IOS_STARTUP) diagSample(CACurrentMediaTime(),"boot");
        });
    }
    [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidBecomeActiveNotification object:nil
        queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *n) { overlayAttach(); }];
    [NSTimer scheduledTimerWithTimeInterval:4 repeats:YES block:^(NSTimer *timer) {
        if (!atomic_load(&active)) return;
        overlayAttach();
        lpMeterNote();
        diagSample(CACurrentMediaTime(),"active");
    }];
}
static void handleScene(const char *status) {
    lpMapPicker=strstr(status," picker=1")!=NULL;
    if (strstr(status," map="))
        battleRoyale=strstr(status,"map=mp_mgl_escape4") || strstr(status,"map=mp_mgl_verdansk");
    int before=lpScene;
    int scene=before;
    if (strstr(status,"game=1")) scene=IOS_PLAYING;
    else if (strstr(status,"match=loading")) scene=IOS_LOADING_MAP;
    else if (strstr(status,"ui=MainMenuMobile") || strstr(status,"match=idle")) scene=IOS_LOBBY;
    if (before!=scene) {
        practiceScene(before,scene);
        if (scene==IOS_PLAYING) resetLocalStage();
        if (scene==IOS_PLAYING || scene==IOS_LOBBY) {
            atomic_store_explicit(&lpForceEnterBypass,false,memory_order_release);
            atomic_store_explicit(&lpMapForceDismissed,false,memory_order_release);
        }
        if (before==IOS_PLAYING && scene==IOS_LOBBY) lpFlags=0;
        lpScene=scene;
        atomic_store_explicit(&lpCrashScene,scene,memory_order_relaxed);
        matchTuningScene(before,scene);
        dispatch_async(dispatch_get_main_queue(),^{ overlayAttach();diagSample(CACurrentMediaTime(),"scene"); });
    }
}
