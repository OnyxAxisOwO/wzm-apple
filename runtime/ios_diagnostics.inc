/* UIKit thread only. Keep local raw logs separate from the shareable report.
 * The report is generated from known app/device counters, never by copying
 * arbitrary lines containing account data, URLs or sandbox paths. */
extern void rt_mem_numbers(double *, double *);
extern int rt_gfx_fps_limit(void);
static CFTimeInterval diagStart, diagNext, diagPlay;
static int diagScene = -1, diagPhase = -1;
static BOOL diagPending;
static NSString *diagPath(BOOL previous) {
    return [NSHomeDirectory() stringByAppendingPathComponent:previous ?
        @"Documents/WZM-Previous.txt" : @"Documents/WZM-Report.txt"];
}
static BOOL diagHasReport(BOOL previous) {
    NSDictionary *attr = [NSFileManager.defaultManager attributesOfItemAtPath:diagPath(previous) error:nil];
    return [attr.fileType isEqualToString:NSFileTypeRegular] && attr.fileSize > 0 && attr.fileSize <= 512*1024;
}
static void diagSetPending(BOOL pending) {
    if (diagPending == pending) return;
    diagPending = pending;
    [NSUserDefaults.standardUserDefaults setBool:pending forKey:@"unfinishedLoad"];
}
static void diagnosticsBegin(void) {
    /* Rotate only after Continue. Cancelling the share sheet or reopening
     * the recovery screen must not replace the failed session. */
    diagStart = CACurrentMediaTime();
    if (diagHasReport(NO)) rename(diagPath(NO).fileSystemRepresentation,diagPath(YES).fileSystemRepresentation);
    struct stat st;
    if (!lstat("wzm_log.txt",&st) && S_ISREG(st.st_mode) && st.st_size > 0)
        rename("wzm_log.txt","wzm_log_previous.txt");
    struct utsname u = {0};
    uname(&u);
    FILE *f = fopen(diagPath(NO).fileSystemRepresentation,"w");
    if (f) {
        fprintf(f,"WZM iOS v%s (build %s) | game %s | %s | %s | %s | iOS %s | RAM %llu MiB\n",
                iosPortVersion().UTF8String,
                [[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"] UTF8String],
                [[NSBundle.mainBundle objectForInfoDictionaryKey:@"WZMGameVersion"] UTF8String] ?: "?",
                iosEdition(), NSDate.date.description.UTF8String, u.machine,
                UIDevice.currentDevice.systemVersion.UTF8String,
                (unsigned long long)(NSProcessInfo.processInfo.physicalMemory >> 20));
        fprintf(f,"seconds event scene shaders pipelines frames footprintMiB availableMiB tier native fpsTarget output options cdn receivedBytes error touches(down/move/recovered/sent/handled)\n");
        fclose(f);
    }
    diagSetPending(YES);
}
static void diagSample(CFTimeInterval now, const char *event) {
    int scene = rt_ios_scene();
    long long count = 0;
    int phase = rt_ios_shader_progress(&count);
    if (scene != IOS_PLAYING) diagPlay=0;
    else if (!diagPlay) diagPlay=now;
    if (scene == IOS_STARTUP || scene == IOS_LOADING_MAP) diagSetPending(YES);
    else if (scene == IOS_LOBBY || (diagPlay && now-diagPlay >= 20)) diagSetPending(NO);
    if (!event && scene==diagScene && phase==diagPhase && now<diagNext) return;
    diagScene = scene; diagPhase = phase;
    diagNext = now + (diagPending ? (rt_ios_startup_compat() ? 0.5 : 2) : 15);
    const char *scenes[] = {"boot","lobby","map","play"};
    const char *phases[] = {"idle","reading","rebuild","warm"};
    double phys = 0;
    rt_mem_numbers(&phys,NULL);
    FILE *f=fopen(diagPath(NO).fileSystemRepresentation,"a");
    if (!f) return;
    if (!fseek(f,0,SEEK_END) && ftell(f)<500*1024)
        fprintf(f,"%.1f %s %s %s %lld %lld %.0f %zu %d %d %d %dx%d %x cdn=%d received=%lld error=%d touch=%u/%u/%u/%u/%u\n",
            now-diagStart, event ?: "tick", (unsigned)scene<4 ? scenes[scene] : "?",
            (unsigned)phase<4 ? phases[phase] : "?", count, rt_vk_frames_total(), phys,
            os_proc_available_memory()>>20, rt_ios_quality_preset(), rt_ios_native_resolution(),
            rt_gfx_fps_limit(),g_ios_draw_w,g_ios_draw_h,rt_practice_status(),
            rt_ios_content_stage(),rt_ios_content_bytes(),rt_ios_content_error(),
            rt_ios_touch_count(IOS_TOUCH_BEGAN),rt_ios_touch_count(IOS_TOUCH_MOVE),
            rt_ios_touch_count(IOS_TOUCH_REPAIRED),rt_ios_touch_count(IOS_TOUCH_SENT),
            rt_ios_touch_count(IOS_TOUCH_HANDLED));
    fclose(f);
}

static BOOL diagChinese(void) {
    return [NSLocale.preferredLanguages.firstObject.lowercaseString hasPrefix:@"zh"];
}
static void shareReport(UIViewController *host, BOOL previous, BOOL zh) {
    if (!host || host.presentedViewController) return;
    /* A stable snapshot lets the game continue writing during the share. */
    NSString *file = [NSString stringWithFormat:@"WZM-iOS-%lld.txt",
                      (long long)(NSDate.date.timeIntervalSince1970 * 1000)];
    NSURL *url = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:file]];
    if (!diagHasReport(previous) || ![NSFileManager.defaultManager copyItemAtURL:[NSURL fileURLWithPath:diagPath(previous)] toURL:url error:nil]) {
        UIAlertController *err = [UIAlertController alertControllerWithTitle:zh ? @"暂时无法导出日志" : @"Report unavailable"
            message:zh ? @"请到「文件」中的游戏目录查看 WZM-Report.txt。" : @"Look for WZM-Report.txt in the app folder in Files."
            preferredStyle:UIAlertControllerStyleAlert];
        [err addAction:[UIAlertAction actionWithTitle:zh ? @"知道了" : @"OK" style:UIAlertActionStyleCancel handler:nil]];
        [host presentViewController:err animated:YES completion:nil];
        return;
    }
    /* A fatal event can occur after the last periodic sample. */
    NSString *raw = [NSHomeDirectory() stringByAppendingPathComponent:previous ?
        @"Documents/wzm_log_previous.txt" : @"Documents/wzm_log.txt"];
    FILE *src = fopen(raw.fileSystemRepresentation,"r");
    FILE *dst = fopen(url.fileSystemRepresentation,"a");
    if (src && dst) wzmDiagnosticSummary(src,dst);
    if (src) fclose(src);
    if (dst) fclose(dst);
    UIActivityViewController *sheet = [[UIActivityViewController alloc] initWithActivityItems:@[url] applicationActivities:nil];
    UIPopoverPresentationController *popover = sheet.popoverPresentationController;
    popover.sourceView = host.view;
    popover.sourceRect = CGRectMake(CGRectGetMidX(host.view.bounds),CGRectGetMidY(host.view.bounds),1,1);
    popover.permittedArrowDirections = 0;
    sheet.completionWithItemsHandler = ^(UIActivityType type, BOOL done, NSArray *items, NSError *err) {
        [NSFileManager.defaultManager removeItemAtURL:url error:nil];
    };
    [host presentViewController:sheet animated:YES completion:nil];
}

/* No engine, Metal allocations or log rotation until the player has had a
 * chance to export the report. This also works on devices that exit early. */
@interface WZMRecovery : UIViewController
@property(nonatomic,copy) void (^resume)(void);
@end
@implementation WZMRecovery
- (void)viewDidLoad {
    [super viewDidLoad];
    BOOL zh = diagChinese();
    self.view.backgroundColor = [UIColor colorWithRed:0.055 green:0.068 blue:0.08 alpha:1];
    UILabel *title = [[UILabel alloc] init];
    title.font = [UIFont systemFontOfSize:23 weight:UIFontWeightBold];
    title.textColor = UIColor.whiteColor;
    title.textAlignment = NSTextAlignmentCenter;
    title.text = zh ? @"上次加载中断" : @"Loading was interrupted";
    title.text = [NSString stringWithFormat:@"%@  ·  v%@",title.text,iosPortVersion()];
    UILabel *note = [[UILabel alloc] init];
    note.font = [UIFont systemFontOfSize:14];
    note.textAlignment = NSTextAlignmentCenter;
    note.textColor = UIColor.lightGrayColor;
    note.numberOfLines = 0;
    note.text = zh ? @"已在本机保存上次日志，包含机型、系统版本、加载进度和内存用量。分享时由你选择接收人。" :
        @"A report is saved on this device. It includes the device model, system version, loading progress and memory use. You choose who receives it.";
    UIButton *send = [UIButton buttonWithType:UIButtonTypeSystem];
    [send setTitle:zh ? @"  分享上次日志" : @"  Share last report" forState:UIControlStateNormal];
    [send setImage:[UIImage systemImageNamed:@"square.and.arrow.up"] forState:UIControlStateNormal];
    send.tintColor = UIColor.blackColor;
    send.backgroundColor = [UIColor colorWithRed:1 green:0.81 blue:0.22 alpha:1];
    send.layer.cornerRadius = 12;
    [send addTarget:self action:@selector(exportPrevious) forControlEvents:UIControlEventTouchUpInside];
    UIButton *play = [UIButton buttonWithType:UIButtonTypeSystem];
    [play setTitle:zh ? @"继续启动游戏" : @"Continue to game" forState:UIControlStateNormal];
    play.tintColor = UIColor.whiteColor;
    [play addTarget:self action:@selector(start) forControlEvents:UIControlEventTouchUpInside];
    UIStackView *stack = [[UIStackView alloc] initWithArrangedSubviews:@[title,note,send,play]];
    stack.axis=UILayoutConstraintAxisVertical;
    stack.spacing=12;
    stack.translatesAutoresizingMaskIntoConstraints=NO;
    [self.view addSubview:stack];
    UILayoutGuide *area=self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [stack.centerXAnchor constraintEqualToAnchor:area.centerXAnchor],
        [stack.centerYAnchor constraintEqualToAnchor:area.centerYAnchor],
        [stack.widthAnchor constraintLessThanOrEqualToAnchor:area.widthAnchor constant:-36],
        [stack.widthAnchor constraintLessThanOrEqualToConstant:390],
        [send.heightAnchor constraintEqualToConstant:46],
        [play.heightAnchor constraintEqualToConstant:44]
    ]];
}
- (void)exportPrevious { shareReport(self,NO,diagChinese()); }
- (void)start { if (self.resume) self.resume(); }
@end
