"""Compile the previous iOS UIKit menu against the native app's local controls."""
from .menu import HERE, once, section

NATIVE = HERE.parents[2]/'runtime'


def ui_sources(to):
    source=(NATIVE/'ios_practice_ui.inc').read_text()
    source=once(source,'    int _lastSlow;','')
    source=once(source,'    CADisplayLink *_refresh;','    NSTimer *_refresh;')
    source=once(source,'    int _rate;','')
    source=once(source,'    CFTimeInterval _nextCheck, _mapStarted;','    CFTimeInterval _mapStarted;')
    source=once(source,'    UILabel *_monitor;', '''    UILabel *_monitor;
    UIView *_meterSheet;
    UISegmentedControl *_meterOptions[5];
    NSInteger _meterCorner;
    UIColor *_meterColor;''')
    source=section(source,'#include "ios_shader_ui.inc"','@implementation WZMPracticeMenu','')
    source=section(source,'    _progress = [[WZMShaderProgress alloc]', '    [self addMonitorTo:host];','')
    source=section(source,'    /* Keep the loading status readable', '    [self placeMonitor];','')
    source=once(source,'''    _refresh = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick:)];
    [_refresh addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];''',
                '''    _refresh = [NSTimer timerWithTimeInterval:0.25 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:_refresh forMode:NSRunLoopCommonModes];''')
    source=section(source,'- (void)tick:(CADisplayLink *)link {','    if (rt_vk_frames_total() < 10) return;', '''- (void)tick:(NSTimer *)timer {
    CFTimeInterval now = CACurrentMediaTime();
    int scene = lpScene;
    if (_host.window && !CGRectEqualToRect(lastBounds,_host.bounds)) {
        lastBounds=_host.bounds; [self layout];
    }
    [self updateMonitor:now scene:scene];
    if (scene==IOS_STARTUP) { _button.hidden=YES; _panel.hidden=YES; return; }
''')
    source=section(source,'    if (rt_vk_frames_total() < 10) return;','    _button.hidden = NO;', '')
    source=source.replace('link.timestamp','now')
    source=once(source,'    _button.hidden = NO;', '''    _button.hidden = scene==IOS_LOADING_MAP && !atomic_load_explicit(&lpForceEnterBypass,memory_order_acquire);
    if (_button.hidden) _panel.hidden=YES;
    if (!_panel.hidden && _panel.superview!=_host) _panel.hidden=YES;''')
    source=once(source,'    _flight.on = (state & PRACTICE_NOCLIP) != 0;', '''    _flight.on = (state & PRACTICE_NOCLIP) != 0;
    const unsigned optionMap[14]={1,2,32,0,0,0,0,64,128,256,512,1024,2048,4096};
    for (int i=0;i<14;i++) if (optionMap[i]) {
        BOOL ready=(lpSupported & optionMap[i])!=0;
        _controls[i].enabled=!blocked && ready;
        if (!ready) _rowTitles[i].text=[_rowTitles[i].text stringByAppendingString:@"  ·  暂不可用"];
    }
    _walkRate.enabled=_controls[11].enabled;
    _blueprints.enabled=NO;
''')
    source=once(source,'    _group.frame = CGRectMake(64,263,192,44);', '    _group.frame = CGRectMake(196,263,119,44);')
    source=once(source,'    [_panel addSubview:_group];', """    [_panel addSubview:_group];
    UIButton *reload=[UIButton buttonWithType:UIButtonTypeSystem];
    reload.frame=CGRectMake(5,263,77,44);
    reload.autoresizingMask=UIViewAutoresizingFlexibleTopMargin;
    reload.tintColor=practiceGold();
    reload.titleLabel.font=[UIFont systemFontOfSize:14 weight:UIFontWeightSemibold];
    [reload setImage:[UIImage systemImageNamed:@"arrow.clockwise" withConfiguration:
        [UIImageSymbolConfiguration configurationWithPointSize:13]] forState:UIControlStateNormal];
    [reload setTitle:@" 重载" forState:UIControlStateNormal];
    reload.accessibilityLabel=@"重载游戏菜单";
    reload.accessibilityHint=@"刷新菜单与大厅模型，局内保留对局";
    [reload addTarget:self action:@selector(reloadTapped) forControlEvents:UIControlEventTouchUpInside];
    [_panel addSubview:reload];
    UIButton *username=[UIButton buttonWithType:UIButtonTypeSystem];
    username.frame=CGRectMake(79,263,116,44);
    username.autoresizingMask=UIViewAutoresizingFlexibleTopMargin;
    username.tintColor=practiceGold();
    username.titleLabel.font=[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold];
    [username setImage:[UIImage systemImageNamed:@"person.crop.circle" withConfiguration:
        [UIImageSymbolConfiguration configurationWithPointSize:14]] forState:UIControlStateNormal];
    [username setTitle:@" 更改用户名" forState:UIControlStateNormal];
    username.accessibilityLabel=@"更改用户名";
    [username addTarget:self action:@selector(changeName) forControlEvents:UIControlEventTouchUpInside];
    [_panel addSubview:username];""")
    source=section(source,'    UILabel *version =', '    UIButton *close =',
                   '    _group.titleLabel.font=[UIFont systemFontOfSize:11 weight:UIFontWeightMedium];\n')
    source=once(source,'- (void)copyGroup {', """- (void)changeName {
    lpNameDialog(playWindow());
}
- (void)copyGroup {""")
    source=once(source,'@"  QQ 群 1138450665"','@" 群 1138450665"')
    source=source.replace('_host.window.screen.maximumFramesPerSecond', 'panelHz()').replace('if (_host.window &&', 'if (_host &&')
    source=once(source,'- (void)stop;',"""- (void)stop;
- (void)detach;
- (void)reopen:(NSInteger)index;""")
    source=once(source,'- (void)toggleMenu {',"""- (void)detach {
    [self stop];
    [NSObject cancelPreviousPerformRequestsWithTarget:self];
    [_monitor removeFromSuperview];
    [_panel removeFromSuperview];
    [_button removeFromSuperview];
}
- (void)reloadTapped {
    NSInteger index=_tabs.selectedSegmentIndex;
    dispatch_async(dispatch_get_main_queue(),^{ reloadOverlay(index); });
}
- (void)reopen:(NSInteger)index {
    _tabs.selectedSegmentIndex=MAX(0,MIN(4,index));
    [self toggleMenu];
    _hint.text=@"菜单已重载";
    _hint.textColor=practiceGold();
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        self->_hint.textColor=[UIColor colorWithWhite:0.76 alpha:1];
        self->_shown=UINT_MAX;
        [self syncState];
    });
}
- (void)toggleMenu {""")
    pages=(NATIVE/'ios_menu_pages.inc').read_text()
    pages=pages.replace('_host.window.screen.maximumFramesPerSecond', 'panelHz()').replace('_host.window.rootViewController','playWindow().rootViewController')
    pages=once(pages,'    [self buildMetrics];', """    [self buildMetrics];
    [self buildStyle];""")
    pages=once(pages,'- (void)selectPage {',"""- (void)selectPage {
    _meterSheet.hidden=YES;""")
    pages=once(pages,'    info.tag = row;',"""    info.tag = row;
    if (row==6) info.frame=CGRectMake(12,y,136,44);""")
    pages=once(pages,'    i.tintColor =',"""    if (row==6) {
        _rowTitles[row].frame=CGRectMake(36,0,76,44);
        i.frame=CGRectMake(115,14,16,16);
    }
    i.tintColor =""")
    pages=once(pages,'@"战区为什么暂时玩不了？"','[NSString stringWithFormat:@"本地人机  ·  v%@  ·  iOS 3.10.0",iosPortVersion()]')
    pages=once(pages,'@"佛丹斯科需要同时加载大地图、角色和图形资源。当前版本分配内存时可能闪退，建议先玩多人对战。"',
               '@"轻点大厅右侧地图卡选择地图。佛丹斯科需另装资源，最多 32 人。当前没有装卸货场资源包。"')
    pages=once(pages,'@"Verdansk can run out of memory while loading terrain, players and graphics. Play standard multiplayer for now."',
               '@"Verdansk requires an extra download and supports up to 32 players. Shipment is unavailable."')
    pages=once(pages,'重建着色器时请勿退出，进度为预估值。','进图时请等候地图加载完成。')
    pages=section(pages,'    _resolution.text = restart ?', '    int hz = (int)panelHz();',
                  '    _resolution.text = pixelReadout(native);\n')
    pages=once(pages,'    BOOL restart = preset != g_boot_preset || native != g_boot_native;', '')
    pages=once(pages,'@"解锁原生分辨率"','@"原生分辨率"')
    pages=section(pages,'        @"按屏幕原生像素渲染','        @"在支持高刷的屏幕',
        '        @"屏幕是设备的物理像素，输出是游戏当前提交给 Metal 的画面尺寸。开启后请求全尺寸输出，实际以这两个读数为准。超低画质会关闭此项。",\n')
    pages=once(pages,'gameTabs(_pages[2],3,49,NO)','gameTabs(_pages[2],4,49,NO)')
    pages=once(pages,'    for (NSUInteger i=0;i<names.count;i++) {','''    [_fps setTitle:@"120 FPS" forSegmentAtIndex:3];
    for (NSUInteger i=0;i<names.count;i++) {''')
    pages=once(pages,'@"解锁 120 FPS"','@"无上限"')
    pages=once(pages,'@"Unlock 120 FPS"','@"Uncapped"')
    pages=section(pages,'        @"在支持高刷的屏幕','        @"轻点下方六项',
        '        @"打开后使用游戏最高帧率档位，跟随屏幕刷新率。关闭后恢复上次的固定档位。实际显示帧率受屏幕、温度和省电模式影响。",\n')
    pages=section(pages,'        @"Targets 120 FPS','        @"Select any of the six',
        '        @"Use the highest native setting and follow the display. Turn off to restore your previous fixed target.",\n')
    pages=section(pages,'    int cap = rt_gfx_fps_limit();','- (void)chooseQuality {','''    int cap=lpTarget;
    _fast.enabled=YES;
    _fast.on=lpUncapped;
    _overlay.on=rt_overlay_enabled();
    for (int i=0;i<4;i++) [_fps setEnabled:hz>=30*(i+1) forSegmentAtIndex:i];
    _fps.selectedSegmentIndex=lpUncapped ? UISegmentedControlNoSegment : cap/30-1;
    _fpsNote.text=lpUncapped
        ? [NSString stringWithFormat:@"无上限  ·  屏幕最高 %d Hz",hz]
        : [NSString stringWithFormat:@"屏幕最高 %d Hz  ·  目标 %d FPS",hz,cap];
}
''')
    pages=section(pages,'    int preset = (int)_quality.selectedSegmentIndex;','- (void)chooseFPS {','''    int preset = (int)_quality.selectedSegmentIndex;
    rt_ios_request_quality(preset, -1);
    _nextRefresh = CACurrentMediaTime()+0.6;
    [self refreshDisplayOptions];
}
''')
    pages=section(pages,'    _lastSlow = 30 *','- (void)chooseWalkRate {','''    NSInteger i=_fps.selectedSegmentIndex;
    if (i<0 || i>3) return;
    rt_ios_request_frame_options(30*((int)i+1),-1);
    [self refreshDisplayOptions];
}
''')
    pages=once(pages,'case 5: rt_ios_request_frame_options(sender.on ? 120 : (_lastSlow ?: 60), -1); break;',
                     'case 5: rt_ios_request_frame_options(sender.on ? 0 : -2,-1); [self refreshDisplayOptions]; break;')
    perf=(NATIVE/'ios_perf_ui.inc').read_text()
    perf=perf[perf.index('enum { StatFPS'):]
    perf=perf.replace('rt_vk_frame_stats2','lpFrameStats').replace('rt_cpu_percent','lpCPU').replace('rt_mem_numbers','lpMemory')
    perf=once(perf,'    _monitor.userInteractionEnabled = NO;', '''    _monitor.userInteractionEnabled = YES;
    _monitor.accessibilityLabel=@"性能监视器";
    [_monitor addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(moveMonitor)]];
''')
    perf=section(perf,'- (void)placeMonitor {','- (void)buildMetrics {',
                 (HERE/'MonitorStyle.inc').read_text()+'\n')
    perf=once(perf,'if (!_metrics || scene==IOS_STARTUP', 'if (!_metrics || lpMapPicker || scene==IOS_STARTUP')
    perf=once(perf,'practiceGold() : [UIColor colorWithRed:0.66 green:1 blue:0.83 alpha:1];',
                   'practiceGold() : _meterColor;')
    perf=once(perf,'''    CGSize size=[_monitor sizeThatFits:CGSizeMake(245,120)];
    _monitor.bounds=CGRectMake(0,0,ceil(size.width)+18,ceil(size.height)+9);
    _monitor.hidden=NO;
    [self placeMonitor];''','''    _monitor.hidden=NO;
    [self sizeMeter];''')
    from .Sidebar import sidebar
    source,pages=sidebar(source,pages)
    for name,text in [('ios_menu_pages.inc',pages),('ios_perf_ui.inc',perf),('LocalOverlay.h',source)]:
        (to/name).write_text(text)
    (to/'ios_practice.h').write_bytes((NATIVE/'ios_practice.h').read_bytes())
