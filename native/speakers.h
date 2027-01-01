#pragma once
// Only the audio worker touches a device. Each host queues short blocks,
// retains at most three of them and releases the output after the last tail.
// No microphone or system volume changes are involved.
enum { BLOCK_FRAMES = 192, BLOCK_BYTES = 4 * BLOCK_FRAMES, BUFFERS = 3 };

#if defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#include <dispatch/dispatch.h>
typedef struct {
    AudioQueueRef device;
    AudioQueueBufferRef buffers[BUFFERS];
    dispatch_semaphore_t available, stopped;
    int at, primed;
    bool started;
} Speakers;

static void returned(void *user, AudioQueueRef device, AudioQueueBufferRef buffer) {
    (void)device; (void)buffer;
    dispatch_semaphore_signal(((Speakers *)user)->available);
}

static void running_changed(void *user, AudioQueueRef device, AudioQueuePropertyID property) {
    UInt32 running = 1, bytes = sizeof running;
    if (!AudioQueueGetProperty(device, property, &running, &bytes) && !running)
        dispatch_semaphore_signal(((Speakers *)user)->stopped);
}

static bool speakers_open(Speakers *out) {
    AudioStreamBasicDescription fmt = {
        .mSampleRate = BM_SOUND_RATE, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked,
        .mBytesPerPacket = 4, .mFramesPerPacket = 1, .mBytesPerFrame = 4,
        .mChannelsPerFrame = 2, .mBitsPerChannel = 16
    };
    out->available = dispatch_semaphore_create(BUFFERS);
    out->stopped = dispatch_semaphore_create(0);
    if (!out->available || !out->stopped || AudioQueueNewOutput(&fmt, returned, out, NULL, NULL, 0, &out->device)) return false;
    if (AudioQueueSetParameter(out->device,kAudioQueueParam_Volume,1.0f)) return false;
    if (AudioQueueAddPropertyListener(out->device, kAudioQueueProperty_IsRunning, running_changed, out)) return false;
    for (int i=0; i<BUFFERS; ++i)
        if (AudioQueueAllocateBuffer(out->device, BLOCK_BYTES, &out->buffers[i])) return false;
    return true;
}

static bool speakers_write(Speakers *out, const int16_t *samples, unsigned n) {
    // Three queued blocks cover 24 ms. A stalled device must not hold
    // the mixer (and every later tap) for a full second.
    if (dispatch_semaphore_wait(out->available, dispatch_time(DISPATCH_TIME_NOW, 150 * NSEC_PER_MSEC))) return false;
    if (out->started && !dispatch_semaphore_wait(out->stopped, DISPATCH_TIME_NOW)) return false;
    AudioQueueBufferRef buf = out->buffers[out->at];
    out->at = (out->at + 1) % BUFFERS;
    memcpy(buf->mAudioData, samples, n*4);
    buf->mAudioDataByteSize = n*4;
    if (AudioQueueEnqueueBuffer(out->device, buf, 0, NULL)) return false;
    // Start with a full queue so a cold device cannot exhaust a single
    // eight-millisecond buffer before the remaining buffers arrive.
    if (!out->started && ++out->primed == BUFFERS) {
        if (AudioQueueStart(out->device, NULL)) return false;
        out->started = true;
    }
    return true;
}

static void speakers_close(Speakers *out, bool drain) {
    if (out->device) {
        if (drain && out->started && !AudioQueueStop(out->device, false))
            dispatch_semaphore_wait(out->stopped, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC));
        // Dispose synchronously before releasing the callback's context.
        AudioQueueDispose(out->device, true);
    }
    if (out->available) dispatch_release(out->available);
    if (out->stopped) dispatch_release(out->stopped);
}
#elif defined(_WIN32)
#include <mmsystem.h>
typedef struct {
    HWAVEOUT device;
    HANDLE event;
    unsigned at;
    WAVEHDR buffers[BUFFERS];
    int16_t block[BUFFERS][BLOCK_FRAMES * 2];
} Speakers;

static bool speakers_open(Speakers *out) {
    WAVEFORMATEX fmt = {WAVE_FORMAT_PCM, 2, BM_SOUND_RATE, BM_SOUND_RATE*4, 4, 16, 0};
    out->event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!out->event || waveOutOpen(&out->device, WAVE_MAPPER, &fmt,
                                   (DWORD_PTR)out->event, 0, CALLBACK_EVENT)) return false;
    for (int i=0; i<BUFFERS; ++i) {
        WAVEHDR *buf = &out->buffers[i];
        buf->lpData = (LPSTR)out->block[i];
        buf->dwBufferLength = BLOCK_BYTES;
        if (waveOutPrepareHeader(out->device, buf, sizeof(*buf))) return false;
    }
    return true;
}

static bool audio_ready(Speakers *out, WAVEHDR *buf) {
    while (buf->dwFlags & WHDR_INQUEUE)
        if (WaitForSingleObject(out->event, 250) != WAIT_OBJECT_0) return false;
    return true;
}

static bool speakers_write(Speakers *out, const int16_t *samples, unsigned n) {
    WAVEHDR *buf = &out->buffers[out->at];
    out->at = (out->at+1) % BUFFERS;
    if (!audio_ready(out, buf)) return false;
    memcpy(buf->lpData, samples, n * 4);
    buf->dwBufferLength = n*4;
    return !waveOutWrite(out->device, buf, sizeof(*buf));
}

static void speakers_close(Speakers *out, bool drain) {
    if (out->device) {
        if (drain) for (int i=0; i<BUFFERS; ++i) if (!audio_ready(out, &out->buffers[i])) break;
        waveOutReset(out->device);
        for (int i=0; i<BUFFERS; ++i)
            if (out->buffers[i].dwFlags & WHDR_PREPARED)
                waveOutUnprepareHeader(out->device, &out->buffers[i], sizeof(WAVEHDR));
        waveOutClose(out->device);
    }
    if (out->event) CloseHandle(out->event);
}
#else
#include <dlfcn.h>
#include <unistd.h>
// Resolve the desktop's PulseAudio/PipeWire or ALSA client at first use.
// Minimal systems without either library can still run the whole client.
typedef struct {
    void *lib, *device;
    bool pulse;
    union {
        struct {
            int (*write)(void *, const void *, size_t, int *);
            int (*drain)(void *, int *);
            int (*flush)(void *, int *);
            void (*release)(void *);
        } pa;
        struct {
            long (*write)(void *, const void *, unsigned long);
            int (*recover)(void *, int, int);
            int (*drain)(void *);
            int (*drop)(void *);
            int (*close)(void *);
        } alsa;
    };
} Speakers;

static bool pulse_open(Speakers *out) {
    struct Format { int format; uint32_t rate; uint8_t channels; };
    struct Attributes { uint32_t maxlength, tlength, prebuf, minreq, fragsize; };
    const struct Format fmt = {3, BM_SOUND_RATE, 2}; // PA_SAMPLE_S16LE
    const struct Attributes limits = {BLOCK_BYTES*4, BLOCK_BYTES*3, BLOCK_BYTES, BLOCK_BYTES, UINT32_MAX};
    void *(*create)(const char *,const char *,int,const char *,const char *,const struct Format *,
                    const void *,const struct Attributes *,int *) = dlsym(out->lib, "pa_simple_new");
    out->pa.write = dlsym(out->lib, "pa_simple_write");
    out->pa.drain = dlsym(out->lib, "pa_simple_drain");
    out->pa.flush = dlsym(out->lib, "pa_simple_flush");
    out->pa.release = dlsym(out->lib, "pa_simple_free");
    if (!create || !out->pa.write || !out->pa.drain || !out->pa.flush || !out->pa.release) return false;
    out->pulse = true;
    out->device = create(NULL, "Boltmail", 1, NULL, "Interactions", &fmt, NULL, &limits, NULL);
    return out->device != NULL;
}

static bool speakers_open(Speakers *out) {
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    char path[4096];
    int n = runtime ? snprintf(path,sizeof path,"%s/pulse/native",runtime) : -1;
    if (getenv("PULSE_SERVER") || (n > 0 && n < (int)sizeof path && !access(path,F_OK))) {
        out->lib = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
        if (out->lib && pulse_open(out)) return true;
        if (out->lib) dlclose(out->lib);
        *out = (Speakers){0};
    }
    if (access("/dev/snd", F_OK) && !getenv("ALSA_CONFIG_PATH")) return false;
    out->lib = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!out->lib) return false;
    int (*open_pcm)(void **, const char *, int, int) = dlsym(out->lib,"snd_pcm_open");
    int (*params)(void *, int, int, unsigned, unsigned, int, unsigned) = dlsym(out->lib,"snd_pcm_set_params");
    out->alsa.write = dlsym(out->lib, "snd_pcm_writei");
    out->alsa.recover = dlsym(out->lib, "snd_pcm_recover");
    out->alsa.drain = dlsym(out->lib, "snd_pcm_drain");
    out->alsa.drop = dlsym(out->lib, "snd_pcm_drop");
    out->alsa.close = dlsym(out->lib, "snd_pcm_close");
    if (!open_pcm || !params || !out->alsa.write || !out->alsa.recover || !out->alsa.drain ||
        !out->alsa.drop || !out->alsa.close) return false;
    void *device = NULL;
    if (open_pcm(&device,"default",0,0) < 0) return false;
    out->device = device;
    // Signed 16-bit little-endian PCM, interleaved stereo, 24 ms target queue.
    return params(device,2,3,2,BM_SOUND_RATE,1,24000) >= 0;
}

static bool speakers_write(Speakers *out, const int16_t *samples, unsigned n) {
    if (out->pulse) return out->pa.write(out->device, samples, n*4, NULL) >= 0;
    for (int attempts = 0; n && attempts < 8; ++attempts) {
        long frames = out->alsa.write(out->device, samples, n);
        if (frames < 0) {
            if (out->alsa.recover(out->device, (int)frames, 1) < 0) return false;
        } else {
            if (!frames || frames > n) return false;
            samples += frames*2;
            n -= (unsigned)frames;
        }
    }
    return n == 0;
}

static void speakers_close(Speakers *out, bool drain) {
    if (out->device && out->pulse) {
        if (drain) out->pa.drain(out->device, NULL);
        else out->pa.flush(out->device, NULL);
        out->pa.release(out->device);
    } else if (out->device) {
        if (drain) out->alsa.drain(out->device);
        else out->alsa.drop(out->device);
        out->alsa.close(out->device);
    }
    if (out->lib) dlclose(out->lib);
}
#endif
