#include "platform.h"

uint64_t time_us(void)
{
    uint64_t ticks, frequency;
    __asm__ volatile("isb; mrs %0, cntpct_el0" : "=r"(ticks));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    return (ticks / frequency) * 1000000u + (ticks % frequency) * 1000000u / frequency;
}

uint64_t time_ms(void)
{
    return time_us() / 1000;
}

bool timeout_us_elapsed(uint64_t start_us, uint64_t duration_us)
{
    return time_us() - start_us >= duration_us;
}

static uint64_t tick_period;

void timer_next_tick(void)
{
    __asm__ volatile("msr cntp_tval_el0, %0; isb" :: "r"(tick_period) : "memory");
}

void timer_start_ticks(void)
{
    uint64_t frequency;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    tick_period = frequency / 1000;
    timer_next_tick();
    __asm__ volatile("msr cntp_ctl_el0, %0; isb" :: "r"((uint64_t)1) : "memory");
}
