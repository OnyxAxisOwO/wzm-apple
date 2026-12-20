// Read only the report header and a bounded tail, including v0.2.1 logs.
// A forced termination in the foreground may not deliver a signal. A normal
// background transition or a graceful shutdown disarms the prompt.
#pragma once
#include <stdio.h>
#include <fcntl.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static bool interruptedRun(const char *path) {
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (fd<0) return false;
    struct stat st;
    char header[96]={0};
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 ||
        pread(fd,header,sizeof header-1,0)<=0) { close(fd); return false; }
    const char *name=strchr(header,' ');
    if (!name || strncmp(name," WZM v",6)!=0 || !strstr(name,"iOS engine 3.10.0/202409120")) {
        close(fd);
        return false;
    }
    const off_t max=16384;
    char tail[16385];
    off_t offset=st.st_size>max ? st.st_size-max : 0;
    ssize_t n=pread(fd,tail,sizeof tail-1,offset);
    close(fd);
    if (n<=0) return false;
    tail[n]=0;
    bool interrupted=true;
    char *cursor=tail, *line;
    if (offset) (void)strsep(&cursor,"\n");
    while ((line=strsep(&cursor,"\n"))) {
        if (!strncmp(line,"fatal SIG",9)) return true;
        const char *event=strchr(line,' ');
        if (!event) continue;
        if (!strcmp(event," background") || !strcmp(event," will terminate")) interrupted=false;
        else if (!strcmp(event," active")) interrupted=true;
    }
    return interrupted;
}
