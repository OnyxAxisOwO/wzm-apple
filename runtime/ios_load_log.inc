/* Display only game counters and predefined names. The player can share a
 * separate report. Raw stderr can contain filesystem paths and URLs. */
@interface WZMLoadLog : UIView {
    UILabel *_lines[5], *_heading;
    int _scene;
    CFTimeInterval _next, _start;
}
- (void)update:(CFTimeInterval)now scene:(int)scene;
- (void)placeIn:(CGRect)space;
@end

@implementation WZMLoadLog
- (instancetype)init {
    if (!(self=[super initWithFrame:CGRectMake(0,0,326,113)])) return nil;
    self.userInteractionEnabled=NO;
    self.clipsToBounds=YES;
    self.hidden=YES;
    self.backgroundColor=[UIColor colorWithRed:0.025 green:0.044 blue:0.05 alpha:0.86];
    self.layer.cornerRadius=11;
    self.layer.borderWidth=0.5;
    self.layer.borderColor=[UIColor colorWithWhite:1 alpha:0.20].CGColor;
    _heading=practiceText(self,CGRectMake(12,5,300,20),12,UIFontWeightSemibold);
    _heading.textColor=practiceGold();
    for (int i=0;i<5;i++) {
        UILabel *l=practiceText(self,CGRectMake(12,26+i*16,302,16),11.5,UIFontWeightRegular);
        l.font=[UIFont monospacedSystemFontOfSize:11.5 weight:UIFontWeightMedium];
        l.textColor=[UIColor colorWithRed:0.58 green:1 blue:0.79 alpha:0.50+0.125*i];
        _lines[i]=l;
    }
    _scene=-1;
    return self;
}
- (void)placeIn:(CGRect)space {
    CGFloat scale=MAX(0.1,MIN(1,MIN((space.size.width-12)/326,(space.size.height/2-66)/113)));
    self.transform=CGAffineTransformMakeScale(scale,scale);
    self.center=CGPointMake(round(CGRectGetMinX(space)+5+163*scale),round(CGRectGetMinY(space)+5+56.5*scale));
}
- (void)update:(CFTimeInterval)now scene:(int)scene {
    if (scene!=IOS_STARTUP && scene!=IOS_LOADING_MAP) {
        if (!self.hidden) self.hidden=YES;
        _scene=scene;
        return;
    }
    BOOL map=scene==IOS_LOADING_MAP;
    if (scene!=_scene) {
        _scene=scene;
        _start=map ? now : g_boot_time;
        _next=0;
        self.hidden=NO;
        NSString *name=diagChinese() ? (map ? @"地图加载日志" : @"启动日志") : (map ? @"MAP LOG" : @"STARTUP LOG");
        _heading.text=[NSString stringWithFormat:@"%@   /   WZM v%@    ·    %d × %d",name,iosPortVersion(),g_ios_draw_w,g_ios_draw_h];
        for (int i=0;i<5;i++) _lines[i].text=nil;
    }
    if (now<_next) return;
    _next=now+0.50;
    long long count=0, frames=rt_vk_frames_total();
    int phase=rt_ios_shader_progress(&count), cdn=rt_ios_content_stage();
    int elapsed=(int)MAX(0,(now-_start)*10);
    double mem=0;
    rt_mem_numbers(&mem,NULL);
    NSString *msg;
    if (map) msg=[NSString stringWithFormat:@"[map] pso=%lld  ram=%.0f MiB",count,mem];
    else if (ios_installing(cdn))
        msg=[NSString stringWithFormat:@"[cdn] %02X  %.1fMB  err=%d",cdn,rt_ios_content_bytes()/1e6,rt_ios_content_error()];
    else if (phase==IOS_SHADER_READING) msg=[NSString stringWithFormat:@"[metal] cache.read  %.0f MiB",mem];
    else if (phase!=IOS_SHADER_IDLE || frames)
        msg=[NSString stringWithFormat:@"[gfx] pso=%lld  frames=%lld",count,frames];
    else msg=[NSString stringWithFormat:@"[boot] stage=%d  ram=%.0f MiB",
              __atomic_load_n(&g_boot_stage,__ATOMIC_RELAXED),mem];
    for (int i=0;i<4;i++) _lines[i].text=_lines[i+1].text;
    _lines[4].text=[NSString stringWithFormat:@"%02d:%02d.%d  %@",elapsed/600,elapsed/10%60,elapsed%10,msg];
    if (!UIAccessibilityIsReduceMotionEnabled()) {
        for (int i=0;i<5;i++) _lines[i].transform=CGAffineTransformMakeTranslation(0,14);
        [UIView animateWithDuration:0.16 delay:0 options:UIViewAnimationOptionCurveEaseOut animations:^{
            for (int i=0;i<5;i++) self->_lines[i].transform=CGAffineTransformIdentity;
        } completion:nil];
    }
}
@end
