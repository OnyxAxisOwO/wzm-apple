/* Included in WZMPracticeMenu. Icons and titles open an explanation. */
static const unsigned trainingOptions[] = {
    PRACTICE_RESERVE, PRACTICE_MAGAZINE, PRACTICE_SPEED, PRACTICE_STREAKS, PRACTICE_SKILLS
};
static const unsigned walkPercent[] = {125,150,200};
static const int menuOrder[] = {0,4,1,2,3};
static UISegmentedControl *gameTabs(UIView *view, int count, CGFloat y, BOOL gold) {
    UISegmentedControl *t = [[UISegmentedControl alloc] initWithFrame:CGRectMake(14,y,292,32)];
    for (int i=0; i<count; i++) [t insertSegmentWithTitle:@" " atIndex:i animated:NO];
    t.backgroundColor = [UIColor colorWithWhite:1 alpha:0.09];
    t.selectedSegmentTintColor = gold ? practiceGold() : [UIColor colorWithWhite:0.32 alpha:1];
    [t setTitleTextAttributes:@{NSForegroundColorAttributeName:UIColor.lightGrayColor,
        NSFontAttributeName:[UIFont systemFontOfSize:13 weight:UIFontWeightMedium]} forState:UIControlStateNormal];
    [t setTitleTextAttributes:@{NSForegroundColorAttributeName:gold ? UIColor.blackColor : UIColor.whiteColor,
        NSFontAttributeName:[UIFont systemFontOfSize:13 weight:UIFontWeightBold]} forState:UIControlStateSelected];
    t.selectedSegmentIndex = 0;
    [view addSubview:t];
    return t;
}
static UIView *gameRule(UIView *view, CGFloat y) {
    UIView *line = [[UIView alloc] initWithFrame:CGRectMake(15,y,290,0.5)];
    line.backgroundColor = [UIColor colorWithWhite:1 alpha:0.16];
    [view addSubview:line];
    return line;
}
static UILabel *gameNote(UIView *view, CGFloat y, CGFloat h, CGFloat size) {
    UILabel *l = practiceText(view,CGRectMake(16,y,288,h),size,UIFontWeightRegular);
    l.numberOfLines = 0;
    l.textColor = [UIColor colorWithWhite:0.82 alpha:1];
    return l;
}
- (UISwitch *)newRow:(int)row page:(int)page y:(CGFloat)y icon:(NSString *)name {
    UIView *v = _pages[page];
    UIButton *info = [UIButton buttonWithType:UIButtonTypeSystem];
    info.frame = CGRectMake(12,y,230,44);
    info.tag = row;
    [info addTarget:self action:@selector(explain:) forControlEvents:UIControlEventTouchUpInside];
    [v addSubview:info];
    UIImageView *symbol = [[UIImageView alloc] initWithImage:[UIImage systemImageNamed:name]];
    symbol.frame = CGRectMake(4,12,21,21);
    symbol.tintColor = practiceGold();
    symbol.contentMode = UIViewContentModeScaleAspectFit;
    [info addSubview:symbol];
    _rowTitles[row] = practiceText(info, CGRectMake(36,0,150,44),14,UIFontWeightSemibold);
    UIImageView *i = [[UIImageView alloc] initWithImage:[UIImage systemImageNamed:@"info.circle"]];
    i.frame = CGRectMake(201,14,16,16);
    i.tintColor = [UIColor colorWithWhite:1 alpha:0.65];
    [info addSubview:i];
    UISwitch *control = [[UISwitch alloc] initWithFrame:CGRectMake(252,y+7,51,31)];
    control.onTintColor = [UIColor colorWithRed:0.09 green:0.66 blue:0.43 alpha:1];
    control.tag = row;
    [control addTarget:self action:@selector(optionChanged:) forControlEvents:UIControlEventValueChanged];
    [v addSubview:control];
    _controls[row] = control;
    return control;
}
- (void)buildPages {
    _tabs = gameTabs(_panel,5,43,YES);
    [_tabs addTarget:self action:@selector(selectPage) forControlEvents:UIControlEventValueChanged];
    for (int i=0;i<5;i++) {
        _pages[i] = [[UIView alloc] initWithFrame:CGRectMake(0,80,320,i == 0 || i == 2 || i == 4 ? 272 : i == 3 ? 227 : 182)];
        [_panel addSubview:_pages[i]];
    }
    _shield = [self newRow:0 page:0 y:0 icon:@"shield.fill"];
    _flight = [self newRow:1 page:0 y:45 icon:@"paperplane.fill"];
    _camera = [self newRow:2 page:0 y:90 icon:@"person.crop.rectangle"];
    _enemies = [self newRow:7 page:0 y:135 icon:@"eye.fill"];
    _recoil = [self newRow:8 page:0 y:180 icon:@"scope"];
    _blueprints = [self newRow:3 page:0 y:225 icon:@"square.stack.3d.up.fill"];
    _blueprints.on = YES;
    for (int i=1;i<6;i++) gameRule(_pages[0],45*i);
    [self newRow:9 page:4 y:0 icon:@"tray.full.fill"];
    [self newRow:10 page:4 y:45 icon:@"infinity"];
    [self newRow:11 page:4 y:90 icon:@"figure.walk"];
    _walkRate=gameTabs(_pages[4],3,136,NO);
    unsigned rate=(unsigned)[NSUserDefaults.standardUserDefaults integerForKey:@"practiceSpeed"];
    rt_practice_speed(rate);
    for (int i=0;i<3;i++) {
        [_walkRate setTitle:[NSString stringWithFormat:@"%g×",walkPercent[i]/100.0] forSegmentAtIndex:i];
        if (walkPercent[i]==rt_practice_speed_percent()) _walkRate.selectedSegmentIndex=i;
    }
    [_walkRate addTarget:self action:@selector(chooseWalkRate) forControlEvents:UIControlEventValueChanged];
    [self newRow:12 page:4 y:180 icon:@"airplane"];
    [self newRow:13 page:4 y:225 icon:@"bolt.fill"];
    gameRule(_pages[4],45); gameRule(_pages[4],90); gameRule(_pages[4],178); gameRule(_pages[4],225);
    _quality = gameTabs(_pages[1],3,6,NO);
    [_quality addTarget:self action:@selector(chooseQuality) forControlEvents:UIControlEventValueChanged];
    _qualityNote = gameNote(_pages[1],41,33,12);
    _recommendation = gameNote(_pages[1],74,32,11.5);
    _recommendation.textColor = practiceGold();
    gameRule(_pages[1],110);
    _nativeSwitch = [self newRow:4 page:1 y:113 icon:@"viewfinder"];
    _resolution = gameNote(_pages[1],154,23,11.5);
    _fast = [self newRow:5 page:2 y:0 icon:@"speedometer"];
    _fps = gameTabs(_pages[2],3,49,NO);
    [_fps addTarget:self action:@selector(chooseFPS) forControlEvents:UIControlEventValueChanged];
    _fpsNote = gameNote(_pages[2],81,23,12);
    gameRule(_pages[2],105);
    _overlay = [self newRow:6 page:2 y:106 icon:@"chart.bar.fill"];
    [self buildMetrics];
    _noticeTitle = practiceText(_pages[3], CGRectMake(16,1,288,26),14,UIFontWeightBold);
    _noticeTitle.textColor = practiceGold();
    _notice = gameNote(_pages[3],26,60,12.5);
    gameRule(_pages[3],91);
    _caution = gameNote(_pages[3],96,82,12.5);
    for (int i=0;i<2;++i) {
        UIButton *b = [UIButton buttonWithType:UIButtonTypeSystem];
        _report[i]=b;
        b.tag=i;
        b.frame=CGRectMake(14+i*150,179,142,42);
        b.backgroundColor=[UIColor colorWithWhite:1 alpha:0.09];
        b.layer.cornerRadius=10;
        b.tintColor=practiceGold();
        b.titleLabel.font=[UIFont systemFontOfSize:13 weight:UIFontWeightSemibold];
        [b setImage:[UIImage systemImageNamed:@"square.and.arrow.up"] forState:UIControlStateNormal];
        [b addTarget:self action:@selector(exportReport:) forControlEvents:UIControlEventTouchUpInside];
        [_pages[3] addSubview:b];
    }
    _report[1].enabled=diagHasReport(YES);
    gameRule(_panel,263).autoresizingMask = UIViewAutoresizingFlexibleTopMargin;
    _detail = [[UIView alloc] initWithFrame:CGRectMake(0,43,320,219)];
    _detail.hidden = YES;
    [_panel addSubview:_detail];
    _back = [UIButton buttonWithType:UIButtonTypeSystem];
    _back.frame = CGRectMake(13,0,290,40);
    _back.contentHorizontalAlignment = UIControlContentHorizontalAlignmentLeft;
    [_back setImage:[UIImage systemImageNamed:@"chevron.left"] forState:UIControlStateNormal];
    _back.tintColor = practiceGold();
    [_back addTarget:self action:@selector(selectPage) forControlEvents:UIControlEventTouchUpInside];
    [_detail addSubview:_back];
    _explanation = gameNote(_detail,42,165,14);
    _explanation.textColor = UIColor.whiteColor;
    [self selectPage];
}
- (void)exportReport:(UIButton *)sender {
    diagSample(CACurrentMediaTime(),"export");
    shareReport(_host.window.rootViewController, sender.tag==1, _zh);
}
- (void)selectPage {
    _detail.hidden = YES;
    _tabs.hidden = NO;
    NSInteger tab=_tabs.selectedSegmentIndex;
    int page=tab>=0 && tab<5 ? menuOrder[tab] : 0;
    for (int i=0;i<5;i++) _pages[i].hidden = page != i;
    if (_button) [self layout];
    [self refreshDisplayOptions];
}
- (void)explain:(UIButton *)sender {
    NSInteger row = sender.tag;
    NSArray *notes = _zh ? @[
        @"只保护本地人机对局中的自己，敌人和队友仍会受到伤害。\n\n无法复活已阵亡的角色。对局结束后自动关闭。",
        @"用摇杆沿视角飞行，满推时以正常步速移动。抬头前进可上升，低头前进可下降。\n\n先移出墙体并靠近地面，再关闭穿墙。飞行时也会忽略普通伤害。",
        @"镜头移到角色身后，方便观察周围。关闭后回到第一人称。\n\n瞄准时沿用游戏原有镜头。倒地、观战和乘车时由游戏接管视角。",
        @"从大厅进入「装备」，选择主武器或副武器，然后点选武器查看可用蓝图。\n\n点一下蓝图预览外观和配件，再点「点击以装备」将它放入当前配装。",
        @"按屏幕原生像素渲染，重启游戏后生效。会增加内存占用、发热和耗电，进图闪退时建议关闭。\n\n若加载地图时异常退出，下次启动会自动关闭此项。选择超低画质也会关闭此项。",
        @"在支持高刷的屏幕上将游戏目标设为每秒 120 帧。实际帧率受芯片、温度及低电量模式影响。读图期间会临时降至 30 帧。\n\n关闭后可选 30、60 或 90 帧。选择画质预设也会更新目标帧率。",
        @"轻点下方六项可独立选择。总开关能临时隐藏面板并保留选择。\n\n帧耗时以毫秒计。CPU 按全部核心折算，内存和余量均针对本游戏。系统热状态表示发热等级。",
        @"用红色菱形标出敌人的位置和距离，隔墙也能看到。只标记视野方向内的敌方人机，最远 150 米，同时最多 16 个。\n\n默认关闭。倒地或观战时隐藏，退出本局后重置。",
        @"关闭本地角色开火时的枪械后坐和视角上跳。滑动瞄准、腰射散布、呼吸晃动和武器动画保留。\n\n仅限本地人机，默认关闭。倒地、观战或乘车时暂停，离开本局后重置。",
        @"自动补充枪械备弹，至少保留一弹匣的备用子弹。打空弹匣后仍需换弹。\n\n想连续射击时，可另外打开「无限弹夹」。",
        @"开火后自动补满枪内弹匣，无需反复换弹。容量跟随武器和配件，手雷与战术装备不受影响。",
        @"开启后按选择的倍率提升移动速度。可在对局中切换，关闭后恢复原速。\n\n穿墙飞行、乘车和观战时暂停加速。下一局保留倍率，开关默认关闭。",
        @"本地多人训练中，配装里的三项连杀奖励开局即可使用，用后自动补充。使用时仍受到当前地图和空域规则限制。",
        @"本地多人训练中自动补充当前配装的战地升级。技能正在生效或部署时，请等动作结束后再使用。"
    ] : @[
        @"Blocks damage to your living character in solo practice. Other characters still take damage. Resets after the match.",
        @"Fly at walking speed along your view direction. Look up to climb or down to descend. Exit walls and approach the ground before switching it off. Flight also blocks ordinary damage.",
        @"Places the camera behind your character. Switch off to return to first person. Aiming, vehicle, downed and spectator cameras follow the game.",
        @"Open Loadouts and choose a weapon. Select a blueprint to preview its appearance and attachments, then tap Equip to use it in that loadout.",
        @"Uses the native resolution after restarting. Increases memory use, heat and power draw. Turns off with Ultra Low or after an interrupted map start.",
        @"Targets 120 FPS on supported screens. Heat and Low Power Mode can limit the actual rate. Map loading uses a 30 FPS limit. Select a lower rate when needed.",
        @"Select any of the six readings. The main switch hides the display and keeps your choices. CPU is normalized across cores. RAM and remaining memory refer to the game. Thermal state is reported by iOS.",
        @"Red diamonds show enemy bots and their distance through walls. Tracks up to 16 bots within 150 m in solo practice. Hidden when downed or spectating. Off by default and resets after each match.",
        @"Stops weapon recoil and camera kick for your character in solo practice. Manual aim, hip-fire spread, breathing and animations are unchanged. Pauses in vehicles, when downed or spectating. Resets after the match.",
        @"Keeps at least one spare magazine in reserve. You still reload normally. Turn on Unlimited mag for continuous fire.",
        @"Refills your gun's magazine as you fire. Uses the capacity of the equipped weapon and attachments. Does not refill grenades.",
        @"Choose your movement multiplier. Suspended during noclip, in vehicles or while spectating. The selected rate is remembered. The switch resets each match.",
        @"Use your three equipped streaks from the start of solo multiplayer practice. Replenishes spent rewards. Map and airspace rules still apply.",
        @"Recharges your equipped field upgrade in solo multiplayer practice. Wait for any active effect or deployment to finish before using it again."
    ];
    [_back setTitle:[@"  " stringByAppendingString:_rowTitles[row].text] forState:UIControlStateNormal];
    _explanation.text = notes[row];
    _tabs.hidden = YES;
    for (int i=0;i<5;i++) _pages[i].hidden = YES;
    _detail.hidden = NO;
    [self layout];
}
- (void)menuLanguage {
    NSArray *titles = _zh ? @[@"功能",@"训练",@"画质",@"帧率",@"须知"] : @[@"Play",@"Drills",@"Quality",@"FPS",@"Notes"];
    NSArray *tiers = _zh ? @[@"超低画质",@"性能画质",@"极高画质"] : @[@"Ultra Low",@"Balanced",@"Ultra"];
    NSArray *names = _zh ? @[@"无伤害",@"穿墙飞行 · Noclip",@"第三人称",@"解锁全部蓝图",@"解锁原生分辨率",@"解锁 120 FPS",@"性能监视器",@"显示敌人",@"枪械无后座",
                              @"无限子弹",@"无限弹夹",@"走路加速",@"无限连杀",@"无限技能"] :
                          @[@"Invulnerable",@"Noclip",@"Third person",@"All blueprints",@"Native resolution",@"Unlock 120 FPS",@"Performance monitor",@"Show enemies",@"No recoil",
                            @"Unlimited reserve",@"Unlimited mag",@"Move faster",@"Unlimited streaks",@"Field upgrades"];
    _walkRate.accessibilityLabel=_zh ? @"走路加速倍率" : @"Movement multiplier";
    for (int i=0;i<5;i++) [_tabs setTitle:titles[i] forSegmentAtIndex:i];
    [self paintMetrics];
    for (int i=0;i<3;i++) {
        [_quality setTitle:tiers[i] forSegmentAtIndex:i];
        [_fps setTitle:[NSString stringWithFormat:@"%d FPS",30*(i+1)] forSegmentAtIndex:i];
    }
    for (NSUInteger i=0;i<names.count;i++) {
        _rowTitles[i].text = names[i];
        _controls[i].accessibilityLabel = names[i];
        _rowTitles[i].superview.accessibilityLabel = [names[i] stringByAppendingString:_zh ? @"使用说明" : @" details"];
    }
    _recommendation.text = _zh ? @"极高画质仅推荐搭载 M4 或更新芯片的 iPad Pro，以及 iPhone 17 及以上机型。" :
        @"Ultra is recommended only on iPad Pro with M4 or later and iPhone 17 or newer.";
    _noticeTitle.text = _zh ? @"战区为什么暂时玩不了？" : @"Why is Warzone unavailable?";
    [_report[0] setTitle:_zh ? @"  分享本次日志" : @"  Share current" forState:UIControlStateNormal];
    [_report[1] setTitle:_zh ? @"  分享上次日志" : @"  Share previous" forState:UIControlStateNormal];
    for (int i=0;i<2;i++) _report[i].accessibilityHint = _zh ? @"选择接收人，分享设备和游戏运行摘要" : @"Choose who receives a device and game performance summary";
    _notice.text = _zh ? @"佛丹斯科需要同时加载大地图、角色和图形资源。当前版本分配内存时可能闪退，建议先玩多人对战。" :
        @"Verdansk can run out of memory while loading terrain, players and graphics. Play standard multiplayer for now.";
    _caution.text = _zh ? @"• 重建着色器时请勿退出，进度为预估值。\n• 发热或卡顿时，选超低画质并关闭原生分辨率。\n• 训练功能仅限本地人机，离开本局后重置。\n• 点功能名称查看详情，拖动悬浮按钮可移位。" :
        @"• Keep the game open during shader rebuilds.\n• If hot, use Ultra Low with native resolution off.\n• Practice settings reset after each solo match.\n• Tap a feature for help. Drag the button to move it.";
}
- (void)refreshDisplayOptions {
    if (_panel.hidden) return;
    int preset = rt_ios_quality_preset(), native = rt_ios_native_resolution();
    _quality.selectedSegmentIndex = preset;
    _nativeSwitch.on = native;
    NSArray *notes = _zh ? @[
        @"降低画面细节，关闭阴影和抗锯齿。默认 30 FPS，优先减轻旧设备负担。",
        @"平衡细节与流畅度，使用中等阴影，最高 120 FPS。适合日常游玩。",
        @"提升纹理、阴影和抗锯齿质量。内存占用与耗电量也会增加。"
    ] : @[
        @"Reduced detail, no anti-aliasing and a 30 FPS target to ease the load on older devices.",
        @"Balanced detail and shadows, up to 120 FPS. Recommended for everyday play.",
        @"Higher detail, shadows and anti-aliasing. Uses more memory and battery."
    ];
    _qualityNote.text = notes[preset];
    BOOL restart = preset != g_boot_preset || native != g_boot_native;
    _resolution.text = restart ? (_zh ? @"已选择新设置，重启游戏后完整生效。" : @"Restart the game to apply all changes.") :
        g_native_map_recovery ? (_zh ? @"上次进图中断，已关闭原生分辨率。" : @"Map interrupted. Native resolution turned off.") :
        [NSString stringWithFormat:_zh ? @"当前输出 %d × %d  ·  点名称查看说明" : @"Output %d × %d  ·  Tap titles for details",g_ios_draw_w,g_ios_draw_h];
    int hz = (int)_host.window.screen.maximumFramesPerSecond;
    if (!hz) hz = 60;
    int cap = rt_gfx_fps_limit();
    if (cap <= 0) cap = MIN(60,hz);
    BOOL fast = cap >= 120;
    _fast.enabled = hz >= 120;
    _fast.on = fast;
    _overlay.on = rt_overlay_enabled();
    [_fps setEnabled:hz >= 90 forSegmentAtIndex:2];
    _fps.selectedSegmentIndex = fast ? UISegmentedControlNoSegment : (cap >= 90 ? 2 : cap >= 60 ? 1 : cap == 30 ? 0 : UISegmentedControlNoSegment);
    if (!fast) _lastSlow = cap >= 90 ? 90 : cap >= 60 ? 60 : 30;
    _fpsNote.text = [NSString stringWithFormat:_zh ? @"屏幕最高 %d Hz  ·  目标 %d FPS" :
        @"Display %d Hz  ·  Target %d FPS",hz,cap];
}
- (void)chooseQuality {
    int preset = (int)_quality.selectedSegmentIndex;
    if (preset == 0) _nativeSwitch.on = NO;
    rt_ios_request_quality(preset,_nativeSwitch.on);
    _nextRefresh = CACurrentMediaTime()+0.6;
    [self refreshDisplayOptions];
}
- (void)chooseFPS {
    _lastSlow = 30 * ((int)_fps.selectedSegmentIndex + 1);
    _fast.on = NO;
    rt_ios_request_frame_options(_lastSlow,-1);
    _nextRefresh = CACurrentMediaTime()+0.6;
}
- (void)chooseWalkRate {
    NSInteger index=_walkRate.selectedSegmentIndex;
    if(index<0 || index>=3) return;
    rt_practice_speed(walkPercent[index]);
    [NSUserDefaults.standardUserDefaults setInteger:walkPercent[index] forKey:@"practiceSpeed"];
}
- (void)optionChanged:(UISwitch *)sender {
    if (sender.tag>=9 && sender.tag<14) {
        rt_practice_set(trainingOptions[sender.tag-9],sender.on);
        [self syncState];
        return;
    }
    switch (sender.tag) {
        case 0: rt_practice_set(PRACTICE_PROTECT,sender.on); break;
        case 1: rt_practice_set(PRACTICE_NOCLIP,sender.on); break;
        case 2: rt_practice_set(PRACTICE_THIRD,sender.on); break;
        case 3: return;
        case 4: rt_ios_request_quality((int)_quality.selectedSegmentIndex,sender.on); break;
        case 5: rt_ios_request_frame_options(sender.on ? 120 : (_lastSlow ?: 60), -1); break;
        case 6:
            if (sender.on && !_metrics) _metrics=StatFPS|StatFrame;
            [self saveMetrics];
            rt_ios_request_frame_options(-1,sender.on);
            break;
        case 7: rt_practice_set(PRACTICE_ENEMIES,sender.on); break;
        case 8: rt_practice_set(PRACTICE_NO_RECOIL,sender.on); break;
    }
    _nextRefresh = CACurrentMediaTime()+0.6;
    [self syncState];
}
