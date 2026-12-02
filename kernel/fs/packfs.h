#ifndef KERNBOY_PACKFS_H
#define KERNBOY_PACKFS_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
bool packfs_mount(void);
bool packfs_size(const char *name, size_t *length);
bool packfs_read(const char *name, void *data, size_t capacity, size_t *length);
bool packfs_save_slot(uint32_t *sector, uint32_t *count);
size_t packfs_slot_size(void);
bool packfs_slot_read(size_t offset, void *buffer, size_t size);
bool packfs_slot_write(const void *record, size_t size);
#endif
