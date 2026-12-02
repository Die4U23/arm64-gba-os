#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include "kernel.h"
#include "platform.h"

int *__errno_location(void) { static int error; return &error; }
void *malloc(size_t n) { void *p = kmalloc(n); if (!p && n) errno = ENOMEM; return p; }
void *calloc(size_t n, size_t size) { void *p = kcalloc(n, size); if (!p && n && size) errno = ENOMEM; return p; }
void *realloc(void *old, size_t n) { void *p = krealloc(old, n); if (!p && n) errno = ENOMEM; return p; }
void free(void *p) { kfree(p); }
int abs(int v) { return v < 0 ? -v : v; }
div_t div(int n, int d) { return (div_t){ n / d, n % d }; }

_Noreturn void kpanic(const char *message)
{
    kprintf("PANIC %s\n", message);
    psci_system_off();
}
_Noreturn void abort(void) { kpanic("abort"); }
_Noreturn void __assert_fail(const char *expr, const char *file, unsigned line, const char *fn)
{
    kprintf("%s:%u %s: ", file, line, fn);
    kpanic(expr);
}

static unsigned digit(unsigned char c)
{
    if (isdigit(c)) return c - '0';
    if (isalpha(c)) return tolower(c) - 'a' + 10;
    return 36;
}

static unsigned long integer(const char *s, char **end, int base, bool signed_result,
                             bool *negative, bool *overflow)
{
    const char *p = s;
    if (end) *end = (char *)s;
    if (base < 0 || base == 1 || base > 36) { errno = EINVAL; return 0; }
    while (isspace((unsigned char)*p)) ++p;
    *negative = *p == '-';
    if (*p == '+' || *p == '-') ++p;
    if ((*p == '0') && (base == 0 || base == 16) && tolower(p[1]) == 'x' && isxdigit(p[2])) {
        base = 16; p += 2;
    } else if (!base) {
        base = *p == '0' ? 8 : 10;
    }
    unsigned long max = signed_result ? (unsigned long)LONG_MAX + *negative : ULONG_MAX;
    unsigned long value = 0;
    const char *start = p;
    for (unsigned d; (d = digit((unsigned char)*p)) < (unsigned)base; ++p) {
        if (value > (max - d) / (unsigned)base) *overflow = true;
        if (!*overflow) value = value * (unsigned)base + d;
    }
    if (p != start && end) *end = (char *)p;
    if (*overflow) { errno = ERANGE; return max; }
    return value;
}

long strtol(const char *s, char **end, int base)
{
    bool neg = false, over = false;
    unsigned long n = integer(s, end, base, true, &neg, &over);
    if (!neg) return (long)n;
    return n == (unsigned long)LONG_MAX + 1 ? LONG_MIN : -(long)n;
}
unsigned long strtoul(const char *s, char **end, int base)
{
    bool neg = false, over = false;
    unsigned long n = integer(s, end, base, false, &neg, &over);
    return neg && !over ? 0UL - n : n;
}

/* Decimal C-locale configuration values, including an optional exponent. */
float strtof(const char *s, char **end)
{
    const char *p = s;
    if (end) *end = (char *)s;
    while (isspace((unsigned char)*p)) ++p;
    bool negative = *p == '-';
    if (*p == '+' || *p == '-') ++p;
    bool any = false, fraction = false;
    double value = 0;
    int exponent = 0;
    while (isdigit((unsigned char)*p) || (*p == '.' && !fraction)) {
        if (*p == '.') { fraction = true; ++p; continue; }
        unsigned d = *p++ - '0';
        any = true;
        if (value < 1e16) { value = value * 10 + d; if (fraction && exponent > -10000) --exponent; }
        else if (!fraction && exponent < 10000) ++exponent;
    }
    if (!any) return 0;
    if (tolower((unsigned char)*p) == 'e') {
        const char *q = p + 1;
        bool minus = *q == '-';
        if (*q == '+' || *q == '-') ++q;
        if (isdigit((unsigned char)*q)) {
            int e = 0;
            while (isdigit((unsigned char)*q)) { if (e < 10000) e = e * 10 + *q - '0'; ++q; }
            exponent += minus ? -e : e;
            p = q;
        }
    }
    if (end) *end = (char *)p;
    if (value != 0) {
        if (exponent > 50) value = __builtin_inff();
        else if (exponent < -80) { value = 0; errno = ERANGE; }
        else {
            while (exponent > 0) { value *= 10; --exponent; }
            while (exponent < 0) { value *= 0.1; ++exponent; }
        }
        if (__builtin_isinf((float)value) || (float)value == 0) errno = ERANGE;
    }
    return (float)(negative ? -value : value);
}

static void swap(unsigned char *a, unsigned char *b, size_t n)
{
    while (n--) { unsigned char x = *a; *a++ = *b; *b++ = x; }
}
static void sift(unsigned char *base, size_t i, size_t n, size_t width,
                 int (*cmp)(const void *, const void *))
{
    while (i < n / 2) {
        size_t child = 2 * i + 1;
        if (child + 1 < n && cmp(base + child * width, base + (child + 1) * width) < 0) ++child;
        if (cmp(base + i * width, base + child * width) >= 0) break;
        swap(base + i * width, base + child * width, width);
        i = child;
    }
}
void qsort(void *data, size_t n, size_t width, int (*cmp)(const void *, const void *))
{
    if (n < 2 || !width || n > SIZE_MAX / width) return;
    unsigned char *base = data;
    for (size_t i = n / 2; i; --i) sift(base, i - 1, n, width, cmp);
    while (--n) { swap(base, base + n * width, width); sift(base, 0, n, width, cmp); }
}
