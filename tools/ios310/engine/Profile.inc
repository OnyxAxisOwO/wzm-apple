// The nickname is presentation data for this local app only. It is passed
// to LUI as a string argument, never appended to commands or source text.
static NSString *const LPNameKey=@"lp.nickname";
static NSString *const LPNameDefault=@"本地玩家";
static NSString *lpDisplayName(void) {
    NSString *name=[NSUserDefaults.standardUserDefaults stringForKey:LPNameKey];
    return name.length?name:LPNameDefault;
}
static NSString *lpCleanName(NSString *text) {
    NSString *trimmed=[text.precomposedStringWithCanonicalMapping
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!trimmed.length || trimmed.length>48) return nil;
    static NSCharacterSet *bad;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        NSMutableCharacterSet *chars=[NSCharacterSet.alphanumericCharacterSet mutableCopy];
        [chars formUnionWithCharacterSet:NSCharacterSet.nonBaseCharacterSet];
        [chars addCharactersInString:@" _.-·"];
        bad=chars.invertedSet;
    });
    if ([trimmed rangeOfCharacterFromSet:bad].location!=NSNotFound ||
        [trimmed rangeOfCharacterFromSet:NSCharacterSet.alphanumericCharacterSet].location==NSNotFound) return nil;
    __block NSUInteger count=0;
    [trimmed enumerateSubstringsInRange:NSMakeRange(0,trimmed.length)
        options:NSStringEnumerationByComposedCharacterSequences
        usingBlock:^(NSString *part,NSRange range,NSRange context,BOOL *stop) {
            if (++count>16) *stop=YES;
        }];
    return count<=16?trimmed:nil;
}
static void lpNameDialog(UIWindow *host) {
    if (!host || host!=playWindow()) return;
    UIViewController *vc=host.rootViewController;
    while (vc.presentedViewController) vc=vc.presentedViewController;
    if (!vc.view.window || [vc isKindOfClass:UIAlertController.class]) return;
    NSString *message=@"仅用于本机人机对局。可输入 1–16 个字符，支持中文、英文、数字、空格和 _ - . ·";
    UIAlertController *dialog=[UIAlertController alertControllerWithTitle:@"更改用户名"
        message:message preferredStyle:UIAlertControllerStyleAlert];
    [dialog addTextFieldWithConfigurationHandler:^(UITextField *f) {
        f.placeholder=@"输入自定义用户名";
        f.accessibilityLabel=@"自定义用户名";
        f.text=[NSUserDefaults.standardUserDefaults stringForKey:LPNameKey];
        f.clearButtonMode=UITextFieldViewModeWhileEditing;
        f.autocapitalizationType=UITextAutocapitalizationTypeNone;
        f.autocorrectionType=UITextAutocorrectionTypeNo;
        f.spellCheckingType=UITextSpellCheckingTypeNo;
        f.returnKeyType=UIReturnKeyDone;
    }];
    __weak UIAlertController *weakDialog=dialog;
    __block NSString *draft=lpCleanName(dialog.textFields.firstObject.text);
    UIAlertAction *save=[UIAlertAction actionWithTitle:@"保存" style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        NSString *s=draft;
        if (s) {
            [NSUserDefaults.standardUserDefaults setObject:s forKey:LPNameKey];
            report("local nickname saved");
        }
    }];
    save.enabled=lpCleanName(dialog.textFields.firstObject.text)!=nil;
    [dialog.textFields.firstObject addAction:[UIAction actionWithHandler:^(UIAction *sender) {
        UITextField *input=weakDialog.textFields.firstObject;
        if (input.markedTextRange) return;
        draft=lpCleanName(input.text);
        save.enabled=draft!=nil;
        weakDialog.message=save.enabled||input.text.length==0?message:@"请使用 1–16 个字符，至少包含一个汉字、字母或数字。";
    }] forControlEvents:UIControlEventEditingChanged];
    [dialog addAction:save];
    [dialog addAction:[UIAlertAction actionWithTitle:@"恢复默认" style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        [NSUserDefaults.standardUserDefaults removeObjectForKey:LPNameKey];
        report("local nickname reset");
    }]];
    [dialog addAction:[UIAlertAction actionWithTitle:@"取消" style:UIAlertActionStyleCancel handler:nil]];
    dialog.preferredAction=save;
    [vc presentViewController:dialog animated:YES completion:nil];
}
