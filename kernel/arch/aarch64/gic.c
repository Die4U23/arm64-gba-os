#include "kernel.h"
#include "platform.h"

#define GICD 0x08000000u
#define GICC 0x08010000u
#define IRQ_COUNT 128u

static struct {
    void (*handler)(void *);
    void *arg;
} irq_table[IRQ_COUNT];

void gic_init(void)
{
    mmio_write32(GICD, 0);
    mmio_write32(GICC + 4, 0xff);  /* admit all interrupt priorities */
    mmio_write32(GICC, 1);
    mmio_write32(GICD, 1);
    __asm__ volatile("dsb sy; isb" ::: "memory");
}

void irq_set_priority(unsigned irq, uint8_t priority)
{
    if (irq >= IRQ_COUNT) {
        kprintf("ERROR unsupported priority IRQ %u\n", irq);
        psci_system_off();
    }
    __asm__ volatile("dmb oshst" ::: "memory");
    *(volatile uint8_t *)(uintptr_t)(GICD + 0x400 + irq) = priority;
    __asm__ volatile("dsb sy" ::: "memory");
}

void irq_set(unsigned irq, void (*fn)(void *), void *arg)
{
    if (irq < 16 || irq >= IRQ_COUNT || !fn) {
        kprintf("ERROR unsupported IRQ %u\n", irq);
        psci_system_off();
    }

    irq_table[irq].arg = arg;
    irq_table[irq].handler = fn;
    /* QEMU virt advertises rising-edge SPIs for the virtio-mmio transports. */
    if (irq >= 32) {
        uintptr_t cfg = GICD + 0xc00 + 4 * (irq / 16);
        unsigned edge = 2u << ((irq % 16) * 2);
        mmio_write32(cfg, mmio_read32(cfg) | edge);
        *(volatile uint8_t *)(uintptr_t)(GICD + 0x800 + irq) = 1;
    }
    irq_set_priority(irq, 0x80);
    mmio_write32(GICD + 0x100 + 4 * (irq / 32), 1u << (irq % 32));
    __asm__ volatile("dsb sy" ::: "memory");
}

void gic_handle_irq(void)
{
    uint32_t iar = mmio_read32(GICC + 0x0c);
    unsigned irq = iar & 0x3ffu;
    if (irq >= 1020)
        return;
    if (irq < IRQ_COUNT && irq_table[irq].handler)
        irq_table[irq].handler(irq_table[irq].arg);
    else {
        kprintf("ERROR unexpected IRQ %u\n", irq);
        psci_system_off();
    }
    __asm__ volatile("dsb sy" ::: "memory");
    mmio_write32(GICC + 0x10, iar);
}
