// Watch only the bundled installer, not any other web content. Do not read
// URLs, account information or arbitrary text back into the shared report.
#import <WebKit/WebKit.h>
static BOOL isBootPage(WKWebView *page) {
    NSURL *url=page.URL;
    return url.isFileURL && [url.path hasSuffix:@"/discdata/bootstrap/index.html"];
}
static WKWebView *bootPageIn(UIView *container) {
    if ([container isKindOfClass:WKWebView.class])
        return isBootPage((WKWebView *)container) ? (WKWebView *)container : nil;
    for (UIView *child in container.subviews) {
        WKWebView *page=bootPageIn(child);
        if (page) return page;
    }
    return nil;
}
static void watchBootPage(void) {
    __block BOOL pending=NO;
    __block NSArray *last=nil;
    __block unsigned idle=0;
    [NSTimer scheduledTimerWithTimeInterval:0.8 repeats:YES block:^(NSTimer *timer) {
        if (!active || pending) return;
        UIWindow *window=playWindow();
        WKWebView *page=bootPageIn(window);
        if (!page) {
            if (lpScene!=IOS_STARTUP || ++idle>=225) [timer invalidate];
            return;
        }
        idle=0;
        pending=YES;
        [page evaluateJavaScript:@"window.wzmInstallStatus && window.wzmInstallStatus()"
            completionHandler:^(id object,NSError *err) {
                pending=NO;
                if (err || !isBootPage(page) ||
                    ![object isKindOfClass:NSArray.class] || [object count]!=10) return;
                NSArray *v=object;
                for (id n in v) if (![n isKindOfClass:NSNumber.class]) return;
                NSMutableArray *state=[v mutableCopy];
                [state removeObjectAtIndex:6];
                if (![last isEqual:state]) {
                    report("资源 %d 检查=%d 连接请求=%d 下载=%d/%d MiB 停止=%d 页面=%d 完成=%d 通知=%d",
                        [v[1] intValue],[v[0] intValue],[v[2] intValue],
                        [v[3] intValue],[v[4] intValue],[v[5] intValue],
                        [v[7] intValue],[v[8] intValue],[v[9] intValue]);
                    last=state;
                }
                if ([v[6] boolValue] && page.window==window) {
                    UIViewController *vc=window.rootViewController;
                    while (vc.presentedViewController && ![vc.presentedViewController isKindOfClass:UIActivityViewController.class])
                        vc=vc.presentedViewController;
                    presentReport(vc,briefCurrent,NO);
                }
            }];
    }];
}
