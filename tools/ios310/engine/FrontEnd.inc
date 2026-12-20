// Local FrontEnd is the stock single-device presentation world, distinct
// from a match. It must be started on the engine's Main thread, after LUI
// has a usable OFFLINE profile. The engine owns the renderer, mesh loading,
// streaming, camera, character poses, teardown and transitions to play.
static _Atomic bool lpOpened,lpReturning;
static _Atomic unsigned lpAttempts;
static void resetLocalStage(void) {
    lpReturning=true;
    atomic_store(&lpOpened,false);
    atomic_store(&lpAttempts,0);
}
static int openLocalStage(GameUI *ui) {
    if (lpOpened || lpMapPicker || ui!=currentUI() || !atomic_load(&active) || lpScene!=IOS_LOBBY) return 0;
    volatile uint32_t *phase=(volatile uint32_t *)(game+0x73db8ac);
    if (*phase!=3 || !*(uintptr_t *)(game+0xbb57000)) return 0;
    uint8_t *worldSetting=*(uint8_t **)(game+0x5137508);
    const char *world=worldSetting?*(const char **)(worldSetting+0x28):NULL;
    if (!world || strcmp(world,"mp_frontend_mgl")) return 0;
    char name[64]={0};
    if (pthread_getname_np(pthread_self(),name,sizeof name) || strcmp(name,"Main")) return 0;
    if (!lpReturning && poolUsed()<300000 && ++lpAttempts<10) return 0;
    // A front end has its own rules and local view. Do not contact a
    // matchmaking service or change any network, account or sign-in state.
    void (*prepareView)(int)=(void *)(game+0x32b86a8);
    void (*sceneRules)(const char *)=(void *)(game+0xc4ef88);
    void (*initView)(int)=(void *)(game+0x32a8bb0);
    void (*streamAssets)(const char *)=(void *)(game+0x1cf1164);
    void (*startWorld)(const char *,const char *)=(void *)(game+0xc6b0cc);
    uint32_t (*milliseconds)(void)=(void *)(game+0x422144c);
    lpOpened=true;
    lpReturning=false;
    prepareMap();
    // Mark the view as loading. Never set the ready states (8 and 9).
    *(uint32_t *)(game+0x7448638)=milliseconds();
    *phase=5;
    prepareView(2);
    if (!*(uintptr_t *)(game+0x73772e8)) {
        report("no local viewport");
        *phase=3;
        return 0;
    }
    sceneRules("frontend");
    initView(1);
    *(uint8_t *)(game+0xc119270)=1;
    streamAssets(world);
    // The root timer runs inside a render callback. Do not wait here for
    // that same frame to finish. The presentation world queues its own load.
    startWorld(world,"frontend");
    report("3D lobby requested");
    return 0;
}
