// Compile on macOS with clang -fobjc-arc -framework Foundation test_memory.m.
// Run with a signed executable and expected result (true, missing or unknown).
#include "engine/MemoryPermission.inc"
#include <assert.h>
int main(int argc,char **argv) {
    @autoreleasepool {
        assert(argc==3);
        NSData *data=[NSData dataWithContentsOfFile:[NSString stringWithUTF8String:argv[1]]];
        assert(data.length>=sizeof(struct mach_header_64));
        const struct mach_header_64 *head=data.bytes;
        assert(head->magic==MH_MAGIC_64);
        const struct load_command *cmd=(const void *)(head+1);
        for (uint32_t i=0;i<head->ncmds;i++) {
            if (cmd->cmd==LC_CODE_SIGNATURE) {
                const struct linkedit_data_command *sig=(const void *)cmd;
                assert((size_t)sig->dataoff+sig->datasize<=data.length);
                const unsigned char *begin=(const unsigned char *)data.bytes+sig->dataoff;
                MemoryPermission actual=memoryFromSignature(begin,sig->datasize);
                const char *name=actual==MemoryRequested?"true":actual==MemoryMissing?"missing":"unknown";
                printf("increased-memory-limit=%s\n",name);
                assert(!strcmp(name,argv[2]));
                assert(memoryFromSignature(begin,11)==MemoryUnknown);
                assert(memoryFromSignature(begin,16)==MemoryUnknown);
                return 0;
            }
            cmd=(const struct load_command *)((const char *)cmd+cmd->cmdsize);
        }
    }
    return 1;
}
