#include "stats.h"
#include "sync.h"

static struct spinlock lock;

static uint64_t frames, underruns;
static unsigned minimum = (unsigned)-1;
static unsigned latest = (unsigned)-1;
static unsigned window_minimum = (unsigned)-1;

void stats_frame(void)
{
    uint64_t f = spin_lock_irqsave(&lock);
    ++frames;
    spin_unlock_irqrestore(&lock, f);
}

void stats_audio_level(unsigned buffered_frames)
{
    uint64_t f = spin_lock_irqsave(&lock);
    latest = buffered_frames;
    if (buffered_frames < minimum)
        minimum = buffered_frames;
    if (buffered_frames < window_minimum)
        window_minimum = buffered_frames;
    spin_unlock_irqrestore(&lock, f);
}

void stats_start_audio_window(void)
{
    uint64_t f = spin_lock_irqsave(&lock);
    window_minimum = latest;
    spin_unlock_irqrestore(&lock, f);
}

void stats_audio_underrun(void)
{
    uint64_t f = spin_lock_irqsave(&lock);
    ++underruns;
    spin_unlock_irqrestore(&lock, f);
}

struct runtime_stats stats_snapshot(void)
{
    extern void sched_snapshot_locked(struct runtime_stats *);
    uint64_t f = spin_lock_irqsave(&lock);
    struct runtime_stats out = {
        .frames=frames, .underruns=underruns,
        .min_audio_frames=minimum == (unsigned)-1 ? 0 : minimum,
        .window_min_audio_frames=window_minimum == (unsigned)-1 ? 0 : window_minimum
    };
    sched_snapshot_locked(&out);
    spin_unlock_irqrestore(&lock, f);
    return out;
}
