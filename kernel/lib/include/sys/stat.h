#ifndef KB_LIBC_SYS_STAT_H
#define KB_LIBC_SYS_STAT_H
#include <sys/types.h>
#define S_IFDIR 0040000
#define S_IFREG 0100000
struct stat { mode_t st_mode; off_t st_size; };
int fstat(int, struct stat *);
#endif
