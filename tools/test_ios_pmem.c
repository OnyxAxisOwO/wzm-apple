/* Host-side check of the four descriptors and the 4 GiB iOS 26 trace. */
#include "rt.h"
#include "ios_loading.h"
#include <assert.h>
#include <stdio.h>

static _Alignas(16) unsigned char state[0x40000];
uint64_t rt_img_base;
static uint64_t pool;
static int trial;
int rt_ios_startup_compat(void) { return trial; }
uint64_t rt_ios_shrunk_pool_size(void) { return pool; }
void rt_call(Ctx *c,uint64_t target) { (void)c; assert(target==IMG(0x17151f8) || target==IMG(0x17171c0)); }
#include "ios_pmem.inc"

static void check(unsigned mib, int test, int busy, int compact) {
    const uint64_t unit=1ull<<20, base=0x300000000ull;
    const uint64_t desc=IMG(0x713aa20);
    unsigned sizes[]={600,1550,256,64};
    memset(state,0,sizeof state);
    trial=test;
    pool=mib*unit;
    ios_db_extra=0;
    ios_stream_extra=0;
    st64(IMG(0x7114f90),base);
    uint64_t pos=base;
    for (unsigned i=0;i<4;i++) {
        uint64_t ref=desc+0x338+i*0x340, r=desc+0xd10+i*24;
        st64(ref,r);
        st64(r,pos);
        st64(r+8,sizes[i]*unit);
        pos+=sizes[i]*unit;
    }
    if (busy) st64(desc+0x338+3*0x340+8,1);
    st64(IMG(0x7114fa8),pos-base);
    Ctx c={0};
    assert(ios_pmem_init(&c,0x17151f8)==1);
    ios_compact_pmem(); /* no second transfer */
    assert(ios_db_extra==(compact ? (mib==4096 ? 296 : 344)*unit : 0));
    if (compact) sizes[0]=(mib==4096 ? 224 : 256);
    if (mib==4096 && compact) sizes[1]=1518;
    pos=base;
    for (unsigned i=0;i<4;i++) {
        uint64_t r=ld64(desc+0x338+i*0x340);
        assert(ld64(r)==pos && ld64(r+8)==sizes[i]*unit);
        pos+=sizes[i]*unit;
    }
    assert(ld64(IMG(0x7114fa8))==pos-base);
    assert(pos-base+ios_db_extra+ios_stream_extra+(mib==4096 && compact ? 80*unit : 0)==2470*unit);
    c.x[30]=IMG(0x1717234);
    c.x[0]=1550*unit; c.x[1]=0x4000; c.x[3]=1;
    ios_virtual_reserve(&c);
    assert(c.x[0]==sizes[1]*unit);
    int resized=ios_virtual_init(&c,0x17171c0);
    assert(resized==(mib==4096 && compact));
    if (resized) {
        assert(ld32(IMG(0x713b8f8))==sizes[1]*64);
        assert(ld32(IMG(0x713b8f8)+0x1c)==sizes[1]*64);
    }
    if (mib==4096) {
        uint64_t beforeDB=0xe53dc000ull-(2470*unit-(pos-base))+(compact?(288+512-256-384)*unit:0);
        uint64_t db=320*unit+ios_db_extra;
        assert(db/unit==(compact ? 616 : 320));
        assert(beforeDB+db==0xf93dc000ull+(compact?48*unit:0));
        assert(beforeDB+db+16*unit+0x16a0000+21*unit < pool);
    }
}
int main(void) {
    rt_img_base=(uintptr_t)state-0x7110000;
    check(4096,0,0,1);
    check(4096,1,0,1);
    check(4096,1,1,0);
    check(3584,1,0,0);
    check(4608,0,0,1);
    check(4864,1,0,1);
    puts("PASS: 4 GiB test layout, unchanged total, nonempty and standard layouts protected");
}
