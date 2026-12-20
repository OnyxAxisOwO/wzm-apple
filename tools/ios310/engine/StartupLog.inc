// The native engine may exit before the first UIKit timer or the lobby.
// Use one append-only report per run so the Files app and share sheet agree.
#import <sys/utsname.h>
#import <sys/ucontext.h>
#import <dlfcn.h>
#import <signal.h>
#import <unistd.h>
#import <fcntl.h>
static NSString *briefCurrent,*briefPrevious;
static volatile sig_atomic_t crashFD=-1;
static uintptr_t lpImageBase;
static _Atomic int lpCrashScene;

// Async-signal-safe bounded writer into a stack buffer. No locks, snprintf,
// Objective-C or heap allocation on a faulting thread. Preserve iOS reporting.
typedef struct { char buf[1024]; size_t len; } CrashBuf;
static void cbPut(CrashBuf *b,const char *s) {
    while (*s && b->len<sizeof b->buf) b->buf[b->len++]=*s++;
}
static void cbHex(CrashBuf *b,uint64_t v) {
    static const char hex[]="0123456789abcdef";
    cbPut(b,"0x");
    char tmp[16]; int n=0;
    do { tmp[n++]=hex[v&15]; v>>=4; } while (v && n<16);
    while (n>0 && b->len<sizeof b->buf) b->buf[b->len++]=tmp[--n];
}
static void cbDec(CrashBuf *b,uint64_t v) {
    char tmp[24]; int n=0;
    do { tmp[n++]=(char)('0'+(v%10)); v/=10; } while (v && n<24);
    while (n>0 && b->len<sizeof b->buf) b->buf[b->len++]=tmp[--n];
}
static void cbAddr(CrashBuf *b,uintptr_t addr) {
    if (game && addr>=game && addr<game+0x5000000u) {
        cbPut(b,"game+"); cbHex(b,(uint64_t)(addr-game));
    } else if (lpImageBase && addr>=lpImageBase && addr<lpImageBase+0x400000u) {
        cbPut(b,"lp+"); cbHex(b,(uint64_t)(addr-lpImageBase));
    } else {
        cbHex(b,(uint64_t)addr);
    }
}
static void cbEngineStr(CrashBuf *b,const char *tag,uintptr_t addr) {
    if (!game) return;
    const volatile char *p=(const volatile char *)addr;
    if (!p[0]) return;
    cbPut(b,tag);
    for (size_t i=0;i<160 && b->len<sizeof b->buf-2;++i) {
        unsigned char c=(unsigned char)p[i];
        if (!c) break;
        b->buf[b->len++]=(c>=0x20 && c<0x7f)?(char)c:' ';
    }
    cbPut(b,"\n");
}
static void noteFatalSignal(int sig,siginfo_t *info,void *uctx) {
    int fd=crashFD;
    if (fd>=0) {
        CrashBuf b={.len=0};
        cbPut(&b,"\nfatal ");
        switch (sig) {
            case SIGSEGV: cbPut(&b,"SIGSEGV"); break;
            case SIGBUS:  cbPut(&b,"SIGBUS"); break;
            case SIGABRT: cbPut(&b,"SIGABRT"); break;
            case SIGILL:  cbPut(&b,"SIGILL"); break;
            case SIGTRAP: cbPut(&b,"SIGTRAP"); break;
            case SIGFPE:  cbPut(&b,"SIGFPE"); break;
            default:      cbPut(&b,"SIG"); cbDec(&b,(uint64_t)(sig>0?sig:0)); break;
        }
        cbPut(&b,"\ncrash sig="); cbDec(&b,(uint64_t)(sig>0?sig:0));
        if (info) {
            cbPut(&b," code="); cbHex(&b,(uint64_t)(uint32_t)info->si_code);
            cbPut(&b," far="); cbHex(&b,(uint64_t)(uintptr_t)info->si_addr);
        }
        uintptr_t btFp=0, btSp=0;
#if defined(__aarch64__) && defined(__APPLE__)
        if (uctx) {
            ucontext_t *uc=(ucontext_t *)uctx;
            if (uc->uc_mcontext) {
                uintptr_t pc=(uintptr_t)uc->uc_mcontext->__ss.__pc;
                uintptr_t lr=(uintptr_t)uc->uc_mcontext->__ss.__lr;
                btFp=(uintptr_t)uc->uc_mcontext->__ss.__fp;
                btSp=(uintptr_t)uc->uc_mcontext->__ss.__sp;
                cbPut(&b," pc="); cbAddr(&b,pc);
                cbPut(&b," lr="); cbAddr(&b,lr);
                cbPut(&b," scene="); cbDec(&b,(uint64_t)atomic_load_explicit(&lpCrashScene,memory_order_relaxed));
                if (game) {
                    uint32_t pu=__atomic_load_n((uint32_t *)(game+0xa4745d4),__ATOMIC_RELAXED);
                    cbPut(&b," pool="); cbDec(&b,pu);
                    uintptr_t mainTid=__atomic_load_n((uintptr_t *)(game+0x7032b38),__ATOMIC_RELAXED);
                    uintptr_t self=(uintptr_t)pthread_self();
                    cbPut(&b," thread=");
                    if (self && self==mainTid) cbPut(&b,"Main");
                    else if (pthread_main_np()) cbPut(&b,"UI");
                    else cbPut(&b,"other");
                }
            }
        }
#endif
        cbPut(&b,"\n");
        if (game) {
            cbEngineStr(&b,"sysErr: ",game+0x9a9d8ac);
            cbEngineStr(&b,"comErr: ",game+0x52109c8);
        }
        // Persist registers and engine error buffers before walking the stack, so a
        // corrupt frame pointer never drops the primary crash summary.
        (void)write(fd,b.buf,b.len);
        if (btFp && (btFp&7)==0 && btFp>=btSp && btFp-btSp<0x400000u) {
            CrashBuf bt={.len=0};
            cbPut(&bt,"bt:");
            uintptr_t fp=btFp;
            for (int f=0;f<8 && fp && (fp&7)==0 && fp>=btSp && fp-btSp<0x400000u;++f) {
                uintptr_t *frame=(uintptr_t *)fp;
                uintptr_t next=frame[0], ret=frame[1];
                if (!ret) break;
                cbPut(&bt," ");
                cbAddr(&bt,ret);
                if (next<=fp || next-fp>0x40000u) break;
                fp=next;
            }
            cbPut(&bt,"\n");
            (void)write(fd,bt.buf,bt.len);
        }
    }
    // SA_RESETHAND restores the default action before delivery.
    signal(sig,SIG_DFL);
    raise(sig);
}
static void watchFatalSignals(int fd) {
    Dl_info dli={0};
    if (dladdr((const void *)watchFatalSignals,&dli) && dli.dli_fbase)
        lpImageBase=(uintptr_t)dli.dli_fbase;
    crashFD=fd;
    struct sigaction action={0},old={0};
    action.sa_sigaction=noteFatalSignal;
    action.sa_flags=SA_SIGINFO|SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    const int signals[]={SIGSEGV,SIGBUS,SIGABRT,SIGILL,SIGTRAP,SIGFPE};
    for (unsigned i=0;i<sizeof signals/sizeof *signals;i++) {
        int sig=signals[i];
        if (sigaction(sig,NULL,&old)==0 && old.sa_handler==SIG_DFL)
            sigaction(sig,&action,NULL);
    }
}
static void locateReports(void) {
    NSString *dir=[NSHomeDirectory() stringByAppendingPathComponent:@"Documents"];
    briefCurrent=[dir stringByAppendingPathComponent:@"WZM-Report.txt"];
    briefPrevious=[dir stringByAppendingPathComponent:@"WZM-Previous.txt"];
}
static void beginJournal(void) {
    firstTime=CFAbsoluteTimeGetCurrent();
    const char *path=briefCurrent.fileSystemRepresentation;
    struct stat st;
    if (!lstat(path,&st) && S_ISREG(st.st_mode) && st.st_size>0) {
        if (rename(path,briefPrevious.fileSystemRepresentation)!=0) return;
    }
    int fd=open(path,O_CREAT|O_TRUNC|O_APPEND|O_WRONLY|O_NOFOLLOW|O_CLOEXEC,0600);
    if (fd<0) return;
    journal=fdopen(fd,"a");
    if (!journal) { close(fd); return; }
    watchFatalSignals(fd);
    NSDictionary *info=NSBundle.mainBundle.infoDictionary;
    struct utsname hw={0};
    uname(&hw);
    report("WZM v%s (%s) iOS engine 3.10.0/202409120",
           [info[@"CFBundleShortVersionString"] UTF8String],[info[@"CFBundleVersion"] UTF8String]);
    report("启动 %s %s %s RAM=%llu MiB available=%llu MiB",
           NSDate.date.description.UTF8String,hw.machine,NSProcessInfo.processInfo.operatingSystemVersionString.UTF8String,
           (unsigned long long)(NSProcessInfo.processInfo.physicalMemory>>20),
           (unsigned long long)(os_proc_available_memory()>>20));
    report("签名权限 Increased Memory Limit = %s",memoryPermission==MemoryRequested ? "true" :
           memoryPermission==MemoryMissing ? "missing" : "unknown");
}
