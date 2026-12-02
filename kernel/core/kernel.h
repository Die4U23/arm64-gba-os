#ifndef KERNBOY_KERNEL_H
#define KERNBOY_KERNEL_H

#include <stdint.h>

void kprintf(const char *format, ...) __attribute__((format(printf, 1, 2)));
void uart_putc(char c);
_Noreturn void psci_system_off(void);

static inline uint32_t mmio_read32(uintptr_t address)
{
    uint32_t value = *(volatile uint32_t *)address;
    __asm__ volatile("dmb oshld" ::: "memory");
    return value;
}

static inline void mmio_write32(uintptr_t address, uint32_t value)
{
    __asm__ volatile("dmb oshst" ::: "memory");
    *(volatile uint32_t *)address = value;
}

#endif
