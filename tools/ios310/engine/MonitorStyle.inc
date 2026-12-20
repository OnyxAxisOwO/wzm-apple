// Native monitor controls are kept inside the fixed-size FPS page. Retain
// the existing corner IDs so an upgrade will not move a saved monitor.
static const NSInteger meterPositions[]={1,4,0,3,2};
static const CGFloat meterSizes[]={10,12,15,18};
static NSString *const meterKeys[]={@"lp.corner",@"lp.font",@"lp.shadow",@"lp.backdrop",@"lp.ink"};
static const NSInteger meterDefaults[]={4,1,1,1,0};
static NSInteger meterValue(NSInteger row) {
    NSNumber *number=[NSUserDefaults.standardUserDefaults objectForKey:meterKeys[row]];
    return number ? number.integerValue : meterDefaults[row];
}
- (void)readStyle {
    for (int row=0;row<5;row++) {
        NSInteger choice=meterValue(row);
        if (!row) {
            _meterCorner=choice>=0 && choice<5 ? choice : meterDefaults[0];
            for (NSInteger n=0;n<5;n++) if (meterPositions[n]==_meterCorner) { choice=n; break; }
        }
        UISegmentedControl *selector=_meterOptions[row];
        selector.selectedSegmentIndex=choice>=0 && choice<(NSInteger)selector.numberOfSegments ? choice : meterDefaults[row];
    }
    _monitor.font=[UIFont monospacedDigitSystemFontOfSize:meterSizes[_meterOptions[1].selectedSegmentIndex]
                                                  weight:UIFontWeightSemibold];
    NSInteger depth=_meterOptions[2].selectedSegmentIndex;
    _monitor.shadowColor=depth ? [UIColor colorWithWhite:0 alpha:depth==1?0.62:1] : nil;
    _monitor.shadowOffset=CGSizeMake(0,depth==2?2:1);
    NSInteger bg=_meterOptions[3].selectedSegmentIndex;
    _monitor.backgroundColor=[UIColor colorWithRed:0.02 green:0.035 blue:0.04 alpha:bg==0?0:bg==1?0.52:0.85];
    _meterColor=@[[UIColor colorWithRed:0.66 green:1 blue:0.83 alpha:1],UIColor.whiteColor,practiceGold()][_meterOptions[4].selectedSegmentIndex];
    _monitor.textColor=_meterColor;
    _statsNext=0;
    [self sizeMeter];
}
- (void)saveStyle:(UISegmentedControl *)control {
    NSInteger i=control.selectedSegmentIndex;
    if (i<0 || i>=(NSInteger)control.numberOfSegments) return;
    [NSUserDefaults.standardUserDefaults setInteger:control.tag ? i : meterPositions[i] forKey:meterKeys[control.tag]];
    [self readStyle];
}
- (void)resetStyle {
    for (int i=0;i<5;i++)
        [NSUserDefaults.standardUserDefaults setInteger:meterDefaults[i] forKey:meterKeys[i]];
    [self readStyle];
}
- (void)moveMonitor {
    NSInteger next=(_meterCorner+1)%5;
    [NSUserDefaults.standardUserDefaults setInteger:next forKey:meterKeys[0]];
    [self readStyle];
}
- (void)sizeMeter {
    if (_monitor.hidden) return;
    CGFloat limit=MAX(100,CGRectGetWidth(self.area)-24);
    CGSize size=[_monitor sizeThatFits:CGSizeMake(limit,CGFLOAT_MAX)];
    _monitor.bounds=CGRectMake(0,0,ceil(size.width)+16,ceil(size.height)+8);
    [self placeMonitor];
}
- (void)placeMonitor {
    if (_monitor.hidden) return;
    CGRect area=self.area;
    CGFloat w=_monitor.bounds.size.width,h=_monitor.bounds.size.height;
    CGFloat left=CGRectGetMinX(area)+3,right=CGRectGetMaxX(area)-w-3;
    CGFloat top=CGRectGetMinY(area)+2,bottom=CGRectGetMaxY(area)-h-2;
    CGFloat x=(_meterCorner==4) ? CGRectGetMidX(area)-w/2 : (_meterCorner&1) ? left : right;
    CGFloat y=(_meterCorner&2) ? bottom : top;
    // While the panel is open, keep the live values visible beside it.
    if (!_panel.hidden && CGRectIntersectsRect(CGRectMake(x,y,w,h),_panel.frame))
        x=CGRectGetMidX(_panel.frame)>CGRectGetMidX(area)?left:right;
    if (versionLabel.superview==_host && CGRectIntersectsRect(CGRectMake(x,y,w,h),CGRectInset(versionLabel.frame,-3,-3)))
        y=ceil(CGRectGetMaxY(versionLabel.frame))+4;
    _monitor.frame=CGRectMake(round(x),round(y),w,h);
}
- (void)toggleStyle {
    _meterSheet.hidden=!_meterSheet.hidden;
    [self placeMonitor];
}
- (UIButton *)meterButton:(NSString *)title in:(UIView *)parent frame:(CGRect)frame action:(SEL)action {
    UIButton *b=[UIButton buttonWithType:UIButtonTypeSystem];
    b.frame=frame;
    [b setTitle:title forState:UIControlStateNormal];
    b.titleLabel.font=[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold];
    b.tintColor=practiceGold();
    [b addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    [parent addSubview:b];
    return b;
}
- (void)buildStyle {
    UIView *page=_pages[2];
    UIButton *open=[self meterButton:@"显示样式 ›" in:page frame:CGRectMake(151,111,86,34) action:@selector(toggleStyle)];
    open.accessibilityLabel=@"显示样式";
    open.backgroundColor=[practiceGold() colorWithAlphaComponent:0.11];
    open.layer.cornerRadius=8;
    _meterSheet=[[UIView alloc] initWithFrame:page.bounds];
    _meterSheet.backgroundColor=[UIColor colorWithRed:0.060 green:0.074 blue:0.084 alpha:1];
    _meterSheet.hidden=YES;
    [page addSubview:_meterSheet];
    [self meterButton:@"‹ 返回" in:_meterSheet frame:CGRectMake(4,0,70,40) action:@selector(toggleStyle)];
    UILabel *title=practiceText(_meterSheet,CGRectMake(76,0,168,40),15,UIFontWeightSemibold);
    title.text=@"监视器样式";
    title.textAlignment=NSTextAlignmentCenter;
    [self meterButton:@"恢复默认" in:_meterSheet frame:CGRectMake(236,0,80,40) action:@selector(resetStyle)];
    NSArray *names=@[@"位置",@"字号",@"阴影",@"底色",@"字色"];
    NSArray *choices=@[@[@"左上",@"中上",@"右上",@"左下",@"右下"],@[@"小",@"标准",@"大",@"特大"],
                       @[@"关",@"浅",@"深"],@[@"透明",@"半透",@"深色"],@[@"薄荷",@"白色",@"金色"]];
    for (NSInteger row=0;row<5;row++) {
        CGFloat y=44+row*45;
        UILabel *label=practiceText(_meterSheet,CGRectMake(15,y,42,36),13,UIFontWeightMedium);
        label.text=names[row];
        UISegmentedControl *c=[[UISegmentedControl alloc] initWithItems:choices[row]];
        c.frame=CGRectMake(58,y,248,36);
        c.accessibilityLabel=names[row];
        c.tag=row;
        c.backgroundColor=[UIColor colorWithWhite:1 alpha:0.08];
        c.selectedSegmentTintColor=practiceGold();
        [c setTitleTextAttributes:@{NSForegroundColorAttributeName:UIColor.lightGrayColor,
            NSFontAttributeName:[UIFont systemFontOfSize:13 weight:UIFontWeightMedium]} forState:UIControlStateNormal];
        [c setTitleTextAttributes:@{NSForegroundColorAttributeName:UIColor.blackColor,
            NSFontAttributeName:[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold]} forState:UIControlStateSelected];
        [c addTarget:self action:@selector(saveStyle:) forControlEvents:UIControlEventValueChanged];
        [_meterSheet addSubview:c];
        _meterOptions[row]=c;
    }
    [self readStyle];
}
