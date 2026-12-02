#include "bgm.h"
#include "kernel.h"
#include "platform.h"
#include "packfs.h"
#include "sched.h"
#include "sync.h"
#include "stats.h"
#include "sound.h"
#include <stdio.h>

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#define DR_WAV_NO_CONVERSION_API
/* The PCM-only build leaves an upstream static allocation helper unused. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "dr_wav.h"
#pragma GCC diagnostic pop

struct track {
    drwav reader;
    void *file;
};
static struct track tracks[2];
static const char *const filenames[] = {"bgm1.wav", "bgm2.wav"};
/* The six PCM periods are the producer/device ring. A slot is writable only
 * after its matching TX completion; it stays backed for the whole stream. */
static int16_t pcm[SOUND_PERIODS][SOUND_FRAMES][2];
static struct semaphore completions, startup;
static bool playing, emptied, paused;
static unsigned requested, volume = 100, restart, applied_restart, submitted_frames;
static char error[64];

const char *bgm_error(void) { return error; }

static bool load_track(unsigned index)
{
    struct track *track = &tracks[index];
    if (track->file)
        return true;
    const char *name = filenames[index];
    size_t size, read;
    if (!packfs_size(name, &size)) {
        snprintf(error, sizeof(error), "Missing %s", name);
        return false;
    }
    void *file = kmalloc(size);
    if (!file || !packfs_read(name, file, size, &read) || read != size ||
        !drwav_init_memory(&track->reader, file, size, NULL)) {
        snprintf(error, sizeof(error), "Cannot load %s", name);
        kfree(file);
        return false;
    }
    drwav *r = &track->reader;
    if (r->translatedFormatTag != DR_WAVE_FORMAT_PCM || r->channels != 2 ||
        r->sampleRate != 48000 || r->bitsPerSample != 16 || r->fmt.blockAlign != 4 ||
        !r->totalPCMFrameCount || r->dataChunkDataSize % 4) {
        snprintf(error, sizeof(error), "Invalid PCM in %s", name);
        drwav_uninit(r);
        kfree(file);
        return false;
    }
    track->file = file;
    return true;
}

void bgm_pause(bool value) { __atomic_store_n(&paused, value, __ATOMIC_RELEASE); }
void bgm_set_volume(unsigned percent)
{
    __atomic_store_n(&volume, percent > 100 ? 100 : percent, __ATOMIC_RELEASE);
}

static void select_loaded(unsigned index)
{
    requested = index;
    ++restart;
    paused = false;
}

bool bgm_select(unsigned number)
{
    if (number < 1 || number > 2 || !load_track(number - 1))
        return false;
    uint64_t flags = irq_save();
    select_loaded(number - 1);
    irq_restore(flags);
    return true;
}

bool bgm_key(unsigned evdev, char *message, size_t cap)
{
    enum { KEY_MINUS = 12, KEY_EQUAL = 13, KEY_P = 25, KEY_N = 49 };
    if (evdev != KEY_MINUS && evdev != KEY_EQUAL && evdev != KEY_P && evdev != KEY_N)
        return false;
    /* Reading a new packfs file may block. Keep disk I/O outside the masked
     * region, then publish the key change at one DMA-period boundary. */
    unsigned next = requested ^ 1u;
    if (evdev == KEY_N && !load_track(next)) {
        snprintf(message, cap, "%s", error);
        return true;
    }
    uint64_t flags = irq_save();
    switch (evdev) {
    case KEY_P: paused = !paused; break;
    case KEY_N: select_loaded(next); break;
    case KEY_MINUS: volume = volume < 10 ? 0 : volume - 10; break;
    case KEY_EQUAL: volume = volume > 90 ? 100 : volume + 10; break;
    }
    unsigned frame = submitted_frames, track = requested, gain = volume;
    bool silent = paused;
    irq_restore(flags);
    snprintf(message, cap, "%s %s %u%%", filenames[track], silent ? "PAUSED" : "PLAYING", gain);
    kprintf("MUSIC key=%u frame=%u\n", evdev, frame);
    return true;
}

static bool refill(unsigned slot)
{
    unsigned next = __atomic_load_n(&requested, __ATOMIC_ACQUIRE);
    drwav *r = &tracks[next].reader;
    if (restart != applied_restart) {
        if (!drwav_seek_to_pcm_frame(r, 0))
            return false;
        applied_restart = restart;
    }
    if (__atomic_load_n(&paused, __ATOMIC_ACQUIRE)) {
        memset(pcm[slot], 0, sizeof(pcm[slot]));
    } else {
        unsigned filled = 0;
        while (filled < SOUND_FRAMES) {
            if (r->readCursorInPCMFrames == r->totalPCMFrameCount &&
                !drwav_seek_to_pcm_frame(r, 0))
                return false;
            unsigned got = (unsigned)drwav_read_pcm_frames(r, SOUND_FRAMES - filled,
                                                             pcm[slot][filled]);
            if (!got)
                return false;
            filled += got;
        }
        int gain = (int)__atomic_load_n(&volume, __ATOMIC_ACQUIRE);
        if (gain != 100)
            for (unsigned i = 0; i < SOUND_FRAMES; ++i)
                for (unsigned ch = 0; ch < 2; ++ch)
                    pcm[slot][i][ch] = (int16_t)((int32_t)pcm[slot][i][ch] * gain / 100);
    }
    if (!sound_submit(slot, pcm[slot]))
        return false;
    submitted_frames += SOUND_FRAMES;
    return true;
}

static void record_level(void)
{
    uint64_t flags = irq_save();
    if (playing) {
        unsigned queued = sound_queued_periods();
        stats_audio_level(queued * SOUND_FRAMES);
        if (!queued && !emptied)
            stats_audio_underrun();
        emptied = (queued == 0);
    }
    irq_restore(flags);
}

static void completed_irq(void *unused)
{
    (void)unused;
    record_level();
    sem_post(&completions);
}

static void audio_thread(void *unused)
{
    (void)unused;
    bool ok = true;
    for (unsigned slot = 0; ok && slot < SOUND_PERIODS; ++slot)
        ok = refill(slot);
    if (ok)
        ok = sound_start();
    playing = ok;
    record_level();
    sem_post(&startup);
    while (ok) {
        sem_wait(&completions);
        record_level(); /* Handles completions delivered in a single interrupt. */
        unsigned slot;
        int done;
        while ((done = sound_reap(&slot)) > 0) {
            if (!refill(slot)) {
                ok = false;
                break;
            }
            record_level();
        }
        if (done < 0)
            ok = false;
    }
    playing = false;
    sound_reset();
    kprintf("BGM stream failed\n");
}

bool bgm_start(uintptr_t base, unsigned irq)
{
    if (!load_track(0))
        return false;
    snprintf(error, sizeof(error), "BGM device unavailable");
    if (!sound_open(base, irq))
        return false;
    sem_init(&completions, 0);
    sem_init(&startup, 0);
    sound_set_tx_irq(completed_irq, NULL);
    if (!sound_prepare() ||
        thread_create("bgm", audio_thread, NULL, PRIO_HIGH) < 0) {
        sound_reset();
        return false;
    }
    sem_wait(&startup);
    if (playing) error[0] = '\0';
    return playing;
}
