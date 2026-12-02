#include "kernel.h"
#include "platform.h"
#include "pmm.h"
#include "heap.h"
#include "sched.h"

#define HEAP_BYTES (48u * 1024u * 1024u)
#define ALIGNMENT 16u

struct heap_block {
    size_t size;
    struct heap_block *next;
    bool available;
} __attribute__((aligned(ALIGNMENT)));
static struct heap_pool kernel_heap;

bool heap_init(struct heap_pool *pool, void *memory, size_t capacity)
{
    if (!memory || ((uintptr_t)memory % ALIGNMENT) ||
        capacity < sizeof(struct heap_block) + ALIGNMENT)
        return false;
    pool->first = memory;
    pool->first->size = (capacity & ~(size_t)(ALIGNMENT - 1)) - sizeof(*pool->first);
    pool->first->next = NULL;
    pool->first->available = true;
    return true;
}

void memory_init(void)
{
    pmm_init();
    void *memory = alloc_pages(HEAP_BYTES / PAGE_SIZE);
    if (!heap_init(&kernel_heap, memory, HEAP_BYTES)) {
        kprintf("ERROR cannot allocate kernel heap\n");
        psci_system_off();
    }
}

static void *alloc_locked(struct heap_pool *pool, size_t size)
{
    if (!size || size > SIZE_MAX - (ALIGNMENT - 1))
        return NULL;
    size = (size + ALIGNMENT - 1) & ~(size_t)(ALIGNMENT - 1);
    for (struct heap_block *b = pool->first; b; b = b->next) {
        if (!b->available || b->size < size)
            continue;
        if (b->size - size >= sizeof(*b) + ALIGNMENT) {
            struct heap_block *tail = (struct heap_block *)((char *)(b + 1) + size);
            tail->size = b->size - size - sizeof(*b);
            tail->available = true;
            tail->next = b->next;
            b->next = tail;
            b->size = size;
        }
        b->available = false;
        return b + 1;
    }
    return NULL;
}

void *heap_alloc(struct heap_pool *pool, size_t size)
{
    uint64_t flags = irq_save();
    void *address = alloc_locked(pool, size);
    irq_restore(flags);
    return address;
}

void heap_free(struct heap_pool *pool, void *address)
{
    if (!address)
        return;
    uint64_t flags = irq_save();
    ((struct heap_block *)address - 1)->available = true;
    for (struct heap_block *b = pool->first; b && b->next; ) {
        if (b->available && b->next->available) {
            b->size += sizeof(*b) + b->next->size;
            b->next = b->next->next;
        } else {
            b = b->next;
        }
    }
    irq_restore(flags);
}

void *kmalloc(size_t size)
{
    return heap_alloc(&kernel_heap, size);
}

size_t heap_bytes_in_use(void)
{
    uint64_t flags = irq_save();
    size_t total = 0;
    for (struct heap_block *b = kernel_heap.first; b; b = b->next)
        if (!b->available) total += b->size;
    irq_restore(flags);
    return total;
}

void kfree(void *address)
{
    heap_free(&kernel_heap, address);
}

void *kcalloc(size_t count, size_t size)
{
    if (!count || size > SIZE_MAX / count)
        return NULL;
    size_t bytes = count * size;
    unsigned char *p = kmalloc(bytes);
    if (p) {
        for (size_t i = 0; i < bytes; ++i)
            p[i] = 0;
    }
    return p;
}

void *krealloc(void *address, size_t size)
{
    if (!address)
        return kmalloc(size);
    if (!size) {
        kfree(address);
        return NULL;
    }
    size_t previous = ((struct heap_block *)address - 1)->size;
    if (size <= previous)
        return address;
    unsigned char *p = kmalloc(size);
    if (p) {
        for (size_t i = 0; i < previous; ++i)
            p[i] = ((unsigned char *)address)[i];
        kfree(address);
    }
    return p;
}
