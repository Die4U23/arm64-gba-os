#ifndef KERNBOY_HEAP_H
#define KERNBOY_HEAP_H

#include <stdbool.h>
#include <stddef.h>

struct heap_block;
size_t heap_bytes_in_use(void);
struct heap_pool {
    struct heap_block *first;
};

bool heap_init(struct heap_pool *pool, void *memory, size_t capacity);
void *heap_alloc(struct heap_pool *pool, size_t size);
void heap_free(struct heap_pool *pool, void *address);

#endif
