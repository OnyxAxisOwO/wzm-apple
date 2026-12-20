// Compile with -I pointing to the generated ResidentIDs.h directory.
#include <stdint.h>
#include <string.h>
#include <stdbool.h>
#include <assert.h>
#define LP_POOL_UNIT_TEST 1
#include "engine/AssetPool.inc"

static uint8_t meta[LPCells],data[LPCells*LPStride];
static void check(const uint8_t *list,size_t count,enum LabelSet set) {
    for (size_t n=0;n<count;n++) {
        const uint8_t *key=list+12*n;
        if (n) assert(residentKey(list,n-1)<residentKey(list,n));
        unsigned owner=key[8],order=key[9],idx=owner==4?350000:4000;
        uint8_t *item=data+LPStride*idx;
        unsigned status=(owner<<21)|1;
        item[0]=7;
        memcpy(item+1,key+10,2);
        memcpy(item+12,key,8);
        memcpy(item+4,&status,4);
        meta[idx]=order*4+3;
        assert(labelCells(meta,data,idx,set)==(1u<<order));
        if (set==VerdanskLabels) {
            assert(!labelCells(meta,data,idx,IslandLabels));
            assert(!labelCells(meta,data,idx,LobbyLabels));
        }
        item[4]=2;
        assert(!labelCells(meta,data,idx,set));
        item[4]=1;
        meta[idx+1]=3;
        assert(!labelCells(meta,data,idx,set));
        meta[idx+1]=0;
        item[0]=0;
        assert(!labelCells(meta,data,idx,set));
    }
}
int main(void) {
    assert(!labelCells(meta,data,0,true));
    assert(!labelCells(meta,data,LPCells-1,false));
    check(lpResidentIDs,sizeof lpResidentIDs/12,LobbyLabels);
    check(lpIslandIDs,sizeof lpIslandIDs/12,IslandLabels);
    check(lpVerdanskIDs,sizeof lpVerdanskIDs/12,VerdanskLabels);
    // Verify expanded safe bounds [316000, 470000) for owner=4 in LobbyLabels and IslandLabels.
    for (size_t n=0;n<sizeof lpResidentIDs/12;n++) {
        const uint8_t *key=lpResidentIDs+12*n;
        if (key[8]!=4) continue;
        unsigned order=key[9];
        unsigned testIdx[]={316000, 341992, 400000, 469992};
        for (size_t t=0;t<sizeof testIdx/sizeof *testIdx;t++) {
            unsigned idx=testIdx[t] & ~((1u<<order)-1u);
            uint8_t *item=data+LPStride*idx;
            unsigned status=(4u<<21)|1u;
            item[0]=7;
            memcpy(item+1,key+10,2);
            memcpy(item+12,key,8);
            memcpy(item+4,&status,4);
            meta[idx]=order*4+3;
            assert(labelCells(meta,data,idx,LobbyLabels)==(1u<<order));
            meta[idx]=0;
            item[0]=0;
        }
        break;
    }
    for (size_t n=0;n<sizeof lpIslandIDs/12;n++) {
        const uint8_t *key=lpIslandIDs+12*n;
        unsigned order=key[9];
        unsigned idx=420000 & ~((1u<<order)-1u);
        uint8_t *item=data+LPStride*idx;
        unsigned status=(4u<<21)|1u;
        item[0]=7;
        memcpy(item+1,key+10,2);
        memcpy(item+12,key,8);
        memcpy(item+4,&status,4);
        meta[idx]=order*4+3;
        assert(labelCells(meta,data,idx,IslandLabels)==(1u<<order));
        meta[idx]=0;
        item[0]=0;
        break;
    }
    return 0;
}
