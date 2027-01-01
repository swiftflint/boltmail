// Exercise the exact device writer with ALSA's private file sink.
#include <assert.h>
#include "sound.c"
#include <unistd.h>

static void settle(void) {
    for (int i=0; i<2000 && atomic_load(&running); ++i) usleep(1000);
    assert(!atomic_load(&running) && !queued());
}

int main(int argc, char **argv) {
    assert(argc == 2 && !getenv("PULSE_SERVER") && !getenv("XDG_RUNTIME_DIR") && getenv("ALSA_CONFIG_PATH"));
    assert(bm_sounds_enabled());
    bm_sound(0);
    bm_sound(1);
    assert(!bm_sounds_enabled() && !atomic_load(&running) && access(argv[1], F_OK));
    bm_sound(-1);
    unsigned offset = 0;
    for (int id=1; id<=BM_SOUND_COUNT; ++id) {
        assert(clips[id].offset == offset && clips[id].frames > 0);
        bm_sound(id);
        settle();
        FILE *file = fopen(argv[1], "rb");
        assert(file);
        int peak = 0;
        for (unsigned j=0; j<clips[id].frames*2u; ++j) {
            int a=fgetc(file), b=fgetc(file);
            assert(a==bank[offset] && b==bank[offset+1]);
            int level=abs((int16_t)(a | b<<8));
            if (peak<level) peak=level;
            offset+=2;
        }
        assert(peak==32767 && fgetc(file)==EOF);
        fclose(file);
        assert(!unlink(argv[1]));
        bm_sound(id);
        settle();
        assert(!access(argv[1],F_OK) && !unlink(argv[1]));
    }
    assert(offset==BM_AUDIO_CREDITS);
    bm_sound(BM_SOUND_COUNT+1);
    assert(!atomic_load(&running));
    // Overlapping alerts share the same stereo limiter.
    Mix mix={0};
    for (unsigned i=17; i<21; ++i) play(&mix,i);
    int16_t block[BLOCK_FRAMES*2];
    unsigned n,total=0;
    while ((n=mix_block(&mix,block))) {
        total+=n;
        for (unsigned i=0;i<2*n;++i) assert(abs(block[i])<=32767);
        assert(total<2*BM_SOUND_RATE);
    }
    assert(total==clips[18].frames);
    bm_sound(0);
    return 0;
}
