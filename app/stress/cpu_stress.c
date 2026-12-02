#include "cpu_stress.h"
#include "platform.h"
#include "sched.h"
#include "stats.h"
#include <stdio.h>

struct sample {
    uint64_t us, iterations;
    struct runtime_stats stats;
};

static int worker = -1;
static bool active;
static volatile uint64_t iterations, work_result;
static struct sample baseline;

static void compute(void *unused)
{
    (void)unused;
    uint64_t value = 1;
    for (;;) {
        /* Each counted round depends on the result of the previous one.
         * No wait or yield: only IRQ preemption or F2 can take the CPU away. */
        for (unsigned i = 0; i < 64; ++i) {
            value ^= value << 13;
            value ^= value >> 7;
            value ^= value << 17;
        }
        work_result = value;
        iterations += 64;
    }
}

/* Caller holds local IRQs masked across scheduling counters, the clock,
 * and the worker's aligned publication of completed 64-round batches. */
static struct sample sample_now(void)
{
    return (struct sample){time_us(), iterations, stats_snapshot()};
}

static void print_window(const char *reason, bool loaded, const struct sample *first,
                         const struct sample *last)
{
    const char *mode = loaded ? "stress" : "normal";
    const struct runtime_stats *a = &first->stats, *b = &last->stats;
    uint64_t us = last->us - first->us, frames = b->frames - a->frames;
    uint64_t fps_milli = us ? (frames * 1000000000UL + us/2) / us : 0;
    uint64_t audio_us = (uint64_t)b->window_min_audio_frames * 1000000 / 48000;
    uint64_t completed = last->iterations - first->iterations;
    printf("E2STAT mode=%s reason=%s elapsed_ms=%lu frames=%lu fps_milli=%lu "
           "switches=%lu min_audio_frames=%u underruns=%lu iterations=%lu "
           "total_iterations=%lu total_frames=%lu total_switches=%lu total_underruns=%lu "
           "state=%s min_audio_ms=%lu.%03lu stress_iters=%lu\n",
           mode, reason, us/1000, frames, fps_milli, b->switches-a->switches,
           b->window_min_audio_frames, b->underruns-a->underruns,
           completed, last->iterations, b->frames, b->switches, b->underruns,
           loaded ? "STRESS" : "NORMAL", audio_us/1000, audio_us%1000, last->iterations);
    /* Live threads are installed before the first window, with stable slot
     * order. A later addition starts with zero baseline counts. */
    for (unsigned i = 0; i < b->thread_count; ++i) {
        const struct thread_stats *t = &b->threads[i];
        const struct thread_stats *old = i < a->thread_count ? &a->threads[i] : NULL;
        uint64_t switches = t->switches, ticks = t->ticks;
        if (old && old->name == t->name) {
            switches -= old->switches;
            ticks -= old->ticks;
        }
        printf("E2THREAD mode=%s reason=%s name=%s switches=%lu ticks=%lu "
               "total_switches=%lu total_ticks=%lu\n", mode, reason, t->name,
               switches, ticks, t->switches, t->ticks);
    }
}

bool stress_init(void)
{
    if (worker >= 0)
        return true;
    uint64_t flags = irq_save();
    worker = thread_create("stress", compute, NULL, PRIO_NORMAL);
    bool ready = thread_set_parked(worker, true);
    if (ready) {
        stats_start_audio_window();
        baseline = sample_now();
    }
    irq_restore(flags);
    if (ready)
        print_window("start", false, &baseline, &baseline);
    return ready;
}

bool stress_active(void) { return active; }

void stress_report(const char *reason)
{
    if (worker < 0)
        return;
    uint64_t flags = irq_save();
    struct sample current = sample_now();
    irq_restore(flags);
    print_window(reason, active, &baseline, &current);
}

const char *stress_toggle(void)
{
    uint64_t flags = irq_save();
    /* This is called at a game frame boundary. On one CPU the compute
     * thread is stopped immediately even if preempted halfway through a batch. */
    if (!thread_set_parked(worker, active)) {
        irq_restore(flags);
        return "Stress unavailable";
    }
    struct sample previous = baseline;
    struct sample end = sample_now();
    active = !active;
    stats_start_audio_window();
    baseline = sample_now();
    irq_restore(flags);
    /* Serial I/O can be preempted by an audio completion. */
    print_window("toggle", !active, &previous, &end);
    print_window("start", active, &baseline, &baseline);
    return active ? "Stress ON" : "Stress OFF";
}
