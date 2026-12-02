#include <ctype.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (size_t i = 0; i < n; ++i)
        if (x[i] != y[i]) return (int)x[i] - y[i];
    return 0;
}

void *memmove(void *dst, const void *src, size_t n)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    if ((uintptr_t)d <= (uintptr_t)s) {
        for (size_t i = 0; i < n; ++i) d[i] = s[i];
    } else {
        while (n) { --n; d[n] = s[n]; }
    }
    return dst;
}

size_t strlen(const char *s)
{
    const char *end = s;
    while (*end) ++end;
    return (size_t)(end - s);
}

int strncmp(const char *s, const char *t, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        int delta = (unsigned char)s[i] - (unsigned char)t[i];
        if (delta || !s[i]) return delta;
    }
    return 0;
}

int strcmp(const char *s, const char *t) { return strncmp(s, t, SIZE_MAX); }

int strcasecmp(const char *s, const char *t)
{
    while (*s && tolower((unsigned char)*s) == tolower((unsigned char)*t)) { ++s; ++t; }
    return tolower((unsigned char)*s) - tolower((unsigned char)*t);
}

char *strcpy(char *dst, const char *src)
{
    return memcpy(dst, src, strlen(src) + 1);
}

char *strncpy(char *dst, const char *src, size_t n)
{
    size_t i = 0;
    while (i < n && src[i]) { dst[i] = src[i]; ++i; }
    memset(dst + i, 0, n - i);
    return dst;
}

char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *out = malloc(n);
    if (out) memcpy(out, s, n);
    return out;
}

char *strchr(const char *s, int c)
{
    do { if ((unsigned char)*s == (unsigned char)c) return (char *)s; } while (*s++);
    return NULL;
}

char *strrchr(const char *s, int c)
{
    const char *last = NULL;
    do { if ((unsigned char)*s == (unsigned char)c) last = s; } while (*s++);
    return (char *)last;
}

int isupper(int c) { return c >= 'A' && c <= 'Z'; }
int islower(int c) { return c >= 'a' && c <= 'z'; }
int isdigit(int c) { return c >= '0' && c <= '9'; }
int isalpha(int c) { return isupper(c) || islower(c); }
int isalnum(int c) { return isalpha(c) || isdigit(c); }
int isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
int tolower(int c) { return isupper(c) ? c + ('a' - 'A') : c; }
int toupper(int c) { return islower(c) ? c - ('a' - 'A') : c; }
int isxdigit(int c) { return isdigit(c) || (tolower(c) >= 'a' && tolower(c) <= 'f'); }

/* GNU ctype ABI uses big-endian bit masks and permits signed-char indices.
 * The freestanding headers above call the ASCII predicates directly. */
const unsigned short **__ctype_b_loc(void)
{
    static unsigned short entries[384];
    static const unsigned short *table = entries + 128;
    static bool ready;
    if (!ready) {
        for (int c = 0; c < 128; ++c) {
            int printable = c >= 32 && c <= 126, graph = c > 32 && printable;
            entries[128 + c] = (isupper(c) << 8) | (islower(c) << 9) |
                (isalpha(c) << 10) | (isdigit(c) << 11) | (isxdigit(c) << 12) |
                (isspace(c) << 13) | (printable << 14) | (graph << 15) |
                ((c == ' ' || c == '\t') << 0) | ((!printable) << 1) |
                ((graph && !isalnum(c)) << 2) | (isalnum(c) << 3);
        }
        ready = true;
    }
    return &table;
}
