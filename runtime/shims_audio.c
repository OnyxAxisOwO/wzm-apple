/* shims_audio.c - the game's sound output: AAudio (callback streams) on Windows WASAPI.
 *
 * The game opens AAudio output streams with a data callback and never writes itself. Each stream gets a host thread
 * that owns a shared-mode, event-driven WASAPI client in exactly the stream's format (sample rate, channels, float or
 * 16-bit; Windows converts to the device's mix format) and calls the game's callback whenever the device wants more.
 * Input streams (microphone) report "unavailable". If the device goes away the game's error callback gets
 * AAUDIO_ERROR_DISCONNECTED, as on Android, and the game reopens its stream.
 * Settings: [audio] enabled (1), latency_ms (WASAPI buffer, 30), volume (0-100, 100).
 * Linux: the same with SDL2 audio (PipeWire / PulseAudio / ALSA through SDL). */
#include "rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#endif

#define A(i) (c->x[i])
#define P(i) ((void *)(uintptr_t)c->x[i])
#define RET(v) (c->x[0] = (uint64_t)(int64_t)(v))

#define AAUDIO_OK 0
#define AAUDIO_ERROR_DISCONNECTED (-899)
#define AAUDIO_ERROR_ILLEGAL_ARGUMENT (-898)
#define AAUDIO_ERROR_INVALID_STATE (-895)
#define AAUDIO_ERROR_UNAVAILABLE (-889)
#define AAUDIO_ERROR_TIMEOUT (-885)
enum { ST_UNINIT = 0, ST_OPEN = 2, ST_STARTING = 3, ST_STARTED = 4, ST_STOPPING = 9, ST_STOPPED = 10, ST_CLOSING = 11, ST_CLOSED = 12, ST_DISCONNECTED = 13 };
#define FMT_I16 1
#define FMT_FLOAT 2

extern const char *rt_setting(const char *sec, const char *key, const char *def);
Ctx *rt_new_thread_ctx(void);
void rt_release_thread_ctx(Ctx *c);

typedef struct {
    int32_t dir, rate, ch, fmt, perf, frames_per_cb, sharing;
    uint64_t data_cb, data_ud, err_cb, err_ud;
} Builder;

static int64_t mono_ns(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec; }

void imp_AAudio_createStreamBuilder(Ctx *c) {
    Builder *b = calloc(1, sizeof *b); b->perf = 10; /* AAUDIO_PERFORMANCE_MODE_NONE */
    st64(A(0), (uint64_t)(uintptr_t)b); RET(AAUDIO_OK);
}
void imp_AAudioStreamBuilder_delete(Ctx *c) { free(P(0)); RET(AAUDIO_OK); }
#define BSET(n, f) void imp_AAudioStreamBuilder_##n(Ctx *c) { if (P(0)) ((Builder *)P(0))->f = (int32_t)A(1); }
BSET(setDirection, dir) BSET(setSampleRate, rate) BSET(setChannelCount, ch) BSET(setFormat, fmt) BSET(setPerformanceMode, perf)
BSET(setFramesPerDataCallback, frames_per_cb) BSET(setSharingMode, sharing)
void imp_AAudioStreamBuilder_setDataCallback(Ctx *c) { Builder *b = P(0); if (b) { b->data_cb = A(1); b->data_ud = A(2); } }
void imp_AAudioStreamBuilder_setErrorCallback(Ctx *c) { Builder *b = P(0); if (b) { b->err_cb = A(1); b->err_ud = A(2); } }
#define BNOP(n) void imp_AAudioStreamBuilder_##n(Ctx *c) { (void)c; }
BNOP(setAllowedCapturePolicy) BNOP(setContentType) BNOP(setInputPreset) BNOP(setSessionId) BNOP(setUsage)

#ifdef _WIN32
DEFINE_GUID(WZ_CLSID_MMDeviceEnumerator, 0xBCDE0395, 0xE52F, 0x467C, 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E);
DEFINE_GUID(WZ_IID_IMMDeviceEnumerator, 0xA95664D2, 0x9614, 0x4F35, 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6);
DEFINE_GUID(WZ_IID_IAudioClient, 0x1CB9AD4C, 0xDBFA, 0x4c32, 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2);
DEFINE_GUID(WZ_IID_IAudioRenderClient, 0xF294ACFC, 0x3146, 0x4483, 0xA7, 0xBF, 0xAD, 0xDC, 0xA7, 0xC2, 0x60, 0xE2);
DEFINE_GUID(WZ_KSDATAFORMAT_SUBTYPE_PCM, 0x00000001, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);
DEFINE_GUID(WZ_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, 0x00000003, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);

#define SMAGIC 0x4d41455254534141ull
typedef struct {
    uint64_t magic;
    Builder b;
    int32_t rate, ch, fmt, frame_bytes, burst, buf_frames, buf_size;
    volatile LONG state, want;          /* want: 1 run, 0 stop, -1 quit */
    volatile LONG64 written, played_pos, played_ns, xruns;
    HANDLE thread, wake, ready; DWORD tid; HRESULT init_hr;
    volatile float volume;
} Stream;

static void call_error_cb(Ctx *c, Stream *s, int err) {
    if (!s->b.err_cb) return;
    c->x[0] = (uint64_t)(uintptr_t)s; c->x[1] = s->b.err_ud; c->x[2] = (uint64_t)(int64_t)err; c->x[30] = 0;
    rt_call(c, s->b.err_cb);
}

static DWORD WINAPI stream_thread(LPVOID arg) {
    Stream *s = arg;
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL; IAudioClient *ac = NULL; IAudioRenderClient *rc = NULL;
    HANDLE ev = CreateEventA(NULL, FALSE, FALSE, NULL);
    hr = CoCreateInstance(&WZ_CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &WZ_IID_IMMDeviceEnumerator, (void **)&en);
    if (SUCCEEDED(hr)) hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev);
    if (SUCCEEDED(hr)) hr = IMMDevice_Activate(dev, &WZ_IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac);
    WAVEFORMATEXTENSIBLE wf; memset(&wf, 0, sizeof wf);
    wf.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE; wf.Format.nChannels = (WORD)s->ch; wf.Format.nSamplesPerSec = (DWORD)s->rate;
    wf.Format.wBitsPerSample = s->fmt == FMT_FLOAT ? 32 : 16; wf.Format.nBlockAlign = (WORD)s->frame_bytes;
    wf.Format.nAvgBytesPerSec = (DWORD)(s->rate * s->frame_bytes); wf.Format.cbSize = sizeof wf - sizeof wf.Format;
    wf.Samples.wValidBitsPerSample = wf.Format.wBitsPerSample;
    static const DWORD masks[9] = { 0, 0x4, 0x3, 0x7, 0x33, 0x37, 0x3f, 0x13f, 0x63f };
    wf.dwChannelMask = s->ch >= 1 && s->ch <= 8 ? masks[s->ch] : 0;
    wf.SubFormat = s->fmt == FMT_FLOAT ? WZ_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : WZ_KSDATAFORMAT_SUBTYPE_PCM;
    int lat_ms = atoi(rt_setting("audio", "latency_ms", "30")); if (lat_ms < 5) lat_ms = 5; if (lat_ms > 500) lat_ms = 500;
    UINT32 dev_frames = 0;
    if (SUCCEEDED(hr)) hr = IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
            (REFERENCE_TIME)lat_ms * 10000, 0, (WAVEFORMATEX *)&wf, NULL);
    if (SUCCEEDED(hr)) hr = IAudioClient_SetEventHandle(ac, ev);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetBufferSize(ac, &dev_frames);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetService(ac, &WZ_IID_IAudioRenderClient, (void **)&rc);
    REFERENCE_TIME per = 0, mper = 0; if (SUCCEEDED(hr)) IAudioClient_GetDevicePeriod(ac, &per, &mper);
    s->init_hr = hr;
    if (SUCCEEDED(hr)) {
        s->buf_frames = (int32_t)dev_frames; s->buf_size = (int32_t)dev_frames;
        s->burst = per > 0 ? (int32_t)((per * s->rate + 5000000) / 10000000) : s->rate / 100;
        if (s->burst < 32) s->burst = 32; if (s->burst > s->buf_frames) s->burst = s->buf_frames;
    }
    SetEvent(s->ready);
    if (FAILED(hr)) {
        fprintf(stderr, "[audio] WASAPI output failed (hr %#lx): %d Hz, %d channels, %s\n", (unsigned long)hr, s->rate, s->ch, s->fmt == FMT_FLOAT ? "float" : "16-bit");
        if (rc) IAudioRenderClient_Release(rc); if (ac) IAudioClient_Release(ac); if (dev) IMMDevice_Release(dev); if (en) IMMDeviceEnumerator_Release(en);
        CloseHandle(ev); CoUninitialize(); return 1;
    }
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    Ctx *c = rt_new_thread_ctx();
    uint8_t *tmp = calloc((size_t)s->buf_frames + 4096, (size_t)s->frame_bytes);
    int running = 0, ncb = 0, disconnected = 0;
    for (;;) {
        LONG want = s->want;
        if (want < 0) break;
        if (want == 1 && !running) {
            /* prime the buffer with one burst of game audio, then start the device */
            if (SUCCEEDED(IAudioClient_Start(ac))) { running = 1; InterlockedExchange(&s->state, ST_STARTED); }
            else { disconnected = 1; break; }
        } else if (want == 0 && running) {
            IAudioClient_Stop(ac); IAudioClient_Reset(ac); running = 0; InterlockedExchange(&s->state, ST_STOPPED);
        }
        HANDLE hs[2] = { ev, s->wake };
        WaitForMultipleObjects(2, hs, FALSE, running ? 200 : INFINITE);
        if (!running || s->want != 1) continue;
        UINT32 pad = 0; hr = IAudioClient_GetCurrentPadding(ac, &pad);
        if (hr == AUDCLNT_E_DEVICE_INVALIDATED || FAILED(hr)) { disconnected = 1; break; }
        if (pad == 0 && ncb > 0) InterlockedIncrement64(&s->xruns);
        int32_t room = (int32_t)dev_frames - (int32_t)pad;
        /* timestamp: frames that reached the device ~ written - queued */
        InterlockedExchange64(&s->played_pos, s->written - pad); InterlockedExchange64(&s->played_ns, mono_ns());
        int32_t n = s->b.frames_per_cb > 0 ? s->b.frames_per_cb : s->burst;
        if (n > (int32_t)dev_frames) n = (int32_t)dev_frames;
        int stop_cb = 0;
        while (room >= n && !stop_cb) {
            int32_t r = 0;
            if (s->b.data_cb) {
                c->x[0] = (uint64_t)(uintptr_t)s; c->x[1] = s->b.data_ud; c->x[2] = (uint64_t)(uintptr_t)tmp; c->x[3] = (uint64_t)n; c->x[30] = 0;
                rt_call(c, s->b.data_cb); r = (int32_t)c->x[0];
                if (!ncb++) { fprintf(stderr, "[audio] first sound callback: %d frames\n", n); fflush(stderr); }
            } else memset(tmp, 0, (size_t)n * s->frame_bytes);
            float vol = s->volume;
            if (vol < 0.999f) {
                if (s->fmt == FMT_FLOAT) { float *f = (float *)tmp; for (int i = 0; i < n * s->ch; i++) f[i] *= vol; }
                else { int16_t *q = (int16_t *)tmp; for (int i = 0; i < n * s->ch; i++) q[i] = (int16_t)(q[i] * vol); }
            }
            BYTE *dst = NULL; hr = IAudioRenderClient_GetBuffer(rc, (UINT32)n, &dst);
            if (FAILED(hr)) { if (hr == AUDCLNT_E_DEVICE_INVALIDATED) disconnected = 1; break; }
            memcpy(dst, tmp, (size_t)n * s->frame_bytes);
            IAudioRenderClient_ReleaseBuffer(rc, (UINT32)n, 0);
            InterlockedExchangeAdd64(&s->written, n); room -= n;
            if (r == 1) stop_cb = 1;          /* AAUDIO_CALLBACK_RESULT_STOP */
        }
        if (disconnected) break;
        if (stop_cb) { IAudioClient_Stop(ac); running = 0; InterlockedExchange(&s->want, 0); InterlockedExchange(&s->state, ST_STOPPED); }
    }
    if (running) IAudioClient_Stop(ac);
    if (disconnected) {
        InterlockedExchange(&s->state, ST_DISCONNECTED);
        fprintf(stderr, "[audio] output device lost: telling the game (it reopens its stream)\n"); fflush(stderr);
        call_error_cb(c, s, AAUDIO_ERROR_DISCONNECTED);
    }
    free(tmp);
    rt_release_thread_ctx(c);
    IAudioRenderClient_Release(rc); IAudioClient_Release(ac); IMMDevice_Release(dev); IMMDeviceEnumerator_Release(en);
    CloseHandle(ev); CoUninitialize();
    return 0;
}

static Stream *S(Ctx *c) { Stream *s = P(0); return s && s->magic == SMAGIC ? s : NULL; }

void imp_AAudioStreamBuilder_openStream(Ctx *c) {
    Builder *b = P(0); if (A(1)) st64(A(1), 0);
    static int enabled = -1; if (enabled < 0) enabled = atoi(rt_setting("audio", "enabled", "1"));
    if (!b) { RET(AAUDIO_ERROR_ILLEGAL_ARGUMENT); return; }
    if (b->dir == 1 || !enabled) {   /* AAUDIO_DIRECTION_INPUT: no microphone offline */
        fprintf(stderr, "[audio] %s stream requested: unavailable\n", b->dir == 1 ? "input (microphone)" : "output (sound off in settings)");
        RET(AAUDIO_ERROR_UNAVAILABLE); return; }
    Stream *s = calloc(1, sizeof *s); s->magic = SMAGIC; s->b = *b;
    s->rate = b->rate > 0 ? b->rate : 48000; s->ch = b->ch > 0 ? b->ch : 2; s->fmt = b->fmt == FMT_I16 ? FMT_I16 : FMT_FLOAT;
    if (s->ch > 8) s->ch = 8;
    s->frame_bytes = s->ch * (s->fmt == FMT_FLOAT ? 4 : 2);
    { int v = atoi(rt_setting("audio", "volume", "100")); if (v < 0) v = 0; if (v > 100) v = 100; s->volume = v / 100.0f; }
    s->wake = CreateEventA(NULL, FALSE, FALSE, NULL); s->ready = CreateEventA(NULL, TRUE, FALSE, NULL);
    s->thread = CreateThread(NULL, 1 << 20, stream_thread, s, 0, &s->tid);
    if (!s->thread) { RET(AAUDIO_ERROR_UNAVAILABLE); free(s); return; }
    WaitForSingleObject(s->ready, 5000);
    if (FAILED(s->init_hr) || !s->buf_frames) {
        WaitForSingleObject(s->thread, 2000); CloseHandle(s->thread); CloseHandle(s->wake); CloseHandle(s->ready); s->magic = 0; free(s);
        RET(AAUDIO_ERROR_UNAVAILABLE); return; }
    s->state = ST_OPEN;
    fprintf(stderr, "[audio] output stream open: %d Hz, %d channels, %s, %d frames per callback, buffer %d frames (WASAPI shared)\n",
            s->rate, s->ch, s->fmt == FMT_FLOAT ? "float" : "16-bit", s->b.frames_per_cb > 0 ? s->b.frames_per_cb : s->burst, s->buf_frames);
    fflush(stderr);
    st64(A(1), (uint64_t)(uintptr_t)s); RET(AAUDIO_OK);
}
void imp_AAudioStream_requestStart(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    if (s->state == ST_DISCONNECTED) { RET(AAUDIO_ERROR_DISCONNECTED); return; }
    InterlockedExchange(&s->state, ST_STARTING); InterlockedExchange(&s->want, 1); SetEvent(s->wake);
    for (int i = 0; i < 200 && s->state == ST_STARTING; i++) Sleep(1);
    RET(AAUDIO_OK);
}
void imp_AAudioStream_requestStop(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    if (s->state == ST_STARTED || s->state == ST_STARTING) { InterlockedExchange(&s->state, ST_STOPPING); InterlockedExchange(&s->want, 0); SetEvent(s->wake); }
    if (GetCurrentThreadId() != s->tid) for (int i = 0; i < 200 && s->state == ST_STOPPING; i++) Sleep(1);
    RET(AAUDIO_OK);
}
void imp_AAudioStream_close(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    InterlockedExchange(&s->state, ST_CLOSING); InterlockedExchange(&s->want, -1); SetEvent(s->wake);
    if (GetCurrentThreadId() != s->tid) { WaitForSingleObject(s->thread, 3000); CloseHandle(s->thread); CloseHandle(s->wake); CloseHandle(s->ready); s->magic = 0; free(s); }
    /* closed from its own callback: the thread ends by itself; the small block stays allocated */
    RET(AAUDIO_OK);
}
void imp_AAudioStream_getState(Ctx *c) { Stream *s = S(c); RET(s ? s->state : ST_CLOSED); }
void imp_AAudioStream_getSampleRate(Ctx *c) { Stream *s = S(c); RET(s ? s->rate : 48000); }
void imp_AAudioStream_getChannelCount(Ctx *c) { Stream *s = S(c); RET(s ? s->ch : 2); }
void imp_AAudioStream_getFormat(Ctx *c) { Stream *s = S(c); RET(s ? s->fmt : FMT_FLOAT); }
void imp_AAudioStream_getFramesPerBurst(Ctx *c) { Stream *s = S(c); RET(s ? s->burst : 480); }
void imp_AAudioStream_getBufferSizeInFrames(Ctx *c) { Stream *s = S(c); RET(s ? s->buf_size : 0); }
void imp_AAudioStream_getBufferCapacityInFrames(Ctx *c) { Stream *s = S(c); RET(s ? s->buf_frames : 0); }
void imp_AAudioStream_setBufferSizeInFrames(Ctx *c) {   /* the WASAPI buffer is fixed at open: report what it is */
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t want = (int32_t)A(1); if (want > 0 && want <= s->buf_frames) s->buf_size = want; RET(s->buf_size);
}
void imp_AAudioStream_getFramesWritten(Ctx *c) { Stream *s = S(c); RET(s ? s->written : 0); }
void imp_AAudioStream_getXRunCount(Ctx *c) { Stream *s = S(c); RET(s ? (int32_t)s->xruns : 0); }
void imp_AAudioStream_getDeviceId(Ctx *c) { RET(S(c) ? 1 : 0); }
void imp_AAudioStream_getSessionId(Ctx *c) { (void)c; RET(-1); }
void imp_AAudioStream_getPerformanceMode(Ctx *c) { Stream *s = S(c); RET(s ? s->b.perf : 10); }
void imp_AAudioStream_getTimestamp(Ctx *c) {   /* (stream, clockid, int64 *framePosition, int64 *timeNanoseconds) */
    Stream *s = S(c); if (!s || s->state != ST_STARTED || !s->played_ns) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    if (A(2)) st64(A(2), (uint64_t)s->played_pos); if (A(3)) st64(A(3), (uint64_t)s->played_ns); RET(AAUDIO_OK);
}
void imp_AAudioStream_waitForStateChange(Ctx *c) {   /* (stream, inputState, *nextState, timeoutNanos) */
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t in = (int32_t)A(1); int64_t to = (int64_t)A(3), t0 = mono_ns();
    while (s->state == in && mono_ns() - t0 < to) Sleep(1);
    if (A(2)) st32(A(2), (uint32_t)s->state);
    RET(s->state == in ? AAUDIO_ERROR_TIMEOUT : AAUDIO_OK);
}
#elif defined(WZM_IOS)
#include <AudioToolbox/AudioQueue.h>
#include <pthread.h>
#include <pthread/qos.h>
#include <stdatomic.h>
#include <unistd.h>
extern unsigned rt_ios_audio_session(void); /* zero when paused or interrupted */
#define SMAGIC 0x4d41455254534141ull
#define AQ_MAX_BUFS 128
typedef struct {
    uint64_t magic;
    Builder b;
    int32_t rate, ch, fmt, frame_bytes, burst, buf_frames, nbufs;
    _Atomic int32_t buf_size, state;
    _Atomic int64_t written, played_pos, played_ns, xruns;
    pthread_t thread;
    int self_close;
    float volume;
    AudioQueueRef queue;
    AudioQueueBufferRef available[AQ_MAX_BUFS];
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int nfree;
} Stream;

/* Each buffer holds exactly one guest burst. The system callback just gives
 * the buffer back. Only the worker calls guest code and submits new samples. */
static void aq_callback(void *ud, AudioQueueRef queue, AudioQueueBufferRef buf) {
    (void)queue;
    Stream *s = ud;
    pthread_mutex_lock(&s->mu);
    if (s->nfree < s->nbufs) {
        s->available[s->nfree++] = buf;
        pthread_cond_signal(&s->cv);
    }
    pthread_mutex_unlock(&s->mu);
}
static void aq_close(Stream *s) {
    if (s->queue) AudioQueueDispose(s->queue, true); /* wait for callbacks */
    s->queue = NULL;
    s->nfree = 0;
    s->played_ns = 0;
}
static OSStatus aq_open(Stream *s) {
    AudioStreamBasicDescription fmt = {
        .mSampleRate = s->rate, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsPacked |
            (s->fmt == FMT_FLOAT ? kAudioFormatFlagIsFloat : kAudioFormatFlagIsSignedInteger),
        .mBytesPerPacket = s->frame_bytes, .mFramesPerPacket = 1,
        .mBytesPerFrame = s->frame_bytes, .mChannelsPerFrame = s->ch,
        .mBitsPerChannel = s->fmt == FMT_FLOAT ? 32 : 16
    };
    OSStatus st = AudioQueueNewOutput(&fmt, aq_callback, s, NULL, NULL, 0, &s->queue);
    if (st) return st;
    for (; s->nfree < s->nbufs; s->nfree++) {
        st = AudioQueueAllocateBuffer(s->queue, s->burst * s->frame_bytes, &s->available[s->nfree]);
        if (st) break;
    }
    return st;
}
static void stream_free(Stream *s) {
    pthread_cond_destroy(&s->cv);
    pthread_mutex_destroy(&s->mu);
    s->magic = 0;
    free(s);
}
static void *stream_thread(void *arg) {
    Stream *s = arg;
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    Ctx *c = rt_new_thread_ctx();
    if (!c) { s->state = ST_DISCONNECTED; return NULL; }
    unsigned session = 0;
    int ncb = 0, heard = 0, started = 0, failures = 0;
#ifdef WZM_RELEASE
    const int report_limit = 8;
#else
    const int report_limit = 36;
#endif
    int reports = 0, callbacks = 0, audible = 0;
    double energy = 0;
    float max_peak = 0;
    int64_t report_time = mono_ns();
    int64_t last_progress = 0;
    const int n = s->burst;
    for (;;) {
        int32_t state = s->state;
        if (state == ST_CLOSING) break;
        unsigned current = rt_ios_audio_session();
        if (state == ST_STOPPING || (state == ST_STARTING && started) || current != session) {
            aq_close(s);
            session = current;
            failures = started = 0;
            if (state == ST_STOPPING) atomic_compare_exchange_strong(&s->state, &state, ST_STOPPED);
        }
        if (!session || (state != ST_STARTING && state != ST_STARTED)) { usleep(10000); continue; }
        OSStatus st = noErr;
        const char *op = "open";
        if (!s->queue && (st = aq_open(s))) goto failed;

        pthread_mutex_lock(&s->mu);
        int queued = (s->nbufs - s->nfree) * n;
        int target = s->buf_size;
        if (queued + n > target) {
            /* Start only after prefill. Recheck target each time because the
             * guest can resize its buffer while we prepare the first bursts. */
            if (!started) {
                pthread_mutex_unlock(&s->mu);
                op = "prime";
                st = AudioQueuePrime(s->queue, 0, NULL);
                if (st) goto failed;
                op = "start";
                st = AudioQueueStart(s->queue, NULL);
                if (st) goto failed;
                started = 1;
                last_progress = mono_ns();
                atomic_compare_exchange_strong(&s->state, &state, ST_STARTED);
                fprintf(stderr, "[audio] AudioQueue started: %d channels, %d frames prefilled\n", s->ch, queued);
                continue;
            }
            /* Sleep until an actual AudioQueue completion. Bound the wait so
             * a suspended device cannot block stop, close or a route change. */
            const struct timespec wait = { 0, 20000000 };
            pthread_cond_timedwait_relative_np(&s->cv, &s->mu, &wait);
            pthread_mutex_unlock(&s->mu);
            if (mono_ns() - last_progress > 1000000000LL) {
                op = "no output callbacks"; st = kAudioQueueErr_QueueInvalidated;
                goto failed;
            }
            continue;
        }
        AudioQueueBufferRef buf = s->available[--s->nfree];
        pthread_mutex_unlock(&s->mu);
        if (started) {
            if (!s->played_ns) fprintf(stderr, "[audio] AudioQueue returned first buffer: %d channels\n", s->ch);
            if (queued == 0) s->xruns++;
            s->played_pos = s->written - queued;
            s->played_ns = last_progress = mono_ns();
            failures = 0;
        }
        void *pcm = buf->mAudioData;
        buf->mAudioDataByteSize = n * s->frame_bytes;
        if (s->b.data_cb) {
            c->x[0] = (uintptr_t)s; c->x[1] = s->b.data_ud; c->x[2] = (uintptr_t)pcm;
            c->x[3] = n; c->x[30] = 0;
            rt_call(c, s->b.data_cb);
            if ((int32_t)c->x[0] == 1) { /* AAUDIO_CALLBACK_RESULT_STOP */
                atomic_compare_exchange_strong(&s->state, &state, ST_STOPPING);
                continue;
            }
        } else memset(pcm, 0, buf->mAudioDataByteSize);

        if (s->volume < 1.f || reports < report_limit) {
            float peak = 0.f;
            for (int i = 0; i < n * s->ch; i++) {
                float sample;
                if (s->fmt == FMT_FLOAT) sample = ((float *)pcm)[i] *= s->volume;
                else {
                    int16_t *q = pcm;
                    q[i] = (int16_t)(q[i] * s->volume);
                    sample = q[i] / 32768.f;
                }
                if (fabsf(sample) > peak) peak = fabsf(sample);
                energy += (double)sample * sample;
            }
            if (peak > max_peak) max_peak = peak;
            if (peak > 0.001f) audible++;
            callbacks++;
            if (!heard && peak > 0.0001f) {
                fprintf(stderr, "[audio] first non-silent PCM: %d channels, peak %.5f\n", s->ch, peak);
                heard = 1;
            } else if (!heard && ncb == 15 * s->rate / n) {
                fprintf(stderr, "[audio] %d channels still silent after 15 seconds of PCM (volume %.2f)\n", s->ch, s->volume);
            }
        }
        if (!heard) ncb++;
        op = "enqueue";
        st = AudioQueueEnqueueBuffer(s->queue, buf, 0, NULL);
        if (st) goto failed;
        s->written += n;
        if (reports < report_limit && started && mono_ns() - report_time >= 5000000000LL) {
            AudioTimeStamp clock = {0};
            UInt32 running = 0, bytes = sizeof running;
            AudioQueueParameterValue volume = -1;
            AudioQueueGetProperty(s->queue, kAudioQueueProperty_IsRunning, &running, &bytes);
            AudioQueueGetParameter(s->queue, kAudioQueueParam_Volume, &volume);
            OSStatus status = AudioQueueGetCurrentTime(s->queue, NULL, &clock, NULL);
            double frames = !status && (clock.mFlags & kAudioTimeStampSampleTimeValid) ? clock.mSampleTime : -1;
            fprintf(stderr, "[audio] %dch %.2fs callbacks=%d audible=%d peak=%.6f rms=%.6f xruns=%lld played=%.0f returned=%lld state=%d running=%u gain=%.2f buffered=%d\n",
                    s->ch, (mono_ns() - report_time) / 1e9, callbacks, audible, max_peak,
                    sqrt(energy / ((double)callbacks * n * s->ch)), (long long)s->xruns, frames,
                    (long long)s->played_pos, s->state, (unsigned)running, volume, s->buf_size);
            reports++; report_time = mono_ns();
            callbacks = audible = 0; energy = 0; max_peak = 0;
        }
        continue;

failed:
        fprintf(stderr, "[audio] AudioQueue %s failed: %d\n", op, (int)st);
        aq_close(s);
        started = 0;
        if (s->state != state || session != rt_ios_audio_session()) continue;
        if (++failures <= 3) { usleep(100000); continue; }
        if (!atomic_compare_exchange_strong(&s->state, &state, ST_DISCONNECTED)) continue;
        if (s->b.err_cb) {
            c->x[0] = (uintptr_t)s; c->x[1] = s->b.err_ud;
            c->x[2] = (uint64_t)(int64_t)AAUDIO_ERROR_DISCONNECTED; c->x[30] = 0;
            rt_call(c, s->b.err_cb);
        }
        break;
    }
    aq_close(s);
    rt_release_thread_ctx(c);
    if (s->self_close) stream_free(s);
    return NULL;
}
static Stream *S(Ctx *c) { Stream *s = P(0); return s && s->magic == SMAGIC ? s : NULL; }
void imp_AAudioStreamBuilder_openStream(Ctx *c) {
    Builder *b = P(0); if (A(1)) st64(A(1), 0);
    if (!b || !A(1) || b->rate > 384000 || b->frames_per_cb > 65536) {
        RET(AAUDIO_ERROR_ILLEGAL_ARGUMENT); return;
    }
    if (b->dir == 1 || !atoi(rt_setting("audio", "enabled", "1"))) {
        fprintf(stderr, "[audio] %s stream requested: unavailable\n", b->dir == 1 ? "input (microphone)" : "output (sound off in settings)");
        RET(AAUDIO_ERROR_UNAVAILABLE); return;
    }
    Stream *s = calloc(1, sizeof *s);
    if (!s) { RET(AAUDIO_ERROR_UNAVAILABLE); return; }
    s->magic = SMAGIC; s->b = *b;
    s->rate = b->rate > 0 ? b->rate : 48000; s->ch = b->ch > 0 ? b->ch : 2; s->fmt = b->fmt == FMT_I16 ? FMT_I16 : FMT_FLOAT;
    if (s->ch > 8) s->ch = 8;
    s->frame_bytes = s->ch * (s->fmt == FMT_FLOAT ? 4 : 2);
    { int v = atoi(rt_setting("audio", "volume", "100")); if (v < 0) v = 0; if (v > 100) v = 100; s->volume = v / 100.0f; }
    int lat_ms = atoi(rt_setting("audio", "latency_ms", "40")); if (lat_ms < 10) lat_ms = 10; if (lat_ms > 500) lat_ms = 500;
    s->burst = b->frames_per_cb > 0 ? b->frames_per_cb : 256;
    s->nbufs = (s->rate * lat_ms / 1000 + s->burst - 1) / s->burst;
    if (s->nbufs < 2) s->nbufs = 2;
    if (s->nbufs > AQ_MAX_BUFS) s->nbufs = AQ_MAX_BUFS;
    s->buf_size = s->buf_frames = s->nbufs * s->burst;
    s->state = ST_OPEN;
    pthread_mutex_init(&s->mu, NULL);
    pthread_cond_init(&s->cv, NULL);
    pthread_attr_t at; pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 2 << 20);
    int e = pthread_create(&s->thread, &at, stream_thread, s); pthread_attr_destroy(&at);
    if (e) { stream_free(s); RET(AAUDIO_ERROR_UNAVAILABLE); return; }
    fprintf(stderr, "[audio] output stream open: %d Hz, %d channels, %s, %d frames per callback, %d frame capacity, volume %.2f (iOS AudioQueue)\n",
            s->rate, s->ch, s->fmt == FMT_FLOAT ? "float" : "16-bit", s->burst, s->buf_frames, s->volume);
    st64(A(1), (uint64_t)(uintptr_t)s); RET(AAUDIO_OK);
}
void imp_AAudioStream_requestStart(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t state = s->state;
    if (state == ST_DISCONNECTED) { RET(AAUDIO_ERROR_DISCONNECTED); return; }
    if (state == ST_OPEN || state == ST_STOPPED || state == ST_STOPPING) s->state = ST_STARTING;
    RET(AAUDIO_OK);
}
void imp_AAudioStream_requestStop(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t state = s->state;
    if (state == ST_STARTED || state == ST_STARTING) s->state = ST_STOPPING;
    RET(AAUDIO_OK);
}
void imp_AAudioStream_close(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    s->state = ST_CLOSING;
    if (pthread_equal(s->thread, pthread_self())) {
        s->self_close = 1;
        pthread_detach(s->thread);
    } else {
        pthread_join(s->thread, NULL);
        stream_free(s);
    }
    RET(AAUDIO_OK);
}
void imp_AAudioStream_getState(Ctx *c) { Stream *s = S(c); RET(s ? s->state : ST_CLOSED); }
void imp_AAudioStream_getSampleRate(Ctx *c) { Stream *s = S(c); RET(s ? s->rate : 48000); }
void imp_AAudioStream_getChannelCount(Ctx *c) { Stream *s = S(c); RET(s ? s->ch : 2); }
void imp_AAudioStream_getFormat(Ctx *c) { Stream *s = S(c); RET(s ? s->fmt : FMT_FLOAT); }
void imp_AAudioStream_getFramesPerBurst(Ctx *c) { Stream *s = S(c); RET(s ? s->burst : 480); }
void imp_AAudioStream_getBufferSizeInFrames(Ctx *c) { Stream *s = S(c); RET(s ? s->buf_size : 0); }
void imp_AAudioStream_getBufferCapacityInFrames(Ctx *c) { Stream *s = S(c); RET(s ? s->buf_frames : 0); }
void imp_AAudioStream_setBufferSizeInFrames(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t want = (int32_t)A(1);
    /* The guest immediately asks for 2 x 256 frames. That's only 10.7 ms at
     * 48 kHz, shorter than one common iOS audio render quantum. Keep enough
     * prefilled PCM for several hardware callbacks during game-thread stalls. */
    int32_t minimum = s->rate * 40 / 1000;
    if (minimum > s->buf_frames) minimum = s->buf_frames;
    if (want > 0 && want < minimum) want = minimum;
    if (want >= 2 * s->burst && want <= s->buf_frames)
        s->buf_size = ((want + s->burst - 1) / s->burst) * s->burst;
    RET(s->buf_size);
}
void imp_AAudioStream_getFramesWritten(Ctx *c) { Stream *s = S(c); RET(s ? s->written : 0); }
void imp_AAudioStream_getXRunCount(Ctx *c) { Stream *s = S(c); RET(s ? (int32_t)s->xruns : 0); }
void imp_AAudioStream_getDeviceId(Ctx *c) { RET(S(c) ? 1 : 0); }
void imp_AAudioStream_getSessionId(Ctx *c) { (void)c; RET(-1); }
void imp_AAudioStream_getPerformanceMode(Ctx *c) { Stream *s = S(c); RET(s ? s->b.perf : 10); }
void imp_AAudioStream_getTimestamp(Ctx *c) {
    Stream *s = S(c); if (!s || s->state != ST_STARTED || !s->played_ns) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    if (A(2)) st64(A(2), (uint64_t)s->played_pos); if (A(3)) st64(A(3), (uint64_t)s->played_ns); RET(AAUDIO_OK);
}
void imp_AAudioStream_waitForStateChange(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t in = (int32_t)A(1); int64_t to = (int64_t)A(3), t0 = mono_ns();
    while (s->state == in && mono_ns() - t0 < to) usleep(1000);
    if (A(2)) st32(A(2), (uint32_t)s->state);
    RET(s->state == in ? AAUDIO_ERROR_TIMEOUT : AAUDIO_OK);
}
#else   /* Linux: SDL2 audio. Same design as WASAPI above: one host thread per stream owns an SDL output device in the
         * stream's format (SDL converts to the device), keeps about latency_ms of sound queued and calls the game's data
         * callback for more. A lost device reports AAUDIO_ERROR_DISCONNECTED and the game reopens its stream. */
#include <pthread.h>
#include <unistd.h>
#include <SDL.h>
#define SMAGIC 0x4d41455254534141ull
typedef struct {
    uint64_t magic;
    Builder b;
    int32_t rate, ch, fmt, frame_bytes, burst, buf_frames, buf_size;
    volatile int32_t state, want;          /* want: 1 run, 0 stop, -1 quit */
    volatile int64_t written, played_pos, played_ns, xruns;
    pthread_t thread, self; volatile int ready, ok, have_self;
    SDL_AudioDeviceID dev;
    volatile float volume;
} Stream;
static int sdl_audio_up(void) {
    static int st; static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&mx);
    if (!st) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) { st = 1; fprintf(stderr, "[audio] SDL audio driver: %s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?"); }
        else { st = -1; fprintf(stderr, "[audio] SDL audio unavailable: %s\n", SDL_GetError()); }
    }
    pthread_mutex_unlock(&mx);
    return st > 0;
}
static void call_error_cb(Ctx *c, Stream *s, int err) {
    if (!s->b.err_cb) return;
    c->x[0] = (uint64_t)(uintptr_t)s; c->x[1] = s->b.err_ud; c->x[2] = (uint64_t)(int64_t)err; c->x[30] = 0;
    rt_call(c, s->b.err_cb);
}
static void *stream_thread(void *arg) {
    Stream *s = arg;
    s->self = pthread_self(); s->have_self = 1;
    int lat_ms = atoi(rt_setting("audio", "latency_ms", "30")); if (lat_ms < 5) lat_ms = 5; if (lat_ms > 500) lat_ms = 500;
    SDL_AudioSpec want, have; memset(&want, 0, sizeof want); memset(&have, 0, sizeof have);
    want.freq = s->rate; want.format = s->fmt == FMT_FLOAT ? AUDIO_F32SYS : AUDIO_S16SYS; want.channels = (Uint8)s->ch;
    want.samples = 512; want.callback = NULL;   /* queue mode: this thread feeds it */
    s->dev = sdl_audio_up() ? SDL_OpenAudioDevice(NULL, 0, &want, &have, 0) : 0;
    if (s->dev) {
        s->burst = s->b.frames_per_cb > 0 ? s->b.frames_per_cb : s->rate / 100;
        if (s->burst < 32) s->burst = 32;
        s->buf_frames = s->rate * lat_ms / 1000; if (s->buf_frames < 2 * s->burst) s->buf_frames = 2 * s->burst;
        s->buf_size = s->buf_frames; s->ok = 1;
    } else fprintf(stderr, "[audio] SDL output failed (%s): %d Hz, %d channels, %s\n", SDL_GetError(), s->rate, s->ch, s->fmt == FMT_FLOAT ? "float" : "16-bit");
    __atomic_store_n(&s->ready, 1, __ATOMIC_SEQ_CST);
    if (!s->dev) return NULL;
    Ctx *c = rt_new_thread_ctx();
    uint8_t *tmp = calloc((size_t)s->burst + 4096, (size_t)s->frame_bytes);
    int running = 0, ncb = 0, disconnected = 0;
    for (;;) {
        int32_t w = s->want;
        if (w < 0) break;
        if (w == 1 && !running) { SDL_PauseAudioDevice(s->dev, 0); running = 1; s->state = ST_STARTED; }
        else if (w == 0 && running) { SDL_PauseAudioDevice(s->dev, 1); SDL_ClearQueuedAudio(s->dev); running = 0; s->state = ST_STOPPED; }
        if (!running) { usleep(2000); continue; }
        if (SDL_GetAudioDeviceStatus(s->dev) == SDL_AUDIO_STOPPED) { disconnected = 1; break; }
        int32_t queued = (int32_t)(SDL_GetQueuedAudioSize(s->dev) / (Uint32)s->frame_bytes);
        if (queued == 0 && ncb > 0) s->xruns++;
        s->played_pos = s->written - queued; s->played_ns = mono_ns();
        int32_t n = s->burst; int stop_cb = 0;
        while (queued + n <= s->buf_size + n / 2 && !stop_cb && s->want == 1) {
            int32_t r = 0;
            if (s->b.data_cb) {
                c->x[0] = (uint64_t)(uintptr_t)s; c->x[1] = s->b.data_ud; c->x[2] = (uint64_t)(uintptr_t)tmp; c->x[3] = (uint64_t)n; c->x[30] = 0;
                rt_call(c, s->b.data_cb); r = (int32_t)c->x[0];
                if (!ncb++) { fprintf(stderr, "[audio] first sound callback: %d frames\n", n); fflush(stderr); }
            } else memset(tmp, 0, (size_t)n * s->frame_bytes);
            float vol = s->volume;
            if (vol < 0.999f) {
                if (s->fmt == FMT_FLOAT) { float *f = (float *)tmp; for (int i = 0; i < n * s->ch; i++) f[i] *= vol; }
                else { int16_t *q = (int16_t *)tmp; for (int i = 0; i < n * s->ch; i++) q[i] = (int16_t)(q[i] * vol); }
            }
            if (SDL_QueueAudio(s->dev, tmp, (Uint32)(n * s->frame_bytes)) != 0) { disconnected = 1; break; }
            s->written += n; queued += n;
            if (r == 1) stop_cb = 1;          /* AAUDIO_CALLBACK_RESULT_STOP */
        }
        if (disconnected) break;
        if (stop_cb) { SDL_PauseAudioDevice(s->dev, 1); running = 0; s->want = 0; s->state = ST_STOPPED; continue; }
        usleep(1000);
    }
    if (running) SDL_PauseAudioDevice(s->dev, 1);
    if (disconnected) {
        s->state = ST_DISCONNECTED;
        fprintf(stderr, "[audio] output device lost: telling the game (it reopens its stream)\n"); fflush(stderr);
        call_error_cb(c, s, AAUDIO_ERROR_DISCONNECTED);
    }
    SDL_CloseAudioDevice(s->dev); s->dev = 0;
    free(tmp);
    rt_release_thread_ctx(c);
    return NULL;
}
static int on_own_thread(Stream *s) { return s->have_self && pthread_equal(s->self, pthread_self()); }
static Stream *S(Ctx *c) { Stream *s = P(0); return s && s->magic == SMAGIC ? s : NULL; }
void imp_AAudioStreamBuilder_openStream(Ctx *c) {
    Builder *b = P(0); if (A(1)) st64(A(1), 0);
    static int enabled = -1; if (enabled < 0) enabled = atoi(rt_setting("audio", "enabled", "1"));
    if (!b) { RET(AAUDIO_ERROR_ILLEGAL_ARGUMENT); return; }
    if (b->dir == 1 || !enabled) {   /* AAUDIO_DIRECTION_INPUT: no microphone offline */
        fprintf(stderr, "[audio] %s stream requested: unavailable\n", b->dir == 1 ? "input (microphone)" : "output (sound off in settings)");
        RET(AAUDIO_ERROR_UNAVAILABLE); return; }
    Stream *s = calloc(1, sizeof *s); s->magic = SMAGIC; s->b = *b;
    s->rate = b->rate > 0 ? b->rate : 48000; s->ch = b->ch > 0 ? b->ch : 2; s->fmt = b->fmt == FMT_I16 ? FMT_I16 : FMT_FLOAT;
    if (s->ch > 8) s->ch = 8;
    s->frame_bytes = s->ch * (s->fmt == FMT_FLOAT ? 4 : 2);
    { int v = atoi(rt_setting("audio", "volume", "100")); if (v < 0) v = 0; if (v > 100) v = 100; s->volume = v / 100.0f; }
    pthread_attr_t at; pthread_attr_init(&at);
#ifdef __APPLE__
    pthread_attr_setstacksize(&at, 8 << 20);
#else
    pthread_attr_setstacksize(&at, 1 << 20);
#endif
    int e = pthread_create(&s->thread, &at, stream_thread, s); pthread_attr_destroy(&at);
    if (e) { s->magic = 0; free(s); RET(AAUDIO_ERROR_UNAVAILABLE); return; }
    for (int i = 0; i < 5000 && !__atomic_load_n(&s->ready, __ATOMIC_SEQ_CST); i++) usleep(1000);
    if (!s->ok) { pthread_join(s->thread, NULL); s->magic = 0; free(s); RET(AAUDIO_ERROR_UNAVAILABLE); return; }
    s->state = ST_OPEN;
    fprintf(stderr, "[audio] output stream open: %d Hz, %d channels, %s, %d frames per callback, %d frames queued (SDL)\n",
            s->rate, s->ch, s->fmt == FMT_FLOAT ? "float" : "16-bit", s->burst, s->buf_frames);
    fflush(stderr);
    st64(A(1), (uint64_t)(uintptr_t)s); RET(AAUDIO_OK);
}
void imp_AAudioStream_requestStart(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    if (s->state == ST_DISCONNECTED) { RET(AAUDIO_ERROR_DISCONNECTED); return; }
    s->state = ST_STARTING; s->want = 1;
    if (!on_own_thread(s)) for (int i = 0; i < 200 && s->state == ST_STARTING; i++) usleep(1000);
    RET(AAUDIO_OK);
}
void imp_AAudioStream_requestStop(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    if (s->state == ST_STARTED || s->state == ST_STARTING) { s->state = ST_STOPPING; s->want = 0; }
    if (!on_own_thread(s)) for (int i = 0; i < 200 && s->state == ST_STOPPING; i++) usleep(1000);
    RET(AAUDIO_OK);
}
void imp_AAudioStream_close(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    s->state = ST_CLOSING; s->want = -1;
    if (!on_own_thread(s)) { pthread_join(s->thread, NULL); s->magic = 0; free(s); }
    else pthread_detach(s->thread);   /* closed from its own callback: the thread ends by itself */
    RET(AAUDIO_OK);
}
void imp_AAudioStream_getState(Ctx *c) { Stream *s = S(c); RET(s ? s->state : ST_CLOSED); }
void imp_AAudioStream_getSampleRate(Ctx *c) { Stream *s = S(c); RET(s ? s->rate : 48000); }
void imp_AAudioStream_getChannelCount(Ctx *c) { Stream *s = S(c); RET(s ? s->ch : 2); }
void imp_AAudioStream_getFormat(Ctx *c) { Stream *s = S(c); RET(s ? s->fmt : FMT_FLOAT); }
void imp_AAudioStream_getFramesPerBurst(Ctx *c) { Stream *s = S(c); RET(s ? s->burst : 480); }
void imp_AAudioStream_getBufferSizeInFrames(Ctx *c) { Stream *s = S(c); RET(s ? s->buf_size : 0); }
void imp_AAudioStream_getBufferCapacityInFrames(Ctx *c) { Stream *s = S(c); RET(s ? s->buf_frames : 0); }
void imp_AAudioStream_setBufferSizeInFrames(Ctx *c) {
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t want = (int32_t)A(1); if (want >= 2 * s->burst && want <= s->buf_frames) s->buf_size = want; RET(s->buf_size);
}
void imp_AAudioStream_getFramesWritten(Ctx *c) { Stream *s = S(c); RET(s ? s->written : 0); }
void imp_AAudioStream_getXRunCount(Ctx *c) { Stream *s = S(c); RET(s ? (int32_t)s->xruns : 0); }
void imp_AAudioStream_getDeviceId(Ctx *c) { RET(S(c) ? 1 : 0); }
void imp_AAudioStream_getSessionId(Ctx *c) { (void)c; RET(-1); }
void imp_AAudioStream_getPerformanceMode(Ctx *c) { Stream *s = S(c); RET(s ? s->b.perf : 10); }
void imp_AAudioStream_getTimestamp(Ctx *c) {   /* (stream, clockid, int64 *framePosition, int64 *timeNanoseconds) */
    Stream *s = S(c); if (!s || s->state != ST_STARTED || !s->played_ns) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    if (A(2)) st64(A(2), (uint64_t)s->played_pos); if (A(3)) st64(A(3), (uint64_t)s->played_ns); RET(AAUDIO_OK);
}
void imp_AAudioStream_waitForStateChange(Ctx *c) {   /* (stream, inputState, *nextState, timeoutNanos) */
    Stream *s = S(c); if (!s) { RET(AAUDIO_ERROR_INVALID_STATE); return; }
    int32_t in = (int32_t)A(1); int64_t to = (int64_t)A(3), t0 = mono_ns();
    while (s->state == in && mono_ns() - t0 < to) usleep(1000);
    if (A(2)) st32(A(2), (uint32_t)s->state);
    RET(s->state == in ? AAUDIO_ERROR_TIMEOUT : AAUDIO_OK);
}
#endif
