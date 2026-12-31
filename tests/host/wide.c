/* Numbers that need more than one register: long double, __int128 and _Complex. */
#include "check.h"
#include <complex.h>
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdlib.h>
int failures;

static volatile int one = 1, three = 3;
static long double table[] = {1.0L, 0.1L, -2.5L, LDBL_MAX, 0x1p-16400L};
static unsigned __int128 big = ((unsigned __int128)0x0123456789abcdef << 64) | 0xfedcba9876543210;
static double _Complex start = 1.0 + 2.0 * I;

static const char *text(unsigned __int128 v) { /* in decimal */
    static char b[4][48];
    static int k;
    char *p = b[k = (k + 1) & 3] + 47;
    *p = 0;
    do *--p = (char)('0' + (int)(v % 10)); while (v /= 10);
    return p;
}
static long double sum(int n, ...) {
    va_list ap;
    long double s = 0;
    va_start(ap, n);
    while (n--) { s += va_arg(ap, long double); s += va_arg(ap, int); s += (long double)va_arg(ap, __int128); s += creal(va_arg(ap, double _Complex)); }
    va_end(ap);
    return s;
}
static long double power(long double x, int n) { return n ? x * power(x, n - 1) : 1; }

/* 128-bit variables that begin with 0 */
static unsigned __int128 addup(int n) { unsigned __int128 s = 0; int i; for (i = 1; i <= n; i++) s += (unsigned __int128)i << 60; return s; }
static __int128 some(int n) { __int128 j = 0; if (n) j += n; return j; }

int main(void) {
    long double x = one, y = x / three, z;
    __int128 a = -one, b;
    unsigned __int128 u = big;
    double _Complex c = start, d;
    float _Complex f;
    char s[80];
    int i;
    CHECK((unsigned long)(addup(1000) >> 60) == 500500 && (unsigned long)(addup(1000) >> 64) == 500500 / 16 && some(0) == 0 && some(-5) == -5);
    /* long double */
    CHECK(sizeof x == 16 && LDBL_MANT_DIG == 64);
    snprintf(s, sizeof s, "%.20Lf", y); SAME(s, "0.33333333333333333334");
    CHECK(y != (double)y && y * 3 == 1 && -y < 0 && !(y > 1) && (y ? 1 : 0));
    z = y; z += 1; z *= 2; z -= x; CHECK(z > 1.66L && z < 1.67L);
    CHECK((long)(table[2] * 2) == -5 && (unsigned long)(18446744073709551615.0L) == 18446744073709551615ul && (int)table[2] == -2);
    CHECK((long double)18446744073709551615ul == 18446744073709551615.0L && (long double)-7L == -7);
    CHECK(table[3] > DBL_MAX && table[4] > 0 && (double)table[4] == 0 && isinf(table[3] * 2) && isnan(table[3] * 0 * NAN));
    CHECK(power(2, 100) == 0x1p100L && sqrtl(power(3, 2)) == 3 && fabsl(-y) == y);
    x++; ++x; CHECK(x-- == 3 && x == 2);
    CHECK(strtold("0.1", NULL) == table[1] && table[1] != 0.1);
    /* 128-bit integers */
    CHECK(sizeof a == 16 && a < 0 && (unsigned __int128)a > big && (long)a == -1 && (a >> 127) == -1);
    SAME(text(big), "1512366075204170947332355369683137040");
    CHECK(big / 1000000007 * 1000000007 + big % 1000000007 == big);
    CHECK((unsigned long)(big >> 64) == 0x0123456789abcdef && (unsigned long)(big >> (three + 1)) == 0xffedcba987654321);
    b = a * 12345678901234567ll * 98765432109876543ll; SAME(text((unsigned __int128)-b), "1219326311370217861743636654061881");
    CHECK(b / 98765432109876543ll == -12345678901234567ll && b % 10 == -1);
    u <<= 60; u >>= 60; CHECK((unsigned long)u == 0xfedcba9876543210 && (u >> 64) == 15);
    u = 5; u -= 6; CHECK(u == ~(unsigned __int128)0 && ++u == 0 && !u);
    CHECK((double)big == 0x1.23456789abcdfp120 && (__int128)-1e30 / 1000000 < -999999999999999ll && (unsigned __int128)0x1p100 == (unsigned __int128)1 << 100);
    { struct { char k; __int128 v; } t = {1, -5}; __int128 *p = &t.v; CHECK(sizeof t == 32 && *p == -5 && --*p == -6); }
    switch ((int)(big >> 120)) { case 1: break; default: CHECK(!"the top of big"); }
    /* complex numbers */
    CHECK(sizeof c == 16 && sizeof f == 8 && creal(c) == 1 && cimag(c) == 2 && __real__ c == 1 && __imag__ c == 2);
    d = c * c; CHECK(d == -3 + 4 * I);
    d = d / c; CHECK(cabs(d - c) < 1e-15);
    d += 1; d -= I; d *= 2; CHECK(d == 4 + 2 * I && d != 4 && conj(d) == 4 - 2 * I && ~d == conj(d) && -d == -4 - 2 * I);
    f = (float _Complex)d; __imag__ f = 7; CHECK(crealf(f) == 4 && cimagf(f) == 7 && (double)f == 4);
    CHECK(cabs(cexp(I * M_PI) + 1) < 1e-15 && c ? 1 : 0);
    d = (1 + 0 * I) / (0 * I + 0.0); CHECK(isinf(creal(d)) || isinf(cimag(d)));
    { long double _Complex l = 3 + 4 * (long double _Complex)I; CHECK(sizeof l == 32 && cabsl(l) == 5 && l / l == 1); }
    { double _Complex v[3] = {1, I, 2 + I}; d = 0; for (i = 0; i < 3; i++) d += v[i]; CHECK(d == 3 + 2 * I && ((double *)v)[3] == 1); }
    CHECK(sum(2, 1.5L, 2, (__int128)3 << 70, 4.0 + I, 0.25L, 1, (__int128)-1, 1.0 + 0 * I) == 0x3p70L + 7.75L);
    CHECK(_Generic(x, long double: 1, default: 0) && _Generic(c, double _Complex: 1, default: 0) && _Generic(a, __int128: 1, default: 0));
    return failures != 0;
}
