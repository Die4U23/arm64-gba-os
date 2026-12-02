#include "kernel.h"
#include "platform.h"
#include "pmm.h"
#include "heap.h"

bool test_t02(void)
{
    unsigned char *a = kcalloc(128, 1), *b = kmalloc(128);
    bool pass = a && b && a != b;
    if (pass) {
        for (size_t i = 0; i < 128; ++i) {
            pass = pass && a[i] == 0;
            a[i] = (unsigned char)i;
            b[i] = (unsigned char)~i;
        }
        unsigned char *larger = krealloc(a, 512);
        if (larger)
            a = larger;
        pass = pass && larger && !krealloc(a, SIZE_MAX) && !kcalloc(SIZE_MAX, 2);
        for (size_t i = 0; i < 128; ++i)
            pass = pass && a[i] == (unsigned char)i && b[i] == (unsigned char)~i;
    }
    kfree(a);
    kfree(b);

    /* A separately allocated physical page backs this small instance of the
       production allocator. The regular kernel heap remains live throughout. */
    struct heap_pool pool;
    void *pool_page = alloc_pages(1);
    if (!heap_init(&pool, pool_page, PAGE_SIZE)) {
        free_pages(pool_page, 1);
        return false;
    }
    void **held = NULL, **p;
    unsigned chunks = 0;
    const size_t chunk = 224;
    while ((p = heap_alloc(&pool, chunk)) != NULL) {
        pass = pass && (uintptr_t)p >= (uintptr_t)pool_page &&
               (uintptr_t)p + chunk <= (uintptr_t)pool_page + PAGE_SIZE;
        *p = held;
        held = p;
        ++chunks;
    }
    unsigned char *ordinary = kmalloc(chunk);
    bool kernel_ok = ordinary != NULL;
    if (ordinary) {
        ordinary[0] = 0x3c;
        ordinary[chunk - 1] = 0xc3;
        kernel_ok = ordinary[0] == 0x3c && ordinary[chunk - 1] == 0xc3;
    }
    while (held) {
        p = *held;
        heap_free(&pool, held);
        held = p;
    }
    void *again = heap_alloc(&pool, PAGE_SIZE / 2);
    pass = pass && chunks && kernel_ok && again;
    heap_free(&pool, again);
    kfree(ordinary);
    free_pages(pool_page, 1);
    void *pages = alloc_pages(2);
    pass = pass && pages && !((uintptr_t)pages & (PAGE_SIZE - 1));
    free_pages(pages, 2);
    void *reused = alloc_pages(2);
    pass = pass && reused == pages;
    free_pages(reused, 2);
    kprintf("T02 isolated %u-byte pool OOM at %u x %u; kernel_heap=%s; reuse=%s\n",
            PAGE_SIZE, chunks, (unsigned)chunk, kernel_ok ? "ok" : "failed",
            again ? "ok" : "failed");
    return pass;
}
