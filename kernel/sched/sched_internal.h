#ifndef KERNBOY_SCHED_INTERNAL_H
#define KERNBOY_SCHED_INTERNAL_H
#include "sched.h"
#include <stddef.h>

/* Binary layout shared with save_context in vectors.S. */
struct context {
    uint64_t x[31], pc, pstate, fpcr, fpsr, pad, q[64];
};
_Static_assert(sizeof(struct context) == 800, "AArch64 exception frame size");
_Static_assert(offsetof(struct context, pc) == 248 && offsetof(struct context, q) == 288,
               "AArch64 exception frame offsets");

enum state { FREE, READY, WAITING, SLEEPING, PARKED, FINISHED };
struct thread {
    struct context *frame;
    void (*entry)(void *);
    void *arg;
    const char *name;
    const void *channel;
    uint64_t wake_us, wait_order, switches, ticks;
    int priority;
    enum state state;
};
extern struct thread sched_threads[THREAD_LIMIT];
extern unsigned sched_current;
extern bool sched_active;
void thread_prepare_slot(unsigned id, const char *name, void (*fn)(void *), void *arg, int priority);
static inline void sched_trap(void) { __asm__ volatile("svc #0x31" ::: "memory"); }
#endif
