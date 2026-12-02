#ifndef KERNBOY_PMM_H
#define KERNBOY_PMM_H

#include <stddef.h>
#define PAGE_SIZE 4096u
void pmm_init(void);
void *alloc_pages(size_t count);
void free_pages(void *address, size_t count);

#endif
