#ifndef WZM_LAB_IOS310_LOCALE_H
#define WZM_LAB_IOS310_LOCALE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>

/* 3.10.0 uses an ordinary little-endian cache index. The stock language
   choice 16 (chs) fell back to English on zh-Hans-CN devices. Choose 14
   (sch) for the official simplified Chinese frontend and in-match strings.
   Do not discard the rest of an existing table or write incompatible files. */
enum { WZM_INDEX_SIZE = 63296, WZM_ZH = 14, WZM_EN = 0 };
static uint32_t toc_read(const uint8_t *p) {
    uint32_t u;
    memcpy(&u,p,sizeof(u));
    return u;
}
static void toc_write(uint8_t *p,uint32_t u) { memcpy(p,&u,sizeof(u)); }
static int update_language(uint8_t *buf, size_t len, int create, int language) {
    const uint32_t magic=0x22c0000d;
    if (!buf || len!=WZM_INDEX_SIZE || (language!=WZM_EN && language!=WZM_ZH)) return -1;
    if (create) {
        memset(buf,0,len);
        toc_write(buf+4,magic);
        toc_write(buf+12,UINT32_MAX);
        toc_write(buf+len-8,UINT32_MAX);
    } else {
        if (toc_read(buf+4)!=magic || toc_read(buf+8)>23 ||
            toc_read(buf)!=(uint32_t)crc32(0,buf+4,(uInt)(len-4))) return -1;
        if (toc_read(buf+8)==(uint32_t)language) return 0;
    }
    toc_write(buf+8,(uint32_t)language);
    toc_write(buf,(uint32_t)crc32(0,buf+4,(uInt)(len-4)));
    return 1;
}
#endif
