// A map handoff can include 10-25 seconds of black frames. Keep the native
// touch surface accessible and never display a fabricated progress percentage.
static UIView *loadingPill;
static unsigned loadingEpoch;
static UIWindow *playWindow(void) {
    for (UIScene *scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class] || scene.activationState!=UISceneActivationStateForegroundActive) continue;
        UIWindow *w=((UIWindowScene *)scene).keyWindow;
        if (w) return w;
    }
    return nil;
}
static void clearLoading(void) {
    ++loadingEpoch;
    [loadingPill removeFromSuperview];
    loadingPill=nil;
}
static void drawLobby(unsigned generation) {
    UIWindow *w=playWindow();
    if (loadingEpoch!=generation || !w || loadingPill) return;
    UIView *card=[UIView new];
    card.userInteractionEnabled=NO;
    card.backgroundColor=[UIColor colorWithRed:0.045 green:0.069 blue:0.085 alpha:0.93];
    card.layer.cornerRadius=8;
    card.layer.borderWidth=0.5;
    card.layer.borderColor=[UIColor colorWithWhite:1 alpha:0.21].CGColor;
    UIActivityIndicatorView *spinner=[[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleMedium];
    spinner.color=[UIColor colorWithRed:0.96 green:0.91 blue:0.19 alpha:1];
    [spinner startAnimating];
    UILabel *caption=[UILabel new];
    caption.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    caption.textColor=UIColor.whiteColor;
    caption.text=@"正在载入大厅和干员模型";
    UIStackView *row=[[UIStackView alloc] initWithArrangedSubviews:@[spinner,caption]];
    row.spacing=12;
    row.alignment=UIStackViewAlignmentCenter;
    row.translatesAutoresizingMaskIntoConstraints=NO;
    card.translatesAutoresizingMaskIntoConstraints=NO;
    [card addSubview:row];
    [w addSubview:card];
    [NSLayoutConstraint activateConstraints:@[
        [card.centerXAnchor constraintEqualToAnchor:w.centerXAnchor],
        [card.bottomAnchor constraintEqualToAnchor:w.safeAreaLayoutGuide.bottomAnchor constant:-32],
        [row.topAnchor constraintEqualToAnchor:card.topAnchor constant:14],
        [row.bottomAnchor constraintEqualToAnchor:card.bottomAnchor constant:-14],
        [row.leadingAnchor constraintEqualToAnchor:card.leadingAnchor constant:20],
        [row.trailingAnchor constraintEqualToAnchor:card.trailingAnchor constant:-20],
    ]];
    loadingPill=card;
}
#include "MapSteps.h"
#include "MapFailure.h"
static _Atomic unsigned lpForceEnterSeq;
static _Atomic unsigned lpMapLoadGen;
static _Atomic unsigned lpForceEnterGen;
static bool lpForceActive(void) {
    return mapForceIsActive(atomic_load_explicit(&lpMapLoadGen,memory_order_acquire),
                            atomic_load_explicit(&lpForceEnterGen,memory_order_acquire));
}
static int currentLoadFailure(void) {
    // The verified app build saves its diagnostic before a stalled renderer
    // can display it. Only look when handling an error, and only parse codes.
    if (!__atomic_load_n((uint32_t *)(game+0x75b81b4),__ATOMIC_ACQUIRE) &&
        !__atomic_load_n((uint32_t *)(game+0x75bc32c),__ATOMIC_ACQUIRE)) return 0;
    const volatile char *message=(void *)(game+0x52109c8);
    char bytes[192];
    for (size_t i=0;i<sizeof bytes;++i) {
        bytes[i]=message[i];
        if (!bytes[i]) return mapFailureCode(bytes,i);
    }
    return 0;
}
static void presentReport(UIViewController *vc,NSString *source,BOOL last);

// Only the explicit action buttons take touches. Crossing a time threshold
// changes the help text, never the progress indicator.
@interface WZMMapCard : UIView
@property(nonatomic,strong) UILabel *summary,*detail,*clockLabel;
@property(nonatomic,strong) NSArray<UIView *> *steps;
@property(nonatomic,strong) UIButton *share,*force;
@property(nonatomic,strong) NSTimer *timer;
@property(nonatomic,copy) NSString *map;
@property(nonatomic) MapLoad progress;
@property(nonatomic) unsigned loadGen;
@property(nonatomic) int failure;
@property(nonatomic) CFTimeInterval since;
@end
@implementation WZMMapCard
- (UIView *)hitTest:(CGPoint)p withEvent:(UIEvent *)event {
    UIView *hit=[super hitTest:p withEvent:event];
    if (!hit) return nil;
    if (!self.share.hidden && [hit isDescendantOfView:self.share]) return self.share;
    if (!self.force.hidden && [hit isDescendantOfView:self.force]) return self.force;
    return nil;
}
- (void)shareLoad {
    if (self!=loadingPill || self.share.hidden) return;
    report("分享载图日志 stage=%d members=%d elapsed=%.0f",self.progress.step,self.progress.joined,CACurrentMediaTime()-self.since);
    presentReport(self.window.rootViewController,briefCurrent,NO);
}
- (void)forceEnter {
    if (self!=loadingPill || self.force.hidden || !mapStepCanForce(self.progress.step)) return;
    report("强制进入地图 stage=%d members=%d elapsed=%.0f error=%d",
           self.progress.step,self.progress.joined,CACurrentMediaTime()-self.since,self.failure);
    atomic_store_explicit(&lpForceEnterGen,self.loadGen,memory_order_release);
    atomic_fetch_add_explicit(&lpForceEnterSeq,1,memory_order_acq_rel);
    clearLoading();
}
- (void)removeFromSuperview {
    [self.timer invalidate];
    self.timer=nil;
    [super removeFromSuperview];
}
- (void)refresh {
    NSInteger seconds=MAX(0,(NSInteger)(CACurrentMediaTime()-self.since));
    int step=self.progress.step;
    if (step<MapHost || step>MapReady) return;
    BOOL slow=seconds>=45 && step!=MapReady;
    self.summary.text=[NSString stringWithFormat:@"%@   ·   %@",self.map,
        @[@"创建房间",@"集合玩家",@"载入场景",@"对局就绪"][step-1]];
    self.clockLabel.text=[NSString stringWithFormat:@"%02ld:%02ld",(long)seconds/60,(long)seconds%60];
    NSMutableString *detail=[NSMutableString stringWithFormat:@"阶段 %d / 4",step];
    if (self.progress.joined) [detail appendFormat:@"   ·   已加入 %d 人",self.progress.joined];
    if (slow) [detail appendString:@"   ·   等待较久"];
    if (!self.failure && seconds>=8 && step!=MapReady) {
        self.failure=currentLoadFailure();
        if (self.failure) report("DEV ERROR %d stage=%d elapsed=%ld",self.failure,step,(long)seconds);
    }
    if (self.failure && step!=MapReady) {
        slow=YES;
        self.summary.text=[NSString stringWithFormat:@"%@  ·  DEV ERROR %d",self.map,self.failure];
        self.detail.text=self.failure==7216?@"地图资源空间不足，请重启重试":
                         self.failure==1244?@"缺少场景资源，请分享日志":@"资源异常，请分享日志";
    } else self.detail.text=detail;
    self.share.hidden=!slow;
    self.force.hidden=!mapStepCanForce(step);
    for (int i=0;i<4;i++)
        self.steps[i].backgroundColor=i<step ? [UIColor colorWithRed:0.78 green:0.94 blue:0.34 alpha:1]
                                           : [UIColor colorWithWhite:1 alpha:0.17];
}
- (instancetype)initWithMap:(NSString *)name {
    if (!(self=[super initWithFrame:CGRectZero])) return nil;
    self.map=name;
    self.since=CACurrentMediaTime();
    self.backgroundColor=[UIColor colorWithRed:0.04 green:0.065 blue:0.08 alpha:0.94];
    self.layer.cornerRadius=10;
    self.layer.borderWidth=0.5;
    self.layer.borderColor=[UIColor colorWithWhite:1 alpha:0.20].CGColor;
    self.summary=[UILabel new];
    self.summary.textColor=UIColor.whiteColor;
    self.summary.font=[UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    self.clockLabel=[UILabel new];
    self.clockLabel.font=[UIFont monospacedDigitSystemFontOfSize:14 weight:UIFontWeightSemibold];
    self.clockLabel.textColor=[UIColor colorWithRed:0.78 green:0.94 blue:0.34 alpha:1];
    self.clockLabel.textAlignment=NSTextAlignmentRight;
    self.detail=[UILabel new];
    self.detail.font=[UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightRegular];
    self.detail.textColor=[UIColor colorWithWhite:0.85 alpha:1];
    self.detail.adjustsFontSizeToFitWidth=YES;
    self.steps=@[[UIView new],[UIView new],[UIView new],[UIView new]];
    for (UIView *bar in self.steps) bar.layer.cornerRadius=1.5;
    self.share=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.share setTitle:@"分享日志" forState:UIControlStateNormal];
    self.share.accessibilityLabel=@"分享日志";
    self.share.titleLabel.font=[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold];
    self.share.tintColor=self.clockLabel.textColor;
    self.share.contentHorizontalAlignment=UIControlContentHorizontalAlignmentLeft;
    [self.share addTarget:self action:@selector(shareLoad) forControlEvents:UIControlEventTouchUpInside];
    self.force=[UIButton buttonWithType:UIButtonTypeSystem];
    [self.force setTitle:@"强制进入" forState:UIControlStateNormal];
    self.force.accessibilityLabel=@"强制进入";
    self.force.titleLabel.font=[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold];
    self.force.tintColor=self.clockLabel.textColor;
    self.force.backgroundColor=[UIColor colorWithRed:0.78 green:0.94 blue:0.34 alpha:0.18];
    self.force.layer.cornerRadius=6;
    self.force.layer.borderWidth=0.75;
    self.force.layer.borderColor=[UIColor colorWithRed:0.78 green:0.94 blue:0.34 alpha:0.65].CGColor;
    [self.force addTarget:self action:@selector(forceEnter) forControlEvents:UIControlEventTouchUpInside];
    for (UIView *v in @[self.summary,self.clockLabel,self.detail,self.share,self.force]) [self addSubview:v];
    for (UIView *v in self.steps) [self addSubview:v];
    __weak WZMMapCard *weakSelf=self;
    self.timer=[NSTimer scheduledTimerWithTimeInterval:1 repeats:YES block:^(NSTimer *unused){ [weakSelf refresh]; }];
    return self;
}
- (void)layoutSubviews {
    [super layoutSubviews];
    CGFloat w=self.bounds.size.width;
    self.summary.frame=CGRectMake(15,10,w-90,21);
    self.clockLabel.frame=CGRectMake(w-74,10,59,21);
    CGFloat bw=(w-30-3*5)/4;
    for (int i=0;i<4;i++) self.steps[i].frame=CGRectMake(15+i*(bw+5),37,bw,3);
    self.detail.frame=CGRectMake(15,45,w-30,19);
    self.share.frame=CGRectMake(15,66,84,36);
    self.force.frame=CGRectMake(w-105,66,90,36);
}
@end
static void displayMapStep(MapLoad load,NSString *name,unsigned gen) {
    WZMMapCard *card=[loadingPill isKindOfClass:WZMMapCard.class] ? (WZMMapCard *)loadingPill : nil;
    if (!load.step) {
        if (card) clearLoading();
        return;
    }
    if (mapForceIsActive(gen,atomic_load_explicit(&lpForceEnterGen,memory_order_acquire))) {
        if (card) clearLoading();
        return;
    }
    if (!card) {
        UIWindow *w=playWindow();
        if (!w || load.step==MapReady) return;
        clearLoading();
        card=[[WZMMapCard alloc] initWithMap:name];
        loadingPill=card;
        card.translatesAutoresizingMaskIntoConstraints=NO;
        [w addSubview:card];
        NSLayoutConstraint *prefW=[card.widthAnchor constraintEqualToConstant:360];
        prefW.priority=UILayoutPriorityDefaultHigh;
        [NSLayoutConstraint activateConstraints:@[
            [card.centerXAnchor constraintEqualToAnchor:w.safeAreaLayoutGuide.centerXAnchor],
            [card.bottomAnchor constraintEqualToAnchor:w.safeAreaLayoutGuide.bottomAnchor constant:-28],
            [card.widthAnchor constraintLessThanOrEqualToAnchor:w.safeAreaLayoutGuide.widthAnchor constant:-24],
            prefW,
            [card.heightAnchor constraintEqualToConstant:110]
        ]];
    }
    card.loadGen=gen;
    card.progress=load;
    [card refresh];
    if (load.step==MapReady) {
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,850*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            if (loadingPill==card && card.progress.step==MapReady) clearLoading();
        });
    }
}

static void updateLoading(const char *status) {
    static bool stage;
    static MapLoad previous;
    static NSString *name;
    bool waiting=strstr(status,"ui=MainMenuMobile") && strstr(status,"scene=false") && strstr(status,"match=idle");
    if (stage && (!waiting && (strstr(status,"scene=true") || strstr(status,"match=") ||
                              strstr(status,"game=1") || strstr(status,"menu error")))) {
        stage=false;
        dispatch_async(dispatch_get_main_queue(),^{ clearLoading(); });
    }
    if (!stage && waiting) {
        stage=true;
        dispatch_async(dispatch_get_main_queue(),^{
            clearLoading();
            unsigned cycle=loadingEpoch;
            drawLobby(cycle);
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,45*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                if (cycle==loadingEpoch) clearLoading();
            });
        });
    }
    MapLoad load=mapStatus(previous,status);
    if (load.step==previous.step && load.joined==previous.joined) return;
    if (load.step && (!previous.step || previous.step==MapReady)) {
        unsigned nextGen=atomic_fetch_add_explicit(&lpMapLoadGen,1,memory_order_acq_rel)+1;
        if (!nextGen) nextGen=atomic_fetch_add_explicit(&lpMapLoadGen,1,memory_order_acq_rel)+1;
        name=strstr(status,"mp_mgl_rust")?@"炼油厂":
            strstr(status,"mp_mgl_hardhat")?@"建筑工地":
            strstr(status,"mp_mgl_crash2")?@"坠机之地":
            strstr(status,"mp_mgl_slaughterhouse")?@"屠宰场":
            strstr(status,"mp_mgl_escape4")?@"重生岛":
            strstr(status,"mp_mgl_verdansk")?@"佛丹斯科":@"地图";
    }
    if (mapForceShouldReset(load.step))
        atomic_store_explicit(&lpForceEnterGen,0,memory_order_release);
    unsigned gen=atomic_load_explicit(&lpMapLoadGen,memory_order_acquire);
    previous=load;
    NSString *map=name;
    report("map stage=%d/4 members=%d",load.step,load.joined);
    dispatch_async(dispatch_get_main_queue(),^{ displayMapStep(load,map,gen); });
}
