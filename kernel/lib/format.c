#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <limits.h>
#include <ctype.h>
#include <stdbool.h>

struct output { char *buf; size_t cap, count; FILE *stream; };

static void put(struct output *out, const char *s, size_t len)
{
    if (out->stream) fwrite(s, 1, len, out->stream);
    else if (out->count < out->cap) {
        size_t room = out->cap - out->count - 1;
        memcpy(out->buf + out->count, s, len < room ? len : room);
    }
    out->count += len;
}

static void pad(struct output *out, int n, char c)
{
    char chunk[32];
    memset(chunk, c, sizeof chunk);
    while (n > 0) {
        int k = n < (int)sizeof chunk ? n : (int)sizeof chunk;
        put(out, chunk, (size_t)k);
        n -= k;
    }
}

static int decimal(const char **p)
{
    int n = 0;
    while (**p >= '0' && **p <= '9') {
        if (n <= (INT_MAX - 9) / 10) n = n * 10 + (**p - '0');
        ++*p;
    }
    return n;
}

/* General decimal notation used by mGBA's configuration formatter. */
static size_t general(char *dst, double x, int precision, bool upper, bool alternate)
{
    if (__builtin_isnan(x) || __builtin_isinf(x)) {
        const char *word = __builtin_isnan(x) ? (upper ? "NAN" : "nan") : (upper ? "INF" : "inf");
        memcpy(dst, word, 3);
        return 3;
    }
    if (!precision) precision = 1;
    if (precision > 17) precision = 17;
    int exponent = 0;
    if (x) {
        while (x >= 10) { x /= 10; ++exponent; }
        while (x < 1) { x *= 10; --exponent; }
    }
    char digits[17];
    for (int i = 0; i < precision; ++i) {
        int d = (int)x;
        digits[i] = '0' + d;
        x = (x - d) * 10;
    }
    if (x >= 5) {
        int i = precision - 1;
        while (i >= 0 && digits[i] == '9') digits[i--] = '0';
        if (i >= 0) ++digits[i];
        else { digits[0] = '1'; ++exponent; }
    }
    bool scientific = exponent < -4 || exponent >= precision;
    if (!alternate) while (precision > 1 && digits[precision - 1] == '0') --precision;
    char *p = dst;
    if (scientific) {
        *p++ = digits[0];
        if (precision > 1 || alternate) *p++ = '.';
        for (int i = 1; i < precision; ++i) *p++ = digits[i];
        *p++ = upper ? 'E' : 'e';
        *p++ = exponent < 0 ? '-' : '+';
        int e = exponent < 0 ? -exponent : exponent;
        if (e >= 100) *p++ = '0' + e / 100;
        *p++ = '0' + e / 10 % 10;
        *p++ = '0' + e % 10;
    } else {
        if (exponent < 0) *p++ = '0';
        for (int i = 0; i <= exponent; ++i) *p++ = i < precision ? digits[i] : '0';
        if (alternate || exponent + 1 < precision) *p++ = '.';
        for (int i = exponent + 1; i < precision; ++i) *p++ = i < 0 ? '0' : digits[i];
    }
    return (size_t)(p - dst);
}

static int format(struct output *out, const char *fmt, va_list ap)
{
    while (*fmt) {
        const char *start = fmt;
        while (*fmt && *fmt != '%') ++fmt;
        put(out, start, (size_t)(fmt - start));
        if (!*fmt++) break;
        bool left = false, zero = false, alternate = false;
        char sign = 0;
        for (;;) {
            if (*fmt == '-') left = true;
            else if (*fmt == '0') zero = true;
            else if (*fmt == '#') alternate = true;
            else if (*fmt == '+') sign = '+';
            else if (*fmt == ' ') { if (!sign) sign = ' '; }
            else break;
            ++fmt;
        }
        int width, prec = -1;
        if (*fmt == '*') { width = va_arg(ap, int); ++fmt; }
        else width = decimal(&fmt);
        if (width < 0) { left = true; width = width == INT_MIN ? INT_MAX : -width; }
        if (*fmt == '.') {
            ++fmt;
            if (*fmt == '*') { prec = va_arg(ap, int); ++fmt; }
            else prec = decimal(&fmt);
        }
        char length = 0;
        if (*fmt && strchr("zltjh", *fmt)) {
            length = *fmt++;
            if ((length == 'h' || length == 'l') && *fmt == length) {
                length = length == 'l' ? 'L' : 'H'; ++fmt;
            }
        }
        char c = *fmt;
        if (!c) break;
        ++fmt;
        char tmp[72], prefix[3];
        const char *s = tmp;
        int p = 0, zeros = 0;
        size_t n = 0;
        if (c == 's') {
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            while ((prec < 0 || n < (size_t)prec) && s[n]) ++n;
            zero = false;
        } else if (c == 'c' || c == '%') {
            tmp[0] = c == '%' ? '%' : (char)va_arg(ap, int);
            n = 1; zero = false;
        } else if (c == 'g' || c == 'G') {
            double x = va_arg(ap, double);
            if (__builtin_signbit(x)) { x = -x; sign = '-'; }
            if (sign) prefix[p++] = sign;
            n = general(tmp, x, prec < 0 ? 6 : prec, c == 'G', alternate);
        } else if (strchr("diuoxXp", c)) {
            uint64_t u;
            if (c == 'd' || c == 'i') {
                int64_t v;
                if (length == 'L' || length == 'j') v = va_arg(ap, long long);
                else if (length == 'l' || length == 'z' || length == 't') v = va_arg(ap, long);
                else { v = va_arg(ap, int); if (length == 'h') v = (short)v; if (length == 'H') v = (signed char)v; }
                if (v < 0) sign = '-';
                if (sign) prefix[p++] = sign;
                u = v < 0 ? 0 - (uint64_t)v : (uint64_t)v;
            } else if (c == 'p') u = (uintptr_t)va_arg(ap, void *);
            else if (length == 'L' || length == 'j') u = va_arg(ap, unsigned long long);
            else if (length == 'l' || length == 'z' || length == 't') u = va_arg(ap, unsigned long);
            else { u = va_arg(ap, unsigned); if (length == 'h') u = (unsigned short)u; if (length == 'H') u = (unsigned char)u; }
            unsigned base = c == 'o' ? 8 : strchr("xXp", c) ? 16 : 10;
            if (c == 'p' || (alternate && base == 16 && u)) {
                prefix[p++] = '0'; prefix[p++] = c == 'X' ? 'X' : 'x';
            }
            const char *alphabet = c == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
            char *q = tmp + sizeof tmp;
            if (u || prec != 0) do { *--q = alphabet[u % base]; u /= base; } while (u);
            n = (size_t)(tmp + sizeof tmp - q); s = q;
            if (alternate && base == 8 && (!n || *q != '0') && prec <= (int)n) prec = (int)n + 1;
            if (prec >= 0) { zero = false; zeros = prec > (int)n ? prec - (int)n : 0; }
        } else {
            return -1;
        }
        int gap = width > (int)n + p + zeros ? width - (int)n - p - zeros : 0;
        if (!left && !zero) pad(out, gap, ' ');
        put(out, prefix, (size_t)p);
        if (!left && zero) pad(out, gap, '0');
        pad(out, zeros, '0');
        put(out, s, n);
        if (left) pad(out, gap, ' ');
    }
    return out->count > INT_MAX ? -1 : (int)out->count;
}

int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap)
{
    struct output out = {buf, n, 0, NULL};
    int result = format(&out, fmt, ap);
    if (n) buf[out.count < n ? out.count : n-1] = 0;
    return result;
}
int snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int ret = vsnprintf(buf, n, fmt, ap); va_end(ap); return ret;
}
int sprintf(char *buf, const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int ret = vsnprintf(buf, SIZE_MAX, fmt, ap); va_end(ap); return ret;
}
int vfprintf(FILE *stream, const char *fmt, va_list ap)
{
    struct output out = {NULL, 0, 0, stream};
    return format(&out, fmt, ap);
}
int vprintf(const char *fmt, va_list ap) { return vfprintf(stdout, fmt, ap); }
int printf(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    int ret = vprintf(fmt, ap); va_end(ap); return ret;
}

/* VFS save-name parsing uses an unsigned index, a literal suffix, then %n. */
static int scan_name(const char *input, const char *fmt, va_list ap)
{
    const char *p = input;
    int assigned = 0;
    while (*fmt) {
        if (isspace((unsigned char)*fmt)) {
            ++fmt;
            while (isspace((unsigned char)*p)) ++p;
        } else if (*fmt != '%' || fmt[1] == '%') {
            if (*fmt == '%') ++fmt;
            if (*p != *fmt) break;
            ++p; ++fmt;
        } else {
            ++fmt;
            if (*fmt == 'n') { *va_arg(ap, int *) = (int)(p-input); ++fmt; continue; }
            if (*fmt != 'u') break;
            ++fmt;
            while (isspace((unsigned char)*p)) ++p;
            if (!*p) return assigned ? assigned : EOF;
            bool neg = *p == '-';
            if (neg || *p == '+') ++p;
            if (*p < '0' || *p > '9') break;
            unsigned v = 0;
            do { v = 10*v + (unsigned)(*p++ - '0'); } while (*p >= '0' && *p <= '9');
            *va_arg(ap, unsigned *) = neg ? 0u-v : v;
            ++assigned;
        }
    }
    return assigned;
}
#define SCANNER(name) int name(const char *s, const char *fmt, ...) { \
    va_list ap; va_start(ap, fmt); int r = scan_name(s,fmt,ap); va_end(ap); return r; }
SCANNER(sscanf)
SCANNER(__isoc99_sscanf)
