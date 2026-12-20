#include "engine/PanelPixels.h"
#include <assert.h>
int main(void) {
    PixelSize pro=nativePanel("iPhone19,2",1179,2556);
    assert(pro.width==2622 && pro.height==1206);
    PixelSize max=nativePanel("iPhone17,2",2796,1290);
    assert(max.width==2868 && max.height==1320);
    PixelSize old=nativePanel("iPhone14,5",1170,2532);
    assert(old.width==2532 && old.height==1170);
    PixelSize tablet=nativePanel("iPad15,3",2360,1640);
    assert(tablet.width==2360 && tablet.height==1640);
    return 0;
}
