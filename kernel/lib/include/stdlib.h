#ifndef KB_LIBC_STDLIB_H
#define KB_LIBC_STDLIB_H
#include <stddef.h>
typedef struct { int quot, rem; } div_t;
void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void free(void *);
_Noreturn void abort(void);
int abs(int);
div_t div(int, int);
long strtol(const char *, char **, int);
unsigned long strtoul(const char *, char **, int);
float strtof(const char *, char **);
void qsort(void *, size_t, size_t, int (*)(const void *, const void *));
#endif
