// The UI posts one cue number per interaction. A single worker owns the
// output and overlap mixer, then exits once the last voice has drained.
#include "bridge.h"
#include <stdatomic.h>
#include "sound_bank.h"
#ifndef BM_TEST_SPEAKERS
#include "speakers.h"
#endif
#ifndef _WIN32
#include <pthread.h>
#endif

static const uint8_t bank[] = {
#embed "../assets/interactions.pcm"
};
static_assert(BM_AUDIO_CREDITS < sizeof bank);
static_assert(sizeof clips / sizeof clips[0] == BM_SOUND_COUNT + 1);

enum { VOICES = 16, QUEUE_SIZE = 256 };
typedef struct { unsigned cue, frame; } Voice;
typedef struct { Voice voices[VOICES]; int32_t ceiling; } Mix;
typedef struct { unsigned cue, epoch; } Trigger;

// One producer (the window thread), one consumer. The queue stays valid
// across device shutdown. A mute invalidates queued and playing samples.
static Trigger triggers[QUEUE_SIZE];
static atomic_uint posted, consumed, generation;
static atomic_bool running;
static atomic_bool enabled = true;

bool bm_sounds_enabled(void) { return atomic_load(&enabled); }
static bool queued(void) { return atomic_load(&posted) != atomic_load(&consumed); }

static bool play(Mix *mix, unsigned id) {
    for (unsigned i=0; i<VOICES; ++i) {
        if (mix->voices[i].cue) continue;
        mix->voices[i] = (Voice){.cue=id};
        return true;
    }
    return false;
}

static unsigned mix_block(Mix *mix, int16_t *out) {
    int32_t sum[2*BLOCK_FRAMES] = {0};
    unsigned length = 0;
    for (unsigned i=0; i<VOICES; ++i) {
        Voice *v = &mix->voices[i];
        if (!v->cue) continue;
        unsigned n = clips[v->cue].frames - v->frame;
        if (n > BLOCK_FRAMES) n = BLOCK_FRAMES;
        const uint8_t *p = bank + clips[v->cue].offset + v->frame*4;
        for (unsigned j=0; j<2*n; ++j)
            sum[j] += (int16_t)(p[2*j] | (unsigned)p[2*j+1]<<8);
        v->frame += n;
        if (v->frame == clips[v->cue].frames) v->cue = 0;
        if (n > length) length = n;
    }
    // A single cue is bit-exact at full scale. Use one linked gain for
    // both channels when overlapping transients would clip. Let it recover
    // gradually over subsequent blocks without changing the device volume.
    int32_t peak = INT16_MAX;
    for (unsigned i=0; i<2*length; ++i)
        if (abs(sum[i]) > peak) peak = abs(sum[i]);
    if (mix->ceiling > peak) {
        int32_t release = INT16_MAX + (mix->ceiling-INT16_MAX)*3/4;
        if (release > peak) peak = release;
    }
    mix->ceiling = peak;
    for (unsigned i=0; i<2*length; ++i)
        out[i] = (int16_t)(peak == INT16_MAX ? sum[i] : (int64_t)sum[i]*INT16_MAX/peak);
    return length;
}

static void retry_pause(unsigned attempt) {
    unsigned ms = attempt == 1 ? 18 : attempt == 2 ? 54 : 120;
#ifdef _WIN32
    Sleep(ms);
#else
    struct timespec delay = { .tv_nsec = (long)ms*1000000 };
    nanosleep(&delay,NULL);
#endif
}

static bool write_block(Speakers *out, bool *opened, const int16_t *samples, unsigned n, unsigned epoch) {
    for (unsigned attempt=0; attempt<4; ++attempt) {
        if (attempt) retry_pause(attempt);
        if (atomic_load(&generation) != epoch) return false;
        if (!*opened) *opened = speakers_open(out);
        if (*opened && atomic_load(&generation)==epoch && speakers_write(out,samples,n)) return true;
        // A route change can invalidate a previously healthy stream. Reopen
        // and retry this same block without silencing future interactions.
        speakers_close(out,false);
        *out = (Speakers){0};
        *opened = false;
    }
    return false;
}

static void drain_sounds(void) {
    unsigned epoch = atomic_load(&generation);
    Mix mix = {0};
    Speakers out = {0};
    bool opened = false, ok = true;
#ifdef __APPLE__
    unsigned tail = 0;
#endif
    while (atomic_load(&generation) == epoch) {
        // Stagger simultaneous attacks by one short block. Identical cues
        // can overlap, and a busy mixer leaves the next cue in the queue.
        unsigned head = atomic_load(&consumed);
        unsigned end = atomic_load(&posted);
        if (head != end) {
            Trigger t = triggers[head % QUEUE_SIZE];
            if (atomic_load(&generation) != epoch) break;
            if (t.epoch != epoch) { atomic_store(&consumed, head+1); continue; }
            if (play(&mix, t.cue)) atomic_store(&consumed, head+1);
        }
        int16_t block[BLOCK_FRAMES*2];
        unsigned count = mix_block(&mix,block);
#ifdef __APPLE__
        // Keep the queue primed through a short gap between keystrokes.
        // Silent tail blocks are paced by Core Audio, never a polling loop.
        if (count) tail = BM_SOUND_RATE / BLOCK_FRAMES;
        else if (tail) { --tail; memset(block,0,sizeof block); count=BLOCK_FRAMES; }
#endif
        if (!count) break;
        if (!write_block(&out,&opened,block,count,epoch)) {
            ok = false;
            // Do not play a backlog of stale clicks when audio returns.
            // New input arriving during recovery still owns its own turn.
            if (atomic_load(&generation)==epoch) atomic_store(&consumed,end);
            break;
        }
    }
    if (opened) speakers_close(&out,ok && atomic_load(&generation)==epoch);
}

#ifdef _WIN32
static DWORD WINAPI run_sounds(void *unused) {
#else
static void *run_sounds(void *unused) {
#endif
    (void)unused;
    do {
        if (queued()) drain_sounds();
        atomic_store(&running,false);
    } while (queued() && !atomic_exchange(&running,true));
    return 0;
}

void bm_sound(int32_t id) {
    if (id <= 0) {
        atomic_store(&enabled,id == -1);
        atomic_fetch_add(&generation,1);
        return;
    }
    if (id > BM_SOUND_COUNT || !bm_sounds_enabled() ||
        !clips[id].frames || clips[id].offset + clips[id].frames*4u > BM_AUDIO_CREDITS) return;
    unsigned next = atomic_load(&posted);
    if (next-atomic_load(&consumed) < QUEUE_SIZE) {
        triggers[next % QUEUE_SIZE] = (Trigger){(unsigned)id, atomic_load(&generation)};
        atomic_store(&posted,next+1);
    }
    if (atomic_exchange(&running,true)) return;
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL,0,run_sounds,NULL,0,NULL);
    if (thread) { CloseHandle(thread); return; }
#else
    pthread_t thread;
    if (!pthread_create(&thread,NULL,run_sounds,NULL)) { pthread_detach(thread); return; }
#endif
    atomic_store(&running,false);
}
