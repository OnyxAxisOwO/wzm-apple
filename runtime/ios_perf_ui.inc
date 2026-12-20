/* This consumer replaces the old LUI overlay on iOS. Index 2 belongs to
 * the overlay. The heartbeat and console have separate sampling windows. */
extern void rt_vk_frame_stats2(double *, double *, double *);
extern double rt_cpu_percent(int, int *);
enum { StatFPS=1, StatFrame=2, StatCPU=4, StatRAM=8, StatFree=16, StatHeat=32 };

- (void)addMonitorTo:(UIView *)host {
    NSNumber *saved = [NSUserDefaults.standardUserDefaults objectForKey:@"wzmMonitorMask"];
    _metrics = saved ? saved.unsignedIntValue & 63 : StatFPS | StatFrame;
    _monitor = [[UILabel alloc] init];
    _monitor.backgroundColor = [UIColor colorWithRed:0.02 green:0.035 blue:0.04 alpha:0.78];
    _monitor.textColor = UIColor.whiteColor;
    _monitor.textAlignment = NSTextAlignmentCenter;
    _monitor.font = [UIFont monospacedDigitSystemFontOfSize:11 weight:UIFontWeightSemibold];
    _monitor.numberOfLines = 0;
    _monitor.clipsToBounds = YES;
    _monitor.layer.cornerRadius = 6;
    _monitor.hidden = YES;
    _monitor.userInteractionEnabled = NO;
    [host addSubview:_monitor];
}
- (void)placeMonitor {
    if (_monitor.hidden) return;
    CGRect a = self.area;
    CGFloat w = _monitor.bounds.size.width, h = _monitor.bounds.size.height;
    CGFloat x = CGRectGetMaxX(a)-w-4;
    if (!_panel.hidden && CGRectIntersectsRect(CGRectMake(x,a.origin.y+3,w,h),_panel.frame))
        x=CGRectGetMinX(a)+4;
    _monitor.frame = CGRectMake(round(x),round(CGRectGetMinY(a)+3),w,h);
}
- (void)buildMetrics {
    for (int i=0;i<6;++i) {
        UIButton *b = [UIButton buttonWithType:UIButtonTypeCustom];
        b.frame = CGRectMake(14+150*(i%2),151+40*(i/2),142,36);
        b.tag=i;
        b.titleLabel.font = [UIFont systemFontOfSize:12 weight:UIFontWeightSemibold];
        b.layer.cornerRadius=9;
        b.layer.borderWidth=0.7;
        [b addTarget:self action:@selector(changeMetric:) forControlEvents:UIControlEventTouchUpInside];
        [_pages[2] addSubview:b];
        _metric[i]=b;
    }
}
- (void)paintMetrics {
    NSArray *labels=_zh ? @[@"实测帧率",@"帧耗时",@"游戏 CPU 占用",@"游戏内存",@"剩余内存额度",@"系统热状态"] :
        @[@"FPS",@"Frame time",@"Game CPU",@"Game memory",@"Memory left",@"Thermal state"];
    for (int i=0;i<6;++i) {
        BOOL on=(_metrics & (1u<<i)) != 0;
        UIButton *b=_metric[i];
        UIColor *accent=on ? practiceGold() : UIColor.lightGrayColor;
        b.tintColor=accent;
        b.backgroundColor=on ? [practiceGold() colorWithAlphaComponent:0.10] : [UIColor colorWithWhite:1 alpha:0.045];
        b.layer.borderColor=[accent colorWithAlphaComponent:on ? 0.55 : 0.18].CGColor;
        [b setImage:[UIImage systemImageNamed:on ? @"checkmark.circle.fill" : @"circle"
                           withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:13]]
           forState:UIControlStateNormal];
        [b setTitle:[@"  " stringByAppendingString:labels[i]] forState:UIControlStateNormal];
        [b setTitleColor:on ? UIColor.whiteColor : UIColor.lightGrayColor forState:UIControlStateNormal];
        b.accessibilityLabel=labels[i];
        b.accessibilityValue=on ? (_zh ? @"已选择" : @"Selected") : (_zh ? @"未选择" : @"Not selected");
    }
}
- (void)saveMetrics {
    [NSUserDefaults.standardUserDefaults setInteger:_metrics forKey:@"wzmMonitorMask"];
    [self paintMetrics];
    _nextRefresh=CACurrentMediaTime()+0.6;
    _statsNext=0;
    _primed=NO;
}
- (void)changeMetric:(UIButton *)sender {
    _metrics ^= 1u<<sender.tag;
    if (!_metrics || !_overlay.on) {
        _overlay.on=_metrics!=0;
        rt_ios_request_frame_options(-1,_overlay.on);
    }
    [self saveMetrics];
}
- (void)updateMonitor:(CFTimeInterval)now scene:(int)scene {
    if (!_metrics || scene==IOS_STARTUP || scene==IOS_LOADING_MAP || !rt_overlay_enabled()) {
        _monitor.hidden=YES;
        _primed=NO;
        return;
    }
    if (_primed && now < _statsNext) return;
    _statsNext=now+0.5;
    double fps=0,ms=0,peak=0,cpu=0,ram=0;
    int cores=1;
    if (_metrics & (StatFPS|StatFrame)) rt_vk_frame_stats2(&fps,&ms,&peak);
    if (_metrics & StatCPU) cpu=rt_cpu_percent(2,&cores);
    if (!_primed) { _primed=YES; return; }
    NSMutableArray *rows=[NSMutableArray arrayWithCapacity:3];
    NSMutableArray *pair=[NSMutableArray arrayWithCapacity:2];
    if (_metrics & StatFPS) [pair addObject:[NSString stringWithFormat:@"%.0f FPS",fps]];
    if (_metrics & StatFrame) [pair addObject:[NSString stringWithFormat:@"%.1f ms",ms]];
    if (pair.count) [rows addObject:[pair componentsJoinedByString:@"   ·   "]];
    [pair removeAllObjects];
    if (_metrics & StatCPU) [pair addObject:[NSString stringWithFormat:@"CPU %.0f%%",MIN(100.,cpu/MAX(1,cores))]];
    if (_metrics & StatRAM) {
        rt_mem_numbers(&ram,NULL);
        [pair addObject:[NSString stringWithFormat:@"RAM %.0f MiB",ram]];
    }
    if (pair.count) [rows addObject:[pair componentsJoinedByString:@"   ·   "]];
    [pair removeAllObjects];
    if (_metrics & StatFree) [pair addObject:[NSString stringWithFormat:_zh ? @"余量 %zu MiB" : @"Left %zu MiB",os_proc_available_memory()>>20]];
    NSInteger heat=NSProcessInfoThermalStateNominal;
    if (_metrics & StatHeat) {
        heat=NSProcessInfo.processInfo.thermalState;
        NSArray *states=_zh ? @[@"温度正常",@"轻微发热",@"明显发热",@"温度过高"] : @[@"Nominal",@"Warm",@"Serious",@"Critical"];
        [pair addObject:states[MIN((NSUInteger)heat,3u)]];
    }
    if (pair.count) [rows addObject:[pair componentsJoinedByString:@"   ·   "]];
    _monitor.textColor=heat>=NSProcessInfoThermalStateSerious ? practiceGold() : [UIColor colorWithRed:0.66 green:1 blue:0.83 alpha:1];
    _monitor.text=[rows componentsJoinedByString:@"\n"];
    CGSize size=[_monitor sizeThatFits:CGSizeMake(245,120)];
    _monitor.bounds=CGRectMake(0,0,ceil(size.width)+18,ceil(size.height)+9);
    _monitor.hidden=NO;
    [self placeMonitor];
}
