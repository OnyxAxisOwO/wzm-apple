#include "PanelPixels.h"
static CGSize panelPixels(void) {
    UIWindow *w=playWindow();
    UIScreen *screen=w.windowScene.screen;
    CGSize size=screen.nativeBounds.size;
    if (!screen) return CGSizeZero;
    struct utsname hw={0};
    uname(&hw);
    PixelSize pixels=nativePanel(hw.machine,(int)size.width,(int)size.height);
    return CGSizeMake(pixels.width,pixels.height);
}
static NSString *pixelReadout(BOOL requested) {
    CGSize screen=panelPixels();
    int w=g_ios_draw_w,h=g_ios_draw_h;
    if (!w || !h || !screen.width || !screen.height) return @"正在读取屏幕和游戏输出尺寸…";
    NSString *mode=!requested ? @"自动" : (w==screen.width && h==screen.height ? @"原生" : @"未达原生");
    return [NSString stringWithFormat:@"屏幕 %.0f×%.0f  ·  输出 %d×%d  ·  %@",screen.width,screen.height,w,h,mode];
}

// All render state offsets belong to the exact 202409120 executable validated
// by isTarget() and by the build script. Request the renderer's normal resize
// path, leaving UIKit point geometry and input coordinates alone.
// The old engine asks its display input for the game window extent every
// frame. Keep the actual UIKit window, touch and safe-area geometry intact.
// Only the 202409120 renderer reads this separate, tile-aligned extent.
@interface LPDisplayGeometry : NSObject
@property(nonatomic,weak) UIWindow *source;
@property(nonatomic) CGSize extent;
@end
@implementation LPDisplayGeometry
- (CGRect)frame {
    CGRect frame=self.source.frame;
    if (frame.size.width>=frame.size.height && self.extent.width>0) frame.size=self.extent;
    return frame;
}
- (UIWindowScene *)windowScene { return self.source.windowScene; }
- (UIViewController *)rootViewController { return self.source.rootViewController; }
- (id)forwardingTargetForSelector:(SEL)sel { return self.source; }
@end
static LPDisplayGeometry *renderGeometry;
static _Atomic int lpPixelWidth,lpPixelHeight;
static void refreshDisplayTarget(void) {
    UIWindow *window=playWindow();
    if (!window || !window.windowScene.screen) return;
    CGSize pixels=panelPixels();
    CGFloat scale=window.windowScene.screen.nativeScale;
    if (pixels.width<640 || pixels.height<480 || scale<1 || scale>4 ||
        pixels.width>4096 || pixels.height>4096) return;
    if (renderGeometry.source && renderGeometry.source!=window) return;
    if (!renderGeometry) renderGeometry=[LPDisplayGeometry new];
    renderGeometry.source=window;
    renderGeometry.extent=CGSizeMake((((int)pixels.width+15) & ~15)/scale,(((int)pixels.height+15) & ~15)/scale);
    lpPixelWidth=(int)pixels.width;
    lpPixelHeight=(int)pixels.height;
}
static int applyDisplayTarget(GameUI *ui) {
    static int savedMode=-1;
    static bool applied;
    static CFTimeInterval changed;
    static unsigned resets,revision;
    static int lastScene;
    if (ui!=currentUI()) return 0;
#ifdef LP_MATCH_TUNING_POLL
    LP_MATCH_TUNING_POLL();
#endif
    if (!active || (lpScene!=IOS_LOBBY && lpScene!=IOS_PLAYING)) return 0;
    const bool want=lpNative;
    if (!want && !applied) return 0;
    char thread[40]={0};
    if (pthread_getname_np(pthread_self(),thread,sizeof thread) || strcmp(thread,"Main")) return 0;
    int width=lpPixelWidth,height=lpPixelHeight;
    if (width<=0 || height<=0) return 0;
    int *option=*(int **)(game+0x6353558);
    if (!option || !renderGeometry) return 0;
    int *mode=option+14;
    uintptr_t *windowSlot=(void *)(game+0x9a9c868);
    uintptr_t owner=(uintptr_t)(__bridge void *)renderGeometry.source;
    uintptr_t geometry=(uintptr_t)(__bridge void *)renderGeometry;
    if (!owner) return 0;
    CFTimeInterval now=CACurrentMediaTime();
    // Changing the FPS option can reapply the engine's resolution preset.
    // Bound retries per explicit setting change or new scene, not per launch.
    unsigned next=lpRev;
    int scene=lpScene;
    if (next!=revision || lastScene!=scene) {
        resets=0;
        revision=next;
        lastScene=scene;
    }
    if (want) {
        int current=__atomic_load_n(mode,__ATOMIC_RELAXED);
        if (current<0 || current>8) return 0;
        if (applied) {
            // The graphics preset can reapply its scale a frame after the
            // menu action, or again on deployment. Allow time for that
            // change to finish. Never continually resubmit a rejected mode.
            if (!current || now-changed<0.45 || resets>=3) return 0;
            if (__atomic_load_n(windowSlot,__ATOMIC_ACQUIRE)!=geometry) return 0;
            ++resets;
        } else {
            savedMode=current;
            uintptr_t orig=owner;
            if (!__atomic_compare_exchange_n(windowSlot,&orig,geometry,false,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED)) return 0;
            resets=0;
        }
        __atomic_store_n(mode,0,__ATOMIC_RELEASE);
        requestedSurfaceWidth=width;
        requestedSurfaceHeight=height;
        applied=true;
    } else {
        requestedSurfaceWidth=0;
        requestedSurfaceHeight=0;
        __atomic_compare_exchange_n(windowSlot,&geometry,owner,false,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
        __atomic_store_n(mode,savedMode,__ATOMIC_RELEASE);
        applied=false;
    }
    changed=now;
    __atomic_fetch_or((uint32_t *)(game+0x9f38d30),0x40,__ATOMIC_RELEASE);
    report("request display native=%d panel=%dx%d previous=%d",applied,width,height,savedMode);
    return 0;
}
