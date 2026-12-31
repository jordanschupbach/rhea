/* What every C program compiled by rhea may use without declaring it. Only what is used becomes code. */
typedef struct __va_list_tag { unsigned gp_offset, fp_offset; void *overflow_arg_area, *reg_save_area; } __builtin_va_list[1];

/* functions of the C library under the names that never mean anything else */
#define F(t, n, a) t __builtin_##n a __asm__(#n);
#define P const char *
#define Z unsigned long
F(void, abort, (void)) F(void, exit, (int)) F(void, _exit, (int)) F(void *, malloc, (Z)) F(void *, calloc, (Z, Z)) F(void *, realloc, (void *, Z)) F(void, free, (void *))
F(void *, memcpy, (void *, const void *, Z)) F(void *, memmove, (void *, const void *, Z)) F(void *, memset, (void *, int, Z)) F(int, memcmp, (const void *, const void *, Z)) F(void *, memchr, (const void *, int, Z)) F(void *, mempcpy, (void *, const void *, Z))
F(Z, strlen, (P)) F(Z, strnlen, (P, Z)) F(int, strcmp, (P, P)) F(int, strncmp, (P, P, Z)) F(char *, strcpy, (char *, P)) F(char *, strncpy, (char *, P, Z)) F(char *, strcat, (char *, P)) F(char *, strncat, (char *, P, Z)) F(char *, stpcpy, (char *, P))
F(char *, strchr, (P, int)) F(char *, strrchr, (P, int)) F(char *, strstr, (P, P)) F(char *, strpbrk, (P, P)) F(Z, strspn, (P, P)) F(Z, strcspn, (P, P)) F(char *, strdup, (P)) F(char *, index, (P, int)) F(char *, rindex, (P, int)) F(int, bcmp, (const void *, const void *, Z)) F(void, bzero, (void *, Z))
F(int, printf, (P, ...)) F(int, sprintf, (char *, P, ...)) F(int, snprintf, (char *, Z, P, ...)) F(int, puts, (P)) F(int, putchar, (int)) F(int, vprintf, (P, __builtin_va_list)) F(int, vsprintf, (char *, P, __builtin_va_list)) F(int, vsnprintf, (char *, Z, P, __builtin_va_list))
F(int, isdigit, (int)) F(int, isalpha, (int)) F(int, isspace, (int)) F(int, toupper, (int)) F(int, tolower, (int))
#define M1(n) F(double, n, (double)) F(float, n##f, (float)) F(long double, n##l, (long double))
#define M2(n) F(double, n, (double, double)) F(float, n##f, (float, float)) F(long double, n##l, (long double, long double))
M1(sqrt) M1(floor) M1(ceil) M1(trunc) M1(rint) M1(nearbyint) M1(round) M1(sin) M1(cos) M1(tan) M1(asin) M1(acos) M1(atan) M1(sinh) M1(cosh) M1(tanh) M1(exp) M1(exp2) M1(expm1) M1(log) M1(log2) M1(log10) M1(log1p) M1(cbrt) M1(erf) M1(erfc) M1(tgamma) M1(lgamma)
M2(pow) M2(fmod) M2(atan2) M2(hypot) M2(fmin) M2(fmax) M2(remainder) M2(nextafter) M2(fdim)
F(double, fabs, (double)) F(float, fabsf, (float)) F(double, fma, (double, double, double)) F(float, fmaf, (float, float, float)) F(double, ldexp, (double, int)) F(float, ldexpf, (float, int)) F(long double, ldexpl, (long double, int)) F(double, frexp, (double, int *)) F(double, modf, (double, double *)) F(long, lrint, (double)) F(long, lround, (double)) F(double, scalbn, (double, int))
#undef F
#undef P
#undef Z
#undef M1
#undef M2

#define I static __inline__
I int __builtin_abs(int x) { return x < 0 ? -x : x; }
I long __builtin_labs(long x) { return x < 0 ? -x : x; }
I long __builtin_llabs(long x) { return x < 0 ? -x : x; }
I long double __builtin_fabsl(long double x) { union { long double f; unsigned short s[8]; } u; u.f = x; u.s[4] &= 0x7fff; return u.f; }
I double __builtin_copysign(double x, double y) { union { double f; unsigned long i; } a, b; a.f = x; b.f = y; a.i = (a.i & ~0ul >> 1) | (b.i & 1ul << 63); return a.f; }
I float __builtin_copysignf(float x, float y) { union { float f; unsigned i; } a, b; a.f = x; b.f = y; a.i = (a.i & ~0u >> 1) | (b.i & 1u << 31); return a.f; }
I long double __builtin_copysignl(long double x, long double y) { union { long double f; unsigned short s[8]; } a, b; a.f = x; b.f = y; a.s[4] = (a.s[4] & 0x7fff) | (b.s[4] & 0x8000); return a.f; }
I unsigned short __builtin_bswap16(unsigned short x) { return (unsigned short)(x << 8 | x >> 8); }
I unsigned __builtin_bswap32(unsigned x) { __asm__("bswapl %0" : "+r"(x)); return x; }
I unsigned long __builtin_bswap64(unsigned long x) { __asm__("bswapq %0" : "+r"(x)); return x; }
I int __builtin_ctz(unsigned x) { __asm__("bsfl %1, %0" : "=r"(x) : "r"(x)); return (int)x; }
I int __builtin_ctzl(unsigned long x) { __asm__("bsfq %1, %0" : "=r"(x) : "r"(x)); return (int)x; }
I int __builtin_ctzll(unsigned long x) { __asm__("bsfq %1, %0" : "=r"(x) : "r"(x)); return (int)x; }
I int __builtin_clz(unsigned x) { __asm__("bsrl %1, %0" : "=r"(x) : "r"(x)); return (int)x ^ 31; }
I int __builtin_clzl(unsigned long x) { __asm__("bsrq %1, %0" : "=r"(x) : "r"(x)); return (int)x ^ 63; }
I int __builtin_clzll(unsigned long x) { __asm__("bsrq %1, %0" : "=r"(x) : "r"(x)); return (int)x ^ 63; }
I int __builtin_clrsb(int x) { x = x < 0 ? ~x : x; return x ? __builtin_clz((unsigned)x) - 1 : 31; }
I int __builtin_clrsbl(long x) { x = x < 0 ? ~x : x; return x ? __builtin_clzl((unsigned long)x) - 1 : 63; }
I int __builtin_clrsbll(long x) { return __builtin_clrsbl(x); }
I int __builtin_ffs(int x) { return x ? __builtin_ctz((unsigned)x) + 1 : 0; }
I int __builtin_ffsl(long x) { return x ? __builtin_ctzl((unsigned long)x) + 1 : 0; }
I int __builtin_ffsll(long x) { return x ? __builtin_ctzl((unsigned long)x) + 1 : 0; }
I int __builtin_popcountl(unsigned long x) {
    x -= x >> 1 & 0x5555555555555555; x = (x & 0x3333333333333333) + (x >> 2 & 0x3333333333333333); x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0f;
    return (int)(x * 0x0101010101010101 >> 56);
}
I int __builtin_popcountll(unsigned long x) { return __builtin_popcountl(x); }
I int __builtin_popcount(unsigned x) { x -= x >> 1 & 0x55555555; x = (x & 0x33333333) + (x >> 2 & 0x33333333); x = (x + (x >> 4)) & 0x0f0f0f0f; return (int)(x * 0x01010101 >> 24); }
I int __builtin_parityl(unsigned long x) { return __builtin_popcountl(x) & 1; }
I int __builtin_parityll(unsigned long x) { return __builtin_popcountl(x) & 1; }
I int __builtin_parity(unsigned x) { return __builtin_popcount(x) & 1; }
I unsigned long __builtin_ia32_rdtsc(void) { unsigned a, d; __asm__ __volatile__("rdtsc" : "=a"(a), "=d"(d)); return (unsigned long)d << 32 | a; }
I void __builtin_ia32_pause(void) { __asm__ __volatile__("pause"); }

typedef __int128 __int128_t;
typedef unsigned __int128 __uint128_t;
/* numbers that have no registers of their own */
static long double __rh_ul(unsigned long x) { long double r = (long double)(long)x; return (long)x < 0 ? r + 18446744073709551616.0L : r; }
static unsigned long __rh_lu(long double x) { return x >= 9223372036854775808.0L ? (unsigned long)(long)(x - 9223372036854775808.0L) ^ 1ul << 63 : (unsigned long)(long)x; }
typedef union { __int128 v; unsigned __int128 u; struct { unsigned long l, h; } p; } __rh_128;
I unsigned __int128 __rh_shl128(unsigned long l, unsigned long h, int n) {
    __rh_128 r;
    if (n & 64) { r.p.h = l << (n & 63); r.p.l = 0; } else { r.p.h = h << (n & 63) | l >> 1 >> (~n & 63); r.p.l = l << (n & 63); }
    return r.u;
}
I unsigned __int128 __rh_shr128(unsigned long l, unsigned long h, int n) {
    __rh_128 r;
    if (n & 64) { r.p.l = h >> (n & 63); r.p.h = 0; } else { r.p.l = l >> (n & 63) | h << 1 << (~n & 63); r.p.h = h >> (n & 63); }
    return r.u;
}
I __int128 __rh_sar128(unsigned long l, unsigned long h, int n) {
    __rh_128 r;
    if (n & 64) { r.p.l = (unsigned long)((long)h >> (n & 63)); r.p.h = (unsigned long)((long)h >> 63); } else { r.p.l = l >> (n & 63) | h << 1 << (~n & 63); r.p.h = (unsigned long)((long)h >> (n & 63)); }
    return r.v;
}
static unsigned __int128 __rh_udivmod128(unsigned __int128 a, unsigned __int128 b, int rem) {
    __rh_128 n, d, q;
    unsigned long r;
    n.u = a; d.u = b; q.u = 0;
    if (!d.p.h) {
        q.p.h = n.p.h / d.p.l;
        r = n.p.h % d.p.l;
        q.p.l = n.p.l;
        __asm__("divq %2" : "+a"(q.p.l), "+d"(r) : "r"(d.p.l));
        n.p.l = r; n.p.h = 0;
    } else if (n.u >= d.u) {
        int s = __builtin_clzl(d.p.h) - __builtin_clzl(n.p.h);
        d.u <<= s;
        for (; s >= 0; s--) { q.u <<= 1; if (n.u >= d.u) { n.u -= d.u; q.p.l |= 1; } d.u >>= 1; }
    }
    return rem ? n.u : q.u;
}
static unsigned __int128 __rh_udiv128(unsigned __int128 a, unsigned __int128 b) { return __rh_udivmod128(a, b, 0); }
static unsigned __int128 __rh_urem128(unsigned __int128 a, unsigned __int128 b) { return __rh_udivmod128(a, b, 1); }
static __int128 __rh_div128(__int128 a, __int128 b) { unsigned __int128 q = __rh_udivmod128((unsigned __int128)(a < 0 ? -a : a), (unsigned __int128)(b < 0 ? -b : b), 0); return (__int128)((a < 0) != (b < 0) ? -q : q); }
static __int128 __rh_rem128(__int128 a, __int128 b) { unsigned __int128 r = __rh_udivmod128((unsigned __int128)(a < 0 ? -a : a), (unsigned __int128)(b < 0 ? -b : b), 1); return (__int128)(a < 0 ? -r : r); }
static long double __rh_u128l(unsigned long l, unsigned long h) { return (long double)h * 18446744073709551616.0L + (long double)l; }
static long double __rh_i128l(unsigned long l, long h) { return (long double)h * 18446744073709551616.0L + (long double)l; }
static double __rh_u128d(unsigned __int128 x) { /* 64 bits, of which the last says whether something was lost, are rounded once */
    __rh_128 v;
    int n;
    v.u = x;
    if (!v.p.h) return (double)v.p.l;
    n = 64 - __builtin_clzl(v.p.h);
    v.u = x >> n;
    if (v.u << n != x) v.p.l |= 1;
    return (double)v.p.l * (n == 64 ? 18446744073709551616.0 : (double)(1ul << n));
}
static float __rh_u128f(unsigned __int128 x) {
    __rh_128 v;
    int n;
    v.u = x;
    if (!v.p.h) return (float)v.p.l;
    n = 64 - __builtin_clzl(v.p.h);
    v.u = x >> n;
    if (v.u << n != x) v.p.l |= 1;
    return (float)v.p.l * (n == 64 ? 18446744073709551616.0f : (float)(1ul << n));
}
static double __rh_i128d(__int128 x) { return x < 0 ? -__rh_u128d((unsigned __int128)-x) : __rh_u128d((unsigned __int128)x); }
static float __rh_i128f(__int128 x) { return x < 0 ? -__rh_u128f((unsigned __int128)-x) : __rh_u128f((unsigned __int128)x); }
static __int128 __rh_l128(long double x) {
    __rh_128 r;
    long double a = x < 0 ? -x : x;
    r.p.h = (unsigned long)(a / 18446744073709551616.0L);
    r.p.l = (unsigned long)(a - (long double)r.p.h * 18446744073709551616.0L);
    return x < 0 ? -r.v : r.v;
}

/* complex numbers: products and quotients that keep infinities, as in the standard (annex G) */
#define INF(x) ((x) > MAX || (x) < -MAX)
#define NAN_(x) ((x) != (x))
#define SIGN(x, y) C_(copysign)(x, y)
#define T float
#define C_(n) __builtin_##n##f
#define N_(n) n##f
#define MAX 0x1.fffffep127f
#define BOTH() \
static _Complex T N_(__rh_cmul)(_Complex T x, _Complex T y) { \
    T a = __real__ x, b = __imag__ x, c = __real__ y, d = __imag__ y, ac = a * c, bd = b * d, ad = a * d, bc = b * c, r = ac - bd, i = ad + bc; \
    if (NAN_(r) && NAN_(i)) { \
        int again = 0; \
        if (INF(a) || INF(b)) { a = SIGN(INF(a) ? 1 : 0, a); b = SIGN(INF(b) ? 1 : 0, b); if (NAN_(c)) c = SIGN(0, c); if (NAN_(d)) d = SIGN(0, d); again = 1; } \
        if (INF(c) || INF(d)) { c = SIGN(INF(c) ? 1 : 0, c); d = SIGN(INF(d) ? 1 : 0, d); if (NAN_(a)) a = SIGN(0, a); if (NAN_(b)) b = SIGN(0, b); again = 1; } \
        if (!again && (INF(ac) || INF(bd) || INF(ad) || INF(bc))) { if (NAN_(a)) a = SIGN(0, a); if (NAN_(b)) b = SIGN(0, b); if (NAN_(c)) c = SIGN(0, c); if (NAN_(d)) d = SIGN(0, d); again = 1; } \
        if (again) { r = (T)__builtin_inf() * (a * c - b * d); i = (T)__builtin_inf() * (a * d + b * c); } \
    } \
    return __builtin_complex(r, i); \
}
BOTH()
#undef T
#undef C_
#undef N_
#undef MAX
#define T double
#define C_(n) __builtin_##n
#define N_(n) n
#define MAX 0x1.fffffffffffffp1023
BOTH()
#undef T
#undef C_
#undef N_
#undef MAX
#define T long double
#define C_(n) __builtin_##n##l
#define N_(n) n##l
#define MAX 0x1.fffffffffffffffep16383L
BOTH()
#undef T
#undef C_
#undef N_
#undef MAX
/* quotients: in a wider type, or scaled so that nothing in between is too large or too small */
#undef C_
#define C_(n) n
#define FIX(T, S, INFINITE) \
    if (NAN_(r) && NAN_(i)) { \
        if (c == 0 && d == 0 && (!NAN_(a) || !NAN_(b))) { r = S(INFINITE, c) * a; i = S(INFINITE, c) * b; } \
        else if ((INF(a) || INF(b)) && !INF(c) && !INF(d) && !NAN_(c) && !NAN_(d)) { a = S(INF(a) ? 1 : 0, a); b = S(INF(b) ? 1 : 0, b); r = INFINITE * (a * c + b * d); i = INFINITE * (b * c - a * d); } \
        else if ((INF(c) || INF(d)) && !INF(a) && !INF(b) && !NAN_(a) && !NAN_(b)) { c = S(INF(c) ? 1 : 0, c); d = S(INF(d) ? 1 : 0, d); r = 0 * (a * c + b * d); i = 0 * (b * c - a * d); } \
    }
#define MAX 0x1.fffffep127f
static _Complex float __rh_cdivf(_Complex float x, _Complex float y) {
    float a = __real__ x, b = __imag__ x, c = __real__ y, d = __imag__ y, r, i;
    double p = a, q = b, s = c, t = d, m = s * s + t * t;
    r = (float)((p * s + q * t) / m); i = (float)((q * s - p * t) / m);
    FIX(float, __builtin_copysignf, __builtin_inff())
    return __builtin_complex(r, i);
}
#undef MAX
#define MAX 0x1.fffffffffffffp1023
static _Complex double __rh_cdiv(_Complex double x, _Complex double y) {
    double a = __real__ x, b = __imag__ x, c = __real__ y, d = __imag__ y, r, i;
    long double p = a, q = b, s = c, t = d, m = s * s + t * t;
    r = (double)((p * s + q * t) / m); i = (double)((q * s - p * t) / m);
    FIX(double, __builtin_copysign, __builtin_inf())
    return __builtin_complex(r, i);
}
#undef MAX
#define MAX 0x1.fffffffffffffffep16383L
#define ABS(x) __builtin_fabsl(x)
static _Complex long double __rh_cdivl(_Complex long double x, _Complex long double y) {
    long double a = __real__ x, b = __imag__ x, c = __real__ y, d = __imag__ y, r, i, q, m;
    int swap = ABS(c) < ABS(d);
    long double big = swap ? ABS(d) : ABS(c);
    if (big >= 0x1p16382L) { a *= 0.5L; b *= 0.5L; c *= 0.5L; d *= 0.5L; }
    if (big < 0x1p-16318L) { a *= 0x1p64L; b *= 0x1p64L; c *= 0x1p64L; d *= 0x1p64L; }
    else if ((ABS(a) < 0x1p-16318L && ABS(b) < 0x1p8191L && big < 0x1p8191L) || (ABS(b) < 0x1p-16318L && ABS(a) < 0x1p8191L && big < 0x1p8191L)) { a *= 0x1p64L; b *= 0x1p64L; c *= 0x1p64L; d *= 0x1p64L; }
    if (swap) {
        q = c / d; m = c * q + d;
        if (ABS(q) > 0x1p-16382L) { r = (a * q + b) / m; i = (b * q - a) / m; } else { r = (c * (a / d) + b) / m; i = (c * (b / d) - a) / m; }
    } else {
        q = d / c; m = d * q + c;
        if (ABS(q) > 0x1p-16382L) { r = (b * q + a) / m; i = (b - a * q) / m; } else { r = (d * (b / c) + a) / m; i = (b - d * (a / c)) / m; }
    }
    FIX(long double, __builtin_copysignl, __builtin_infl())
    return __builtin_complex(r, i);
}
#undef ABS
#undef FIX
#undef MAX
#undef C_
#undef INF
#undef NAN_
#undef SIGN
#undef BOTH
#undef I
