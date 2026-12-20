/* Two small interactive views above the Metal layer. There is deliberately no
 * full-screen gesture recognizer or backdrop consuming the game's touches. */
#include "ios_practice.h"
extern int rt_gfx_fps_limit(void);
extern const char *rt_game_lang(void);

@class WZMShaderProgress, WZMLoadLog;
@interface WZMPracticeMenu : NSObject {
    __weak UIView *_host;
    UIButton *_button, *_group;
    UIView *_panel;
    UIView *_pages[5], *_detail;
    UIButton *_back, *_report[2];
    UILabel *_title, *_hint, *_rowTitles[14], *_qualityNote, *_recommendation;
    UILabel *_resolution, *_fpsNote, *_noticeTitle, *_notice, *_caution, *_explanation;
    UISwitch *_controls[14], *_shield, *_flight, *_camera, *_enemies, *_recoil, *_blueprints, *_nativeSwitch, *_fast, *_overlay;
    UISegmentedControl *_tabs, *_quality, *_fps, *_walkRate;
    UIButton *_metric[6];
    UILabel *_monitor;
    unsigned _metrics;
    BOOL _primed;
    CFTimeInterval _statsNext;
    int _lastSlow;
    CFTimeInterval _nextRefresh;
    CADisplayLink *_refresh;
    WZMShaderProgress *_progress;
    WZMLoadLog *_loadLog;
    BOOL _right, _zh, _dragging;
    CGFloat _heightFraction;
    CGPoint _start;
    unsigned _shown;
    int _rate;
    CFTimeInterval _nextCheck, _mapStarted;
}
- (instancetype)initWithHost:(UIView *)host;
- (void)layout;
- (void)stop;
@end

static UIColor *practiceGold(void) { return [UIColor colorWithRed:1 green:0.81 blue:0.22 alpha:1]; }
static UILabel *practiceText(UIView *inView, CGRect frame, CGFloat size, UIFontWeight weight) {
    UILabel *label = [[UILabel alloc] initWithFrame:frame];
    label.font = [UIFont systemFontOfSize:size weight:weight];
    label.textColor = UIColor.whiteColor;
    label.adjustsFontSizeToFitWidth = YES;
    label.minimumScaleFactor = 0.75;
    [inView addSubview:label];
    return label;
}
#include "ios_shader_ui.inc"
#include "ios_load_log.inc"
@implementation WZMPracticeMenu
#include "ios_perf_ui.inc"
#include "ios_menu_pages.inc"
- (instancetype)initWithHost:(UIView *)host {
    if (!(self = [super init])) return nil;
    _host = host;
    _progress = [[WZMShaderProgress alloc] init];
    [host addSubview:_progress];
    _loadLog = [[WZMLoadLog alloc] init];
    [host addSubview:_loadLog];
    [self addMonitorTo:host];
    _shown = UINT_MAX;
    NSUserDefaults *prefs = NSUserDefaults.standardUserDefaults;
    _right = [prefs boolForKey:@"practiceRight"];
    _heightFraction = [prefs objectForKey:@"practiceY"] ? [prefs doubleForKey:@"practiceY"] : 0.33;
    _panel = [[UIView alloc] initWithFrame:CGRectMake(0,0,320,308)];
    _panel.backgroundColor = [UIColor colorWithRed:0.060 green:0.074 blue:0.084 alpha:0.96];
    _panel.layer.cornerRadius = 17;
    _panel.layer.cornerCurve = kCACornerCurveContinuous;
    _panel.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.21].CGColor;
    _panel.layer.borderWidth = 0.7;
    _panel.hidden = YES;
    [host addSubview:_panel];
    _title = practiceText(_panel, CGRectMake(16,6,106,31),17,UIFontWeightBold);
    _hint = practiceText(_panel, CGRectMake(120,6,152,31),11,UIFontWeightMedium);
    _hint.textAlignment = NSTextAlignmentRight;
    _hint.textColor = [UIColor colorWithWhite:0.76 alpha:1];
    [self buildPages];
    _group = [UIButton buttonWithType:UIButtonTypeSystem];
    _group.frame = CGRectMake(64,263,192,44);
    _group.autoresizingMask = UIViewAutoresizingFlexibleTopMargin;
    _group.titleLabel.font = [UIFont monospacedDigitSystemFontOfSize:13 weight:UIFontWeightSemibold];
    _group.tintColor = practiceGold();
    [_group setImage:[UIImage systemImageNamed:@"doc.on.doc"
                      withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:12]] forState:UIControlStateNormal];
    [_group addTarget:self action:@selector(copyGroup) forControlEvents:UIControlEventTouchUpInside];
    [_panel addSubview:_group];
    UILabel *version = practiceText(_panel,CGRectMake(257,263,52,44),11,UIFontWeightMedium);
    version.autoresizingMask = UIViewAutoresizingFlexibleTopMargin;
    version.textAlignment = NSTextAlignmentRight;
    version.textColor = UIColor.lightGrayColor;
    version.text = [@"v" stringByAppendingString:iosPortVersion()];
    UIButton *close = [UIButton buttonWithType:UIButtonTypeSystem];
    close.frame = CGRectMake(276,0,44,42);
    close.accessibilityLabel = [NSLocale.preferredLanguages.firstObject.lowercaseString hasPrefix:@"zh"] ? @"关闭游戏菜单" : @"Close game menu";
    [close setImage:[UIImage systemImageNamed:@"xmark"] forState:UIControlStateNormal];
    close.tintColor = UIColor.lightGrayColor;
    [close addTarget:self action:@selector(toggleMenu) forControlEvents:UIControlEventTouchUpInside];
    [_panel addSubview:close];

    _button = [UIButton buttonWithType:UIButtonTypeCustom];
    _button.bounds = CGRectMake(0,0,44,44);
    _button.layer.cornerRadius = 22;
    _button.layer.borderWidth = 1.0;
    _button.layer.shadowColor = UIColor.blackColor.CGColor;
    _button.layer.shadowOffset = CGSizeMake(0,1);
    _button.layer.shadowRadius = 3;
    _button.layer.shadowOpacity = 0.28;
    [_button setImage:[UIImage systemImageNamed:@"slider.horizontal.3"
                            withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:18 weight:UIImageSymbolWeightBold]]
             forState:UIControlStateNormal];
    [_button addTarget:self action:@selector(toggleMenu) forControlEvents:UIControlEventTouchUpInside];
    UIPanGestureRecognizer *drag = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(drag:)];
    drag.maximumNumberOfTouches = 1;
    [_button addGestureRecognizer:drag];
    _button.hidden = YES;
    [host addSubview:_button];
    [self layout];
    _refresh = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
    [_refresh addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    return self;
}
- (void)stop { [_refresh invalidate]; _refresh = nil; }
- (CGRect)area {
    return CGRectInset(UIEdgeInsetsInsetRect(_host.bounds, _host.safeAreaInsets), 6, 6);
}
- (void)placePanel {
    CGRect a = self.area;
    CGFloat panelHeight = (!_pages[0].hidden || !_pages[2].hidden || !_pages[4].hidden) ? 398 : !_pages[3].hidden ? 353 : 308;
    _panel.bounds = CGRectMake(0,0,320,panelHeight);
    CGFloat scale = MIN(1.0,MIN(CGRectGetHeight(a)/panelHeight,(CGRectGetWidth(a)-52)/320.0));
    CGFloat width = 320*scale, height = panelHeight*scale;
    CGFloat x = _button.center.x < CGRectGetMidX(a) ? CGRectGetMaxX(_button.frame)+8 : CGRectGetMinX(_button.frame)-8-width;
    x = MAX(CGRectGetMinX(a), MIN(x, CGRectGetMaxX(a)-width));
    CGFloat y = MAX(CGRectGetMinY(a), MIN(_button.center.y-height/2, CGRectGetMaxY(a)-height));
    _panel.transform = CGAffineTransformMakeScale(scale,scale);
    _panel.center = CGPointMake(round(x+width/2),round(y+height/2));
    /* Keep the loading status readable with the settings open. */
    CGRect space = a;
    if (!_panel.hidden) {
        if (CGRectGetMidX(_panel.frame) > CGRectGetMidX(a))
            space.size.width = CGRectGetMinX(_panel.frame) - CGRectGetMinX(a) - 8;
        else {
            space.origin.x = CGRectGetMaxX(_panel.frame) + 8;
            space.size.width = CGRectGetMaxX(a) - space.origin.x;
        }
    }
    CGFloat fit = MAX(0.1,MIN(1,space.size.width/330));
    _progress.transform = CGAffineTransformMakeScale(fit,fit);
    _progress.center = CGPointMake(CGRectGetMidX(space),CGRectGetMidY(space));
    [_loadLog placeIn:space];
    [self placeMonitor];
}
- (void)layout {
    if (_dragging) return;
    CGRect a = self.area;
    if (a.size.width < 44 || a.size.height < 44) return;
    _button.center = CGPointMake(_right ? CGRectGetMaxX(a)-22 : CGRectGetMinX(a)+22,
        round(CGRectGetMinY(a)+22+MAX(0,MIN(_heightFraction,1))*(a.size.height-44)));
    [self placePanel];
}
- (void)drag:(UIPanGestureRecognizer *)pan {
    CGRect a = self.area;
    if (pan.state == UIGestureRecognizerStateBegan) {
        _dragging = YES;
        _start = _button.center;
    }
    CGPoint d = [pan translationInView:_host];
    _button.center = CGPointMake(MAX(CGRectGetMinX(a)+22,MIN(_start.x+d.x,CGRectGetMaxX(a)-22)),
                                 MAX(CGRectGetMinY(a)+22,MIN(_start.y+d.y,CGRectGetMaxY(a)-22)));
    if (!_panel.hidden) [self placePanel];
    if (pan.state == UIGestureRecognizerStateEnded || pan.state == UIGestureRecognizerStateCancelled) {
        _right = _button.center.x > CGRectGetMidX(a);
        _heightFraction = (_button.center.y-CGRectGetMinY(a)-22)/MAX(1,a.size.height-44);
        _dragging = NO;
        [NSUserDefaults.standardUserDefaults setBool:_right forKey:@"practiceRight"];
        [NSUserDefaults.standardUserDefaults setDouble:_heightFraction forKey:@"practiceY"];
        [UIView animateWithDuration:0.16 animations:^{ [self layout]; }];
    }
}
- (void)toggleMenu {
    if (_dragging) return;
    _panel.hidden = !_panel.hidden;
    [self layout];
    [self syncState];
    if (!_panel.hidden) {
        [self selectPage];
        _panel.alpha = 0;
        [UIView animateWithDuration:0.12 animations:^{ self->_panel.alpha = 1; }];
    }
}
- (void)showGroup {
    [_group setTitle:_zh ? @"  QQ 群 1138450665" : @"  QQ Group 1138450665" forState:UIControlStateNormal];
    _group.accessibilityHint = _zh ? @"轻点复制群号" : @"Tap to copy group number";
}
- (void)copyGroup {
    UIPasteboard.generalPasteboard.string = @"1138450665";
    [_group setTitle:_zh ? @"  群号已复制" : @"  Group number copied" forState:UIControlStateNormal];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(showGroup) object:nil];
    [self performSelector:@selector(showGroup) withObject:nil afterDelay:1.5];
}
- (void)syncState {
    unsigned state = rt_practice_status();
    BOOL zh = !strcmp(rt_game_lang(), "zh");
    if (_shown == state && _zh == zh) return;
    _shown = state; _zh = zh;
    [self showGroup];
    BOOL active = (state & PRACTICE_OPTIONS) != 0, blocked = (state & PRACTICE_BLOCKED) != 0;
    _button.backgroundColor = active ? practiceGold() : [UIColor colorWithWhite:0.055 alpha:0.73];
    _button.tintColor = active ? UIColor.blackColor : practiceGold();
    _button.layer.borderColor = [practiceGold() colorWithAlphaComponent:0.8].CGColor;
    _title.text = zh ? @"游戏菜单" : @"Game menu";
    _button.accessibilityLabel = _title.text;
    _button.accessibilityHint = zh ? @"轻点展开或收起，拖动可移位" : @"Tap to toggle, drag to move";
    [self menuLanguage];
    [self refreshDisplayOptions];
    _hint.text = blocked ? (zh ? @"联机时不可用" : @"Practice unavailable") :
        state & PRACTICE_READY ? (state & PRACTICE_NOCLIP ?
            (zh ? @"离开墙体后再关闭穿墙" : @"Exit walls before disabling") :
            (zh ? @"本地人机 · 本局生效" : @"Solo practice active")) :
        (zh ? @"训练功能仅限本地人机" : @"Solo practice only");
    _shield.enabled = _flight.enabled = _camera.enabled = _enemies.enabled = _recoil.enabled = !blocked;
    _recoil.on = (state & PRACTICE_NO_RECOIL) != 0;
    for (int i=0;i<5;i++) {
        _controls[9+i].enabled=!blocked;
        _controls[9+i].on=(state & trainingOptions[i])!=0;
    }
    _walkRate.enabled=!blocked;
    _enemies.on = (state & PRACTICE_ENEMIES) != 0;
    _camera.on = (state & PRACTICE_THIRD) != 0;
    _shield.on = (state & PRACTICE_PROTECT) != 0;
    _flight.on = (state & PRACTICE_NOCLIP) != 0;
}
- (void)tick:(CADisplayLink *)link {
    /* Request a matching display cadence without driving game logic from
     * UIKit. Throttle UI and settings reads, including in 120 Hz mode. */
    if (link.timestamp < _nextCheck) return;
    _nextCheck = link.timestamp + 0.25;
#ifndef WZM_RELEASE
    if (getenv("WZM_AIR_VALIDATE")) {
        FILE *f=fopen("wzm_practice_test.cmd","r");
        if (f) {
            int c=fgetc(f); fclose(f); remove("wzm_practice_test.cmd");
            if (c=='O') [self toggleMenu];
            unsigned op=c=='A'?PRACTICE_RESERVE:c=='M'?PRACTICE_MAGAZINE:c=='S'?PRACTICE_SPEED:c=='K'?PRACTICE_STREAKS:c=='U'?PRACTICE_SKILLS:0;
            if(op) rt_practice_set(op,(rt_practice_status()&op)==0);
            if(c=='5')rt_practice_speed(150);
            if(c=='2')rt_practice_speed(200);
            if (c=='D') [self explain:(UIButton *)_rowTitles[8].superview];
            if (c=='0') { _tabs.selectedSegmentIndex=0; [self selectPage]; }
            if (c=='T') { _tabs.selectedSegmentIndex=1; [self selectPage]; }
            if (c=='X' || c=='Y') {
                BOOL two = c=='Y';
                for (int j=0;j<14;j++) {
                    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,(int64_t)j*23000000),dispatch_get_main_queue(),^{
                        float w=g_ios_draw_w, h=g_ios_draw_h;
                        if (!j) {
                            RtInputEv down={.type=RT_IN_TOUCH,.action=0,.id=0,.x=w*(two?.16:.57),.y=h*(two?.68:.44)};
                            rt_ios_push_touch(&down,0);
                            if(two) { down.id=1; down.x=.56*w; down.y=.44*h; rt_ios_push_touch(&down,0); }
                        } else if (j<=12) {
                            RtInputEv move={.type=RT_IN_TOUCH,.action=2,.id=two?1:0,.moved=two?3:1};
                            if(two) { move.move_x[0]=.16*w; move.move_y[0]=h*(.68-j*.008); }
                            move.move_x[move.id]=w*(.57+j*.020);
                            move.move_y[move.id]=h*.44;
                            rt_ios_push_touch(&move,0);
                        } else {
                            RtInputEv up={.type=RT_IN_TOUCH,.action=1,.id=two?1:0,.x=.81*w,.y=.44*h};
                            rt_ios_push_touch(&up,0);
                            if(two) { up.id=0; up.x=.16*w; up.y=.584*h; rt_ios_push_touch(&up,0); }
                        }
                    });
                }
            }
            if (c=='Z') { [_host performSelector:@selector(cancelAllTouches)]; }
            UISwitch *ctrl=c=='P' ? _shield : c=='R' ? _recoil : c=='E' ? _enemies : nil;
            if (ctrl && ctrl.enabled) { ctrl.on=!ctrl.on; [self optionChanged:ctrl]; }
        }
    }
#endif
    int scene = rt_ios_scene();
    diagSample(link.timestamp,NULL);
    if (g_boot_native) {
        if (scene != IOS_PLAYING) _mapStarted = 0;
        else if (!_mapStarted) _mapStarted = link.timestamp;
        BOOL loading = scene == IOS_LOADING_MAP || (_mapStarted && link.timestamp - _mapStarted < 20);
        nativeMapPending(loading && !__atomic_load_n(&g_ios_background, __ATOMIC_ACQUIRE));
    }
    [_progress update:link.timestamp scene:scene];
    [_loadLog update:link.timestamp scene:scene];
    [self updateMonitor:link.timestamp scene:scene];
    if (rt_vk_frames_total() < 10) return;
    NSInteger panel = _host.window.screen.maximumFramesPerSecond;
    int requested = rt_gfx_fps_limit();
    if (scene == IOS_LOADING_MAP && requested > 30) requested = 30;
    int rate = (int)MIN(panel > 0 ? panel : 60, requested > 0 ? requested : 60);
    if (rate != _rate) {
        _rate = rate;
        link.preferredFrameRateRange = CAFrameRateRangeMake(MIN(rate, 80), rate, rate);
        fprintf(stderr, "[ios] preferred refresh %d Hz, panel %ld Hz\n", rate, (long)panel);
    }
    _button.hidden = NO;
    if (!_panel.hidden && link.timestamp > _nextRefresh && (!_pages[1].hidden || !_pages[2].hidden)) {
        [self refreshDisplayOptions];
        _nextRefresh = link.timestamp + 0.6;
    }
    [self syncState];
}
@end
