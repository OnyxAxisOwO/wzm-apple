// A separate, short-lived test app. It never opens a network connection.
#import <UIKit/UIKit.h>
#import <Network/Network.h>

@interface Check : UIResponder <UIApplicationDelegate>
@property (strong, nonatomic) UIWindow *window;
@property (strong, nonatomic) nw_path_monitor_t monitor;
@end

@implementation Check
- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options {
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    UIViewController *vc = [UIViewController new];
    self.window.rootViewController = vc;
    UILabel *text = [[UILabel alloc] initWithFrame:vc.view.bounds];
    text.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    text.text = @"WZM 3.10 · 检查设备网络";
    text.textColor = UIColor.whiteColor;
    text.backgroundColor = UIColor.blackColor;
    text.textAlignment = NSTextAlignmentCenter;
    [vc.view addSubview:text];
    [self.window makeKeyAndVisible];
    self.monitor = nw_path_monitor_create();
    nw_path_monitor_set_queue(self.monitor, dispatch_get_main_queue());
    nw_path_monitor_set_update_handler(self.monitor, ^(nw_path_t path) {
        BOOL offline = nw_path_get_status(path) == nw_path_status_unsatisfied;
        fprintf(stderr, "WZM310 path=%s wifi=%d cellular=%d wired=%d\n",
            offline ? "offline" : "available-or-unknown",
            nw_path_uses_interface_type(path, nw_interface_type_wifi),
            nw_path_uses_interface_type(path, nw_interface_type_cellular),
            nw_path_uses_interface_type(path, nw_interface_type_wired));
        text.text = offline ? @"WZM 3.10 · 当前无网络连接" : @"WZM 3.10 · 仍有网络路径";
    });
    nw_path_monitor_start(self.monitor);
    return YES;
}
@end
int main(int argc, char **argv) {
    @autoreleasepool { return UIApplicationMain(argc, argv, nil, NSStringFromClass(Check.class)); }
}
