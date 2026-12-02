#include "sync.h"
#include "kernel.h"

void sem_init(struct semaphore *sem, unsigned count) { sem->count = count; }

void sem_wait(struct semaphore *sem)
{
    uint64_t flags = irq_save();
    if (sem->count)
        --sem->count;
    else
        thread_wait_locked(sem);
    irq_restore(flags);
}

void sem_post(struct semaphore *sem)
{
    uint64_t flags = irq_save();
    if (!thread_wake_one_locked(sem))
        ++sem->count;
    sched_resume(flags);
}

void mutex_init(struct mutex *m) { sem_init(&m->available, 1); }
void mutex_lock(struct mutex *m) { sem_wait(&m->available); }
void mutex_unlock(struct mutex *m) { sem_post(&m->available); }

uint64_t spin_lock_irqsave(struct spinlock *lock)
{
    uint64_t flags = irq_save();
    if (lock->held) {
        kprintf("ERROR recursive single-CPU spinlock\n");
        psci_system_off();
    }
    lock->held = true;
    return flags;
}

void spin_unlock_irqrestore(struct spinlock *lock, uint64_t flags)
{
    lock->held = false;
    sched_resume(flags);
}

void ring_init(struct ringbuf *r, void *storage, size_t capacity)
{
    *r = (struct ringbuf){ .bytes = storage, .capacity = capacity };
}

size_t ring_write(struct ringbuf *r, const void *src, size_t length)
{
    size_t done = 0;
    while (done < length) {
        uint64_t flags = irq_save();
        while (!r->closed && r->used == r->capacity) {
            ++r->write_waits;
            thread_wait_locked(&r->write_at);
        }
        if (r->closed) {
            irq_restore(flags);
            break;
        }
        size_t n = length - done;
        if (n > r->capacity - r->used) n = r->capacity - r->used;
        if (n > r->capacity - r->write_at) n = r->capacity - r->write_at;
        for (size_t i = 0; i < n; ++i)
            r->bytes[r->write_at + i] = ((const unsigned char *)src)[done + i];
        r->write_at += n;
        if (r->write_at == r->capacity) {
            r->write_at = 0;
            ++r->write_wraps;
        }
        r->used += n;
        done += n;
        thread_wake_one_locked(&r->read_at);
        sched_resume(flags);
    }
    return done;
}

size_t ring_read(struct ringbuf *r, void *dst, size_t length)
{
    if (!length)
        return 0;
    uint64_t flags = irq_save();
    while (!r->used && !r->closed) {
        ++r->read_waits;
        thread_wait_locked(&r->read_at);
    }
    size_t n = length < r->used ? length : r->used;
    for (size_t i = 0; i < n; ++i) {
        ((unsigned char *)dst)[i] = r->bytes[r->read_at++];
        if (r->read_at == r->capacity) {
            r->read_at = 0;
            ++r->read_wraps;
        }
    }
    r->used -= n;
    thread_wake_one_locked(&r->write_at);
    sched_resume(flags);
    return n;
}

void ring_close(struct ringbuf *r)
{
    uint64_t flags = irq_save();
    r->closed = true;
    while (thread_wake_one_locked(&r->read_at)) {}
    while (thread_wake_one_locked(&r->write_at)) {}
    sched_resume(flags);
}
