#include "Locale.h"

// Only this lab bundle's own language record. The game initializes the other
// cache tables. A partially written or unknown cache remains untouched.
static void selectGameLanguage(void) {
    NSString *doc=[NSHomeDirectory() stringByAppendingPathComponent:@"Documents"];
    NSString *path=[doc stringByAppendingPathComponent:@"cod22_toc1.dcache"];
    NSFileManager *fm=NSFileManager.defaultManager;
    NSDictionary *state=[fm attributesOfItemAtPath:path error:NULL];
    BOOL fresh=state==nil;
    if (!fresh && (![state.fileType isEqualToString:NSFileTypeRegular] || state.fileSize!=WZM_INDEX_SIZE)) {
        report("language index has an unknown format");
        return;
    }
    NSMutableData *data=fresh?[NSMutableData dataWithLength:WZM_INDEX_SIZE]:
                             [NSMutableData dataWithContentsOfFile:path];
    NSString *pref=[NSUserDefaults.standardUserDefaults stringForKey:@"lp.language"];
    int language=[pref isEqualToString:@"en"]?WZM_EN:WZM_ZH;
    int rc=update_language(data.mutableBytes,data.length,fresh,language);
    if (rc>0 && ![data writeToFile:path options:NSDataWritingAtomic error:NULL]) rc=-2;
    report("language=%s index=%s result=%d",language==WZM_ZH?"zh-Hans":"en",fresh?"new":"existing",rc);
}
