#include "Locale.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    uint8_t b[WZM_INDEX_SIZE];
    assert(update_language(NULL,0,1,WZM_ZH)<0);
    assert(update_language(b,sizeof(b)-1,1,WZM_ZH)<0);
    assert(update_language(b,sizeof(b),1,30)<0);
    assert(update_language(b,sizeof(b),1,WZM_ZH)==1);
    assert(toc_read(b+8)==WZM_ZH);
    assert(update_language(b,sizeof(b),0,WZM_ZH)==0);
    assert(update_language(b,sizeof(b),0,WZM_EN)==1);
    assert(toc_read(b+8)==WZM_EN);
    toc_write(b+8,16);
    toc_write(b,(uint32_t)crc32(0,b+4,sizeof(b)-4));
    assert(toc_read(b)==0xe9733d2aU);
    assert(update_language(b,sizeof(b),0,WZM_ZH)==1);
    uint8_t old[WZM_INDEX_SIZE];
    b[1121]=17;
    memcpy(old,b,sizeof(b));
    assert(update_language(b,sizeof(b),0,WZM_EN)<0);
    assert(!memcmp(old,b,sizeof(b)));
    toc_write(b,(uint32_t)crc32(0,b+4,sizeof(b)-4));
    assert(update_language(b,sizeof(b),0,WZM_EN)==1);
    assert(!memcmp(old+12,b+12,sizeof(b)-12));
    puts("3.10.0 native locale index passed");
}
