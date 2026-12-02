#ifndef KERNBOY_SYNC_H
#define KERNBOY_SYNC_H
#include "sched.h"
#include <stddef.h>

struct semaphore { unsigned count; };
void sem_init(struct semaphore *sem, unsigned count);
void sem_wait(struct semaphore *sem);
void sem_post(struct semaphore *sem);

struct mutex { struct semaphore available; };
void mutex_init(struct mutex *mutex);
void mutex_lock(struct mutex *mutex);
void mutex_unlock(struct mutex *mutex);

/* Single CPU: disabling IRQs also disables asynchronous preemption. */
struct spinlock { bool held; };
uint64_t spin_lock_irqsave(struct spinlock *lock);
void spin_unlock_irqrestore(struct spinlock *lock, uint64_t flags);

struct ringbuf {
    unsigned char *bytes;
    size_t capacity, used, read_at, write_at;
    unsigned read_waits, write_waits, read_wraps, write_wraps;
    bool closed;
};
void ring_init(struct ringbuf *r, void *storage, size_t capacity);
size_t ring_read(struct ringbuf *r, void *dst, size_t length);
size_t ring_write(struct ringbuf *r, const void *src, size_t length);
void ring_close(struct ringbuf *r);
#endif
