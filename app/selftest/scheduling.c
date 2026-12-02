#include "kernel.h"
#include "platform.h"
#include "sched.h"
#include "sync.h"
#include "stats.h"

extern bool busy_context_test(volatile unsigned *stop, volatile unsigned *counter,
                              unsigned tag);

struct busy_worker {
    volatile unsigned count;
    unsigned tag;
    bool registers_ok;
};
static struct busy_worker workers[2];
static struct semaphore high_gate, worker_done;
static volatile unsigned stop_workers;
static volatile bool high_started, high_ran, high_timer_wake;
static volatile uint64_t post_time, wake_time;

static void busy(void *arg)
{
    struct busy_worker *w = arg;
    w->registers_ok = busy_context_test(&stop_workers, &w->count, w->tag);
    sem_post(&worker_done);
}

static void audio_waiter(void *unused)
{
    (void)unused;
    high_started = true;
    sem_wait(&high_gate);
    wake_time = time_us();
    high_ran = true;
    thread_sleep_ms(5);
    high_timer_wake = true;
    sem_post(&worker_done);
}

bool test_t03(void)
{
    sem_init(&high_gate, 0);
    sem_init(&worker_done, 0);
    stop_workers = 0;
    high_started = high_ran = high_timer_wake = false;
    workers[0] = (struct busy_worker){ .tag=0x12345678 };
    workers[1] = (struct busy_worker){ .tag=0xa5f34567 };
    struct runtime_stats before = stats_snapshot();
    if (thread_create("audio-wait", audio_waiter, NULL, PRIO_HIGH) < 0 ||
        thread_create("cpu-A", busy, &workers[0], PRIO_NORMAL) < 0 ||
        thread_create("cpu-B", busy, &workers[1], PRIO_NORMAL) < 0)
        return false;
    thread_sleep_ms(80);
    unsigned first_a = workers[0].count, first_b = workers[1].count;
    thread_sleep_ms(35);
    bool both_progress = first_a && first_b &&
        workers[0].count > first_a && workers[1].count > first_b;
    post_time = time_us();
    sem_post(&high_gate);
    bool immediate = high_ran; /* The posting normal task has just resumed. */
    sem_wait(&worker_done);    /* A real timer IRQ readies the sleeping high task. */
    stop_workers = 1;
    sem_wait(&worker_done);
    sem_wait(&worker_done);
    struct runtime_stats after = stats_snapshot();
    kprintf("T03 normal-A=%u normal-B=%u timer_ticks=%u switches=%u high_wake_us=%u "
            "immediate=%u timer_wake=%u simd=%u\n", workers[0].count, workers[1].count,
            (unsigned)(after.ticks-before.ticks), (unsigned)(after.switches-before.switches),
            (unsigned)(wake_time-post_time), (unsigned)immediate, (unsigned)high_timer_wake,
            (unsigned)(workers[0].registers_ok && workers[1].registers_ok));
    return both_progress && immediate && high_started && high_timer_wake &&
        workers[0].registers_ok && workers[1].registers_ok &&
        after.switches > before.switches + 4 && after.ticks > before.ticks + 10;
}

#define RECORD_COUNT 1024u
static struct ringbuf pipe_buffer;
static unsigned char storage[37];
static volatile bool writer_done, reader_done, sequence_ok;
static volatile unsigned received;
static struct mutex count_lock;
static unsigned transfers;

static void count_transfer(uint32_t record)
{
    mutex_lock(&count_lock);
    unsigned value = transfers;
    /* Leave a waiter a chance to contend while this thread owns the mutex. */
    if (record != 0 && (record & 63u) == 0)
        thread_yield();
    transfers = value + 1;
    mutex_unlock(&count_lock);
}

static void producer(void *unused)
{
    (void)unused;
    for (uint32_t n=0; n<RECORD_COUNT; ++n) {
        if (ring_write(&pipe_buffer, &n, sizeof(n)) != sizeof(n))
            break;
        count_transfer(n);
    }
    ring_close(&pipe_buffer);
    writer_done = true;
}

static void consumer(void *unused)
{
    (void)unused;
    unsigned char bytes[13];
    unsigned shift = 0;
    uint32_t record = 0;
    size_t n;
    while ((n = ring_read(&pipe_buffer, bytes, sizeof(bytes))) != 0) {
        for (size_t i=0; i<n; ++i) {
            record |= (uint32_t)bytes[i] << shift;
            shift += 8;
            if (shift == 32) {
                if (record != received) sequence_ok = false;
                count_transfer(record);
                ++received;
                shift = 0;
                record = 0;
            }
        }
    }
    if (shift) sequence_ok = false;
    reader_done = true;
}

bool test_t04(void)
{
    ring_init(&pipe_buffer, storage, sizeof(storage));
    mutex_init(&count_lock);
    transfers = 0;
    writer_done = reader_done = false;
    sequence_ok = true;
    received = 0;
    if (thread_create("reader", consumer, NULL, PRIO_NORMAL) < 0 ||
        thread_create("writer", producer, NULL, PRIO_NORMAL) < 0)
        return false;
    uint64_t start = time_us();
    while ((!writer_done || !reader_done) && !timeout_us_elapsed(start, 3000000))
        thread_sleep_ms(2);
    bool finished = writer_done && reader_done;
    if (!finished)
        ring_close(&pipe_buffer);
    kprintf("T04 records=%u bytes=%u read_wait=%u write_wait=%u "
            "read_wrap=%u write_wrap=%u eof=%u ordered=%u locked_transfers=%u\n",
            received, received * 4, pipe_buffer.read_waits, pipe_buffer.write_waits,
            pipe_buffer.read_wraps, pipe_buffer.write_wraps, (unsigned)reader_done,
            (unsigned)sequence_ok, transfers);
    return finished && received == RECORD_COUNT && sequence_ok && pipe_buffer.closed &&
        !pipe_buffer.used && pipe_buffer.read_waits && pipe_buffer.write_waits &&
        pipe_buffer.read_wraps > 1 && pipe_buffer.write_wraps > 1 &&
        transfers == 2 * RECORD_COUNT;
}
