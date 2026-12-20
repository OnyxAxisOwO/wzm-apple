#ifndef WZM_IOS_CONTENT_H
#define WZM_IOS_CONTENT_H
#include <stdio.h>
#include <stdint.h>
/* The installer, not the graphics backend, owns these steps. 0x18
 * completed installation. 0x1d is terminal, even when frames continue. */
enum { IOS_CONTENT_DONE=0x18, IOS_CONTENT_FAILED=0x1d };
static inline int ios_installing(int stage) {
    return (stage>=0 && stage<IOS_CONTENT_DONE) || stage==IOS_CONTENT_FAILED;
}
static inline int ios_valid_range(int status, const char *header, long long first,
                                  long long last, size_t len) {
    long long a,b,total;
    char extra;
    return status==206 && header && first>=0 && first<=last &&
           sscanf(header,"bytes %18lld-%18lld/%18lld %c",&a,&b,&total,&extra)==3 &&
           a==first && b>=a && b<=last && total>b && (uint64_t)(b-a+1)==len;
}
long long rt_ios_content_bytes(void);
int rt_ios_content_error(void);
#endif
