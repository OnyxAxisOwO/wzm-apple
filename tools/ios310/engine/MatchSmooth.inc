// Local-only match fixes for the native 202409120 build:
// 1. Enable finishing move hints and execution eligibility in solo offline play.
// 2. Remove the mobile 30 FPS character animation/LOD throttling and 60 Hz
//    usercmd cap when the user selects a frame rate target above 30 FPS.
// All engine dvars and the CgGlobalsMP vtable pointer are restored on leaving
// local play, on foreign roster detection, or when dropping back to 30 FPS.
#ifndef LP_DVAR_SET_BOOL
static inline void lpEngineSetBoolByHash(uint64_t hash, int value) {
    void (*fn)(uint64_t, int) = (void *)(game + 0x35b328c);
    fn(hash, value ? 1 : 0);
}
#define LP_DVAR_SET_BOOL(hash, value) lpEngineSetBoolByHash((hash), (value))
#endif

#ifndef LP_DVAR_SET_INT
static inline void lpEngineSetIntByHash(uint64_t hash, int value) {
    void (*fn)(uint64_t, int) = (void *)(game + 0x35b34a0);
    fn(hash, value);
}
#define LP_DVAR_SET_INT(hash, value) lpEngineSetIntByHash((hash), (value))
#endif

#ifndef LP_IS_GAME_MAIN_THREAD
static inline bool lpIsGameMainThread(void) {
    char thread[40] = {0};
    return pthread_getname_np(pthread_self(), thread, sizeof thread) == 0 && strcmp(thread, "Main") == 0;
}
#define LP_IS_GAME_MAIN_THREAD() lpIsGameMainThread()
#endif

#ifndef LP_CALLER_IS_GENERATE_SCENE
#define LP_CALLER_IS_GENERATE_SCENE() ((uintptr_t)__builtin_return_address(0) == (uintptr_t)game + 0x21e7c04u)
#endif

enum {
    LP_DVAR_TYPE_BOOL = 0,
    LP_DVAR_TYPE_INT  = 5,
    LP_CG_VTABLE_WORDS = 24,
    LP_CG_VTABLE_ISMP_SLOT = 10,
    LP_CG_MASK_BYTES = 0x58,
    LP_CG_MAX_CHARS = 256,
    LP_CG_MAX_ENTITIES = 2048,
    LP_DOBJ_STRIDE = 0x178,
};

enum {
    LP_DVAR_EXEC_HINT = 0,
    LP_DVAR_EXEC_ENABLE,
    LP_DVAR_POSE_REUSE,
    LP_DVAR_5F74_GATE,
    LP_DVAR_6024_GATE,
    LP_DVAR_BOOL_COUNT,
};

typedef struct {
    size_t globalOff;
    uint64_t hash;
    int desired;
} LPBoolDvarSpec;

static const LPBoolDvarSpec lpBoolDvars[LP_DVAR_BOOL_COUNT] = {
    [LP_DVAR_EXEC_HINT]   = { 0xbec5b68u, UINT64_C(0xecf8ccf59868962e), 1 },
    [LP_DVAR_EXEC_ENABLE] = { 0xbec7ca0u, UINT64_C(0x29e13d2b6fded76e), 1 },
    [LP_DVAR_POSE_REUSE]  = { 0xc3a32c0u, UINT64_C(0xa7527e3a5c3b69a9), 0 },
    [LP_DVAR_5F74_GATE]   = { 0xc2a8618u, UINT64_C(0xba6c272f0e680ff2), 0 },
    [LP_DVAR_6024_GATE]   = { 0xc3a32c8u, UINT64_C(0x436aa747679f43b2), 0 },
};

static const size_t lpMinCmdGlobalOff = 0x75b7170u;
static const uint64_t lpMinCmdHash = UINT64_C(0x72fcf8c4b66430ed);

static pthread_mutex_t lpTuningLock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int lpAnimBoostActive;
static _Atomic int lpAnimLastCgTime = -1;
static _Atomic bool lpCgHookInstalled;
static _Atomic bool lpTuningPendingRestore;
static _Atomic bool lpTuningActive;

typedef int (*LPCgIsMPFn)(void *);
static void *lpCgVtableCopy[LP_CG_VTABLE_WORDS];
static _Atomic(LPCgIsMPFn) lpOrigCgIsMP;
static bool lpCgVtableReady;
static uint8_t *lpHookedCg;

typedef struct {
    bool engaged;
    unsigned serial;
    bool boolSaved[LP_DVAR_BOOL_COUNT];
    int boolOrig[LP_DVAR_BOOL_COUNT];
    bool cmdSaved;
    int cmdOrig;
    int lastTarget;
    int lastCmd;
    bool lastAnimOn;
    bool lastExecOn;
    bool lastHookOn;
} LPMatchTuningState;

static LPMatchTuningState lpTuning;

static uint8_t *lpFindDvar(size_t globalOff, uint64_t hash, uint8_t expectedType) {
    if (!game) return NULL;
    uint8_t *node = __atomic_load_n((uint8_t **)((uintptr_t)game + globalOff), __ATOMIC_ACQUIRE);
    if (!node || ((uintptr_t)node & 7u)) return NULL;
    uint64_t gotHash = 0;
    memcpy(&gotHash, node, sizeof gotHash);
    if (gotHash != hash || node[0x15] != expectedType) return NULL;
    return node;
}

static bool lpApplyBoolDvarLocked(unsigned idx) {
    const LPBoolDvarSpec *spec = &lpBoolDvars[idx];
    uint8_t *node = lpFindDvar(spec->globalOff, spec->hash, LP_DVAR_TYPE_BOOL);
    if (!node) return false;
    int cur = node[0x28] ? 1 : 0;
    if (!lpTuning.boolSaved[idx]) {
        lpTuning.boolOrig[idx] = cur;
        lpTuning.boolSaved[idx] = true;
    }
    if (cur != spec->desired) {
        LP_DVAR_SET_BOOL(spec->hash, spec->desired);
        cur = node[0x28] ? 1 : 0;
    }
    return cur == spec->desired;
}

static bool lpRestoreBoolDvarLocked(unsigned idx, bool *failed) {
    if (!lpTuning.boolSaved[idx]) return false;
    const LPBoolDvarSpec *spec = &lpBoolDvars[idx];
    uint8_t *node = lpFindDvar(spec->globalOff, spec->hash, LP_DVAR_TYPE_BOOL);
    int orig = lpTuning.boolOrig[idx] ? 1 : 0;
    if (!node) {
        lpTuning.boolSaved[idx] = false;
        return false;
    }
    int cur = node[0x28] ? 1 : 0;
    if (cur != orig) {
        LP_DVAR_SET_BOOL(spec->hash, orig);
        cur = node[0x28] ? 1 : 0;
    }
    if (cur != orig) {
        if (failed) *failed = true;
        return false;
    }
    lpTuning.boolSaved[idx] = false;
    return true;
}

static int lpApplyMinCmdLocked(int desired) {
    uint8_t *node = lpFindDvar(lpMinCmdGlobalOff, lpMinCmdHash, LP_DVAR_TYPE_INT);
    if (!node) return -1;
    int cur = 0;
    memcpy(&cur, node + 0x28, sizeof cur);
    if (!lpTuning.cmdSaved) {
        lpTuning.cmdOrig = cur;
        lpTuning.cmdSaved = true;
    }
    int target = (lpTuning.cmdOrig > 0 && lpTuning.cmdOrig < desired) ? lpTuning.cmdOrig : desired;
    if (cur != target) {
        LP_DVAR_SET_INT(lpMinCmdHash, target);
        memcpy(&cur, node + 0x28, sizeof cur);
    }
    return cur;
}

static bool lpRestoreMinCmdLocked(bool *failed) {
    if (!lpTuning.cmdSaved) return false;
    uint8_t *node = lpFindDvar(lpMinCmdGlobalOff, lpMinCmdHash, LP_DVAR_TYPE_INT);
    int orig = lpTuning.cmdOrig;
    if (!node) {
        lpTuning.cmdSaved = false;
        return false;
    }
    int cur = 0;
    memcpy(&cur, node + 0x28, sizeof cur);
    if (cur != orig) {
        LP_DVAR_SET_INT(lpMinCmdHash, orig);
        memcpy(&cur, node + 0x28, sizeof cur);
    }
    if (cur != orig) {
        if (failed) *failed = true;
        return false;
    }
    lpTuning.cmdSaved = false;
    return true;
}

static bool lpHasSavedStateLocked(void) {
    if (lpTuning.engaged || lpTuning.cmdSaved) return true;
    for (unsigned i = 0; i < LP_DVAR_BOOL_COUNT; ++i)
        if (lpTuning.boolSaved[i]) return true;
    return false;
}

static void lpUnthrottleScene(uint8_t *cg) {
    // Match the engine's own unthrottled <=4 character fast path:
    // 5fcc/607c = all 1s (update every frame), 6024/612c = all 0s (no low-rate IK skip).
    memset(cg + 0x195fccu, 0xff, LP_CG_MASK_BYTES);
    memset(cg + 0x19607cu, 0xff, LP_CG_MASK_BYTES);
    memset(cg + 0x196024u, 0x00, LP_CG_MASK_BYTES);
    memset(cg + 0x19612cu, 0x00, LP_CG_MASK_BYTES);

    uint32_t dobjCount = __atomic_load_n((uint32_t *)((uintptr_t)game + 0x8c67d00u), __ATOMIC_ACQUIRE);
    uint8_t *dobjPool = __atomic_load_n((uint8_t **)((uintptr_t)game + 0x8c6c920u), __ATOMIC_ACQUIRE);
    if (!dobjCount || !dobjPool || ((uintptr_t)dobjPool & 7u)) return;

    uint16_t numChars = 0;
    memcpy(&numChars, cg + 0x18b5d8u, sizeof numChars);
    if (numChars > LP_CG_MAX_CHARS) numChars = LP_CG_MAX_CHARS;

    const int16_t *dobjMap = (const int16_t *)((uintptr_t)game + 0x8c6b5ccu);
    const uint16_t zero = 0;
    for (uint16_t i = 0; i < numChars; ++i) {
        uint16_t ent = 0;
        memcpy(&ent, cg + 0x18b5deu + (size_t)i * 2u, sizeof ent);
        if (ent >= LP_CG_MAX_ENTITIES) continue;
        int16_t handle = dobjMap[ent];
        if (handle <= 0 || (uint32_t)handle >= dobjCount) continue;
        uint8_t *dobj = dobjPool + (size_t)(uint32_t)handle * LP_DOBJ_STRIDE;
        uint8_t *tree = NULL;
        memcpy(&tree, dobj, sizeof tree);
        if (!tree || ((uintptr_t)tree & 7u)) continue;
        uint8_t *anims = NULL;
        memcpy(&anims, tree, sizeof anims);
        if (!anims || ((uintptr_t)anims & 7u) || !anims[0x2eu]) continue;
        memcpy(tree + 0x16u, &zero, sizeof zero);
        memcpy(tree + 0x18u, &zero, sizeof zero);
        memcpy(tree + 0x1au, &zero, sizeof zero);
    }
}

static int lpHookCgIsMP(void *self) {
    if (atomic_load_explicit(&lpAnimBoostActive, memory_order_acquire) &&
        self && LP_CALLER_IS_GENERATE_SCENE()) {
        uint8_t *cg = (uint8_t *)self;
        int cgTime = 0;
        memcpy(&cgTime, cg + 0x51484u, sizeof cgTime);
        int prev = atomic_load_explicit(&lpAnimLastCgTime, memory_order_relaxed);
        if (cgTime != prev) {
            atomic_store_explicit(&lpAnimLastCgTime, cgTime, memory_order_relaxed);
            lpUnthrottleScene(cg);
        }
    }
    LPCgIsMPFn orig = atomic_load_explicit(&lpOrigCgIsMP, memory_order_acquire);
    return orig ? orig(self) : 1;
}

static uint8_t *lpCurrentCg(void) {
    if (!game) return NULL;
    uint32_t count = __atomic_load_n((uint32_t *)((uintptr_t)game + 0xc2ae2f0u), __ATOMIC_ACQUIRE);
    uint32_t valid = __atomic_load_n((uint32_t *)((uintptr_t)game + 0xc2ae2f4u), __ATOMIC_ACQUIRE);
    if (!count || !valid) return NULL;
    uint8_t *cg = __atomic_load_n((uint8_t **)((uintptr_t)game + 0xc2ae2f8u), __ATOMIC_ACQUIRE);
    if (!cg || ((uintptr_t)cg & 7u)) return NULL;
    return cg;
}

static bool lpInstallCgHookOnMain(void) {
    if (!LP_IS_GAME_MAIN_THREAD()) return false;
    uint8_t *cg = lpCurrentCg();
    if (!cg) return false;
    void *curVt = __atomic_load_n((void **)cg, __ATOMIC_ACQUIRE);
    if (lpCgVtableReady && curVt == (void *)&lpCgVtableCopy[2]) {
        lpHookedCg = cg;
        atomic_store_explicit(&lpCgHookInstalled, true, memory_order_release);
        return true;
    }
    void *expectedVt = (void *)((uintptr_t)game + 0x4aa2020u);
    if (curVt != expectedVt) return false;
    void **slots = (void **)expectedVt;
    if (slots[LP_CG_VTABLE_ISMP_SLOT] != (void *)((uintptr_t)game + 0x21eedc0u)) return false;
    if (!lpCgVtableReady) {
        memcpy(lpCgVtableCopy, slots - 2, sizeof lpCgVtableCopy);
        atomic_store_explicit(&lpOrigCgIsMP, (LPCgIsMPFn)slots[LP_CG_VTABLE_ISMP_SLOT], memory_order_release);
        lpCgVtableCopy[2 + LP_CG_VTABLE_ISMP_SLOT] = (void *)lpHookCgIsMP;
        lpCgVtableReady = true;
    }
    atomic_store_explicit(&lpAnimLastCgTime, -1, memory_order_relaxed);
    __atomic_store_n((void **)cg, (void *)&lpCgVtableCopy[2], __ATOMIC_RELEASE);
    lpHookedCg = cg;
    atomic_store_explicit(&lpCgHookInstalled, true, memory_order_release);
    return true;
}

static void lpRestoreCgHookOnMain(void) {
    atomic_store_explicit(&lpAnimBoostActive, 0, memory_order_release);
    if (!LP_IS_GAME_MAIN_THREAD()) return;
    uint8_t *target = lpHookedCg;
    if (!target) return;
    uint8_t *cg = lpCurrentCg();
    if (cg && cg == target && lpCgVtableReady) {
        void *expected = (void *)&lpCgVtableCopy[2];
        __atomic_compare_exchange_n((void **)cg, &expected, (void *)((uintptr_t)game + 0x4aa2020u),
                                    false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    }
    lpHookedCg = NULL;
    atomic_store_explicit(&lpCgHookInstalled, false, memory_order_release);
    atomic_store_explicit(&lpAnimLastCgTime, -1, memory_order_relaxed);
}

static bool lpRestoreAnimDvarsLocked(bool *failed) {
    bool changed = false;
    for (unsigned i = LP_DVAR_POSE_REUSE; i < LP_DVAR_BOOL_COUNT; ++i)
        changed |= lpRestoreBoolDvarLocked(i, failed);
    changed |= lpRestoreMinCmdLocked(failed);
    return changed;
}

static void matchTuningRestoreAllOnMain(void) {
    atomic_store_explicit(&lpAnimBoostActive, 0, memory_order_release);
    // Engine Dvar_SetVariant silently drops writes to flagged dvars (e.g. exec_enable,
    // flags=0x40) when called off the "Main" thread, and cg vtable restoration also
    // belongs strictly on "Main". Defer off-Main teardown to the next Main poll.
    if (!LP_IS_GAME_MAIN_THREAD()) {
        atomic_store_explicit(&lpTuningPendingRestore, true, memory_order_release);
        return;
    }
    lpRestoreCgHookOnMain();
    bool execRestored = false;
    bool animRestored = false;
    bool failed = false;
    pthread_mutex_lock(&lpTuningLock);
    for (unsigned i = 0; i < LP_DVAR_POSE_REUSE; ++i)
        execRestored |= lpRestoreBoolDvarLocked(i, &failed);
    animRestored = lpRestoreAnimDvarsLocked(&failed);
    bool wasEngaged = lpTuning.engaged;
    lpTuning.engaged = false;
    lpTuning.serial = 0;
    lpTuning.lastTarget = 0;
    lpTuning.lastCmd = -1;
    lpTuning.lastAnimOn = false;
    lpTuning.lastExecOn = false;
    lpTuning.lastHookOn = false;
    bool stillPending = failed || lpHasSavedStateLocked() ||
                        atomic_load_explicit(&lpCgHookInstalled, memory_order_acquire);
    atomic_store_explicit(&lpTuningActive, lpHasSavedStateLocked(), memory_order_release);
    atomic_store_explicit(&lpTuningPendingRestore, stillPending, memory_order_release);
    pthread_mutex_unlock(&lpTuningLock);
    if (wasEngaged || execRestored || animRestored)
        report("local match tuning restored exec=%d anim=%d pending=%d",
               execRestored, animRestored, stillPending);
}

static void matchTuningStop(void) {
    if (!LP_IS_GAME_MAIN_THREAD()) {
        atomic_store_explicit(&lpAnimBoostActive, 0, memory_order_release);
        atomic_store_explicit(&lpTuningPendingRestore, true, memory_order_release);
        return;
    }
    if (!atomic_load_explicit(&lpTuningPendingRestore, memory_order_acquire) &&
        !atomic_load_explicit(&lpCgHookInstalled, memory_order_acquire) &&
        !atomic_load_explicit(&lpTuningActive, memory_order_acquire))
        return;
    matchTuningRestoreAllOnMain();
}

static void matchTuningScene(int previous, int scene) {
    if (scene != IOS_PLAYING &&
        (previous == IOS_PLAYING || previous == IOS_LOADING_MAP ||
         atomic_load_explicit(&lpAnimBoostActive, memory_order_acquire) ||
         atomic_load_explicit(&lpCgHookInstalled, memory_order_acquire) ||
         atomic_load_explicit(&lpTuningActive, memory_order_acquire))) {
        matchTuningRestoreAllOnMain();
    }
}

static void matchTuningPollOnMain(void) {
    if (!atomic_load_explicit(&lpTuningPendingRestore, memory_order_acquire) &&
        !atomic_load_explicit(&lpCgHookInstalled, memory_order_acquire) &&
        !atomic_load_explicit(&lpTuningActive, memory_order_acquire))
        return;
    if (ownMatch && lpScene == IOS_PLAYING) return;
    if (LP_IS_GAME_MAIN_THREAD()) matchTuningRestoreAllOnMain();
}

static void matchTuningTick(bool ready) {
    if (!LP_IS_GAME_MAIN_THREAD() || !atomic_load(&active)) return;
    if (!ownMatch || lpScene != IOS_PLAYING) {
        matchTuningStop();
        return;
    }
    unsigned serial = gameSerial;
    int target = rt_gfx_fps_limit();
    bool wantAnim = target > 30;
    int wantCmdMs = target > 60 ? 4 : 8;

    bool shouldLog = false;
    bool execOk = false;
    bool animOk = false;
    bool hookOk = false;
    int cmdApplied = -1;

    pthread_mutex_lock(&lpTuningLock);
    if (ready) {
        if (!lpTuning.engaged || lpTuning.serial != serial) {
            lpTuning.engaged = true;
            lpTuning.serial = serial;
            lpTuning.lastTarget = -1;
            atomic_store_explicit(&lpAnimLastCgTime, -1, memory_order_relaxed);
            atomic_store_explicit(&lpTuningPendingRestore, false, memory_order_release);
        }
    } else if (!lpTuning.engaged || lpTuning.serial != serial) {
        bool needFlush = atomic_load_explicit(&lpTuningPendingRestore, memory_order_acquire);
        pthread_mutex_unlock(&lpTuningLock);
        if (needFlush) matchTuningRestoreAllOnMain();
        return;
    }

    bool hOk = lpApplyBoolDvarLocked(LP_DVAR_EXEC_HINT);
    bool eOk = lpApplyBoolDvarLocked(LP_DVAR_EXEC_ENABLE);
    execOk = hOk && eOk;

    if (wantAnim) {
        bool a0 = lpApplyBoolDvarLocked(LP_DVAR_POSE_REUSE);
        bool a1 = lpApplyBoolDvarLocked(LP_DVAR_5F74_GATE);
        bool a2 = lpApplyBoolDvarLocked(LP_DVAR_6024_GATE);
        cmdApplied = lpApplyMinCmdLocked(wantCmdMs);
        animOk = a0 && a1 && a2 && cmdApplied > 0;
        hookOk = lpInstallCgHookOnMain();
        atomic_store_explicit(&lpAnimBoostActive, hookOk ? 1 : 0, memory_order_release);
    } else {
        lpRestoreCgHookOnMain();
        lpRestoreAnimDvarsLocked(NULL);
        animOk = false;
        hookOk = false;
        cmdApplied = -1;
    }
    atomic_store_explicit(&lpTuningActive, lpHasSavedStateLocked(), memory_order_release);

    if (lpTuning.lastTarget != target || lpTuning.lastExecOn != execOk ||
        lpTuning.lastAnimOn != animOk || lpTuning.lastHookOn != hookOk ||
        lpTuning.lastCmd != cmdApplied) {
        lpTuning.lastTarget = target;
        lpTuning.lastExecOn = execOk;
        lpTuning.lastAnimOn = animOk;
        lpTuning.lastHookOn = hookOk;
        lpTuning.lastCmd = cmdApplied;
        shouldLog = true;
    }
    pthread_mutex_unlock(&lpTuningLock);

    if (shouldLog) {
        report("local match tuning exec=%d anim=%d hook=%d target=%d cmd=%d",
               execOk, animOk, hookOk, target, cmdApplied);
    }
}
