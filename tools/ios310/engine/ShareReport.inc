static void presentReport(UIViewController *vc,NSString *source,BOOL last) {
    if (!vc.view.window || vc.presentedViewController) return;
    NSString *dir=[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    NSURL *url=[NSURL fileURLWithPath:[dir stringByAppendingPathComponent:last ? @"WZM-Previous.txt" : @"WZM-Report.txt"]];
    NSFileManager *fm=NSFileManager.defaultManager;
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:NO attributes:nil error:NULL] ||
        ![[fm attributesOfItemAtPath:source error:NULL].fileType isEqualToString:NSFileTypeRegular] ||
        ![fm copyItemAtPath:source toPath:url.path error:NULL]) {
        [fm removeItemAtPath:dir error:NULL];
        UIAlertController *error=[UIAlertController alertControllerWithTitle:@"无法分享日志"
            message:@"请到“文件”中的 WZM 离线文件夹查看日志是否还在。" preferredStyle:UIAlertControllerStyleAlert];
        [error addAction:[UIAlertAction actionWithTitle:@"知道了" style:UIAlertActionStyleCancel handler:nil]];
        [vc presentViewController:error animated:YES completion:nil];
        return;
    }
    UIActivityViewController *sheet=[[UIActivityViewController alloc] initWithActivityItems:@[url] applicationActivities:nil];
    sheet.completionWithItemsHandler=^(UIActivityType type,BOOL done,NSArray *items,NSError *error) {
        [fm removeItemAtPath:dir error:NULL];
    };
    sheet.popoverPresentationController.permittedArrowDirections=0;
    sheet.popoverPresentationController.sourceView=vc.view;
    sheet.popoverPresentationController.sourceRect=CGRectMake(CGRectGetMidX(vc.view.bounds),CGRectGetMidY(vc.view.bounds),1,1);
    [vc presentViewController:sheet animated:YES completion:nil];
}
