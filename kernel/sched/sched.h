#ifndef KERNBOY_SCHED_H
#define KERNBOY_SCHED_H
#include <stdbool.h>
#include <stdint.h>

enum thread_priority { PRIO_NORMAL, PRIO_HIGH };
#define THREAD_LIMIT 12

void sched_init(void);
int thread_create(const char *name, void (*fn)(void *), void *arg, enum thread_priority priority);
/* Park/resume another runnable thread without disturbing a semaphore or timed wait. */
bool thread_set_parked(int id, bool parked);
void thread_yield(void);
void thread_sleep_ms(unsigned ms);

static inline uint64_t irq_save(void)
{
    uint64_t flags;
    __asm__ volatile("mrs %0, daif; msr daifset, #2" : "=r"(flags) :: "memory");
    return flags;
}
static inline void irq_restore(uint64_t flags)
{
    __asm__ volatile("msr daif, %0" :: "r"(flags) : "memory");
}

/* Queue operations run with local IRQs masked. A woken waiter owns its permit. */
void thread_wait_locked(const void *channel);
bool thread_wake_one_locked(const void *channel);
void sched_resume(uint64_t flags);
#endif
