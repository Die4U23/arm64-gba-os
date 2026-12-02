#include "sched_internal.h"

#define STACK_BYTES (128u * 1024u)
static unsigned char stacks[THREAD_LIMIT - 1][STACK_BYTES] __attribute__((aligned(16)));

static void entry_point(void)
{
    struct thread *t = &sched_threads[sched_current];
    t->entry(t->arg);
    (void)irq_save();
    t->state = FINISHED;
    sched_trap();
    __builtin_unreachable();
}

void thread_prepare_slot(unsigned id, const char *name, void (*fn)(void *), void *arg, int priority)
{
    struct context *f = (struct context *)(stacks[id - 1] + STACK_BYTES) - 1;
    *f = (struct context){ .pc = (uintptr_t)entry_point, .pstate = 0x345 };
    sched_threads[id] = (struct thread){ .frame=f, .name=name, .entry=fn, .arg=arg,
                                    .priority=priority, .state=READY };
}

int thread_create(const char *name, void (*fn)(void *), void *arg, enum thread_priority priority)
{
    if (!sched_active || !name || !fn || (priority != PRIO_NORMAL && priority != PRIO_HIGH))
        return -1;
    uint64_t flags = irq_save();
    for (unsigned i=2; i<THREAD_LIMIT; ++i) {
        if (sched_threads[i].state == FREE || sched_threads[i].state == FINISHED) {
            thread_prepare_slot(i,name,fn,arg,priority);
            sched_resume(flags);
            return (int)i;
        }
    }
    irq_restore(flags);
    return -1;
}

bool thread_set_parked(int id, bool parked)
{
    uint64_t flags = irq_save();
    bool ok = id >= 2 && id < THREAD_LIMIT && (unsigned)id != sched_current &&
              sched_threads[id].state == (parked ? READY : PARKED);
    if (ok)
        sched_threads[id].state = parked ? PARKED : READY;
    sched_resume(flags);
    return ok;
}
