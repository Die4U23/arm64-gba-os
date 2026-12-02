#ifndef KB_LIBC_LOCALE_H
#define KB_LIBC_LOCALE_H
typedef struct kb_locale *locale_t;
#define LC_NUMERIC 1
#define LC_NUMERIC_MASK (1 << LC_NUMERIC)
locale_t newlocale(int, const char *, locale_t);
void freelocale(locale_t);
locale_t uselocale(locale_t);
#endif
