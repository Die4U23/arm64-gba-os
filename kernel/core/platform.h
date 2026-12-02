#ifndef KERNBOY_PLATFORM_H
#define KERNBOY_PLATFORM_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct mmio_node { uintptr_t base; unsigned irq; };
struct platform_info {
    const char *bootargs;
    struct mmio_node nodes[32];
    unsigned count;
};
bool fdt_read(uintptr_t address, struct platform_info *out);
void platform_init(void);
void irq_set(unsigned irq, void (*handler)(void *), void *arg);
void irq_set_priority(unsigned irq, uint8_t priority);
uint64_t time_us(void);
uint64_t time_ms(void);
bool timeout_us_elapsed(uint64_t start_us, uint64_t duration_us);
void *kmalloc(size_t size);
void *kcalloc(size_t count, size_t size);
void *krealloc(void *address, size_t size);
void kfree(void *address);
int uart_getc_timeout(uint64_t timeout_us);
bool test_t01(void);
bool test_t02(void);
bool test_t03(void);
bool test_t04(void);
bool test_gpu(uintptr_t base, unsigned irq);
bool test_keyboard(uintptr_t base, unsigned irq);
bool test_sound(uintptr_t base, unsigned irq);
bool test_block(uintptr_t base, unsigned irq);
#endif
