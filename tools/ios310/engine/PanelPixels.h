// The original iOS 17 SDK application can be letterboxed by iOS on newer phones.
// Xcode device profiles give the integrated displays in landscape pixels.
#pragma once
#include <string.h>
typedef struct { int width,height; } PixelSize;
static inline PixelSize nativePanel(const char *model,int w,int h) {
    if (!strcmp(model,"iPhone17,1") || !strcmp(model,"iPhone18,1") ||
        !strcmp(model,"iPhone18,3") || !strcmp(model,"iPhone19,2")) return (PixelSize){2622,1206};
    if (!strcmp(model,"iPhone17,2") || !strcmp(model,"iPhone18,2") ||
        !strcmp(model,"iPhone19,3") || !strcmp(model,"iPhone19,7")) return (PixelSize){2868,1320};
    if (!strcmp(model,"iPhone18,4")) return (PixelSize){2736,1260};
    return (PixelSize){w>h?w:h,w>h?h:w};
}
