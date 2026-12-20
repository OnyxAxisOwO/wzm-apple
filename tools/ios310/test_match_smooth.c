// Synthetic host test for MatchSmooth.inc + Drills.inc integration using exact 202409120 offsets. No device required.
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../runtime/ios_practice.h"

#define MAX(a,b) ((a)>(b)?(a):(b))
#define report(...) ((void)0)

enum { IOS_STARTUP, IOS_LOBBY, IOS_LOADING_MAP, IOS_PLAYING };

typedef int GameUI;
static GameUI fakeMenu;
static GameUI *currentUI(void) { return &fakeMenu; }
static struct { void (*pushString)(GameUI *, const char *); } api;

static uint8_t *game;
static _Atomic int active = 1;
static _Atomic int lpScene = IOS_LOBBY;
static _Atomic unsigned lpFlags, lpSupported, lpWalk;

static void matchTuningTick(bool ready);
static void matchTuningStop(void);
#define LP_MATCH_TUNING_TICK(ready) matchTuningTick(ready)
#define LP_MATCH_TUNING_STOP() matchTuningStop()
#include "engine/Drills.inc"

static int fakeFpsLimit = 120;
static int rt_gfx_fps_limit(void) { return fakeFpsLimit; }

static bool fakeOnMainThread = true;
static bool fakeCallerGenerateScene = false;
static int fakeOrigIsMPCalls = 0;

static int fakeOrigIsMP(void *self) {
    (void)self;
    ++fakeOrigIsMPCalls;
    return 1;
}

typedef struct {
    uint8_t raw[0x40];
} FakeDvar;

enum { NUM_FAKE_DVARS = 6 };
static FakeDvar fakeDvars[NUM_FAKE_DVARS];
static int boolSetCalls = 0;
static int intSetCalls = 0;
static int offMainDvarSetCalls = 0;
static bool rejectNextDvarWrite = false;

static void fakeSetBoolByHash(uint64_t hash, int value) {
    ++boolSetCalls;
    if (!fakeOnMainThread) ++offMainDvarSetCalls;
    for (int i = 0; i < NUM_FAKE_DVARS; ++i) {
        uint64_t h = 0;
        uint32_t flags = 0;
        memcpy(&h, fakeDvars[i].raw, sizeof h);
        memcpy(&flags, fakeDvars[i].raw + 0x10, sizeof flags);
        if (h == hash && fakeDvars[i].raw[0x15] == 0) {
            // Emulate engine Dvar_SetVariant (0x1035ab424): silently drops writes to
            // flagged dvars (e.g. exec_enable flags=0x40) when called off "Main".
            if ((flags != 0 && !fakeOnMainThread) || rejectNextDvarWrite) {
                rejectNextDvarWrite = false;
                return;
            }
            fakeDvars[i].raw[0x28] = value ? 1 : 0;
            return;
        }
    }
    assert(!"unexpected bool dvar hash");
}

static void fakeSetIntByHash(uint64_t hash, int value) {
    ++intSetCalls;
    if (!fakeOnMainThread) ++offMainDvarSetCalls;
    for (int i = 0; i < NUM_FAKE_DVARS; ++i) {
        uint64_t h = 0;
        uint32_t flags = 0;
        memcpy(&h, fakeDvars[i].raw, sizeof h);
        memcpy(&flags, fakeDvars[i].raw + 0x10, sizeof flags);
        if (h == hash && fakeDvars[i].raw[0x15] == 5) {
            if ((flags != 0 && !fakeOnMainThread) || rejectNextDvarWrite) {
                rejectNextDvarWrite = false;
                return;
            }
            memcpy(fakeDvars[i].raw + 0x28, &value, sizeof value);
            return;
        }
    }
    assert(!"unexpected int dvar hash");
}

#define LP_DVAR_SET_BOOL(h, v) fakeSetBoolByHash((h), (v))
#define LP_DVAR_SET_INT(h, v)  fakeSetIntByHash((h), (v))
#define LP_IS_GAME_MAIN_THREAD() (fakeOnMainThread)
#define LP_CALLER_IS_GENERATE_SCENE() (fakeCallerGenerateScene)

#include "engine/MatchSmooth.inc"

static void putPtr(uint8_t *base, size_t off, void *ptr) {
    memcpy(base + off, &ptr, sizeof ptr);
}
static void putU32(uint8_t *base, size_t off, uint32_t v) {
    memcpy(base + off, &v, sizeof v);
}
static void putU16(uint8_t *base, size_t off, uint16_t v) {
    memcpy(base + off, &v, sizeof v);
}
static void putI32(uint8_t *base, size_t off, int32_t v) {
    memcpy(base + off, &v, sizeof v);
}
static void initDvar(int idx, size_t globalOff, uint64_t hash, uint8_t type, uint32_t flags, int initial) {
    memset(&fakeDvars[idx], 0, sizeof fakeDvars[idx]);
    memcpy(fakeDvars[idx].raw, &hash, sizeof hash);
    memcpy(fakeDvars[idx].raw + 0x10, &flags, sizeof flags);
    fakeDvars[idx].raw[0x15] = type;
    if (type == 0) fakeDvars[idx].raw[0x28] = initial ? 1 : 0;
    else memcpy(fakeDvars[idx].raw + 0x28, &initial, sizeof initial);
    putPtr(game, globalOff, fakeDvars[idx].raw);
}
static int readBoolDvar(int idx) { return fakeDvars[idx].raw[0x28] ? 1 : 0; }
static int readIntDvar(int idx) {
    int v = 0;
    memcpy(&v, fakeDvars[idx].raw + 0x28, sizeof v);
    return v;
}
static uint16_t readU16(const uint8_t *base, size_t off) {
    uint16_t v = 0;
    memcpy(&v, base + off, sizeof v);
    return v;
}
static void *readPtr(const uint8_t *base, size_t off) {
    void *p = NULL;
    memcpy(&p, base + off, sizeof p);
    return p;
}

static bool allBytesEq(const uint8_t *buf, size_t n, uint8_t val) {
    for (size_t i = 0; i < n; ++i)
        if (buf[i] != val) return false;
    return true;
}

int main(void) {
    // Demand-paged virtual image covering all 202409120 globals referenced by MatchSmooth.inc.
    game = calloc(1, 0xc3a4000u);
    assert(game);

    // Register stock dvars with their real 3.10.0 defaults and flags (exec_enable has flags=0x40).
    initDvar(0, 0xbec5b68u, UINT64_C(0xecf8ccf59868962e), 0, 0x00u, 0); // exec_hint_enable
    initDvar(1, 0xbec7ca0u, UINT64_C(0x29e13d2b6fded76e), 0, 0x40u, 0); // exec_enable (DVAR_CODINFO)
    initDvar(2, 0xc3a32c0u, UINT64_C(0xa7527e3a5c3b69a9), 0, 0x00u, 1); // pose0a_reuse
    initDvar(3, 0xc2a8618u, UINT64_C(0xba6c272f0e680ff2), 0, 0x00u, 0); // 5f74_gate
    initDvar(4, 0xc3a32c8u, UINT64_C(0x436aa747679f43b2), 0, 0x00u, 1); // 6024_gate
    initDvar(5, 0x75b7170u, UINT64_C(0x72fcf8c4b66430ed), 5, 0x00u, 16); // minCmdMs

    // Stock CgGlobalsMP vtable at game + 0x4aa2020 with slot 10 = game + 0x21eedc0.
    // Note: in unit test we temporarily point slots[10] to expected address to verify the guard,
    // and then substitute lpOrigCgIsMP with fakeOrigIsMP when invoking lpHookCgIsMP.
    void **stockVt = (void **)(game + 0x4aa2020u);
    for (int i = 0; i < 22; ++i) stockVt[i] = (void *)(uintptr_t)(0x1000u + (uintptr_t)i * 8u);
    stockVt[10] = (void *)(game + 0x21eedc0u);

    uint8_t *cg = calloc(1, 0x1a0000u);
    assert(cg);
    putPtr(cg, 0, stockVt);
    putU32(game, 0xc2ae2f0u, 1);
    putU32(game, 0xc2ae2f4u, 1);
    putPtr(game, 0xc2ae2f8u, cg);

    // Synthetic DObj pool with 5 slots (indices 1..4 valid; 0 invalid).
    uint8_t *dobjPool = calloc(5, LP_DOBJ_STRIDE);
    uint8_t *treeA = calloc(1, 0x40);
    uint8_t *treeB = calloc(1, 0x40);
    uint8_t *treeNoAnims = calloc(1, 0x40);
    uint8_t *treeNoLod = calloc(1, 0x40);
    uint8_t fakeAnimsWithLod[0x40] = {0};
    uint8_t fakeAnimsNoLod[0x40] = {0};
    fakeAnimsWithLod[0x2e] = 1;
    assert(dobjPool && treeA && treeB && treeNoAnims && treeNoLod);
    putPtr(treeA, 0, fakeAnimsWithLod);
    putPtr(treeB, 0, fakeAnimsWithLod);
    putPtr(treeNoLod, 0, fakeAnimsNoLod);
    putPtr(dobjPool + 1 * LP_DOBJ_STRIDE, 0, treeA);
    putPtr(dobjPool + 2 * LP_DOBJ_STRIDE, 0, treeB);
    putPtr(dobjPool + 3 * LP_DOBJ_STRIDE, 0, treeNoAnims);
    putPtr(dobjPool + 4 * LP_DOBJ_STRIDE, 0, treeNoLod);
    putU32(game, 0x8c67d00u, 5);
    putPtr(game, 0x8c6c920u, dobjPool);

    int16_t *dobjMap = (int16_t *)(game + 0x8c6b5ccu);
    dobjMap[2] = 1;  // valid, anims[0x2e] == 1
    dobjMap[5] = 2;  // valid, anims[0x2e] == 1
    dobjMap[6] = 3;  // valid handle, tree->anims == NULL -> skipped
    dobjMap[7] = 99; // out-of-bounds handle -> skipped
    dobjMap[8] = -1; // negative handle -> skipped
    dobjMap[9] = 4;  // valid handle, anims[0x2e] == 0 -> skipped (matches 0x1021e7d20)

    // 1. Must not activate off Main thread or before ready=true.
    ownMatch = true;
    lpScene = IOS_PLAYING;
    gameSerial = 1;
    fakeOnMainThread = false;
    matchTuningTick(true);
    assert(readBoolDvar(0) == 0 && readIntDvar(5) == 16 && readPtr(cg, 0) == stockVt);
    fakeOnMainThread = true;
    matchTuningTick(false); // spectator before ever engaged
    assert(readBoolDvar(0) == 0 && readIntDvar(5) == 16 && readPtr(cg, 0) == stockVt);

    // 2. Activate at 120 FPS in local match.
    fakeFpsLimit = 120;
    matchTuningTick(true);
    assert(readBoolDvar(0) == 1 && readBoolDvar(1) == 1);
    assert(readBoolDvar(2) == 0 && readBoolDvar(3) == 0 && readBoolDvar(4) == 0);
    assert(readIntDvar(5) == 4);
    assert(readPtr(cg, 0) == (void *)&lpCgVtableCopy[2]);
    assert(atomic_load(&lpAnimBoostActive) == 1);
    assert(atomic_load(&lpOrigCgIsMP) == (LPCgIsMPFn)(game + 0x21eedc0u));

    // Steady-state tick performs zero extra dvar writes.
    int prevBoolCalls = boolSetCalls, prevIntCalls = intSetCalls;
    matchTuningTick(true);
    assert(boolSetCalls == prevBoolCalls && intSetCalls == prevIntCalls);

    // 3. Exercise lpHookCgIsMP with fakeOrigIsMP.
    atomic_store(&lpOrigCgIsMP, fakeOrigIsMP);
    memset(cg + 0x195fccu, 0x00, LP_CG_MASK_BYTES);
    memset(cg + 0x19607cu, 0x00, LP_CG_MASK_BYTES);
    memset(cg + 0x196024u, 0xff, LP_CG_MASK_BYTES);
    memset(cg + 0x19612cu, 0xff, LP_CG_MASK_BYTES);
    putU16(treeA, 0x16, 0x100); putU16(treeA, 0x18, 0x100); putU16(treeA, 0x1a, 0x80);
    putU16(treeB, 0x16, 0x300); putU16(treeB, 0x18, 0x200); putU16(treeB, 0x1a, 0x40);
    putU16(treeNoAnims, 0x16, 0x200);
    putU16(treeNoLod, 0x16, 0x180);
    putU16(cg, 0x18b5d8u, 7);
    putU16(cg, 0x18b5deu + 0, 2);
    putU16(cg, 0x18b5deu + 2, 5);
    putU16(cg, 0x18b5deu + 4, 6);
    putU16(cg, 0x18b5deu + 6, 7);
    putU16(cg, 0x18b5deu + 8, 8);
    putU16(cg, 0x18b5deu + 10, 4096); // out-of-range entity
    putU16(cg, 0x18b5deu + 12, 9);    // anims[0x2e] == 0 -> skipped
    putI32(cg, 0x51484u, 1000);

    // Non-GenerateScene caller must NOT touch masks or tree LODs.
    fakeCallerGenerateScene = false;
    assert(lpHookCgIsMP(cg) == 1);
    assert(fakeOrigIsMPCalls == 1);
    assert(allBytesEq(cg + 0x195fccu, LP_CG_MASK_BYTES, 0x00));
    assert(readU16(treeA, 0x16) == 0x100);

    // GenerateScene caller unthrottles all valid characters and writes exact mask polarities.
    fakeCallerGenerateScene = true;
    assert(lpHookCgIsMP(cg) == 1);
    assert(fakeOrigIsMPCalls == 2);
    assert(allBytesEq(cg + 0x195fccu, LP_CG_MASK_BYTES, 0xff));
    assert(allBytesEq(cg + 0x19607cu, LP_CG_MASK_BYTES, 0xff));
    assert(allBytesEq(cg + 0x196024u, LP_CG_MASK_BYTES, 0x00));
    assert(allBytesEq(cg + 0x19612cu, LP_CG_MASK_BYTES, 0x00));
    assert(readU16(treeA, 0x16) == 0 && readU16(treeA, 0x18) == 0 && readU16(treeA, 0x1a) == 0);
    assert(readU16(treeB, 0x16) == 0 && readU16(treeB, 0x18) == 0 && readU16(treeB, 0x1a) == 0);
    assert(readU16(treeNoAnims, 0x16) == 0x200); // untouched when anims == NULL
    assert(readU16(treeNoLod, 0x16) == 0x180);   // untouched when anims[0x2e] == 0

    // Same cgTime deduplicates within the same frame.
    putU16(treeA, 0x16, 0x100);
    assert(lpHookCgIsMP(cg) == 1);
    assert(readU16(treeA, 0x16) == 0x100);
    // Advancing cgTime runs unthrottle again.
    putI32(cg, 0x51484u, 1008);
    assert(lpHookCgIsMP(cg) == 1);
    assert(readU16(treeA, 0x16) == 0);

    // 4. Mid-match drift (e.g., playlist resets exec_hint_enable to 0) gets re-applied without losing saved original.
    fakeDvars[0].raw[0x28] = 0;
    matchTuningTick(true);
    assert(readBoolDvar(0) == 1);
    assert(lpTuning.boolOrig[0] == 0);

    // 5. Spectator / redeployment keeps tuning active and follows FPS changes (120 -> 60 -> 30 -> 120).
    fakeFpsLimit = 60;
    matchTuningTick(false);
    assert(readIntDvar(5) == 8);
    assert(atomic_load(&lpAnimBoostActive) == 1);

    fakeFpsLimit = 30;
    matchTuningTick(false);
    assert(atomic_load(&lpAnimBoostActive) == 0);
    assert(readPtr(cg, 0) == stockVt);
    assert(readBoolDvar(2) == 1 && readBoolDvar(4) == 1 && readIntDvar(5) == 16);
    assert(readBoolDvar(0) == 1 && readBoolDvar(1) == 1); // execution stays enabled at 30 FPS

    // Backgrounding pauses without tearing down engaged state.
    active = 0;
    fakeFpsLimit = 120;
    matchTuningTick(true);
    assert(atomic_load(&lpAnimBoostActive) == 0);
    active = 1;
    matchTuningTick(true);
    assert(atomic_load(&lpAnimBoostActive) == 1 && readIntDvar(5) == 4 && readPtr(cg, 0) == (void *)&lpCgVtableCopy[2]);

    // 6. Returning to lobby from background queue (com.onyxaxis.localplay.ui) MUST NOT call
    //    Dvar_Set* or touch cg off-Main (flagged exec_enable=0x40 would be silently dropped).
    //    Instead it immediately disables lpAnimBoostActive and schedules Main-thread restoration.
    fakeOnMainThread = false;
    ownMatch = false;
    lpScene = IOS_LOBBY;
    prevBoolCalls = boolSetCalls; prevIntCalls = intSetCalls;
    matchTuningScene(IOS_PLAYING, IOS_LOBBY);
    assert(offMainDvarSetCalls == 0);
    assert(boolSetCalls == prevBoolCalls && intSetCalls == prevIntCalls);
    assert(atomic_load(&lpAnimBoostActive) == 0);
    assert(atomic_load(&lpTuningPendingRestore) == true);
    assert(readPtr(cg, 0) == (void *)&lpCgVtableCopy[2]); // untouched off Main thread
    // Hook is now pure passthrough even if GenerateScene ran once more before Main poll.
    putU16(treeA, 0x16, 0x100);
    putI32(cg, 0x51484u, 1016);
    assert(lpHookCgIsMP(cg) == 1);
    assert(readU16(treeA, 0x16) == 0x100);

    // Next Main-thread lobby poll restores ALL 6 dvars (including flags=0x40 exec_enable back to 0!)
    // AND restores cg vtable cleanly.
    fakeOnMainThread = true;
    matchTuningPollOnMain();
    assert(readBoolDvar(0) == 0 && readBoolDvar(1) == 0);
    assert(readBoolDvar(2) == 1 && readBoolDvar(3) == 0 && readBoolDvar(4) == 1);
    assert(readIntDvar(5) == 16);
    assert(readPtr(cg, 0) == stockVt);
    assert(!atomic_load(&lpCgHookInstalled));
    assert(!atomic_load(&lpTuningPendingRestore));
    assert(!atomic_load(&lpTuningActive));

    // Double-restore is an idempotent no-op.
    prevBoolCalls = boolSetCalls; prevIntCalls = intSetCalls;
    matchTuningStop();
    matchTuningPollOnMain();
    matchTuningScene(IOS_PLAYING, IOS_LOBBY);
    assert(boolSetCalls == prevBoolCalls && intSetCalls == prevIntCalls);

    // 6b. Verify 2D-lobby restoration path (local.lua calling training() -> matchTuningStop() on Main)
    //     AND retry-on-rejected-write (preserves saved original until write verifies).
    ++gameSerial;
    ownMatch = true;
    lpScene = IOS_PLAYING;
    fakeFpsLimit = 120;
    matchTuningTick(true);
    assert(readBoolDvar(1) == 1 && readIntDvar(5) == 4 && atomic_load(&lpCgHookInstalled));
    fakeOnMainThread = false;
    ownMatch = false;
    lpScene = IOS_LOBBY;
    matchTuningScene(IOS_PLAYING, IOS_LOBBY);
    assert(offMainDvarSetCalls == 0 && atomic_load(&lpTuningPendingRestore));
    fakeOnMainThread = true;
    rejectNextDvarWrite = true; // first dvar write fails -> must stay pending and keep saved original!
    matchTuningStop();
    assert(atomic_load(&lpTuningPendingRestore) == true);
    assert(atomic_load(&lpTuningActive) == true);
    assert(readBoolDvar(0) == 1); // first write failed, NOT falsely cleared
    matchTuningStop(); // retry succeeds
    assert(readBoolDvar(0) == 0 && readBoolDvar(1) == 0 && readIntDvar(5) == 16);
    assert(readPtr(cg, 0) == stockVt && !atomic_load(&lpCgHookInstalled) && !atomic_load(&lpTuningPendingRestore));

    // 6c. Back-to-back Match 2 starting at 30 FPS before a lobby Main poll must NOT overwrite
    //     pre-Match-1 saved originals (exec_enable=0, pose0a_reuse=1, 6024_gate=1, minCmdMs=16).
    ++gameSerial;
    ownMatch = true;
    lpScene = IOS_PLAYING;
    fakeFpsLimit = 120;
    matchTuningTick(true);
    assert(readBoolDvar(1) == 1 && readBoolDvar(2) == 0 && readIntDvar(5) == 4);
    fakeOnMainThread = false;
    ownMatch = false;
    lpScene = IOS_LOBBY;
    matchTuningScene(IOS_PLAYING, IOS_LOBBY);
    assert(atomic_load(&lpTuningPendingRestore) == true);
    // Match 2 begins immediately at 30 FPS before any lobby Main tick ran!
    fakeOnMainThread = true;
    ++gameSerial;
    ownMatch = true;
    lpScene = IOS_PLAYING;
    fakeFpsLimit = 30;
    matchTuningTick(true);
    assert(readBoolDvar(0) == 1 && readBoolDvar(1) == 1);
    assert(readBoolDvar(2) == 1 && readBoolDvar(4) == 1 && readIntDvar(5) == 16);
    assert(readPtr(cg, 0) == stockVt && !atomic_load(&lpCgHookInstalled));
    // Now leave Match 2 cleanly -> must restore exec_enable back to true pre-Match-1 original 0!
    ownMatch = false;
    lpScene = IOS_LOBBY;
    matchTuningStop();
    assert(readBoolDvar(0) == 0 && readBoolDvar(1) == 0);
    assert(readBoolDvar(2) == 1 && readBoolDvar(4) == 1 && readIntDvar(5) == 16);

    // 7. Foreign roster on Main immediately restores both dvars AND cg vtable.
    ++gameSerial;
    ownMatch = true;
    lpScene = IOS_PLAYING;
    fakeFpsLimit = 120;
    matchTuningTick(true);
    assert(readPtr(cg, 0) == (void *)&lpCgVtableCopy[2] && readBoolDvar(0) == 1 && readIntDvar(5) == 4);
    ownMatch = false;
    matchTuningStop();
    assert(readPtr(cg, 0) == stockVt);
    assert(readBoolDvar(0) == 0 && readBoolDvar(1) == 0 && readBoolDvar(2) == 1 && readIntDvar(5) == 16);

    // 8. Hash/type mismatch and vtable mismatch guards refuse unsafe writes.
    fakeDvars[0].raw[0x15] = 1; // wrong type
    fakeDvars[5].raw[0] ^= 1;   // wrong hash
    void *otherVt[24] = {0};
    putPtr(cg, 0, &otherVt[2]);
    ++gameSerial;
    ownMatch = true;
    lpScene = IOS_PLAYING;
    matchTuningTick(true);
    assert(readBoolDvar(0) == 0);
    assert(readIntDvar(5) == 16);
    assert(readPtr(cg, 0) == (void *)&otherVt[2]);
    assert(atomic_load(&lpAnimBoostActive) == 0);
    matchTuningStop();

    // 9. Lower original minCmdMs (e.g. 2ms) is never raised.
    fakeDvars[0].raw[0x15] = 0;
    fakeDvars[5].raw[0] ^= 1;
    initDvar(5, 0x75b7170u, UINT64_C(0x72fcf8c4b66430ed), 5, 0x00u, 2);
    putPtr(cg, 0, stockVt);
    ++gameSerial;
    ownMatch = true;
    lpScene = IOS_PLAYING;
    fakeFpsLimit = 120;
    matchTuningTick(true);
    assert(readIntDvar(5) == 2);
    matchTuningStop();
    assert(readIntDvar(5) == 2);

    // 10. Drills.inc + MatchSmooth.inc integration: pre-spawn loadout (pm == 1, !player.engaged)
    //     engages tuning; if a foreign client joins before spawn, LP_MATCH_TUNING_STOP() MUST still
    //     restore all 6 dvars and cg vtable even though player.engaged is false.
    {
        static _Alignas(8) uint8_t c0[0xb380], c1[0xb380], ent[entitySize], ps0[0x8900];
        memset(c0, 0, sizeof c0);
        memset(c1, 0, sizeof c1);
        memset(ent, 0, sizeof ent);
        memset(ps0, 0, sizeof ps0);
        initDvar(5, 0x75b7170u, UINT64_C(0x72fcf8c4b66430ed), 5, 0x00u, 16);
        putPtr(cg, 0, stockVt);
        lpScene = IOS_LOBBY;
        practiceScene(IOS_LOBBY, IOS_LOADING_MAP);
        lpScene = IOS_PLAYING;
        putU32(game, 0x73db8acu, 0);
        putU32(game, 0x739ac00u, 9);
        putI32(game, 0xbb5afb0u, 2);
        putPtr(game, 0xbb5afc0u, c0);
        putPtr(game, 0xbb5afc8u, c1);
        c0[8] = 2;
        c1[8] = 2;
        putI32(c1, 0xb360u, 2);
        putPtr(c1, 0x6b0u, c1);
        putPtr(game, 0x68230b8u, ent);
        putPtr(game, 0x68230c0u, ps0);
        putPtr(ent, 0x168u, ps0);
        putI32(ent, 0x1d0u, 100);
        putI32(ps0, 0x10u, 1); // pm == 1 (frozen on loadout screen -> alive == false -> !player.engaged)

        fakeFpsLimit = 120;
        localPractice(&fakeMenu);
        assert(hasHost && !player.engaged);
        assert(readBoolDvar(0) == 1 && readBoolDvar(1) == 1 && readIntDvar(5) == 4);
        assert(readPtr(cg, 0) == (void *)&lpCgVtableCopy[2]);

        // Foreign human replaces bot in slot 1 before local player ever spawns!
        putI32(c1, 0xb360u, 0);
        localPractice(&fakeMenu);
        assert(!hasHost);
        assert(readBoolDvar(0) == 0 && readBoolDvar(1) == 0);
        assert(readBoolDvar(2) == 1 && readBoolDvar(4) == 1 && readIntDvar(5) == 16);
        assert(readPtr(cg, 0) == stockVt);
        assert(!atomic_load(&lpCgHookInstalled) && !atomic_load(&lpAnimBoostActive));
    }

    assert(offMainDvarSetCalls == 0);

    free(treeNoLod);
    free(treeNoAnims);
    free(treeB);
    free(treeA);
    free(dobjPool);
    free(cg);
    free(game);
    printf("test_match_smooth: all assertions passed\n");
    return 0;
}
