#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include "kernel.h"
#include "packfs.h"

/* Packfs resources are immutable. Keep each open file's position and private
 * memory maps independent, so closing a descriptor cannot invalidate a map. */
enum { FIRST_FD = 3, MAX_OPEN = 16 };
struct resource { unsigned char *bytes; size_t size, position; };
static struct resource files[MAX_OPEN];
struct mapping { void *bytes; size_t size; };
static struct mapping maps[MAX_OPEN];

static int fail(int code) { errno = code; return -1; }

static struct resource *resource(int fd)
{
    if (fd >= FIRST_FD && fd < FIRST_FD + MAX_OPEN && files[fd - FIRST_FD].bytes)
        return &files[fd - FIRST_FD];
    errno = EBADF;
    return NULL;
}

int open(const char *name, int flags, ...)
{
    if (!name || !*name) return fail(ENOENT);
    if (flags & (O_ACCMODE | O_CREAT | O_TRUNC | O_APPEND)) return fail(EROFS);
    if (flags != O_RDONLY) return fail(EINVAL);
    int id = 0;
    while (id < MAX_OPEN && files[id].bytes) ++id;
    if (id == MAX_OPEN) return fail(EMFILE);
    size_t size, got;
    if (!packfs_size(name, &size)) return fail(ENOENT);
    unsigned char *bytes = malloc(size ? size : 1);
    if (!bytes) return -1;
    if (!packfs_read(name, bytes, size, &got) || got != size) {
        free(bytes);
        return fail(EIO);
    }
    files[id] = (struct resource){ bytes, size, 0 };
    return id + FIRST_FD;
}

int close(int fd)
{
    struct resource *f = resource(fd);
    if (!f) return -1;
    free(f->bytes);
    *f = (struct resource){0};
    return 0;
}

ssize_t read(int fd, void *buffer, size_t count)
{
    struct resource *f = resource(fd);
    if (!f) return -1;
    if (!buffer && count) return fail(EINVAL);
    if (!count || f->position >= f->size) return 0;
    size_t left = f->size - f->position;
    if (count > left) count = left;
    memcpy(buffer, f->bytes + f->position, count);
    f->position += count;
    return (ssize_t)count;
}

ssize_t write(int fd, const void *buffer, size_t count)
{
    if (fd != 1 && fd != 2) return resource(fd) ? fail(EROFS) : -1;
    if ((!buffer && count) || count > PTRDIFF_MAX) return fail(EINVAL);
    const char *s = buffer;
    for (size_t i = 0; i < count; ++i) uart_putc(s[i]);
    return (ssize_t)count;
}

off_t lseek(int fd, off_t offset, int whence)
{
    struct resource *f = resource(fd);
    if (!f) return -1;
    off_t base, pos;
    switch (whence) {
    case SEEK_SET: base = 0; break;
    case SEEK_CUR: base = (off_t)f->position; break;
    case SEEK_END: base = (off_t)f->size; break;
    default: return fail(EINVAL);
    }
    if (__builtin_add_overflow(base, offset, &pos) || pos < 0) return fail(EINVAL);
    f->position = (size_t)pos;
    return pos;
}

int fstat(int fd, struct stat *info)
{
    struct resource *f = resource(fd);
    if (!f) return -1;
    if (!info) return fail(EINVAL);
    *info = (struct stat){ .st_mode = S_IFREG | 0444, .st_size = (off_t)f->size };
    return 0;
}

int fsync(int fd) { return resource(fd) ? 0 : -1; }
int ftruncate(int fd, off_t len)
{
    if (!resource(fd)) return -1;
    return fail(len < 0 ? EINVAL : EROFS);
}

void *mmap(void *hint, size_t len, int prot, int flags, int fd, off_t offset)
{
    (void)hint;
    struct resource *f = resource(fd);
    if (!f) return MAP_FAILED;
    if ((flags != MAP_SHARED && flags != MAP_PRIVATE) || !len || offset < 0 ||
        (size_t)offset > f->size || len > f->size - (size_t)offset ||
        !(prot & PROT_READ) || (prot & ~(PROT_READ | PROT_WRITE))) {
        fail(EINVAL);
        return MAP_FAILED;
    }
    if (flags == MAP_SHARED && (prot & PROT_WRITE)) {
        fail(EROFS);
        return MAP_FAILED;
    }
    for (int i = 0; i < MAX_OPEN; ++i) {
        if (maps[i].bytes) continue;
        void *copy = malloc(len);
        if (!copy) return MAP_FAILED;
        memcpy(copy, f->bytes + offset, len);
        maps[i] = (struct mapping){copy, len};
        return copy;
    }
    fail(ENOMEM);
    return MAP_FAILED;
}

static struct mapping *mapping(void *bytes, size_t len)
{
    for (int i = 0; i < MAX_OPEN; ++i)
        if (bytes && maps[i].bytes == bytes && maps[i].size == len) return &maps[i];
    fail(EINVAL);
    return NULL;
}

int msync(void *bytes, size_t len, int flags)
{
    if (flags != MS_SYNC && flags != MS_ASYNC) return fail(EINVAL);
    return mapping(bytes, len) ? 0 : -1;
}

int munmap(void *bytes, size_t len)
{
    struct mapping *m = mapping(bytes, len);
    if (!m) return -1;
    free(m->bytes);
    *m = (struct mapping){0};
    return 0;
}

struct kb_file { int fd; };
static FILE out = {1}, err = {2};
FILE *stdout = &out, *stderr = &err;

FILE *fopen(const char *path, const char *mode)
{
    if (!mode || (strcmp(mode, "r") && strcmp(mode, "rb"))) {
        fail(EROFS);
        return NULL;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    FILE *stream = malloc(sizeof(*stream));
    if (!stream) { close(fd); return NULL; }
    stream->fd = fd;
    return stream;
}

int fclose(FILE *stream)
{
    if (!stream || stream == stdout || stream == stderr) return fail(EBADF);
    int rc = close(stream->fd);
    free(stream);
    return rc;
}

char *fgets(char *buffer, int capacity, FILE *stream)
{
    if (!buffer || capacity < 1 || !stream) { fail(EINVAL); return NULL; }
    int n = 0;
    while (n < capacity - 1) {
        ssize_t r = read(stream->fd, buffer + n, 1);
        if (r < 0 || (!r && !n)) return NULL;
        if (!r || buffer[n++] == '\n') break;
    }
    buffer[n] = 0;
    return buffer;
}

size_t fwrite(const void *data, size_t size, size_t count, FILE *stream)
{
    if (!count || !size) return 0;
    if (!stream || size > SIZE_MAX / count) { fail(EINVAL); return 0; }
    ssize_t n = write(stream->fd, data, size * count);
    return n < 0 ? 0 : (size_t)n / size;
}

int fputc(int c, FILE *stream)
{
    unsigned char byte = (unsigned char)c;
    return fwrite(&byte, 1, 1, stream) == 1 ? byte : EOF;
}
