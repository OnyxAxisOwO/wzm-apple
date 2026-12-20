/* Linked with the generated shader selector by test_ios_shader_variant.py.
 * Only the dvar accessors, formatter and fatal error sink are mocked. */
#include "rt.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "ios_loading.h"
#include "ios_shader_variant.inc"
uint64_t rt_img_base;
static int startup_test;
int rt_ios_startup_compat(void) { return startup_test; }
static unsigned request, enabled, errors, handled, defaults;
static unsigned char video[0xf000], tls[64];
static _Alignas(16) unsigned char stack[8192];
static void f_143b948(Ctx *c) {
    switch (c->x[0]) {
    case 0x0d9f45b13576587bull: c->x[0]=request; break;
    case 0x0074ee71d979cce2ull:
    case 0x9f8d7a67bf900c57ull: c->x[0]=defaults; break;
    default: c->x[0]=0;
    }
}
static void f_143f490(Ctx *c) { (void)c; }
static void f_fbfa64(Ctx *c) { (void)c; }
static void f_1443974(Ctx *c) {
    assert(c->x[30]==IMG(0x2922e7c) && c->x[0]==0 && c->x[2]==0);
    errors++;
}
static void f_2922854(Ctx *c) { (void)c; abort(); }
void f_2923220(Ctx *c);
static void f_2923284(Ctx *c) { (void)c; abort(); }
static void f_29223f0(Ctx *c) { (void)c; abort(); }
void rt_unwind_note(Ctx *c, uint64_t sp) { (void)c; (void)sp; abort(); }
#define IMPCALL(x) abort()
#include "selector.inc"
void rt_call(Ctx *c,uint64_t address) {
    switch (address-rt_img_base) {
        case 0x143b948: f_143b948(c); break;
        case 0x2923068: f_2923068(c); break;
        case 0x2922494: f_2922494(c); break;
        default: abort();
    }
}
int rt_fn_hook(Ctx *c,uint64_t offset) {
    assert(offset==0x2922c30);
    if (!enabled) return 0;
    Ctx before=*c;
    handled=ios_shader_variant(c);
    if (handled) before.x[0]=c->x[0];
    assert(!memcmp(c,&before,sizeof before));
    return handled;
}
static unsigned select_variant(unsigned table,unsigned idx,int fix) {
    Ctx c={0};
    c.x[0]=table; c.sp=(uintptr_t)(stack+sizeof stack); c.tpidr=(uintptr_t)tls;
    c.x[30]=123;
    enabled=fix; request=idx; errors=handled=0;
    f_2922c30(&c);
    assert(c.x[30]==123 && c.sp==(uintptr_t)(stack+sizeof stack));
    return (unsigned)c.x[0];
}
/* Exercise the actual caller and the zone loader's table access. A no-match
 * from the old selector leaves the index at UINT32_MAX. Don't dereference it. */
static void check_boot(unsigned idx, int fix, unsigned expected) {
    Ctx c={0};
    c.sp=(uintptr_t)(stack+sizeof stack);
    c.tpidr=(uintptr_t)tls;
    c.x[30]=123;
    enabled=fix; request=idx; errors=handled=0;
    st32(IMG(0x5694b00),UINT32_MAX);
    f_2923220(&c);
    assert(c.x[30]==123 && c.sp==(uintptr_t)(stack+sizeof stack));
    assert(ld32(IMG(0x5694b00))==expected);
    if (expected!=UINT32_MAX) {
        assert(expected<10 && !errors);
        f_29223d0(&c);
        assert(c.x[0]==0x9000+expected);
    }
}
int main(void) {
    rt_img_base=(uintptr_t)calloc(1,0x6980000);
    FILE *fp=fopen("rows","rb");
    assert(fp && fread(HP(IMG(0x5564868)),0x38,18,fp)==18);
    fclose(fp);
    for (unsigned i=0;i<10;i++) st64(IMG(0x5564a28)+i*0x38u,0x9000+i);
    st64(IMG(0x5657488),(uintptr_t)video);
    /* Table 0 with a fixed _default on a non-bindless renderer. */
    defaults=1;
    st8(IMG(0x6975ec8)+0x128,1);
    st32((uintptr_t)video+0x39c,1<<14);
    select_variant(0,0,0);
    assert(errors==1);
    assert(select_variant(0,0,1)==1 && !errors && handled);
    assert(select_variant(0,1,1)==1 && !errors && !handled);
    /* Replay missing quality preferences with the observed 16 Pro forced
     * entry and the Air's automatic request, including both entry points. */
    defaults=0;
    check_boot(UINT32_MAX,0,UINT32_MAX);
    check_boot(UINT32_MAX,1,1);
    check_boot(10,1,1);
    check_boot(4,1,1);
    assert(select_variant(0,0,1)==1);
    startup_test=1;
    assert(select_variant(0,0,1)==1 && !errors);
    st8(IMG(0x6975ec8)+0x140,1);
    assert(select_variant(0,0,1)==5 && !errors);
    check_boot(4,1,5);
    assert(ios_base_shader(1,0,0,0)==-1);
    unsigned changed=0, preserved=0, exact=0;
    for (defaults=0;defaults<2;defaults++)
    for (unsigned cap=0;cap<16;cap++) {
        st8(IMG(0x6975ec8)+0x128,cap&1);
        st8(IMG(0x6975ec8)+0x140,(cap>>1)&1);
        st32((uintptr_t)video+0x39c,((cap>>2)&1)<<14);
        video[0xe980]=(cap>>3)&1;
        for (unsigned t=0;t<=1;t++) {
            startup_test=0;
            unsigned automatic=select_variant(t,UINT32_MAX,0);
            assert(!errors);
            for (unsigned i=0;i<(t?9:11);i++) {
                unsigned original=select_variant(t,i,0), bad=errors;
                startup_test=0;
                unsigned result=select_variant(t,i,1);
                int use_auto = !t && i==10;
                unsigned want = (cap&4) ? (cap&1) + ((cap&2) ? 4 : 0) : 8;
                int has_base = !t && ((cap&4) || (cap&3)==0);
                int fallback = has_base && automatic>=10 && (bad || use_auto);
                assert(!errors && handled==(bad || use_auto) &&
                       result==(fallback?want:bad?automatic:original));
                if (bad) changed++; else preserved++;
                startup_test=1;
                unsigned trial=select_variant(t,i,1);
                assert(!errors && handled==(bad || use_auto));
                if (bad && has_base) {
                    assert(trial==want);
                    assert(select_variant(t,trial,0)==trial && !errors);
                    exact++;
                } else assert(trial==result);
            }
        }
    }
    assert(changed && preserved);
    printf("PASS: standard auto=%u unchanged=%u, trial hardware matches=%u\n",changed,preserved,exact);
    free(HP(rt_img_base));
}
