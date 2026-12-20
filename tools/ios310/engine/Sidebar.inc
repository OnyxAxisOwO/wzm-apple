// Native page controls live inside a single content pane. Navigation and
// theme live outside it, so the pane never jumps when the page changes.
- (void)chooseTheme:(UISegmentedControl *)sender {
    BOOL glass=sender.selectedSegmentIndex==1;
    if (glass==appleLook) return;
    [NSUserDefaults.standardUserDefaults setBool:glass forKey:@"lp.glass"];
    NSInteger page=_tabs.selectedSegmentIndex;
    dispatch_async(dispatch_get_main_queue(),^{ rebuildTheme(page); });
}
- (void)chooseSide:(UIButton *)sender {
    _tabs.selectedSegmentIndex=sender.tag;
    [self selectPage];
}
- (void)paintSide {
    NSInteger selected=_tabs.selectedSegmentIndex;
    for (UIButton *b in _navigation) {
        BOOL on=b.tag==selected;
        UIColor *fg=on?(appleLook ? UIColor.whiteColor : UIColor.blackColor):[UIColor colorWithWhite:0.89 alpha:1];
        b.backgroundColor=on?(appleLook ? UIColor.systemBlueColor : practiceGold()) : UIColor.clearColor;
        [b setTitleColor:fg forState:UIControlStateNormal];
        b.tintColor=fg;
        b.accessibilityTraits=UIAccessibilityTraitButton|(on?UIAccessibilityTraitSelected:0);
        if (on) _title.text=b.accessibilityLabel;
    }
}
- (void)buildSidebar {
    _panel.accessibilityIdentifier=@"WZMPracticeMenuPanel";
    _panel.clipsToBounds=YES;
    _panel.layer.cornerRadius=appleLook ? 24:10;
    _panel.overrideUserInterfaceStyle=UIUserInterfaceStyleDark;
    _panel.backgroundColor=[UIColor colorWithRed:.055 green:.072 blue:.087 alpha:.985];
    if (appleLook) {
        _panel.backgroundColor=[UIColor colorWithWhite:.045 alpha:.47];
        UIVisualEffectView *blur=[[UIVisualEffectView alloc] initWithEffect:
            [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThickMaterialDark]];
        blur.frame=_panel.bounds;
        blur.userInteractionEnabled=NO;
        [_panel insertSubview:blur atIndex:0];
    }
    UIView *rail=[[UIView alloc] initWithFrame:CGRectMake(0,0,132,366)];
    rail.backgroundColor=appleLook?[UIColor colorWithWhite:1 alpha:.05]:[UIColor colorWithRed:.093 green:.115 blue:.136 alpha:1];
    [_panel addSubview:rail];
    UIImageView *mark=[[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"scope"]];
    mark.frame=CGRectMake(17,16,22,22);
    mark.tintColor=practiceGold();
    [rail addSubview:mark];
    UILabel *brand=practiceText(rail,CGRectMake(45,12,81,30),16,UIFontWeightBlack);
    brand.text=@"WZM iOS";
    if (!appleLook) brand.font=[UIFont monospacedSystemFontOfSize:16 weight:UIFontWeightHeavy];
    NSArray *icons=@[@"slider.horizontal.3",@"figure.run",@"photo.on.rectangle",@"waveform.path.ecg",@"info.circle"];
    NSArray *titles=@[@"功能",@"训练",@"画质",@"帧率",@"须知"];
    NSMutableArray *buttons=[NSMutableArray array];
    for (int i=0;i<5;i++) {
        UIButton *b=[UIButton buttonWithType:UIButtonTypeCustom];
        b.frame=CGRectMake(10,57+49*i,112,42);
        b.tag=i;
        b.titleLabel.font=[UIFont systemFontOfSize:14 weight:UIFontWeightSemibold];
        b.layer.cornerRadius=appleLook?11:5;
        b.layer.cornerCurve=kCACornerCurveContinuous;
        UIImage *symbol=[UIImage systemImageNamed:icons[i] withConfiguration:
            [UIImageSymbolConfiguration configurationWithPointSize:15 weight:UIImageSymbolWeightSemibold]];
        [b setImage:symbol forState:UIControlStateNormal];
        [b setTitle:[@"   " stringByAppendingString:titles[i]] forState:UIControlStateNormal];
        b.accessibilityLabel=titles[i];
        [b addTarget:self action:@selector(chooseSide:) forControlEvents:UIControlEventTouchUpInside];
        [rail addSubview:b];
        [buttons addObject:b];
    }
    _navigation=buttons;
    UISegmentedControl *theme=[[UISegmentedControl alloc] initWithItems:@[@"绿色",@"蓝色"]];
    theme.frame=CGRectMake(10,316,112,36);
    theme.selectedSegmentIndex=appleLook?1:0;
    theme.accessibilityLabel=@"菜单主题";
    theme.selectedSegmentTintColor=appleLook?UIColor.systemBlueColor:practiceGold();
    [theme setTitleTextAttributes:@{NSForegroundColorAttributeName:appleLook?UIColor.whiteColor:UIColor.blackColor,
        NSFontAttributeName:[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold]} forState:UIControlStateSelected];
    [theme addTarget:self action:@selector(chooseTheme:) forControlEvents:UIControlEventValueChanged];
    [rail addSubview:theme];
    UIView *line=[[UIView alloc] initWithFrame:CGRectMake(132,0,0.5,366)];
    line.backgroundColor=[UIColor colorWithWhite:1 alpha:.1];
    [_panel addSubview:line];
    gameRule(_content,44);
    [self paintSide];
}
