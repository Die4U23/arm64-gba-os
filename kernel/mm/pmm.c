#include <stdint.h>
#include "pmm.h"
#include "sched.h"

#define RAM_BASE 0x40000000u
#define RAM_SIZE (256u * 1024u * 1024u)
#define PAGE_COUNT (RAM_SIZE / PAGE_SIZE)

static uint64_t occupied[PAGE_COUNT / 64];
static size_t first_page;
extern char __stack_top[];

void pmm_init(void)
{
    /* Kernel, stack, DTB and QEMU's ELF boot area all precede first_page. */
    first_page = ((uintptr_t)__stack_top - RAM_BASE + PAGE_SIZE - 1) / PAGE_SIZE;
}

static void *alloc_locked(size_t count)
{
    if (!count || count > PAGE_COUNT - first_page)
        return NULL;
    size_t run = 0;
    for (size_t i = first_page; i < PAGE_COUNT; ++i) {
        if (occupied[i / 64] & (1ull << (i % 64))) {
            run = 0;
            continue;
        }
        if (++run == count) {
            size_t start = i + 1 - count;
            for (size_t j = start; j <= i; ++j)
                occupied[j / 64] |= 1ull << (j % 64);
            return (void *)((uintptr_t)RAM_BASE + start * PAGE_SIZE);
        }
    }
    return NULL;
}

void *alloc_pages(size_t count)
{
    uint64_t flags = irq_save();
    void *address = alloc_locked(count);
    irq_restore(flags);
    return address;
}

void free_pages(void *address, size_t count)
{
    uintptr_t base = (uintptr_t)address;
    if (base < RAM_BASE || (base & (PAGE_SIZE - 1)))
        return;
    size_t start = (base - RAM_BASE) / PAGE_SIZE;
    if (start < first_page || start >= PAGE_COUNT || count > PAGE_COUNT - start)
        return;
    uint64_t flags = irq_save();
    for (size_t i = start; i < start + count; ++i)
        occupied[i / 64] &= ~(1ull << (i % 64));
    irq_restore(flags);
}
