#ifndef KB_LIBC_UNISTD_H
#define KB_LIBC_UNISTD_H
#include <sys/types.h>
#define _POSIX_MAPPED_FILES 1
int close(int);
ssize_t read(int, void *, size_t);
ssize_t write(int, const void *, size_t);
off_t lseek(int, off_t, int);
int fsync(int);
int ftruncate(int, off_t);
#endif
