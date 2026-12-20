// Only for the supplied 202409120 engine and a local BR launch. Use
// the engine's typed script defaults. Leave existing values and all online
// modes alone. These values are normally provided by a match playlist.
static bool lpWeaponMapSaved;
static int lpWeaponMapOrig;
static void restoreWeaponMapLimitOnMain(void) {
    if (!lpWeaponMapSaved || !LP_IS_GAME_MAIN_THREAD()) return;
    uint8_t *node = lpFindDvar(0x75b7160u, UINT64_C(0x1e3b96cc6be30302), LP_DVAR_TYPE_BOOL);
    if (node) {
        int cur = node[0x28] ? 1 : 0;
        if (cur != lpWeaponMapOrig) LP_DVAR_SET_BOOL(UINT64_C(0x1e3b96cc6be30302), lpWeaponMapOrig);
    }
    lpWeaponMapSaved = false;
}
static int resolveMapName(GameUI *ui) {
    if (ui!=currentUI() || !active || (lpScene!=IOS_LOBBY && lpScene!=IOS_LOADING_MAP)) return 0;
    char thread[40]={0};
    if (pthread_getname_np(pthread_self(),thread,sizeof thread) || strcmp(thread,"Main")) return 0;
    size_t size=0;
    const char *map=api.stringAt(ui,1,&size);
    if (!map || !size || size>=48) return 0;
    char buf[48];
    memcpy(buf,map,size);
    buf[size]=0;
    int spec=-1;
    uint8_t *specNode=*(uint8_t **)(game+0x77013f0);
    if (!specNode || *(uint64_t *)specNode!=UINT64_C(0x5ca85511226b7c1c) || specNode[0x15]!=LP_DVAR_TYPE_INT)
        specNode=lpFindDvar(0x75b7160u,UINT64_C(0x5ca85511226b7c1c),LP_DVAR_TYPE_INT);
    if (specNode) spec=*(int *)(specNode+0x28);
    char baseName[64], highName[64], resolved[64];
    snprintf(baseName,sizeof baseName,"%s_base",buf);
    snprintf(highName,sizeof highName,"%s_high",buf);
    strlcpy(resolved,buf,sizeof resolved);
    int plain=-1, hasBase=-1, hasHigh=-1;
    if (*(void **)(game+0x7b92c48)) {
        int (*zoneExists)(const char *)=(void *)(game+0x15bf854);
        plain=zoneExists(buf)?1:0;
        hasBase=zoneExists(baseName)?1:0;
        hasHigh=zoneExists(highName)?1:0;
        bool isVerdansk=!strcmp(buf,"mp_mgl_verdansk");
        if (isVerdansk || plain==0) {
            if (spec==2 && hasHigh==1) strlcpy(resolved,highName,sizeof resolved);
            else if (spec==1 && hasBase==1) strlcpy(resolved,baseName,sizeof resolved);
            else if (plain==0 && hasHigh==1) strlcpy(resolved,highName,sizeof resolved);
            else if (plain==0 && hasBase==1) strlcpy(resolved,baseName,sizeof resolved);
        }
    }
    report("map resolve %s spec=%d plain=%d base=%d high=%d -> %s",
           buf,spec,plain,hasBase,hasHigh,resolved);
    api.pushString(ui,resolved);
    return 1;
}
static int prepareMatchPool(GameUI *ui) {
    if (ui!=currentUI() || !active || (lpScene!=IOS_LOBBY && lpScene!=IOS_LOADING_MAP)) return 0;
    char thread[40]={0};
    if (pthread_getname_np(pthread_self(),thread,sizeof thread) || strcmp(thread,"Main")) return 0;
    size_t size=0;
    const char *map=api.stringAt(ui,1,&size);
    char buf[64]={0};
    if (map && size>0 && size<sizeof buf) memcpy(buf,map,size);
    prepareMapForLaunch(buf[0]?buf:NULL);
    return 0;
}
static int islandDefaults(GameUI *ui) {
    if (ui!=currentUI() || !active || (lpScene!=IOS_LOBBY && lpScene!=IOS_LOADING_MAP)) return 0;
    char thread[40]={0};
    if (pthread_getname_np(pthread_self(),thread,sizeof thread) || strcmp(thread,"Main")) return 0;
    size_t size=0;
    const char *map=api.stringAt(ui,1,&size);
    if (!map) return 0;
    bool large=size==strlen("mp_mgl_verdansk") && !memcmp(map,"mp_mgl_verdansk",size);
    if (!large && (size!=strlen("mp_mgl_escape4") || memcmp(map,"mp_mgl_escape4",size))) return 0;
    // The hosting transition can finish between two UI polling ticks.
    prepareMapForLaunch(large ? "mp_mgl_verdansk" : "mp_mgl_escape4");
    // Ensure GWeaponMap uses 511 entries even in low-bot-count BR matches (<= 20 clients).
    int wmap=0;
    uint8_t *wmapNode = lpFindDvar(0x75b7160u, UINT64_C(0x1e3b96cc6be30302), LP_DVAR_TYPE_BOOL);
    if (wmapNode) {
        int cur = wmapNode[0x28] ? 1 : 0;
        if (!lpWeaponMapSaved) { lpWeaponMapOrig = cur; lpWeaponMapSaved = true; }
        if (!cur) LP_DVAR_SET_BOOL(UINT64_C(0x1e3b96cc6be30302), 1);
        wmap = wmapNode[0x28] ? 1 : 0;
    }
    const char *intro=large ? "ac130_v0" : "chopper";
    typedef uint8_t *(*Register)(uint64_t,int,uint32_t,uint64_t,uint64_t,uint64_t,uint64_t,const char *);
    Register define=(void *)(game+0x35afa58);
    struct { uint64_t key;int type;uint64_t value; } opts[]={
        {UINT64_C(0x2f5821f46995d1e2),10,(uintptr_t)intro},
        {UINT64_C(0x98ad200418c78f99),5,0},
        {UINT64_C(0xdd208e4b059eae0f),5,1},
        {UINT64_C(0x734001c752ad4a12),5,3},
        {UINT64_C(0x0c4a4576c5ca4960),5,large},
    };
    unsigned ok=0;
    for (unsigned i=0;i<sizeof opts/sizeof opts[0];++i) {
        int type=opts[i].type;
        uint64_t limits=type==5 ? UINT64_C(0x7fffffff80000000) : 0;
        uint8_t *node=define(opts[i].key,type,0x80100,opts[i].value,0,limits,0,"");
        if (!node || *(uint64_t *)node!=opts[i].key || node[0x15]!=type) continue;
        if (type==5 && *(int *)(node+0x28)==(int)opts[i].value) ok|=1u<<i;
        if (type==10) {
            const char *name=*(const char **)(node+0x28);
            if (name && !strcmp(name,intro)) ok|=1u<<i;
        }
    }
    report("%s intro=%d extractionOff=%d endScreen=%d plates=%d camera=%d wmap=%d",
           large?"Verdansk":"Rebirth",ok&1,!!(ok&2),!!(ok&4),!!(ok&8),!!(ok&16),wmap);
    // A second map in this process can inherit the previous aircraft.
    // Let the local settings callback refresh just the two changed fields.
    api.pushString(ui,(ok&17)==17?"ready":"refresh");
    return 1;
}
