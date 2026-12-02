#include "kernel.h"
#include "platform.h"
#include "sound.h"

enum { TONE_PERIODS = 100, SILENT_PERIODS = 15 };
static int16_t pcm[SOUND_PERIODS][SOUND_FRAMES][2];

/* Quarter-wave sine table sampled at equal phase intervals, interpolated
 * in integers so the freestanding test requires neither FP state nor libm. */
static int16_t sine_sample(unsigned phase)
{
    static const int16_t quarter[] = {
        0, 589, 1175, 1756, 2329, 2893, 3444, 3981, 4500, 5000, 5479,
        5934, 6364, 6767, 7140, 7483, 7794, 8072, 8315, 8522, 8693, 8827,
        8923, 8981, 9000
    };
    phase %= 48000;
    unsigned x = phase % 24000;
    if (x > 12000)
        x = 24000 - x;
    unsigned j = x / 500;
    int v = quarter[j];
    if (j < 24)
        v += (quarter[j + 1] - v) * (int)(x % 500) / 500;
    return phase < 24000 ? v : -v;
}

static bool send_period(unsigned slot, unsigned number)
{
    for (unsigned i = 0; i < SOUND_FRAMES; ++i) {
        unsigned frame = number * SOUND_FRAMES + i;
        pcm[slot][i][0] = number < TONE_PERIODS ? sine_sample(frame * 440) : 0;
        pcm[slot][i][1] = number < TONE_PERIODS ? sine_sample(frame * 880) : 0;
    }
    return sound_submit(slot, pcm[slot]);
}

static bool play_segment(unsigned segment)
{
    if (!sound_prepare())
        return false;
    unsigned submitted = 0;
    for (; submitted < SOUND_PERIODS; ++submitted)
        if (!send_period(submitted, submitted))
            return false;
    if (!sound_start())
        return false;
    kprintf("sound segment=%u PREPARE START\n", segment);
    unsigned total = TONE_PERIODS + SILENT_PERIODS;
    for (unsigned done = 0; done < total; ++done) {
        unsigned slot;
        if (!sound_complete(&slot) || (submitted < total && !send_period(slot, submitted++)))
            return false;
    }
    if (!sound_stop())
        return false;
    kprintf("sound segment=%u STOP completed=%u tone_frames=%u\n",
            segment, total, SOUND_FRAMES * TONE_PERIODS);
    return true;
}

bool test_sound(uintptr_t base, unsigned irq)
{
    if (!sound_open(base, irq))
        return false;
    bool ok = play_segment(1) && play_segment(2) && sound_release();
    if (!ok)
        sound_reset();
    return ok;
}
