// A deterministic sink lets us hold the first buffer, queue identical taps
// and simulate an output device disappearing during a burst.
#include "bridge.h"
#include <assert.h>
#include <stdatomic.h>
#include <unistd.h>
#define BM_TEST_SPEAKERS
enum { BLOCK_FRAMES = 192 };
typedef struct { bool opened; } Speakers;
static atomic_bool paused, inside;
static unsigned frames, opens, closes, fail_open, fail_write, blocks;
static int peak;
static int16_t first[BLOCK_FRAMES*2];

static bool speakers_open(Speakers *out) {
    ++opens;
    if (fail_open) { --fail_open; return false; }
    out->opened = true;
    return true;
}

static bool speakers_write(Speakers *out, const int16_t *samples, unsigned n) {
    assert(out->opened && n && n <= BLOCK_FRAMES);
    atomic_store(&inside,true);
    while (atomic_load(&paused)) usleep(100);
    if (fail_write) { --fail_write; return false; }
    if (!blocks) memcpy(first,samples,n*4);
    ++blocks;
    frames += n;
    for (unsigned i=0;i<2*n;++i) {
        int p=abs(samples[i]);
        if (p>peak) peak=p;
    }
    return true;
}

static void speakers_close(Speakers *out, bool drain) {
    (void)drain;
    if (out->opened) ++closes;
}

#include "sound.c"

#ifdef __APPLE__
#define TAIL (BM_SOUND_RATE / BLOCK_FRAMES * BLOCK_FRAMES)
#else
#define TAIL 0
#endif

static void settle(void) {
    for (unsigned i=0;i<5000 && atomic_load(&running);++i) usleep(1000);
    assert(!atomic_load(&running) && !queued());
    assert(peak<=INT16_MAX);
}

static void start_burst(void) {
    frames=peak=opens=closes=blocks=0;
    atomic_store(&paused,true);
    atomic_store(&inside,false);
    bm_sound(1);
    for (unsigned i=0;i<5000 && !atomic_load(&inside);++i) usleep(1000);
    assert(atomic_load(&inside));
}

int main(void) {
    start_burst();
    for (unsigned i=1;i<96;++i) bm_sound(1);
    atomic_store(&paused,false);
    settle();
    assert(opens==1 && closes==1);
    assert(frames==95*BLOCK_FRAMES+clips[1].frames+TAIL);
    assert(!memcmp(first,bank,sizeof first));

    frames=blocks=opens=closes=0;
    fail_open=3;
    bm_sound(BM_SOUND_INBOX);
    settle();
    assert(opens==4 && closes==1 && frames==clips[BM_SOUND_INBOX].frames+TAIL);

    frames=blocks=opens=closes=0;
    fail_write=1;
    bm_sound(1);
    settle();
    assert(opens==2 && closes==2 && frames==clips[1].frames+TAIL);
    assert(!memcmp(first,bank,sizeof first));

    // Even after the entire retry window fails, a new tap starts immediately.
    frames=blocks=opens=closes=0;
    fail_open=4;
    bm_sound(2);
    settle();
    assert(!frames && opens==4);
    bm_sound(2);
    settle();
    assert(frames==clips[2].frames+TAIL && opens==5);

    // Invalidate queued requests while a buffer is in flight. Only the
    // completed block and the first sound after re-enable may be heard.
    start_burst();
    for (unsigned i=0;i<75;++i) bm_sound(BM_SOUND_EVENT);
    bm_sound(0);
    bm_sound(BM_SOUND_INBOX);
    bm_sound(-1);
    bm_sound(2);
    atomic_store(&paused,false);
    settle();
    assert(frames==BLOCK_FRAMES+clips[2].frames+TAIL);
    assert(opens==2 && closes==2);
    puts("Repeated taps, device recovery, mute and overlap checks passed.");
}
