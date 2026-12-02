#ifndef KB_LIBC_SYS_MMAN_H
#define KB_LIBC_SYS_MMAN_H
#include <sys/types.h>
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_SHARED 1
#define MAP_PRIVATE 2
#define MS_ASYNC 1
#define MS_SYNC 4
#define MAP_FAILED ((void *)-1)
void *mmap(void *, size_t, int, int, int, off_t);
int msync(void *, size_t, int);
int munmap(void *, size_t);
#endif
