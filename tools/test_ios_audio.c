/* Host regression test for the iOS audio bridge. Only the two test
 * queues are muted. Requires macOS with an audio output device.
 * clang -Iruntime -fsanitize=address,undefined tools/test_ios_audio.c -framework AudioToolbox -o /tmp/wzm-aq
 * /tmp/wzm-aq
 */
#include <AudioToolbox/AudioQueue.h>
#include <stdatomic.h>
#include <assert.h>
static atomic_int start_failures = 1;
static atomic_int enqueue_failures = 1;
static OSStatus test_start(AudioQueueRef q, const AudioTimeStamp *when) {
    if (atomic_exchange(&start_failures,0)) return kAudioQueueErr_CannotStartYet;
    assert(AudioQueueSetParameter(q, kAudioQueueParam_Volume, 0) == noErr);
    return AudioQueueStart(q,when);
}
static OSStatus test_enqueue(AudioQueueRef q, AudioQueueBufferRef buf, UInt32 n, const AudioStreamPacketDescription *descs) {
    if (atomic_exchange(&enqueue_failures,0)) return kAudioQueueErr_QueueInvalidated;
    return AudioQueueEnqueueBuffer(q,buf,n,descs);
}
#define AudioQueueStart test_start
#define AudioQueueEnqueueBuffer test_enqueue
#define WZM_IOS 1
#include "shims_audio.c"
#include <assert.h>

static atomic_uint session = 1;
static atomic_int callback_count;
static atomic_int failed;
static atomic_int seen[3];
unsigned rt_ios_audio_session(void) { return session; }
Ctx *rt_new_thread_ctx(void) { return calloc(1,sizeof(Ctx)); }
void rt_release_thread_ctx(Ctx *c) { free(c); }
const char *rt_setting(const char *sec, const char *key, const char *def) { return def; }
void rt_call(Ctx *c, uint64_t target) {
    if (target==2) { failed++; return; }
    Stream *s = (void *)c->x[0]; int n = c->x[3];
    if (++seen[s->ch]==5 && s->ch==1) {
        Ctx resize = {.x = { (uintptr_t)s, 2 * n }};
        imp_AAudioStream_setBufferSizeInFrames(&resize);
        assert(resize.x[0] >= 1920);
    }
    assert(n == s->b.frames_per_cb);
    if (s->fmt == FMT_FLOAT) {
        float *buf = (void *)c->x[2];
        for (int i=0;i<n*s->ch;i++) buf[i]=i%2 ? 0.0003f : -0.0003f;
    } else {
        int16_t *buf = (void *)c->x[2];
        for (int i=0;i<n*s->ch;i++) buf[i]=i%2 ? 12 : -12;
    }
    ++callback_count;
    c->x[0]=0;
}
static Stream *open_audio(int ch, int fmt, int frames) {
    Builder b={ .rate=48000,.ch=ch,.fmt=fmt,.frames_per_cb=frames,.data_cb=1,.err_cb=2 };
    Stream *s = NULL;
    Ctx c={ .x = { (uintptr_t)&b,(uintptr_t)&s } };
    imp_AAudioStreamBuilder_openStream(&c);
    assert(!c.x[0] && s && s->nbufs >= 2 && s->buf_frames>=1920 && s->burst==frames);
    c.x[0] = (uintptr_t)s;
    imp_AAudioStream_requestStart(&c);
    assert(!c.x[0]);
    return s;
}
static void wait_frames(Stream *s, int64_t n) {
    for(int i=0;i<300 && s->played_pos<n && !failed;i++) usleep(10000);
    fprintf(stderr,"ch=%d state=%d written=%lld played=%lld fails=%d\n", s->ch,s->state,s->written,s->played_pos,failed);
    assert(s->state==ST_STARTED && s->played_pos>=n && !failed);
}
static void close_audio(Stream *s) {
    Ctx c={.x={(uintptr_t)s}};
    imp_AAudioStream_close(&c);
    assert(!c.x[0]);
}
int main(void) {
    Stream *a=open_audio(2,FMT_FLOAT,256);
    Stream *b=open_audio(1,FMT_I16,192);
    usleep(5300000); wait_frames(a,12000);wait_frames(b,12000);
    session=0; usleep(150000);
    int count=callback_count; usleep(50000);
    assert(count==callback_count);
    int64_t ac=a->written,bc=b->written;
    session=2;
    wait_frames(a,ac+9600);wait_frames(b,bc+9600);
    Ctx c={.x={(uintptr_t)a}};
    imp_AAudioStream_requestStop(&c);
    for(int i=0;i<50 && a->state!=ST_STOPPED;i++) usleep(10000);
    assert(a->state==ST_STOPPED);
    ac=a->written;
    c.x[0]=(uintptr_t)a;
    imp_AAudioStream_requestStart(&c);
    wait_frames(a,ac+9600);
    close_audio(a);close_audio(b);
    fprintf(stderr,"PASS %d callbacks. Both AudioQueues muted for testing.\n",callback_count);
    return 0;
}
