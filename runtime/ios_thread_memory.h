#ifndef WZM_IOS_THREAD_MEMORY_H
#define WZM_IOS_THREAD_MEMORY_H
#include <sys/mman.h>
#include <stdlib.h>
/* Reserve before creating a host pthread. A successful pthread_create
 * must never start a guest with SP computed from a null buffer. */
enum { IOS_GUEST_STACK = 2u << 20, IOS_GUEST_TLS = 65536 };
typedef struct {
    Ctx *ctx;
    unsigned char *stack, *tls;
} IOSThreadMemory;
static inline void ios_thread_dispose(IOSThreadMemory m) {
    if (m.stack) munmap(m.stack, IOS_GUEST_STACK);
    free(m.tls);
    free(m.ctx);
}
static inline int ios_thread_reserve(IOSThreadMemory *out) {
    *out = (IOSThreadMemory){0};
    IOSThreadMemory m = {0};
    m.stack = mmap(NULL, IOS_GUEST_STACK, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (m.stack == MAP_FAILED) return 0;
    m.ctx = calloc(1, sizeof(Ctx));
    m.tls = calloc(1, IOS_GUEST_TLS);
    if (!m.ctx || !m.tls) { ios_thread_dispose(m); return 0; }
    *out = m;
    return 1;
}
Ctx *rt_ios_adopt_thread(IOSThreadMemory m);
#endif
