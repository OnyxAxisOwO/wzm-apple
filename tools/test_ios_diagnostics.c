#include <assert.h>
#include "ios_diagnostic_summary.h"
int main(void) {
    FILE *raw=tmpfile(), *exported=tmpfile();
    assert(raw && exported);
    fputs("[boot] stage 4 complete: userdata\n[cdni] state 0x16 (ver cur 22)\n"
          "[mm] iOS shrunk PROT_NONE mmap 0xfe9204000 -> 0x100000000 (4.00 GB) at 0x300000000\n"
          "[mm] iOS DB Zone free-list pages: 0x17700 -> 0x5000 (320 MB)\n"
          "[gfx] iOS shader fallback table=0 requested=0 auto=10 caps=1/1/0\n"
          "[zone] load code_post_gfx (flags 0)\n[gfx] menu=CDNInstallMenu\n[crash] FATAL Memory Error: 12187\n"
          "[crash] access violation at host pc 0x1226e9e98 (accessing 0x13)\n"
          "[crash] in (or inlined into) the recompiled game function 0x25f656c; the guest return address below shows the active call\n"
          "[crash] thread #2 Main, guest return address 0x25f6798, guest sp 0x14fffe290\n"
          "[mvk-error] abc\n[curl] URL = https://example.invalid/?account=Sensitive\n"
          "[ios] Documents: /private/test\n[gfx] menu=Sensitive\n",raw);
    wzmDiagnosticSummary(raw,exported);
    rewind(exported);
    char str[1024]={0};
    assert(fread(str,1,sizeof str-1,exported)>0);
    assert(strstr(str,"bootStage=4 cdnState=22 lastCheckpoint=content crash=1 fatal=1 memoryError=1 gpuError=1"));
    assert(strstr(str,"shaderVariantError=0 shaderFallback=1"));
    assert(strstr(str,"startup=post-gfx reservedMiB=4096 dbMiB=320"));
    assert(strstr(str,"shaderChoice=unmatched table=0 requested=0 selected=10 caps=6"));
    assert(strstr(str,"fault=access thread=main guestFn=0x25f656c guestReturn=0x25f6798"));
    assert(!strstr(str,"1226e9e98") && !strstr(str,"14fffe290") && !strstr(str,"300000000"));
    assert(!wzmGameOffset("return 0x100ec4000","return 0x"));
    assert(!strstr(str,"userdata") && !strstr(str,"Sensitive") && !strstr(str,"private") && !strstr(str,"https"));
    fclose(raw);
    fclose(exported);
    raw=tmpfile(); exported=tmpfile();
    assert(raw && exported);
    fputs("[gfx] iOS shader fallback table=0 requested=10 fixed=1 caps=1/1/0 nofp16=0 ranked=10\n",raw);
    wzmDiagnosticSummary(raw,exported);
    rewind(exported);
    memset(str,0,sizeof str);
    assert(fread(str,1,sizeof str-1,exported)>0);
    assert(strstr(str,"shaderChoice=base table=0 requested=10 selected=1 caps=6 nofp16=0 ranked=10"));
    fclose(raw);
    fclose(exported);
    puts("PASS: numeric checkpoints and error flags, no raw fields");
}
