#ifndef KERNBOY_BLK_H
#define KERNBOY_BLK_H
#include <stdbool.h>
#include <stdint.h>
enum { SECTOR_SIZE = 512 };
bool blk_init(uintptr_t base, unsigned irq);
uint64_t blk_capacity(void);
uint64_t blk_write_count(void);
bool blk_read(uint64_t sector, void *data);
bool blk_write(uint64_t sector, const void *data);
#endif
