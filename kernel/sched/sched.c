#include "kernel.h"
#include "platform.h"
#include "sched.h"
#include "stats.h"
#include "sched_internal.h"

#define TIMESLICE_TICKS 5u
struct thread sched_threads[THREAD_LIMIT];
unsigned sched_current;
static unsigned slice;
bool sched_active;
static bool rotate;
static uint64_t sequence, total_ticks, total_switches;

static void idle(void *unused)
{
    (void)unused;
    for (;;) __asm__ volatile("wfi");
}

static void timer_tick(void *unused)
{
    (void)unused;
    extern void timer_next_tick(void);
    timer_next_tick();
    ++total_ticks;
    ++sched_threads[sched_current].ticks;
    if (++slice >= TIMESLICE_TICKS)
        rotate = true;
    uint64_t now = time_us();
    for (unsigned i=0; i<THREAD_LIMIT; ++i)
        if (sched_threads[i].state == SLEEPING && now >= sched_threads[i].wake_us)
            sched_threads[i].state = READY;
}

void sched_init(void)
{
    if (sched_active)
        return;
    uint64_t flags = irq_save();
    sched_threads[0] = (struct thread){ .name="boot", .priority=PRIO_NORMAL, .state=READY };
    thread_prepare_slot(1, "idle", idle, NULL, PRIO_NORMAL);
    sched_active = true;
    irq_set(30, timer_tick, NULL); /* EL1 non-secure physical timer PPI */
    extern void timer_start_ticks(void);
    timer_start_ticks();
    irq_restore(flags);
}

void thread_yield(void)
{
    uint64_t flags = irq_save();
    rotate = true;
    sched_trap();
    irq_restore(flags);
}

void thread_sleep_ms(unsigned ms)
{
    if (!ms) {
        thread_yield();
        return;
    }
    uint64_t flags = irq_save();
    sched_threads[sched_current].wake_us = time_us() + (uint64_t)ms * 1000;
    sched_threads[sched_current].state = SLEEPING;
    sched_trap();
    irq_restore(flags);
}

void thread_wait_locked(const void *channel)
{
    struct thread *t = &sched_threads[sched_current];
    t->channel = channel;
    t->state = WAITING;
    t->wait_order = ++sequence;
    sched_trap();
}

bool thread_wake_one_locked(const void *channel)
{
    struct thread *chosen = NULL;
    for (unsigned i=0; i<THREAD_LIMIT; ++i) {
        struct thread *t = &sched_threads[i];
        if (t->state != WAITING || t->channel != channel)
            continue;
        if (!chosen || t->priority > chosen->priority ||
            (t->priority == chosen->priority && t->wait_order < chosen->wait_order))
            chosen = t;
    }
    if (!chosen)
        return false;
    chosen->state = READY;
    chosen->channel = NULL;
    return true;
}

void sched_resume(uint64_t flags)
{
    /* IRQ-facing producers leave scheduling to the single IRQ-return path. */
    if (sched_active && !(flags & (1u << 7))) {
        for (unsigned i=0; i<THREAD_LIMIT; ++i) {
            if (sched_threads[i].state == READY && sched_threads[i].priority > sched_threads[sched_current].priority) {
                sched_trap();
                break;
            }
        }
    }
    irq_restore(flags);
}

struct context *sched_pick_frame(struct context *frame, unsigned svc)
{
    (void)svc;
    if (!sched_active)
        return frame;
    sched_threads[sched_current].frame = frame;
    int best_priority = -1;
    /* The normal-priority idle thread is eligible only when no work is ready. */
    unsigned best = 1;
    /* Start after sched_current on rotation. With no rotation, retain sched_current on ties. */
    unsigned start = (rotate || sched_threads[sched_current].state != READY) ? sched_current + 1 : sched_current;
    for (unsigned n=0; n<THREAD_LIMIT; ++n) {
        unsigned i = (start+n) % THREAD_LIMIT;
        if (i != 1 && sched_threads[i].state == READY && sched_threads[i].priority > best_priority) {
            best = i;
            best_priority = sched_threads[i].priority;
        }
    }
    if (rotate || sched_current != best)
        slice = 0;
    rotate = false;
    if (sched_current != best) {
        sched_current = best;
        ++sched_threads[best].switches;
        ++total_switches;
    }
    return sched_threads[best].frame;
}

void sched_snapshot_locked(struct runtime_stats *out)
{
    out->switches = total_switches;
    out->ticks = total_ticks;
    out->thread_count = 0;
    for (unsigned i=0; i<THREAD_LIMIT; ++i) {
        if (!sched_threads[i].name)
            continue;
        out->threads[out->thread_count++] = (struct thread_stats){
            .name=sched_threads[i].name, .switches=sched_threads[i].switches, .ticks=sched_threads[i].ticks
        };
    }
}
