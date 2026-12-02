#include "kernel.h"
#include "platform.h"

#define DESC_BLOCK  1u
#define ACCESSED    (1u << 10)
#define INNER_SHARE (3u << 8)
#define NO_EXEC     ((1ull << 53) | (1ull << 54))
#define T01_FAULT_VA ((uintptr_t)0x80000000u)

static uint64_t l1[512] __attribute__((aligned(4096)));
extern char exception_vectors[];
extern void test_fault_load(const void *addr), test_fault_resume(void);
extern void gic_init(void), memory_init(void);
static volatile unsigned fault_count;

void platform_init(void)
{
    uintptr_t vectors = (uintptr_t)exception_vectors;
    __asm__ volatile("msr vbar_el1, %0; isb" :: "r"(vectors) : "memory");

    /* A 39-bit lower VA with 4 KiB granules starts its walk at L1.
       Each valid block describes 1 GiB with PA equal to VA. */
    l1[0] = DESC_BLOCK | ACCESSED | NO_EXEC;                        /* attr 0: Device-nGnRnE */
    l1[1] = 0x40000000u | DESC_BLOCK | ACCESSED | INNER_SHARE | 4u; /* attr 1: normal WBWA */
    const uint64_t mair = 0xff00;
    const uint64_t tcr = 25u | (1u << 8) | (1u << 10) | (3u << 12) |
                         (1u << 23) | (2ull << 32); /* EPD1; 40-bit PA */
    __asm__ volatile("dsb sy; msr mair_el1, %0; msr tcr_el1, %1; "
                     "msr ttbr0_el1, %2; isb; tlbi vmalle1; dsb sy; isb"
                     :: "r"(mair), "r"(tcr), "r"((uintptr_t)l1) : "memory");
    uint64_t sctlr;
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= (1u << 12) | (1u << 2) | 1u; /* I-cache, D-cache, stage 1 */
    __asm__ volatile("msr sctlr_el1, %0; isb" :: "r"(sctlr) : "memory");

    memory_init();
    gic_init();
    __asm__ volatile("msr daifclr, #2; isb" ::: "memory");
}

uintptr_t sync_exception(uint64_t esr, uintptr_t far, uintptr_t elr)
{
    unsigned ec = (unsigned)(esr >> 26) & 0x3fu, dfsc = esr & 0x3fu;
    if (ec == 0x25 && dfsc == 0x05 && far == T01_FAULT_VA &&
        elr == (uintptr_t)test_fault_load) {
        ++fault_count;
        kprintf("T01 EL1 translation fault ESR=0x%x FAR=%p\n", (unsigned)esr, (void *)far);
        return (uintptr_t)test_fault_resume;
    }
    kprintf("ERROR synchronous exception ESR=0x%x FAR=%p ELR=%p\n",
            (unsigned)esr, (void *)far, (void *)elr);
    psci_system_off();
}

void unexpected_exception(void)
{
    kprintf("ERROR unexpected exception vector\n");
    psci_system_off();
}

bool test_t01(void)
{
    volatile uint64_t word = 0;
    word = 0xabc123u;
    if (word != 0xabc123u)
        return false;
    unsigned previous = fault_count;
    test_fault_load((const void *)T01_FAULT_VA);
    return fault_count == previous + 1;
}
