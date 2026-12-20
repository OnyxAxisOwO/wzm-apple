/* clang -std=gnu11 -Iruntime -fsanitize=address,undefined tools/test_ios_startup.c */
#define WZM_IOS 1
#include <assert.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "rt_input.h"
#include "ios_content.h"
#include "ios_cache_policy.h"

typedef struct { uint64_t sp; } Ctx;
static int fail_map,fail_calloc,allocation;
static void *reserve_test(size_t size) {
    if (fail_map) return MAP_FAILED;
    return mmap(NULL,size,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);
}
static void *calloc_test(size_t a,size_t b) {
    return ++allocation==fail_calloc ? NULL : calloc(a,b);
}
#define mmap(p,n,prot,flags,fd,off) reserve_test(n)
#define calloc(a,b) calloc_test(a,b)
#include "ios_thread_memory.h"
#undef mmap
#undef calloc

int main(void) {
    IOSThreadMemory m;
    fail_map=1;
    assert(!ios_thread_reserve(&m) && !m.stack && !m.ctx && !m.tls);
    fail_map=0;
    for (fail_calloc=1;fail_calloc<=2;fail_calloc++) {
        allocation=0;
        assert(!ios_thread_reserve(&m) && !m.stack && !m.ctx && !m.tls);
    }
    fail_calloc=0;
    for (int i=0;i<100;i++) {
        assert(ios_thread_reserve(&m));
        assert(!m.ctx->sp && m.tls && m.stack);
        m.stack[IOS_GUEST_STACK-64]=1;
        ios_thread_dispose(m);
    }
    assert(ios_installing(0) && ios_installing(0x11) && ios_installing(0x1d));
    assert(!ios_installing(-1) && !ios_installing(0x18));
    assert(ios_valid_range(206,"bytes 1024-2047/2048",1024,2047,1024));
    assert(ios_valid_range(206,"bytes 1024-1535/2048",1024,2047,512));
    assert(!ios_valid_range(200,"bytes 1024-2047/2048",1024,2047,1024));
    assert(!ios_valid_range(206,"bytes 1024-2047/2048",1024,1535,1024));
    assert(!ios_valid_range(206,"bytes 1024-2047/2048",1024,2047,1023));
    assert(!ios_valid_range(206,"bytes 0-1023/2048",1024,2047,1024));
    assert(!ios_valid_range(206,NULL,0,1,2));
    assert(!ios_cache_defer(IOS_LOADING_MAP,IOS_SHADER_WARM,0,0,0,0));
    assert(!ios_cache_defer(IOS_LOADING_MAP,IOS_SHADER_WARM,10,0,0,0));
    assert(!ios_cache_defer(IOS_LOADING_MAP,IOS_SHADER_WARM,10,10,0,-1));
    assert(ios_cache_defer(IOS_PLAYING,IOS_SHADER_WARM,10,10,29999,511));
    assert(!ios_cache_defer(IOS_PLAYING,IOS_SHADER_WARM,10,10,30000,0));
    assert(!ios_cache_defer(IOS_STARTUP,IOS_SHADER_REBUILD,10,10,0,768));
    assert(rt_ios_moved(101,100,100,100));
    assert(!rt_ios_moved(100.01f,100,100,100));
    puts("PASS: allocation faults, content stages, range validation, cache policy, touch deltas");
}
