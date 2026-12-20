// Only the installed main executable's entitlements. Neither the capabilities
// advertised by a profile nor the size of the RAM budget proves this setting.
#import <Foundation/Foundation.h>
#import <mach-o/loader.h>
#import <fcntl.h>
#import <unistd.h>
typedef enum { MemoryUnknown, MemoryMissing, MemoryRequested } MemoryPermission;
static uint32_t readBig32(const unsigned char *p) {
    uint32_t value;
    memcpy(&value,p,sizeof value);
    return CFSwapInt32BigToHost(value);
}
static MemoryPermission memoryFromSignature(const unsigned char *p, size_t size) {
    // Apple's embedded signature container uses big-endian lengths and offsets.
    if (size<12 || readBig32(p)!=0xfade0cc0) return MemoryUnknown;
    uint32_t length=readBig32(p+4), count=readBig32(p+8);
    if (length>size || length<12 || count>(length-12)/8) return MemoryUnknown;
    bool directory=false,der=false;
    for (uint32_t i=0;i<count;i++) {
        uint32_t slot=readBig32(p+12+i*8), off=readBig32(p+16+i*8);
        if (off<12+8*count || off>length-8) return MemoryUnknown;
        uint32_t magic=readBig32(p+off), len=readBig32(p+off+4);
        if (len<8 || len>length-off) return MemoryUnknown;
        if (slot==0 && magic==0xfade0c02) directory=true;
        if (slot==7) der=true;
        if (slot!=5) continue;
        if (magic!=0xfade7171 || len>1024*1024) return MemoryUnknown;
        NSData *payload=[NSData dataWithBytes:p+off+8 length:len-8];
        id entries=[NSPropertyListSerialization propertyListWithData:payload options:0 format:NULL error:NULL];
        if (![entries isKindOfClass:NSDictionary.class]) return MemoryUnknown;
        id flag=entries[@"com.apple.developer.kernel.increased-memory-limit"];
        if (!flag || flag==(__bridge id)kCFBooleanFalse) return MemoryMissing;
        return flag==(__bridge id)kCFBooleanTrue ? MemoryRequested : MemoryUnknown;
    }
    // Do not infer absence if the signer provided only DER entitlements.
    return directory && !der ? MemoryMissing : MemoryUnknown;
}
static MemoryPermission installedMemoryPermission(void) {
    // This port ships a thin arm64 executable. Unknown layouts are inconclusive.
    int fd=open(NSBundle.mainBundle.executablePath.fileSystemRepresentation,O_RDONLY|O_CLOEXEC);
    if (fd<0) return MemoryUnknown;
    MemoryPermission result=MemoryUnknown;
    struct mach_header_64 head;
    if (pread(fd,&head,sizeof head,0)==sizeof head && head.magic==MH_MAGIC_64 &&
        head.sizeofcmds<1024*1024 && head.ncmds<=head.sizeofcmds/sizeof(struct load_command)) {
        off_t at=sizeof head, end=at+head.sizeofcmds;
        for (uint32_t i=0;i<head.ncmds;i++) {
            struct linkedit_data_command cmd;
            if (at+8>end || pread(fd,&cmd,sizeof cmd,at)!=sizeof cmd ||
                cmd.cmdsize<8 || cmd.cmdsize>end-at) break;
            if (cmd.cmd==LC_CODE_SIGNATURE) {
                if (cmd.cmdsize!=sizeof cmd || !cmd.datasize || cmd.datasize>4*1024*1024) break;
                NSMutableData *sig=[NSMutableData dataWithLength:cmd.datasize];
                if (sig && pread(fd,sig.mutableBytes,cmd.datasize,cmd.dataoff)==cmd.datasize)
                    result=memoryFromSignature(sig.bytes,sig.length);
                break;
            }
            at+=cmd.cmdsize;
        }
    }
    close(fd);
    return result;
}
