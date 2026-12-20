#ifndef WZM_IOS_DIAGNOSTIC_SUMMARY_H
#define WZM_IOS_DIAGNOSTIC_SUMMARY_H
#include <stdio.h>
#include <string.h>

/* Only relative offsets in the 3.10 game text. Never export a host PC,
 * stack pointer, device address or the rest of the crash line. */
static unsigned wzmGameOffset(const char *line, const char *prefix) {
    const char *p=strstr(line,prefix);
    unsigned long long addr=0;
    if (!p || sscanf(p+strlen(prefix),"%16llx",&addr)!=1 ||
        addr<0xec4000 || addr>=0x550e9c4 || (addr&3)) return 0;
    return (unsigned)addr;
}
/* Bound the scan and only export numbers and predefined categories. */
static void wzmDiagnosticSummary(FILE *src, FILE *dst) {
    if (fseek(src,0,SEEK_END)) return;
    long end=ftell(src), limit=1024*1024;
    if (end<0 || fseek(src,end>limit ? end-limit : 0,SEEK_SET)) return;
    char line[512];
    int cdn=-1, stage=-1, crash=0, fatal=0, mem=0, gpu=0;
    int variantError=0, variantFallback=0;
    const char *menu="unknown";
    const char *startup="unknown", *fault="none", *thread="unknown", *choice="none";
    unsigned gameFn=0, gameReturn=0, vaMiB=0, dbMiB=0;
    int table=-1, requested=-1, selected=-1, caps=-1, fp16off=-1, ranked=-1;
    while (limit>0 && fgets(line,sizeof line,src)) {
        limit-=(long)strlen(line)+1;
        int n;
        if (sscanf(line,"[boot] stage %3d",&n)==1 && n>=0 && n<100) stage=n;
        if (sscanf(line,"[cdni] state %5i",&n)==1 && n>=0 && n<256) cdn=n;
        if (strstr(line,"[gfx] menu=CDNInstallMenu")) menu="content";
        if (strstr(line,"[gfx] menu=splash_screens")) menu="splash";
        if (strstr(line,"[gfx] menu=MainMenuMobile")) menu="lobby";
        if (strstr(line,"[gfx] menu=MobileIngameLoadoutSelection")) menu="loadout";
        if (!strncmp(line,"[zone] load hwc_override ",25)) startup="hardware";
        if (strstr(line,"[gfx] shader variant choice for table") ||
            strstr(line,"[gfx] iOS shader automatic table=")) startup="shader-choice";
        if (strstr(line,"[zone] load code_post_gfx ")) startup="post-gfx";
        if (strstr(line,"[pcache] loading game pipeline cache")) startup="cache-read";
        if (strstr(line,"[pcache] the game created a pipeline cache")) startup="cache-created";
        if (strstr(line,"[zone] load techsets_code_post_gfx")) startup="techsets";
        if (strstr(line,"[zone] load cs_code_post_gfx")) startup="compute";
        if (strstr(line,"[zone] load code_reloadable ")) startup="reloadable";
        if (strstr(line,"[zone] load frontend_ui_boot ")) startup="frontend";
        unsigned long long bytes;
        unsigned pages;
        if (sscanf(line,"[mm] iOS shrunk PROT_NONE mmap %*18s -> %18llx",&bytes)==1 && bytes<=(64ull<<30))
            vaMiB=(unsigned)(bytes>>20);
        if (sscanf(line,"[mm] iOS DB Zone free-list pages: %*12s -> %10x",&pages)==1 && pages<=0x17700)
            dbMiB=pages>>6;
        if (!strncmp(line,"[crash] ",8)) {
            if (strstr(line,"access violation")) fault="access";
            else if (strstr(line,"bus error")) fault="bus";
            else if (strstr(line,"illegal instruction")) fault="illegal";
            else if (strstr(line,"arithmetic fault")) fault="arithmetic";
            if (strstr(line,"recompiled game function 0x"))
                gameFn=wzmGameOffset(line,"recompiled game function 0x");
            if (strstr(line,"guest return address 0x")) {
                gameReturn=wzmGameOffset(line,"guest return address 0x");
                thread=strstr(line," Main,") ? "main" : strstr(line," Database,") ? "database" :
                       strstr(line," Backend,") ? "backend" : strstr(line,"Worker") ? "worker" : "other";
            }
            if (strstr(line,"host thread without guest state")) thread="host";
        }
        if (strstr(line,"[crash]")) crash=1;
        if (strstr(line,"DEV ERROR 0 (caller 0x2922e7c)")) variantError=1;
        if (strstr(line,"[gfx] iOS shader fallback table=")) {
            variantFallback=1;
            startup="shader-fallback";
            int t,r,s,x,y,z,f;
            int fixed=sscanf(line,"[gfx] iOS shader fallback table=%1d requested=%2d fixed=%2d caps=%1d/%1d/%1d nofp16=%1d",
                             &t,&r,&s,&x,&y,&z,&f)==7;
            if ((fixed || sscanf(line,"[gfx] iOS shader fallback table=%1d requested=%2d auto=%2d caps=%1d/%1d/%1d",
                                &t,&r,&s,&x,&y,&z)==6) &&
                t<=1 && r>=0 && r<=(t?8:10) && s>=0 && s<=(t?8:10) && x<=1 && y<=1 && z<=1) {
                table=t; requested=r; selected=s; caps=x*4+y*2+z;
                fp16off=fixed ? f : -1;
                const char *rank=strstr(line," ranked=");
                int value;
                ranked=rank && sscanf(rank," ranked=%2d",&value)==1 && value>=0 && value<=(t?8:10) ? value : -1;
                choice=fixed ? "base" : s==(t?8:10) ? "unmatched" : "auto";
            }
        }
        if (strstr(line,"FATAL") || strstr(line,"DEV ERROR")) fatal=1;
        if (strstr(line,"Memory Error:") || strstr(line,"out of memory") ||
            strstr(line,"OUT_OF_DEVICE_MEMORY") || strstr(line,"OUT_OF_HOST_MEMORY")) mem=1;
        if (strstr(line,"[mvk-error]") || strstr(line,"VK_ERROR_DEVICE_LOST")) gpu=1;
    }
    fprintf(dst,"\nRecent log indicators\nbootStage=%d cdnState=%d lastCheckpoint=%s crash=%d fatal=%d memoryError=%d gpuError=%d\n",
            stage,cdn,menu,crash,fatal,mem,gpu);
    fprintf(dst,"shaderVariantError=%d shaderFallback=%d\n",variantError,variantFallback);
    fprintf(dst,"startup=%s reservedMiB=%u dbMiB=%u\n",startup,vaMiB,dbMiB);
    if (variantFallback)
        fprintf(dst,"shaderChoice=%s table=%d requested=%d selected=%d caps=%d nofp16=%d ranked=%d\n",
                choice,table,requested,selected,caps,fp16off,ranked);
    if (crash) fprintf(dst,"fault=%s thread=%s guestFn=0x%x guestReturn=0x%x\n",fault,thread,gameFn,gameReturn);
}
#endif
