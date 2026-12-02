#include <math.h>
#include <stdbool.h>
#include <stdint.h>

/* For the BIOS trig table, and for all finite binary32 inputs, reduce x to
 * the nearest quadrant. Fixed-point 2/pi retains fractional bits even at
 * the largest binary32 exponent. */
static unsigned product_bit(const uint32_t product[7], unsigned n)
{
    return n < 224 ? (product[n / 32] >> (n % 32)) & 1u : 0;
}

static unsigned quadrant(float x, double *angle)
{
    if (x <= 0.7853981633974483) { *angle = x; return 0; }
    union { float value; uint32_t bits; } f = {x};
    unsigned exponent = f.bits >> 23;
    uint32_t mantissa = (f.bits & 0x7fffff) | 0x800000;
    /* floor(2/pi * 2^192), least significant limb first */
    static const uint32_t inverse[6] = {
        0x3c439041, 0xdb629599, 0xf534ddc0, 0xfc2757d1, 0x4e441529, 0xa2f9836e
    };
    uint32_t product[7];
    uint64_t carry = 0;
    for (unsigned i = 0; i < 6; ++i) {
        uint64_t limb = (uint64_t)mantissa * inverse[i] + carry;
        product[i] = (uint32_t)limb;
        carry = limb >> 32;
    }
    product[6] = (uint32_t)carry;
    unsigned point = 192 + 23 + 127 - exponent;
    unsigned q = product_bit(product, point) | (product_bit(product, point + 1) << 1);
    uint64_t fraction = 0;
    for (unsigned i = 1; i <= 64; ++i)
        fraction = (fraction << 1) | product_bit(product, point - i);
    bool round_up = (fraction >> 63) != 0;
    double remainder = round_up ? -(double)(~fraction + 1) : (double)fraction;
    *angle = remainder * 0x1p-64 * 1.57079632679489661923;
    return (q + round_up) & 3u;
}

static float trig(float x, bool cosine)
{
    if (!__builtin_isfinite(x)) return __builtin_nanf("");
    if (x == 0.0f) return cosine ? 1.0f : x;
    double a;
    unsigned q = (quadrant(x < 0 ? -x : x, &a) + cosine) & 3u;
    double a2 = a * a, result;
    if (q & 1u) {
        result = 1 + a2 * (-0.5 + a2 * (1.0/24 + a2 * (-1.0/720 +
                 a2 * (1.0/40320 - a2/3628800))));
    } else {
        result = a * (1 + a2 * (-1.0/6 + a2 * (1.0/120 + a2 * (-1.0/5040 +
                 a2 * (1.0/362880 - a2/39916800)))));
    }
    if ((q >= 2) != (x < 0 && !cosine)) result = -result;
    return (float)result;
}
float sinf(float x) { return trig(x, false); }
float cosf(float x) { return trig(x, true); }

float exp2f(float x)
{
    if (__builtin_isnan(x)) return x;
    if (x >= 128) return __builtin_inff();
    if (x <= -150) return 0;
    int n = (int)(x + (x < 0 ? -0.5f : 0.5f));
    double r = ((double)x - n) * 0.69314718055994530942;
    double p = 1 + r * (1 + r * (0.5 + r * (1.0/6 + r * (1.0/24 +
               r * (1.0/120 + r * (1.0/720 + r * (1.0/5040 + r/40320)))))));
    union { uint64_t bits; double value; } power = { (uint64_t)(n + 1023) << 52 };
    return (float)(p * power.value);
}
