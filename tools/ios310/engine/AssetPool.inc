// The 202409120 engine shares a fixed-size string pool between the front end
// and match scripts. Only single-reference, inactive cached resource names in
// this specific build's resident list are eligible. Numeric IDs never move.
// Leave general strings, gameplay labels, animation names and index chains alone.
#include "ResidentIDs.h"

enum { LPCells = 524288, LPStride = 26 };
static uint64_t residentKey(const uint8_t *table,size_t pos) {
    uint64_t id;
    memcpy(&id, table + pos * 12, sizeof id);
    return id;
}
static bool residentName(const uint8_t *table,size_t hi,const uint8_t *node, unsigned owner, unsigned order, unsigned length) {
    uint64_t key;
    memcpy(&key,node+12,8);
    size_t lo=0;
    while (lo<hi) {
        size_t mid=lo+(hi-lo)/2;
        uint64_t candidate=residentKey(table,mid);
        if (candidate<key) lo=mid+1;
        else if (candidate>key) hi=mid;
        else {
            const uint8_t *record=table+mid*12;
            return record[8]==owner && record[9]==order &&
                   (record[10]|(unsigned)record[11]<<8)==length;
        }
    }
    return false;
}
enum LabelSet { LobbyLabels, IslandLabels, BootLabels, VerdanskLabels, LabelSetCount };
static unsigned labelCells(const uint8_t *meta,const uint8_t *data,unsigned j,enum LabelSet set) {
    if (j<4 || j>LPCells-4 || (j&3)) return 0;
    unsigned mark=meta[j]&127;
    if (mark!=11 && mark!=15) return 0;
    unsigned order=mark>>2, cells=1u<<order;
    if (j>LPCells-cells || j&(cells-1)) return 0;
    for (unsigned i=1;i<cells;i++) if (meta[j+i]&127) return 0;
    const uint8_t *node=data+j*LPStride;
    if (node[0]!=7) return 0;
    uint32_t status;
    memcpy(&status,node+4,4);
    unsigned owner=(status>>21)&63;
    if ((status&0x1fffff)!=1) return 0;

    unsigned length=node[1]+256u*node[2];
    if (length<32 || length>cells*LPStride-21) return 0;
    if (set==VerdanskLabels) {
        // Only include the measured late group. Earlier 32–39 byte names
        // are needed while resolving animation trees (DEV ERROR 11358).
        if (owner!=4 || j<150900 || j>=470000) return 0;
        if (j>=316000 && j<342000 &&
            residentName(lpResidentIDs,sizeof(lpResidentIDs)/12,node,owner,order,length)) return cells;
        if (residentName(lpVerdanskIDs,sizeof(lpVerdanskIDs)/12,node,owner,order,length)) return cells;
    }
    if (set==IslandLabels || set==VerdanskLabels) {
        if (owner!=4 || j<150900 || j>=470000 || length<40) return 0;
        return residentName(lpIslandIDs,sizeof(lpIslandIDs)/12,node,owner,order,length)?cells:0;
    }
    if (owner!=0 && !(owner==4 && j>=316000 && j<470000)) return 0;
    return residentName(lpResidentIDs,sizeof(lpResidentIDs)/12,node,owner,order,length)?cells:0;
}
#ifndef LP_POOL_UNIT_TEST
#include <sched.h>
static uint32_t poolUsed(void) {
    return __atomic_load_n((uint32_t *)(game+0xa4745d4), __ATOMIC_RELAXED);
}
static bool mtLock(void) {
    uintptr_t self=(uintptr_t)pthread_self();
    if (!self) return false;
    uintptr_t *owner=(uintptr_t *)(game+0x59c9070);
    uint32_t *depth=(uint32_t *)(game+0x59c9078);
    if (__atomic_load_n(owner,__ATOMIC_ACQUIRE)!=self) {
        for (unsigned spins=0;;++spins) {
            uintptr_t expected=0;
            if (__atomic_compare_exchange_n(owner,&expected,self,false,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED)) break;
            if (spins>=200000) return false;
            if ((spins&0x3f)==0x3f) usleep(100);
            else sched_yield();
        }
    }
    *depth+=1;
    return true;
}
static void mtUnlock(void) {
    uintptr_t self=(uintptr_t)pthread_self();
    uintptr_t *owner=(uintptr_t *)(game+0x59c9070);
    uint32_t *depth=(uint32_t *)(game+0x59c9078);
    if (--(*depth)==0) {
        uintptr_t expected=self;
        __atomic_compare_exchange_n(owner,&expected,0,false,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
    }
}
static uint32_t poolTrueUsedLocked(const uint8_t *meta) {
    uint32_t used=0;
    for (unsigned j=0;j<LPCells;) {
        unsigned mark=meta[j]&127;
        unsigned order=mark>>2;
        unsigned cells=(order<20)?(1u<<order):1u;
        if (cells>LPCells-j) cells=1u;
        if ((mark&3)==3) used+=cells;
        j+=(mark&1)?cells:1u;
    }
    return used;
}
static uint32_t reservePass(enum LabelSet pass) {
    bool early=pass==BootLabels;
    uint32_t initial=poolUsed();
    if (initial>=510000 || initial<127000) return 0;
    if (early && initial>=337000) return 0;
    int (*begin)(void *)=(void *)(game+0x27c513c);
    void (*release)(void *)=(void *)(game+0x27efd98);
    uint8_t *meta=(uint8_t *)(game+0xa474678);
    uint8_t *data=(uint8_t *)(game+0xa4f4680);
    uint8_t *sync=(uint8_t *)(game+0xb234698);
    if (!begin(sync)) return 0;
    if (!mtLock()) {
        __atomic_store_n((uintptr_t *)(sync+0x38),0,__ATOMIC_RELEASE);
        return 0;
    }
    uint32_t saved=0;
    for (unsigned j=4;j<=LPCells-4;j+=4) {
        if (early && j>=150900) break;
        unsigned cells=labelCells(meta,data,j,pass);
        if (!cells) continue;
        // Keep the complete key, length and reference header. The 32-byte optional
        // display buffer is now empty. Free suffixes via the engine allocator while
        // holding pool_sync -> MT_Lock in engine lock order.
        uint8_t *node=data+j*LPStride;
        memset(node+20,0,32);
        meta[j]=(meta[j]&128)|7;
        meta[j+2]=(meta[j+2]&128)|7;
        if (cells==8) {
            meta[j+4]=(meta[j+4]&128)|11;
            release(node+4*LPStride);
        }
        release(node+2*LPStride);
        saved+=cells-2;
    }
    uint32_t trueUsed=saved ? poolTrueUsedLocked(meta) : 0;
    mtUnlock();
    __atomic_store_n((uintptr_t *)(sync+0x38),0,__ATOMIC_RELEASE);
    if (saved)
        report("map pool pass=%u %u -> %u, returned=%u true=%u free=%u",
               pass,initial,poolUsed(),saved,trueUsed,LPCells-trueUsed);
    return saved;
}
// Make small cells available after the boot owner=0 strings finish loading and
// before owner=4 strings are allocated. Wait for poolUsed to reach ~150k or
// plateau briefly so we don't fire halfway through the boot burst.
static void reserveBootLabels(void) {
    static dispatch_source_t watcher;
    dispatch_queue_t q=dispatch_queue_create("localplay.residency",DISPATCH_QUEUE_SERIAL);
    watcher=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,q);
    dispatch_source_set_timer(watcher,DISPATCH_TIME_NOW,20*NSEC_PER_MSEC,2*NSEC_PER_MSEC);
    __block uint32_t prev=0,totalSaved=0;
    __block unsigned waited=0,steady=0,followTicks=0;
    __block bool ranOnce=false;
    dispatch_source_set_event_handler(watcher,^{
        if (!active) return;
        uint32_t n=poolUsed();
        if (!ranOnce) {
            if (n<127000) return;
            if (n>=337000) { dispatch_source_cancel(watcher); return; }
            ++waited;
            if (n==prev) ++steady; else steady=0;
            prev=n;
            if (n<150000 && steady<3 && waited<20) return;
            totalSaved+=reservePass(BootLabels);
            ranOnce=true;
            prev=poolUsed();
            if (totalSaved>=58500) dispatch_source_cancel(watcher);
            return;
        }
        if (++followTicks>150 || n>=300000) {
            dispatch_source_cancel(watcher);
            return;
        }
        if (n>prev+1000) {
            totalSaved+=reservePass(BootLabels);
            prev=poolUsed();
            if (totalSaved>=58500) dispatch_source_cancel(watcher);
        }
    });
    dispatch_resume(watcher);
}
static void prepareMap(void) { reservePass(LobbyLabels); }
static void prepareMapForLaunch(const char *map) {
    reservePass(LobbyLabels);
    reservePass(IslandLabels);
    if (map && strstr(map,"mp_mgl_verdansk")) reservePass(VerdanskLabels);
}
#endif
