// Keep the port version attached to the game window, independently of the
// menu, FPS switch and scene changes. The label never receives touches.
static UILabel *versionLabel;
static void showPortVersion(UIWindow *window) {
    if (!window || versionLabel.superview==window) return;
    if (!versionLabel) {
        UILabel *label=[UILabel new];
        label.text=[NSString stringWithFormat:@"WZM iOS  v%@  ·  QQ群 1138450665",iosPortVersion()];
        label.textColor=[UIColor colorWithWhite:1 alpha:0.95];
        label.backgroundColor=UIColor.clearColor;
        label.shadowColor=[UIColor colorWithWhite:0 alpha:0.92];
        label.shadowOffset=CGSizeMake(0,1);
        label.font=[UIFont monospacedDigitSystemFontOfSize:11.5 weight:UIFontWeightSemibold];
        label.userInteractionEnabled=NO;
        label.minimumScaleFactor=0.74;
        label.adjustsFontSizeToFitWidth=YES;
        label.textAlignment=NSTextAlignmentLeft;
        label.translatesAutoresizingMaskIntoConstraints=NO;
        label.layer.zPosition=100;
        versionLabel=label;
    }
    [versionLabel removeFromSuperview];
    [window addSubview:versionLabel];
    [NSLayoutConstraint activateConstraints:@[
        [versionLabel.widthAnchor constraintLessThanOrEqualToAnchor:window.safeAreaLayoutGuide.widthAnchor multiplier:0.38],
        [versionLabel.leadingAnchor constraintEqualToAnchor:window.safeAreaLayoutGuide.leadingAnchor constant:6],
        [versionLabel.topAnchor constraintEqualToAnchor:window.safeAreaLayoutGuide.topAnchor constant:2]
    ]];
}
