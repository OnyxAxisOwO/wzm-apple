#ifndef WZM_IOS_CACHE_POLICY_H
#define WZM_IOS_CACHE_POLICY_H
#include "ios_loading.h"
#include <stdint.h>
/* Suppress redundant exports only after the game has confirmed the
 * previous dump's size. This never skips a compile, import or first save. */
static inline int ios_cache_defer(int scene, int phase, uint64_t lastBytes,
                                  uint64_t written, uint64_t ageMs, long long built) {
    if (!lastBytes || written != lastBytes || built < 0) return 0;
    if (scene == IOS_LOADING_MAP && phase == IOS_SHADER_WARM) return ageMs < 30000 && built < 1024;
    if (scene == IOS_PLAYING) return ageMs < 30000 && built < 512;
    if (scene == IOS_LOADING_MAP || scene == IOS_STARTUP) return ageMs < 12000 && built < 768;
    return ageMs < 8000 && built < 384;
}
#endif
