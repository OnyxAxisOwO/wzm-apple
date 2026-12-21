/*
 * Local gameplay extension for the developer-signed iPhoneOS 202409120 build.
 * Only the app's own compiled menus are included. No socket, script console or
 * user-provided code. Layouts below belong to this one game build.
 */
#import <UIKit/UIKit.h>
#import <mach-o/dyld.h>
#import <pthread.h>
#import <stdatomic.h>
#import <stdint.h>
#import <sys/stat.h>
#include "LocalSources.h"

static uintptr_t game;
static _Atomic int active;
static FILE *journal;
static pthread_mutex_t logMutex = PTHREAD_MUTEX_INITIALIZER;
static CFTimeInterval firstTime;
#import <os/proc.h>
static void report(const char *format, ...) __attribute__((format(printf,1,2)));
static void report(const char *format, ...) {
    char text[1200]; va_list ap;
    va_start(ap,format);
    vsnprintf(text,sizeof text,format,ap);
    va_end(ap);
    pthread_mutex_lock(&logMutex);
    if (journal) { fprintf(journal,"%.3f %s\n",CFAbsoluteTimeGetCurrent()-firstTime,text); fflush(journal); }
    fprintf(stderr,"[LocalPlay] %s\n",text);
    pthread_mutex_unlock(&logMutex);
}

#include "MemoryPermission.inc"
static MemoryPermission memoryPermission;
#include "StartupLog.inc"
#include "GameLocale.inc"
#include "ContentCache.inc"

typedef struct {
    char reserved[32];
    uint64_t *base;
    uint64_t *top;
    uint64_t *limit;
} GameUI;
typedef struct {
    void (*getField)(GameUI *,int,const char *);
    void (*pushString)(GameUI *,const char *);
    int (*call)(GameUI *,int,int);
    const char *(*stringAt)(GameUI *,int,size_t *);
} UIAPI;
static UIAPI api;
static GameUI *currentUI(void) {
    return __atomic_load_n((GameUI **)(game + 0x06f0c590), __ATOMIC_ACQUIRE);
}
static bool checkUI(GameUI *ui) {
    if (!ui || ((uintptr_t)ui & 7)) return false;
    uintptr_t a=(uintptr_t)ui->base,b=(uintptr_t)ui->top,c=(uintptr_t)ui->limit;
    return a && ((a|b|c)&7)==0 && b>=a && b-a<0x10000 && c>=b && c-b<=0x200000;
}
#include "AssetPool.inc"
#include "Loading.inc"
#include "Profile.inc"
#include "NativeMenu.inc"
#include "Rebirth.inc"
enum { LPMaxState = 1024 * 1024 };
static NSString *savePath;
static NSData *localState;
static pthread_mutex_t stateMutex = PTHREAD_MUTEX_INITIALIZER;
static dispatch_queue_t saveQueue;
static _Atomic unsigned lpCountedMatchSerial;
static void readState(void) {
    NSFileManager *fm=NSFileManager.defaultManager;
    NSString *dir=[NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/LocalPlay"];
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL]) return;
    savePath=[dir stringByAppendingPathComponent:@"Profile.v1"];
    NSDictionary *attrs=[fm attributesOfItemAtPath:savePath error:NULL];
    if (![attrs.fileType isEqualToString:NSFileTypeRegular] || attrs.fileSize<5 || attrs.fileSize>LPMaxState) return;
    NSMutableData *data=[NSMutableData dataWithContentsOfFile:savePath];
    if (data.length<5 || data.length>LPMaxState || memcmp(data.bytes,"LP01\n",5) || memchr(data.bytes,0,data.length)) return;
    [data appendBytes:"" length:1];
    pthread_mutex_lock(&stateMutex);
    localState=data;
    pthread_mutex_unlock(&stateMutex);
    report("profile loaded %lu",(unsigned long)data.length-1);
}
static void writeStateAsync(NSData *raw) {
    if (!savePath || !raw || raw.length<5 || raw.length>LPMaxState || memcmp(raw.bytes,"LP01\n",5)) return;
    NSMutableData *withNul=[raw mutableCopy];
    [withNul appendBytes:"" length:1];
    pthread_mutex_lock(&stateMutex);
    localState=withNul;
    pthread_mutex_unlock(&stateMutex);
    NSString *path=savePath;
    NSData *payload=[raw copy];
    if (!saveQueue) return;
    dispatch_async(saveQueue,^{
        @autoreleasepool {
            if (![payload writeToFile:path options:NSDataWritingAtomic error:NULL])
                report("could not save local profile");
        }
    });
}
static bool isFunction(GameUI *ui) {
    return ((int64_t)ui->top[-1] >> 47)==-10;
}
static int menuCall(GameUI *ui,char *result,size_t capacity,NSData **profile) {
    *result=0;
    if (!checkUI(ui) || ui->limit-ui->top<12) return -1;
    if (lpScene==IOS_LOADING_MAP && !atomic_load_explicit(&lpForceEnterBypass,memory_order_acquire) &&
        *(uint32_t *)(game+0x73db8ac)==0 &&
        *(uint32_t *)(game+0x739ac00)!=9 && battleRoyale) {
        strcpy(result,"wait");
        return 0;
    }
    ptrdiff_t top=ui->top-ui->base;
    int rc=0;
    api.getField(ui,-10002,"LocalPlay310Sync");
    if (isFunction(ui)) {
        char options[128];
        unsigned gs=gameSerial;
        int counted=(gs && gs==lpCountedMatchSerial) ? 1 : 0;
        unsigned forceSeq=atomic_load_explicit(&lpForceEnterSeq,memory_order_acquire);
        snprintf(options,sizeof options,"%u,%d,%d,%d,%u,%u,%d,%u,%d,%u",
                 lpRev,lpUncapped?0:lpTarget,lpPreset,lpNative,lpFlags,lpWalk,(int)lpReturning,lpReload,counted,forceSeq);
        api.pushString(ui,options);
        api.pushString(ui,lpDisplayName().UTF8String);
        api.pushString(ui,ownMatch && hasHost && lpScene==IOS_PLAYING ? "1" : "0");
        rc=api.call(ui,3,1);
    } else {
        ui->top=ui->base+top;
        api.getField(ui,-10002,"loadstring");
        if (!isFunction(ui)) { ui->top=ui->base+top; return -2; }
        api.pushString(ui,menu_check);
        rc=api.call(ui,1,1);
        if (!rc && isFunction(ui)) {
            pthread_mutex_lock(&stateMutex);
            NSData *snapshot=localState;
            pthread_mutex_unlock(&stateMutex);
            api.pushString(ui,snapshot ? snapshot.bytes : "");
            // These callbacks implement fixed, local-only game operations.
            // Invoked strictly on the engine Main thread inside LUI's critical section.
            void (*pushCallback)(GameUI *,int (*)(GameUI *),int)=(void *)(game+0x4774338);
            pushCallback(ui,openLocalStage,0);
            pushCallback(ui,localPractice,0);
            pushCallback(ui,applyDisplayTarget,0);
            pushCallback(ui,islandDefaults,0);
            pushCallback(ui,prepareMatchPool,0);
            pushCallback(ui,resolveMapName,0);
            rc=api.call(ui,7,1);
        } else if (!rc) rc=-3;
    }
    if (ui->top>ui->base+top) {
        size_t n=0;
        const char *s=api.stringAt(ui,-1,&n);
        if (s && n) {
            const char *line=memchr(s,'\n',n);
            if (line) {
                size_t bytes=n-(line+1-s);
                if (!rc && bytes>=5 && bytes<=LPMaxState && !memcmp(line+1,"LP01\n",5))
                    *profile=[NSData dataWithBytes:line+1 length:bytes];
                n=line-s;
            }
            if (n>=capacity) n=capacity-1;
            memcpy(result,s,n); result[n]=0;
        }
    }
    ui->top=ui->base+top;
    return rc;
}
static void updateOnMain(void) {
    static GameUI *last;
    static int stable;
    static bool wasLoaded;
    static bool launchPoolPrepared;
    static int lastPlayed=-1;
    static char prior[512];
    static bool hookLogged;
    if (!hookLogged) { hookLogged=true; report("LUI Main hook active"); }
    if (!atomic_load(&active)) return;
    if (CFAbsoluteTimeGetCurrent()-firstTime < 10.0) return;
    GameUI *ui=currentUI();
    if (!ui || !checkUI(ui)) {
        last=NULL; stable=0; wasLoaded=false; launchPoolPrepared=false; prior[0]=0;
        return;
    }
    ptrdiff_t peekTop=ui->top-ui->base;
    api.getField(ui,-10002,"LocalPlay310Sync");
    bool loaded=isFunction(ui);
    ui->top=ui->base+peekTop;
    if (ui!=last || (wasLoaded && !loaded)) {
        // LUI_Restart reuses the same 50 MiB Lua pool address, so detect
        // both VM pointer changes and a wiped global table to arm the settle guard.
        last=ui; stable=0; wasLoaded=false; prior[0]=0;
    }
    if (!loaded && ++stable<9) return;
    NSData *profile=nil;
    char result[512]={0};
    int rc=menuCall(ui,result,sizeof result,&profile);
    if (!rc) {
        ptrdiff_t postTop=ui->top-ui->base;
        api.getField(ui,-10002,"LocalPlay310Sync");
        wasLoaded=isFunction(ui);
        ui->top=ui->base+postTop;
    }
    if (!rc && (lpScene==IOS_LOADING_MAP || lpScene==IOS_PLAYING) &&
        mapReturnedToFront(result,*(uint32_t *)(game+0x73db8ac),*(uint32_t *)(game+0x739ac00),*(int *)(game+0xbb5afb0))) {
        int code=currentLoadFailure();
        report("match returned to front end scene=%d error=%d pool=%u",lpScene,code,poolUsed());
        // Let the original error sheet or results page take all touches.
        strcpy(result,"binding match=idle");
    }
    if (!rc) {
        bool launching = strstr(result,"match=hosting") || strstr(result,"match=create") ||
                         strstr(result,"match=start") || strstr(result,"match=loading");
        if (launching && !launchPoolPrepared) {
            launchPoolPrepared=true;
            const char *mapPtr=strstr(result,"map=");
            prepareMapForLaunch(mapPtr);
        } else if (!launching && (strstr(result,"match=idle") || strstr(result,"game=1"))) {
            launchPoolPrepared=false;
        }
    }
    if (!rc && strstr(result,"game=1") && lpScene==IOS_LOADING_MAP &&
        !atomic_load_explicit(&lpForceEnterBypass,memory_order_acquire) &&
        (*(uint32_t *)(game+0x73db8ac)!=0 || *(uint32_t *)(game+0x739ac00)!=9 || !*(int *)(game+0xbb5afb0)))
        strcpy(result,"wait");
    if (!rc) {
        updateLoading(result);
        handleScene(result);
        if (lpScene==IOS_LOBBY) {
            restoreWeaponMapLimitOnMain();
            matchTuningPollOnMain();
        }
        const char *playedPtr=strstr(result," played=");
        if (playedPtr && lpScene==IOS_PLAYING) {
            int p=atoi(playedPtr+8);
            if (lastPlayed>=0 && p>lastPlayed && gameSerial) lpCountedMatchSerial=gameSerial;
            lastPlayed=p;
        } else if (lpScene!=IOS_PLAYING) {
            lastPlayed=-1;
        }
    }
    if (profile) writeStateAsync(profile);
    if (stable==9 || strcmp(prior,result)) {
        if (stable==9) ++stable;
        snprintf(prior,sizeof prior,"%s",result);
        report("menu status=%d %s",rc,rc ? "script error" : result);
    }
}
typedef int (*LPLuiHookFn)(void);
static _Atomic(LPLuiHookFn) lpOrigLuiHook;
static _Atomic bool lpLuiHookInstalled;
static int lpOnLuiFrame(void) {
    LPLuiHookFn orig=atomic_load_explicit(&lpOrigLuiHook,memory_order_acquire);
    int ret=orig ? orig() : 0;
    if (!atomic_load(&active) || !lpIsGameMainThread()) return ret;
    int lockDepth=*((volatile int *)(game+0x6f0c4d8));
    if (lockDepth<1 || lockDepth>2) return ret;
    static bool inHook;
    static CFTimeInterval lastRun;
    if (inHook) return ret;
    CFTimeInterval now=CACurrentMediaTime();
    if (now-lastRun<0.25) return ret;
    lastRun=now;
    inHook=true;
    @autoreleasepool { updateOnMain(); }
    inHook=false;
    return ret;
}
static bool installLuiMainHook(void) {
    if (atomic_load_explicit(&lpLuiHookInstalled,memory_order_acquire)) return true;
    void **slot=(void **)(game+0x9a9c830);
    void *expected=(void *)(game+0x433d128);
    if (__atomic_load_n(slot,__ATOMIC_ACQUIRE)!=expected) return false;
    atomic_store_explicit(&lpOrigLuiHook,(LPLuiHookFn)expected,memory_order_release);
    if (__atomic_compare_exchange_n(slot,&expected,(void *)lpOnLuiFrame,false,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED)) {
        atomic_store_explicit(&lpLuiHookInstalled,true,memory_order_release);
        report("LUI Main hook installed");
        return true;
    }
    return false;
}
static bool isTarget(void) {
    static const uint8_t expected[16]={0x33,0x3b,0x8e,0x6a,0xb5,0x78,0x30,0x76,0x85,0xa1,0xef,0x5a,0x81,0xa6,0xf4,0x83};
    const struct mach_header_64 *m=(const void *)_dyld_get_image_header(0);
    if (!m || m->magic != MH_MAGIC_64) return false;
    const struct load_command *p=(const void *)(m+1);
    for (uint32_t i=0;i<m->ncmds;i++) {
        if (p->cmd==LC_UUID && p->cmdsize==sizeof(struct uuid_command) &&
            !memcmp(expected,((const struct uuid_command *)p)->uuid,16)) {
            game=(uintptr_t)m;
            api=(UIAPI){(void *)(game+0x2558c58),(void *)(game+0x2558814),
                        (void *)(game+0x2ca6e4c),(void *)(game+0x2558468)};
            return true;
        }
        p=(const struct load_command *)((const uint8_t *)p+p->cmdsize);
    }
    return false;
}
static void startSession(void) {
    @autoreleasepool {
        beginJournal();
        reserveBootLabels();
        [NSURLProtocol registerClass:LocalCatalog.class];
        installFrameMeter();
        report("Metal observer ready");
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        @autoreleasepool {
            report("main queue ready");
            installLocalCatalog();
            startOverlay();
            readState();
            selectGameLanguage();
            report("lang=%s bundle=%s", NSLocale.preferredLanguages.firstObject.UTF8String, NSBundle.mainBundle.preferredLocalizations.firstObject.UTF8String);
            atomic_store(&active,1);
            NSNotificationCenter *nc=NSNotificationCenter.defaultCenter;
            [nc addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:nil
                usingBlock:^(NSNotification *n) { atomic_store(&active,1); report("active"); }];
            [nc addObserverForName:UIApplicationDidEnterBackgroundNotification object:nil queue:nil
                usingBlock:^(NSNotification *n) { atomic_store(&active,0); report("background"); }];
            [nc addObserverForName:UIApplicationDidReceiveMemoryWarningNotification object:nil queue:nil
                usingBlock:^(NSNotification *n) { report("memory warning available=%llu MiB",(unsigned long long)(os_proc_available_memory()>>20)); }];
            [nc addObserverForName:UIApplicationWillTerminateNotification object:nil queue:nil
                usingBlock:^(NSNotification *n) { report("will terminate"); }];
            saveQueue=dispatch_queue_create("com.onyxaxis.localplay.io",DISPATCH_QUEUE_SERIAL);
            if (!installLuiMainHook()) {
                static dispatch_source_t hookTimer;
                hookTimer=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,dispatch_get_main_queue());
                dispatch_source_set_timer(hookTimer,dispatch_time(DISPATCH_TIME_NOW,250*NSEC_PER_MSEC),250*NSEC_PER_MSEC,20*NSEC_PER_MSEC);
                dispatch_source_set_event_handler(hookTimer,^{
                    if (installLuiMainHook()) dispatch_source_cancel(hookTimer);
                });
                dispatch_resume(hookTimer);
            }
        }
    });
}

#include "LaunchRecovery.inc"
__attribute__((constructor)) static void startLocalPlay(void) {
    if (!isTarget()) return;
    @autoreleasepool {
        locateReports();
        memoryPermission=installedMemoryPermission();
        if (!deferForRecovery()) startSession();
    }
}
