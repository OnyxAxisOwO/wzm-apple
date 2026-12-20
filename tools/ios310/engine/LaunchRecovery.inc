// The original 202409120 delegate calls InitializeAndEnterGame to create its
// window. Defer only that step on interrupted launches or a signing warning.
// UIKit can run normally while the player reads the message or shares a file.
#import <objc/runtime.h>
#include "RecoveryState.h"

static BOOL (*enterGame)(id,SEL);
static UIWindow *recoveryWindow;
static BOOL recoverReport;
static struct {
    const char *name;
    Method method;
    void (*orig)(id,SEL,id);
} recoveryGuards[] = {
    {"applicationWillResignActive:",NULL,NULL},
    {"applicationDidEnterBackground:",NULL,NULL},
    {"applicationWillEnterForeground:",NULL,NULL},
    {"applicationDidBecomeActive:",NULL,NULL},
    {"applicationWillTerminate:",NULL,NULL},
    {"applicationDidReceiveMemoryWarning:",NULL,NULL},
};
static void recoveryGuardVoid(id self,SEL cmd,id arg) {
    if (recoveryWindow) return;
    const char *name=sel_getName(cmd);
    for (size_t i=0;i<sizeof recoveryGuards/sizeof recoveryGuards[0];++i) {
        if (recoveryGuards[i].orig && !strcmp(recoveryGuards[i].name,name)) {
            recoveryGuards[i].orig(self,cmd,arg);
            return;
        }
    }
}
static void installRecoveryGuards(Class delegate) {
    for (size_t i=0;i<sizeof recoveryGuards/sizeof recoveryGuards[0];++i) {
        Method m=class_getInstanceMethod(delegate,sel_registerName(recoveryGuards[i].name));
        char type[8]={0};
        if (!m || method_getNumberOfArguments(m)!=3) continue;
        method_getReturnType(m,type,sizeof type);
        if (strcmp(type,@encode(void))) continue;
        recoveryGuards[i].method=m;
        recoveryGuards[i].orig=(void *)method_setImplementation(m,(IMP)recoveryGuardVoid);
    }
}
static void restoreRecoveryGuards(void) {
    for (size_t i=0;i<sizeof recoveryGuards/sizeof recoveryGuards[0];++i) {
        if (recoveryGuards[i].method && recoveryGuards[i].orig) {
            method_setImplementation(recoveryGuards[i].method,(IMP)recoveryGuards[i].orig);
            recoveryGuards[i].method=NULL;
            recoveryGuards[i].orig=NULL;
        }
    }
}

@interface WZMStartupController : UIViewController
@property(nonatomic,copy) void (^resumeGame)(void);
@property(nonatomic,strong) CAGradientLayer *shade;
@property(nonatomic,weak) UISwitch *forceSwitch;
@property(nonatomic,weak) UIButton *continueButton;
@end
@implementation WZMStartupController
- (BOOL)prefersStatusBarHidden { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    self.shade.frame=self.view.bounds;
}
- (UIButton *)action:(NSString *)label icon:(NSString *)symbol primary:(BOOL)primary selector:(SEL)sel {
    UIButtonConfiguration *style=[UIButtonConfiguration filledButtonConfiguration];
    style.image=[UIImage systemImageNamed:symbol];
    style.preferredSymbolConfigurationForImage=[UIImageSymbolConfiguration configurationWithPointSize:15 weight:UIImageSymbolWeightSemibold];
    style.imagePadding=8;
    style.title=label;
    style.baseForegroundColor=primary?[UIColor colorWithWhite:0.06 alpha:1]:UIColor.whiteColor;
    style.baseBackgroundColor=primary?[UIColor colorWithRed:0.78 green:0.94 blue:0.34 alpha:1]:
        [UIColor colorWithWhite:0.20 alpha:0.89];
    style.cornerStyle=UIButtonConfigurationCornerStyleSmall;
    style.contentInsets=NSDirectionalEdgeInsetsMake(10,12,10,12);
    UIButton *button=[UIButton buttonWithConfiguration:style primaryAction:nil];
    button.titleLabel.adjustsFontSizeToFitWidth=YES;
    button.titleLabel.minimumScaleFactor=0.75;
    [button.heightAnchor constraintGreaterThanOrEqualToConstant:46].active=YES;
    [button addTarget:self action:sel forControlEvents:UIControlEventTouchUpInside];
    return button;
}
- (void)viewDidLoad {
    [super viewDidLoad];
    UIView *view=self.view;
    view.backgroundColor=[UIColor colorWithRed:0.035 green:0.053 blue:0.07 alpha:1];
    NSString *path=[NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"discdata/bootstrap/media/img/bg_cdni.jpg"];
    UIImageView *art=[[UIImageView alloc] initWithImage:[UIImage imageWithContentsOfFile:path]];
    art.frame=view.bounds;
    art.autoresizingMask=UIViewAutoresizingFlexibleWidth|UIViewAutoresizingFlexibleHeight;
    art.contentMode=UIViewContentModeScaleAspectFill;
    [view addSubview:art];
    self.shade=[CAGradientLayer layer];
    self.shade.startPoint=CGPointMake(0,0.5);
    self.shade.endPoint=CGPointMake(1,0.5);
    self.shade.colors=@[(id)view.backgroundColor.CGColor,(id)[view.backgroundColor colorWithAlphaComponent:0.84].CGColor,
                        (id)[view.backgroundColor colorWithAlphaComponent:0.23].CGColor];
    self.shade.locations=@[@0,@0.45,@1];
    [view.layer addSublayer:self.shade];
    BOOL warning=memoryPermission!=MemoryRequested;
    UILabel *tag=[UILabel new];
    tag.text=[NSString stringWithFormat:@"WZM iOS   ·   %@",
              recoverReport ? @"上次运行中断" : @"启动检查"];
    tag.font=[UIFont systemFontOfSize:14 weight:UIFontWeightBold];
    tag.textColor=[UIColor colorWithRed:0.78 green:0.94 blue:0.34 alpha:1];
    UILabel *title=[UILabel new];
    title.text=memoryPermission==MemoryMissing ? @"请开启高内存权限" :
        warning ? @"无法确认内存权限" : @"要分享上次日志吗？";
    title.font=[UIFont systemFontOfSize:34 weight:UIFontWeightHeavy];
    title.adjustsFontSizeToFitWidth=YES;
    title.minimumScaleFactor=0.66;
    title.textColor=UIColor.whiteColor;
    title.accessibilityTraits=UIAccessibilityTraitHeader;
    UILabel *body=[UILabel new];
    body.numberOfLines=0;
    [body setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisVertical];
    body.font=[UIFont systemFontOfSize:16 weight:UIFontWeightMedium];
    body.textColor=[UIColor colorWithWhite:0.9 alpha:1];
    NSString *hint=memoryPermission==MemoryMissing ?
        @"当前签名缺少高内存权限，请联系签名方重新签名。" :
        @"无法确认高内存权限，请联系签名方核对。";
    NSString *privacy=@"日志含机型、系统、进度和内存，仅由你分享。";
    body.text=warning ? (recoverReport ? [NSString stringWithFormat:@"%@\n%@",hint,privacy] : hint) : privacy;
    UIStackView *actions=[UIStackView new];
    actions.spacing=12;
    actions.distribution=UIStackViewDistributionFillEqually;
    if (recoverReport) [actions addArrangedSubview:[self action:@"分享上次日志" icon:@"square.and.arrow.up" primary:YES selector:@selector(shareLast)]];
    if (warning) [actions addArrangedSubview:[self action:@"复制给签名方" icon:@"doc.on.doc" primary:!recoverReport selector:@selector(copyNote:)]];
    UIButton *play=[self action:@"继续启动游戏" icon:@"play.fill" primary:NO selector:@selector(continueGame)];
    UIStackView *stack=[[UIStackView alloc] initWithArrangedSubviews:@[tag,title,body]];
    if (warning) {
        // This opt-in lives only on this screen. It cannot grant entitlements.
        UILabel *label=[UILabel new];
        label.font=[UIFont systemFontOfSize:16 weight:UIFontWeightSemibold];
        label.textColor=UIColor.whiteColor;
        label.text=@"强制进入游戏";
        UILabel *risk=[UILabel new];
        risk.font=[UIFont systemFontOfSize:13 weight:UIFontWeightMedium];
        risk.textColor=[UIColor colorWithRed:1 green:0.78 blue:0.39 alpha:1];
        risk.numberOfLines=0;
        risk.text=@"仅本次有效，不会增加内存，游戏可能闪退。";
        UIStackView *copy=[[UIStackView alloc] initWithArrangedSubviews:@[label,risk]];
        copy.axis=UILayoutConstraintAxisVertical;
        copy.spacing=2;
        UISwitch *toggle=[UISwitch new];
        toggle.on=NO;
        toggle.accessibilityLabel=label.text;
        toggle.accessibilityHint=risk.text;
        [toggle addTarget:self action:@selector(forceChanged:) forControlEvents:UIControlEventValueChanged];
        UIStackView *row=[[UIStackView alloc] initWithArrangedSubviews:@[copy,toggle]];
        row.alignment=UIStackViewAlignmentCenter;
        row.spacing=10;
        [row.heightAnchor constraintGreaterThanOrEqualToConstant:44].active=YES;
        [stack addArrangedSubview:row];
        self.forceSwitch=toggle;
        self.continueButton=play;
        [self forceChanged:toggle];
        toggle.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;
    }
    [stack addArrangedSubview:actions];
    if (actions.arrangedSubviews.count==1) [actions addArrangedSubview:play];
    else [stack addArrangedSubview:play];
    stack.axis=UILayoutConstraintAxisVertical;
    stack.spacing=warning?7:10;
    [stack setCustomSpacing:warning?10:18 afterView:body];
    UIScrollView *scroll=[UIScrollView new];
    scroll.contentInsetAdjustmentBehavior=UIScrollViewContentInsetAdjustmentNever;
    scroll.translatesAutoresizingMaskIntoConstraints=NO;
    stack.translatesAutoresizingMaskIntoConstraints=NO;
    [view addSubview:scroll];
    [scroll addSubview:stack];
    UILayoutGuide *safe=view.safeAreaLayoutGuide, *area=scroll.contentLayoutGuide;
    NSLayoutConstraint *fit=[scroll.widthAnchor constraintEqualToConstant:434]; fit.priority=UILayoutPriorityDefaultHigh;
    NSLayoutConstraint *center=[stack.centerYAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.centerYAnchor]; center.priority=UILayoutPriorityDefaultLow;
    [NSLayoutConstraint activateConstraints:@[
        [scroll.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:32],
        [scroll.trailingAnchor constraintLessThanOrEqualToAnchor:safe.trailingAnchor constant:-22],
        [scroll.topAnchor constraintEqualToAnchor:safe.topAnchor],
        [scroll.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor], fit,
        [stack.leadingAnchor constraintEqualToAnchor:area.leadingAnchor],
        [stack.trailingAnchor constraintEqualToAnchor:area.trailingAnchor],
        [stack.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor],
        [stack.topAnchor constraintGreaterThanOrEqualToAnchor:area.topAnchor constant:21],
        [stack.bottomAnchor constraintEqualToAnchor:area.bottomAnchor constant:-12], center
    ]];
}
- (void)forceChanged:(UISwitch *)sender {
    UIButton *play=self.continueButton;
    play.userInteractionEnabled=sender.isOn;
    play.accessibilityTraits=UIAccessibilityTraitButton | (sender.isOn?0:UIAccessibilityTraitNotEnabled);
    play.alpha=sender.isOn?1:0.64;
    UIButtonConfiguration *style=play.configuration;
    style.title=sender.isOn?@"继续启动游戏":@"请先开启强制进入";
    style.image=[UIImage systemImageNamed:sender.isOn?@"play.fill":@"lock.fill"];
    play.configuration=style;
}
- (void)shareLast {
    // The failed run is still the current file until Continue.
    presentReport(self,briefCurrent,YES);
}
- (void)copyNote:(UIButton *)sender {
    UIPasteboard.generalPasteboard.string=@"请帮我确认 WZM 离线已开启“提高内存上限”（Increased Memory Limit）。请更新对应的描述文件，并在重签游戏时保留 com.apple.developer.kernel.increased-memory-limit = true。";
    [sender setTitle:@"已复制" forState:UIControlStateNormal];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        [sender setTitle:@"复制给签名方" forState:UIControlStateNormal];
    });
}
- (void)continueGame {
    if (memoryPermission!=MemoryRequested && !self.forceSwitch.isOn) return;
    if (self.presentedViewController || !self.resumeGame) return;
    void (^resume)(void)=self.resumeGame;
    self.resumeGame=nil;
    self.view.userInteractionEnabled=NO;
    resume();
}
@end

static BOOL showRecovery(id<UIApplicationDelegate> delegate,SEL selector) {
    if (recoveryWindow) return YES;
    WZMStartupController *controller=[WZMStartupController new];
    // This build uses UIApplicationDelegate with no scene manifest. Give it
    // a temporary launch window and let the original method install its own.
    recoveryWindow=[[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    recoveryWindow.rootViewController=controller;
    delegate.window=recoveryWindow;
    __weak id<UIApplicationDelegate> owner=delegate;
    controller.resumeGame=^{
        id<UIApplicationDelegate> target=owner;
        if (!target) return;
        Method entry=class_getInstanceMethod([target class],selector);
        method_setImplementation(entry,(IMP)enterGame);
        startSession();
        report("continued after launch check");
        enterGame(target,selector);
        recoveryWindow.hidden=YES;
        recoveryWindow.rootViewController=nil;
        recoveryWindow=nil;
        restoreRecoveryGuards();
    };
    [recoveryWindow makeKeyAndVisible];
    showPortVersion(recoveryWindow);
    return YES;
}
static bool deferForRecovery(void) {
    recoverReport=interruptedRun(briefCurrent.fileSystemRepresentation);
    if (!recoverReport && memoryPermission==MemoryRequested) return false;
    Class delegate=NSClassFromString(@"AppDelegate");
    if (!delegate || [NSBundle bundleForClass:delegate]!=NSBundle.mainBundle) return false;
    Method entry=class_getInstanceMethod(delegate,NSSelectorFromString(@"InitializeAndEnterGame"));
    char type[8]={0};
    if (!entry || method_getNumberOfArguments(entry)!=2) return false;
    method_getReturnType(entry,type,sizeof type);
    if (strcmp(type,@encode(BOOL))) return false;
    installRecoveryGuards(delegate);
    enterGame=(void *)method_setImplementation(entry,(IMP)showRecovery);
    return true;
}
