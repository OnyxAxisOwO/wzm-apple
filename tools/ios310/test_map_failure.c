#include <assert.h>
#include "engine/MapFailure.h"
int main(void) {
    char s1[14]; memcpy(s1, "DEV ERROR 7216", sizeof s1);
    const char s2[] = "log: dev  Error : 1244!";
    const char s3[] = "DEV ERROR 9999; [Dev:error:7222]";
    const char s4[] = "DEV ERROR:72179";
    const char s5[] = "XDEV ERROR 7216 DEV ERROR 12440 DEV ERROR 7222_ DEVERROR 7217";
    const char s6[] = "ok\0DEV ERROR 7216";
    assert(mapFailureCode(s1, sizeof(s1)) == 7216);
    assert(mapFailureCode(s2, sizeof(s2) - 1) == 1244);
    assert(mapFailureCode(s3, sizeof(s3) - 1) == 7222);
    assert(mapFailureCode(s4, 14) == 7217);
    assert(mapFailureCode(s5, sizeof(s5) - 1) == 0);
    assert(mapFailureCode(s6, sizeof(s6) - 1) == 0);
    assert(mapFailureCode(NULL,10)==0);
    assert(mapFailureCode(s1,13)==0);
    assert(mapFailureCode(s4,sizeof(s4)-1)==0);
    assert(mapFailureCode("DEV ERROR 7216",14)==7216);
    assert(mapFailureCode("DEV ERROR 11358",15)==11358);
    assert(mapFailureCode("DEV ERROR 7235",14)==7235);
    assert(mapFailureCode("DEV ERROR 11358",14)==0);
    assert(mapFailureCode("DEV ERROR 113580",16)==0);
    assert(mapFailureCode("DEV ERROR 01244",15)==0);
    assert(mapFailureCode("DEV ERROR 11358_",16)==0);
    return 0;
}
