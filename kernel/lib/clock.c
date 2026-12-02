#include <errno.h>
#include <limits.h>
#include <locale.h>
#include <string.h>
#include <time.h>
#include "platform.h"

/* The guest has a monotonically advancing UTC epoch, with time zero at boot. */
time_t time(time_t *result)
{
    time_t now = (time_t)(time_us() / 1000000);
    if (result) *result = now;
    return now;
}

static int64_t floor_div(int64_t x, int64_t divisor)
{
    return x / divisor - (x % divisor < 0);
}

/* March-based years put leap day at the end of a 400-year Gregorian cycle. */
static int64_t civil_days(int64_t year, unsigned month, int day)
{
    year -= month <= 2;
    int64_t era = floor_div(year, 400);
    int64_t y = year - era * 400;
    int64_t m = month > 2 ? month - 3 : month + 9;
    return era * 146097 + y * 365 + y / 4 - y / 100 + (153 * m + 2) / 5 + day - 1 - 719468;
}

struct tm *localtime_r(const time_t *stamp, struct tm *out)
{
    if (!stamp || !out) { errno = EINVAL; return NULL; }
    int64_t days = floor_div(*stamp, 86400);
    int sec = (int)(*stamp % 86400);
    if (sec < 0) sec += 86400;
    int64_t shifted = days + 719468;
    int64_t era = floor_div(shifted, 146097);
    int64_t d = shifted - era * 146097;
    int64_t year_in_era = (d - d / 1460 + d / 36524 - d / 146096) / 365;
    int64_t year = year_in_era + era * 400;
    int64_t doy = d - (365 * year_in_era + year_in_era / 4 - year_in_era / 100);
    int march_month = (int)((5 * doy + 2) / 153);
    int day = (int)(doy - (153 * march_month + 2) / 5 + 1);
    int month = march_month + (march_month < 10 ? 3 : -9);
    year += month <= 2;
    if (year - 1900 > INT_MAX || year - 1900 < INT_MIN) { errno = ERANGE; return NULL; }
    int weekday = (int)((days + 4) % 7);
    *out = (struct tm){
        .tm_sec = sec % 60, .tm_min = sec / 60 % 60, .tm_hour = sec / 3600,
        .tm_year = (int)(year - 1900), .tm_mon = month - 1, .tm_mday = day,
        .tm_yday = (int)(days - civil_days(year, 1, 1)), .tm_wday = weekday < 0 ? weekday + 7 : weekday
    };
    return out;
}

time_t mktime(struct tm *parts)
{
    if (!parts) { errno = EINVAL; return -1; }
    int64_t extra_years = floor_div(parts->tm_mon, 12);
    int64_t year = (int64_t)parts->tm_year + 1900 + extra_years;
    unsigned month = (unsigned)(parts->tm_mon - extra_years * 12 + 1);
    time_t stamp = civil_days(year, month, parts->tm_mday) * 86400 +
                   (int64_t)parts->tm_hour * 3600 + (int64_t)parts->tm_min * 60 + parts->tm_sec;
    return localtime_r(&stamp, parts) ? stamp : -1;
}

struct kb_locale { char decimal_point; };
static struct kb_locale c_locale = {'.'};

locale_t newlocale(int mask, const char *name, locale_t base)
{
    if (mask < 0 || (mask & ~LC_NUMERIC_MASK) || (base && base != &c_locale)) {
        errno = EINVAL;
        return NULL;
    }
    if (!name || (*name && strcmp(name, "C") && strcmp(name, "POSIX"))) {
        errno = ENOENT;
        return NULL;
    }
    return &c_locale;
}
void freelocale(locale_t locale) { (void)locale; /* The immutable C locale has static lifetime. */ }
locale_t uselocale(locale_t locale)
{
    if (locale && locale != &c_locale) { errno = EINVAL; return NULL; }
    return &c_locale;
}
