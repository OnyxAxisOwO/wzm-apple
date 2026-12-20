"""Adapt the shared practice pages to the native two-column panel."""
from .menu import HERE, once, section

def sidebar(source,pages):
    source=once(source,'    UIView *_panel;', '''    UIView *_panel, *_content;
    NSArray<UIButton *> *_navigation;
''')
    source=once(source,'return [UIColor colorWithRed:1 green:0.81 blue:0.22 alpha:1];',
        'return appleLook ? [UIColor colorWithRed:.34 green:.75 blue:1 alpha:1] : [UIColor colorWithRed:.79 green:.95 blue:.32 alpha:1];')
    source=once(source,'    _host = host;', '''    _host = host;
    appleLook=[NSUserDefaults.standardUserDefaults boolForKey:@"lp.glass"];''')
    source=once(source,'_panel = [[UIView alloc] initWithFrame:CGRectMake(0,0,320,308)];',
                       '_panel = [[UIView alloc] initWithFrame:CGRectMake(0,0,452,366)];')
    a=source.index('    _title = practiceText(')
    b=source.index('    _button = [UIButton buttonWithType:',a)
    source=source[:a]+'''    _content=[[UIView alloc] initWithFrame:CGRectMake(132,0,320,308)];
    [_panel addSubview:_content];
'''+source[a:b].replace('_panel','_content')+'''    _content.frame=CGRectMake(132,0,320,366);
    [self buildSidebar];
'''+source[b:]
    source=once(source,'#include "ios_menu_pages.inc"','#include "ios_menu_pages.inc"\n'+(HERE/'Sidebar.inc').read_text())
    source=section(source,'    CGFloat panelHeight =','    CGFloat x = _button.center.x', '''    CGFloat scale=MIN(1,MIN(CGRectGetHeight(a)/366.0,(CGRectGetWidth(a)-52)/452.0));
    CGFloat width=452*scale,height=366*scale;
''')
    source=once(source,'    _title.text = zh ? @"游戏菜单" : @"Game menu";\n    _button.accessibilityLabel = _title.text;', '''    [self paintSide];
    _button.accessibilityLabel=@"游戏菜单";''')
    pages=pages.replace('_panel,5,43,YES','_content,5,43,YES').replace('[_panel addSubview:', '[_content addSubview:').replace('gameRule(_panel,263)','gameRule(_content,263)')
    pages=once(pages,'CGRectMake(0,80,320,','CGRectMake(0,48,320,')
    pages=once(pages,'    _tabs.hidden = NO;','    _tabs.hidden = YES;')
    pages=once(pages,'    if (_button) [self layout];','    [self paintSide];\n    if (_button) [self layout];')
    pages=once(pages,'    control.onTintColor = [UIColor colorWithRed:0.09 green:0.66 blue:0.43 alpha:1];','    control.onTintColor=appleLook ? UIColor.systemGreenColor : [UIColor colorWithRed:.38 green:.65 blue:.09 alpha:1];')
    source=once(source,"    _title = practiceText(_content, CGRectMake(16,6,106,31),17,UIFontWeightBold);",
                      "    _title = practiceText(_content, CGRectMake(16,6,104,31),18,UIFontWeightBold);")
    return source,pages
