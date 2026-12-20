/* UIKit keeps rendering this view while the guest blocks on Metal. */
#include "ios_loading.h"
@interface WZMShaderProgress : UIView {
    UILabel *_heading, *_note, *_numbers, *_time;
    UIActivityIndicatorView *_spinner;
    UIProgressView *_bar;
    CFTimeInterval _started, _hideAt, _lastChange;
    long long _base, _target, _bytes, _pipelines;
    int _scene, _phase, _content;
    BOOL _zh;
}
- (void)update:(CFTimeInterval)now scene:(int)scene;
@end

@implementation WZMShaderProgress
- (instancetype)init {
    if (!(self = [super initWithFrame:CGRectMake(0,0,330,108)])) return nil;
    self.userInteractionEnabled = NO;
    self.hidden = YES;
    self.backgroundColor = [UIColor colorWithRed:0.06 green:0.074 blue:0.084 alpha:0.96];
    self.layer.cornerRadius = 16;
    self.layer.cornerCurve = kCACornerCurveContinuous;
    self.layer.borderWidth = 0.6;
    self.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.24].CGColor;
    _spinner = [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleMedium];
    _spinner.center = CGPointMake(27,26);
    _spinner.color = practiceGold();
    [self addSubview:_spinner];
    _heading = practiceText(self, CGRectMake(46,12,212,28), 16, UIFontWeightBold);
    _time = practiceText(self, CGRectMake(256,12,56,28), 13, UIFontWeightSemibold);
    _time.textAlignment = NSTextAlignmentRight;
    _time.font = [UIFont monospacedDigitSystemFontOfSize:13 weight:UIFontWeightSemibold];
    _time.textColor = practiceGold();
    _note = practiceText(self, CGRectMake(18,40,294,20), 12, UIFontWeightMedium);
    _note.textColor = [UIColor colorWithWhite:0.85 alpha:1];
    _bar = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
    _bar.frame = CGRectMake(18,67,294,5);
    _bar.progressTintColor = practiceGold();
    _bar.trackTintColor = [UIColor colorWithWhite:1 alpha:0.16];
    [self addSubview:_bar];
    _numbers = practiceText(self, CGRectMake(18,77,294,21), 12, UIFontWeightRegular);
    _numbers.textColor = [UIColor colorWithWhite:0.8 alpha:1];
    _scene = -1;
    return self;
}
- (void)update:(CFTimeInterval)now scene:(int)scene {
    long long count = 0;
    int phase = rt_ios_shader_progress(&count);
    BOOL map = scene == IOS_LOADING_MAP;
    int stage=rt_ios_content_stage();
    BOOL installing=scene==IOS_STARTUP && ios_installing(stage);
    BOOL loading = map || installing || (scene == IOS_STARTUP && phase != IOS_SHADER_IDLE);
    if (!loading) {
        if (!self.hidden && !_hideAt) {
            [_spinner stopAnimating];
            [_bar setProgress:1 animated:YES];
            _heading.text = _zh ? @"载入完成" : @"Ready";
            _numbers.text = nil;
            _note.text = nil;
            _hideAt = now + 0.45;
            if (scene == IOS_PLAYING && _scene == IOS_LOADING_MAP && _base == 0 && count > 1000)
                [NSUserDefaults.standardUserDefaults setInteger:count forKey:@"firstMatchPipelines"];
        }
        if (now >= _hideAt) self.hidden = YES;
        _scene = scene;
        return;
    }
    if (_scene != scene || _phase != phase) {
        _started = now;
        _lastChange=now; _content=-1; _bytes=0; _pipelines=count;
        _hideAt = 0;
        _scene = scene; _phase = phase;
        _zh = rt_vk_frames_total() ? !strcmp(rt_game_lang(), "zh") :
              [NSLocale.preferredLanguages.firstObject.lowercaseString hasPrefix:@"zh"];
        /* The number of pipelines varies with map and loadout. Use the
         * previous first match as an estimate, never as a completion test. */
        NSInteger previous = [NSUserDefaults.standardUserDefaults integerForKey:@"firstMatchPipelines"];
        _target = previous > 1000 && previous < 50000 ? previous : 6600;
        _base = map && count >= _target ? count : 0;
        if (_base) _target = 800;
        _bar.progress = 0;
        [_spinner startAnimating];
    }
    CFTimeInterval dt = now - _started;
    if (dt < 0.6 && self.hidden) return;
    self.hidden = NO;
    NSInteger sec = (NSInteger)dt;
    _time.text = [NSString stringWithFormat:@"%02ld:%02ld",(long)sec/60,(long)sec%60];
    long long bytes=rt_ios_content_bytes();
    if (_content!=stage || _bytes!=bytes || (!installing && _pipelines!=count)) {
        _lastChange=now; _content=stage; _bytes=bytes; _pipelines=count;
    }
    if (installing) {
        _bar.hidden=YES;
        BOOL failed=stage==IOS_CONTENT_FAILED;
        BOOL waiting=now-_lastChange>=45;
        if (failed) [_spinner stopAnimating]; else [_spinner startAnimating];
        if (failed) {
            _heading.text=_zh ? @"启动资源加载失败" : @"Content install failed";
            _note.text=_zh ? @"请切换网络后重启游戏，保留已有缓存" : @"Change network and relaunch. Keep your cache.";
            _numbers.text=_zh ? @"可在游戏菜单的「须知」中分享日志" : @"Share your report from the Notes tab.";
        } else {
            BOOL download=stage>=0xd && stage<=0x11;
            _heading.text=waiting ? (_zh ? @"正在等待启动资源" : @"Waiting for content") :
                stage<=7 ? (_zh ? @"正在检查资源清单" : @"Checking content index") :
                download ? (_zh ? @"正在载入启动资源" : @"Loading game content") :
                           (_zh ? @"正在安装启动资源" : @"Installing content");
            _note.text=waiting ? (_zh ? @"进度暂未变化，请检查网络或分享日志" : @"No progress yet. Check network or share report.") :
                (_zh ? @"首次可能需要下载资源，请保持游戏在前台" : @"First launch may download files. Keep app open.");
            _numbers.text=[NSString stringWithFormat:_zh ? @"本次已接收 %.1f MB   ·   阶段 %02X" :
                @"Received %.1f MB   ·   Stage %02X",bytes/1e6,stage];
        }
        return;
    }
    [_spinner startAnimating];
    if (!map && stage==IOS_CONTENT_DONE && now-_lastChange>=4) {
        _bar.hidden=YES;
        _heading.text=_zh ? @"正在进入大厅" : @"Opening lobby";
        _note.text=_zh ? @"启动资源已就绪，正在等待游戏界面" : @"Content ready. Waiting for the game menu.";
        _numbers.text=now-_lastChange>=45 ? (_zh ? @"长时间无变化可在「须知」中分享日志" : @"If stuck, share a report from Notes.") : nil;
        return;
    }
    BOOL reading = phase == IOS_SHADER_READING;
    BOOL rebuild = phase == IOS_SHADER_REBUILD;
    if (reading) {
        _heading.text = _zh ? @"正在读取着色器缓存" : @"Reading shader cache";
        _note.text = _zh ? @"正在准备图形资源，请勿退出游戏" : @"Preparing graphics. Keep the game open.";
        _numbers.text = _zh ? @"正在等待 Metal 完成载入…" : @"Waiting for Metal…";
        /* The synchronous cache import exposes no percentage. */
        _bar.hidden = YES;
        return;
    }
    _bar.hidden = NO;
    _heading.text = rebuild ? (_zh ? @"正在重建着色器" : @"Rebuilding shaders") :
                     map ? (_zh ? @"正在载入地图" : @"Loading map") :
                           (_zh ? @"正在准备着色器" : @"Preparing shaders");
    _note.text = _zh ? @"首次载入可能需要几分钟，请勿退出游戏" :
                       @"First load can take a few minutes. Keep the game open.";
    float progress = MIN(0.99, MAX(0, count-_base)/(double)_target);
    [_bar setProgress:progress animated:YES];
    _numbers.text = [NSString stringWithFormat:_zh ? @"已创建 %lld 条渲染管线   ·   预估 %d%%" :
                      @"%lld pipelines built   ·   Estimated %d%%", count, (int)(progress * 100 + 0.5f)];
}
@end
