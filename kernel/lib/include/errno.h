#ifndef KB_LIBC_ERRNO_H
#define KB_LIBC_ERRNO_H
#define ENOENT 2
#define EIO 5
#define EBADF 9
#define ENOMEM 12
#define EACCES 13
#define EINVAL 22
#define EMFILE 24
#define EROFS 30
#define ERANGE 34
#define ENOSYS 38
int *__errno_location(void);
#define errno (*__errno_location())
#endif
