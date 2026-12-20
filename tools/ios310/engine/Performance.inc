// The old iOS menu and its six metric selectors are shared with this build.
// Here frame times come from this app's Metal drawable presentation callbacks.
#import <QuartzCore/CAMetalLayer.h>
#import <QuartzCore/CAMetalDisplayLink.h>

#import <Metal/Metal.h>
#import <objc/runtime.h>
#import <os/proc.h>
#import <mach/mach.h>
#import <sys/resource.h>
#import <math.h>

static _Atomic int g_ios_draw_w, g_ios_draw_h;
enum { LPFrameSamples=256 };
typedef struct {
    pthread_mutex_t lock;
    double times[LPFrameSamples];
    unsigned count;
} FPSWindow;
static FPSWindow shownFrames={.lock=PTHREAD_MUTEX_INITIALIZER};
static FPSWindow drawableFrames={.lock=PTHREAD_MUTEX_INITIALIZER};
static _Atomic unsigned lpCallbacks,lpSkipped;
static _Atomic int lpClockSource;
static void recordFrame(FPSWindow *ring,double t) {
    if (!isfinite(t) || t<=0) return;
    pthread_mutex_lock(&ring->lock);
    unsigned n=ring->count;
    if (!n || t>ring->times[(n-1)%LPFrameSamples]) {
        ring->times[n%LPFrameSamples]=t;
        ring->count=n+1;
    }
    pthread_mutex_unlock(&ring->lock);
}
static void lpMeasure(FPSWindow *ring,double *fps,double *ms,double *peak) {
    *fps=*ms=*peak=0;
    double now=CACurrentMediaTime();
    pthread_mutex_lock(&ring->lock);
    unsigned n=ring->count;
    if (n>=2) {
        double end=ring->times[(n-1)%LPFrameSamples], start=end;
        unsigned intervals=0;
        if (now-end<1.1) {
            for (unsigned k=1;k<MIN(n,LPFrameSamples);k++) {
                double t=ring->times[(n-1-k)%LPFrameSamples];
                if (end-t>1.2 || start-t>0.8) break;
                *peak=fmax(*peak,(start-t)*1000);
                start=t;
                ++intervals;
            }
            if (intervals && end>start) {
                *fps=intervals/(end-start);
                *ms=1000.0*(end-start)/intervals;
            }
        }
    }
    pthread_mutex_unlock(&ring->lock);
}

static void lpFrameStats(double *fps,double *ms,double *peak) {
    lpMeasure(&shownFrames,fps,ms,peak);
    lpClockSource=*fps>0?1:0;
}
static void lpMeterNote(void) {
    static int samples;
    if (++samples>15 && samples%15) return;
    double fps,ms,peak;
    lpFrameStats(&fps,&ms,&peak);
    pthread_mutex_lock(&drawableFrames.lock);
    unsigned draws=drawableFrames.count;
    pthread_mutex_unlock(&drawableFrames.lock);
    report("Metal %.1f fps %.1f ms peak=%.1f source=%d draw=%u presented=%u skipped=%u",
           fps,ms,peak,lpClockSource,draws,lpCallbacks,lpSkipped);
}
// Only observe the game's renderer. Do not instrument unrelated UI layers or
// retain a drawable past its frame. This build uses CAMetalDisplayLink on
// current devices and the MTKView delegate on its older rendering path.
// Terrain and post-processing targets are tiled in 16-pixel blocks. Only
// trim the padding on the presentation layer after the renderer creates its
// full-size targets. Never enlarge a small framebuffer to claim native output.
static _Atomic int requestedSurfaceWidth,requestedSurfaceHeight;
static void fitPresentation(id<CAMetalDrawable> d) {
    static _Atomic bool changing;
    int width=requestedSurfaceWidth,height=requestedSurfaceHeight;
    if (width<=0 || height<=0 || changing) return;
    NSUInteger w=d.texture.width,h=d.texture.height;
    if (w==(NSUInteger)width && h==(NSUInteger)height) return;
    if (w!=(NSUInteger)((width+15)&~15) || h!=(NSUInteger)((height+15)&~15)) return;
    if (atomic_exchange(&changing,true)) return;
    CAMetalLayer *layer=d.layer;
    dispatch_async(dispatch_get_main_queue(),^{
        if (width==requestedSurfaceWidth && height==requestedSurfaceHeight &&
            CGSizeEqualToSize(layer.drawableSize,CGSizeMake(w,h))) {
            layer.drawableSize=CGSizeMake(width,height);
            report("Metal render %lux%lu -> display %dx%d",(unsigned long)w,(unsigned long)h,width,height);
        }
        changing=false;
    });
}

static void observeDrawable(id<CAMetalDrawable> d) {
    if (!atomic_load(&active) || !d) return;
    atomic_store(&g_ios_draw_w,(int)d.texture.width);
    atomic_store(&g_ios_draw_h,(int)d.texture.height);
    fitPresentation(d);
    recordFrame(&drawableFrames,CACurrentMediaTime());
    [d addPresentedHandler:^(id<MTLDrawable> shown) {
        // A skipped drawable has a zero timestamp. Callback delivery can
        // be batched and does not indicate when a frame reached the panel.
        double t=shown.presentedTime;
        if (t>0 && isfinite(t)) {
            ++lpCallbacks;
            recordFrame(&shownFrames,t);
        } else ++lpSkipped;
    }];
}
static void (*renderMetal)(id,SEL,id,id);

static void onMetalUpdate(id renderer,SEL sel,id display,id update) {
    if (@available(iOS 17.0,*)) {
        CAMetalDisplayLink *link=display;
        int scene=lpScene;
        if (scene!=IOS_STARTUP) {
            int panel=lpPanelRate>0?lpPanelRate:60;
            int target=lpUncapped ? panel : lpTarget;
            if (scene==IOS_LOADING_MAP && target>30) target=30;
            if (target>0) {
                CAFrameRateRange current=link.preferredFrameRateRange;
                int low=scene==IOS_PLAYING ? MIN(60,target) : MIN(30,target);
                if (current.minimum!=low || current.maximum!=target || current.preferred!=target)
                    link.preferredFrameRateRange=CAFrameRateRangeMake(low,target,target);
            }
        }
        observeDrawable([(CAMetalDisplayLinkUpdate *)update drawable]);
    }
    renderMetal(renderer,sel,display,update);
}
static void installFrameMeter(void) {
    for (NSString *name in @[@"DisplayLinkDelegate"]) {
        Class cls=NSClassFromString(name);
        if (!cls || [NSBundle bundleForClass:cls]!=NSBundle.mainBundle) continue;
        unsigned n=0;
        Method *methods=class_copyMethodList(cls,&n);
        for (unsigned i=0;i<n;i++) {
            Method m=methods[i];
            SEL sel=method_getName(m);
            if (!renderMetal && sel==NSSelectorFromString(@"metalDisplayLink:needsUpdate:") && method_getNumberOfArguments(m)==4) {
                renderMetal=(void *)method_getImplementation(m);
                method_setImplementation(m,(IMP)onMetalUpdate);
                report("presentation observer on %s metalDisplayLink",name.UTF8String);
            }
        }
        free(methods);
    }
}
static double lpCPU(int consumer,int *cores) {
    static double at,prev;
    struct rusage u={0};
    *cores=(int)MAX(1,NSProcessInfo.processInfo.activeProcessorCount);
    if (getrusage(RUSAGE_SELF,&u)) return 0;
    double total=u.ru_utime.tv_sec+u.ru_stime.tv_sec+
        (u.ru_utime.tv_usec+u.ru_stime.tv_usec)*0.000001;
    double now=CACurrentMediaTime();
    double v=at && now>at ? (total-prev)*100/(now-at) : 0;
    at=now;prev=total;
    return MAX(v,0);
}
static void lpMemory(double *mb,void *unused) {
    task_vm_info_data_t vm={0};
    mach_msg_type_number_t n=TASK_VM_INFO_COUNT;
    *mb=0;
    if (task_info(mach_task_self(),TASK_VM_INFO,(task_info_t)&vm,&n)==KERN_SUCCESS)
        *mb=(double)vm.phys_footprint/1048576.0;
}
