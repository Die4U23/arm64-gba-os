#ifndef KERNBOY_STATS_H
#define KERNBOY_STATS_H
#include "sched.h"

struct thread_stats {
    const char *name;
    uint64_t switches, ticks;
};
struct runtime_stats {
    uint64_t frames, switches, ticks, underruns;
    unsigned min_audio_frames, window_min_audio_frames, thread_count;
    struct thread_stats threads[THREAD_LIMIT];
};
struct runtime_stats stats_snapshot(void);
void stats_frame(void);
void stats_audio_level(unsigned buffered_frames);
void stats_start_audio_window(void);
void stats_audio_underrun(void);
#endif
