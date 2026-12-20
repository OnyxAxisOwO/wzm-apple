// Run with clang -Wall -Wextra test_recovery.c -o /tmp/wzm-test && /tmp/wzm-test
#include <assert.h>
#include <stdlib.h>
#include "engine/RecoveryState.h"
int main(void) {
    char file[]="/tmp/wzm-recovery.XXXXXX";
    int fd=mkstemp(file);
    assert(fd!=-1);
    FILE *f=fdopen(fd,"w");
    assert(f);
    setbuf(f,NULL);
    assert(!interruptedRun(file));
    fputs("unrelated file\nfatal SIGSEGV\n",f);
    assert(!interruptedRun(file));
    rewind(f);
    fputs("0.001 WZM v0.2.1 (70) iOS engine 3.10.0/202409120\n",f);
    assert(interruptedRun(file));
    fputs("1.230 active\n1.300 background\n1.410 Metal\n",f);
    assert(!interruptedRun(file));
    fputs("2.100 active\n2.200 scene 载入地图\n",f);
    assert(interruptedRun(file));
    for (int i=0;i<2048;i++) fputs("5.123 Metal stats\n",f);
    fputs("6.100 background\n6.101 will terminate\n",f);
    assert(!interruptedRun(file));
    fputs("\nfatal SIGSEGV\n",f);
    assert(interruptedRun(file));
    assert(interruptedRun(file));
    assert(!fclose(f));
    assert(!unlink(file));
    assert(!interruptedRun(file));
    puts("Recovery state tests passed");
}
