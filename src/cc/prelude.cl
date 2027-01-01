/* Built-in functions, written in OpenCL C. Compiled in front of every program;
   only what is used ends up in the output. The compiler calls __rh_NAME_TYPE for
   one lane of the built-in function NAME. */

typedef unsigned char uchar;
typedef unsigned short ushort;
typedef unsigned int uint;
typedef unsigned long ulong;
typedef ulong size_t;
typedef long ptrdiff_t;
typedef long intptr_t;
typedef ulong uintptr_t;
typedef ulong event_t;
typedef uint cl_mem_fence_flags;

/* small numbers, for targets that take them for 0 only some of the time */
#ifdef FLUSH32
#define FZ_f32(x) (fabs(x) < 0x1p-126f ? copysign(0.0f, x) : (x))
#else
#define FZ_f32(x) (x)
#endif
#define FZ_f64(x) (x)

/* ---- division and square root ----
   for GPUs whose own are only accurate in the middle of the range of numbers */

#ifdef WEAK_DIV
float __rh_div_f32(float a, float b) {
    float m = fabs(b), s = m > 0x1p96f ? 0x1p-32f : m < 0x1p-96f ? 0x1p32f : 1.0f;
    return native_divide(a, b * s) * s;
}
double __rh_div_f64(double a, double b) { /* the quotient of the mantissas, correctly rounded, times a power of 2 */
    ulong x = as_ulong(a), y = as_ulong(b), sign = (x ^ y) & 0x8000000000000000UL;
    int ea = (int)(x >> 52) & 2047, eb = (int)(y >> 52) & 2047, e;
    double n, d, r, q, t;
    if (ea == 0 || eb == 0 || ea == 2047 || eb == 2047) {
        int az = a == 0, bz = b == 0, ai = ea == 2047, bi = eb == 2047;
        if (a != a || b != b || (az && bz) || (ai && bi)) return as_double(0x7ff8000000000000UL);
        if (az || bi) return as_double(sign);
        if (ai || bz) return as_double(sign | 0x7ff0000000000000UL);
        if (ea == 0) { x = as_ulong(a * 0x1p54); ea = ((int)(x >> 52) & 2047) - 54; }
        if (eb == 0) { y = as_ulong(b * 0x1p54); eb = ((int)(y >> 52) & 2047) - 54; }
    }
    n = as_double((x & 0xfffffffffffffUL) | 0x3ff0000000000000UL);
    d = as_double((y & 0xfffffffffffffUL) | 0x3ff0000000000000UL);
    y &= 0xfffffffffffffUL;
    e = ea - eb;
    r = (double)native_recip((float)d);
    t = fma(-d, r, 1.0); r = fma(r, t, r);
    t = fma(-d, r, 1.0); r = fma(r, t, r);
    t = fma(-d, r, 1.0); r = fma(r, t, r);
    if (y == 0xfffffffffffffUL) r = 0x1.0000000000001p-1; /* the only one that is not correctly rounded by this */
    q = n * r;
    q = fma(fma(-d, q, n), r, q);
    if (e < -1022 || (e == -1022 && q < 1)) { /* a denormal result: round only once, from the bits of the quotient and the sign of the rest */
        ulong m, rest, half_;
        int k;
        t = fma(-d, q, n);
        x = as_ulong(q) - (t < 0);
        k = 1 - e - ((int)(x >> 52)); /* bits that do not fit */
        if (k > 54) return as_double(sign);
        m = (x & 0xfffffffffffffUL) | 0x10000000000000UL;
        rest = m & (((ulong)1 << k) - 1);
        half_ = (ulong)1 << (k - 1);
        m >>= k;
        if (rest > half_ || (rest == half_ && (t != 0 || (m & 1)))) m++;
        return as_double(m | sign);
    }
    if (e > 1023) q = q * as_double((ulong)(e > 2046 ? 2046 : e) << 52) * 0x1p1023;
    else q = q * as_double((ulong)(e + 1023) << 52);
    return as_double(as_ulong(q) | sign);
}
double __rh_sqrt_f64(double a) {
    ulong x = as_ulong(a);
    int e = (int)(x >> 52) & 2047;
    double m, g, h, r;
    if (a == 0 || a != a || x == 0x7ff0000000000000UL) return a;
    if (a < 0) return as_double(0x7ff8000000000000UL);
    if (e == 0) { x = as_ulong(a * 0x1p54); e = ((int)(x >> 52) & 2047) - 54; }
    e -= 1023;
    m = as_double((x & 0xfffffffffffffUL) | (ulong)(1023 + (e & 1)) << 52); /* from 1 to 4 */
    r = (double)native_rsqrt((float)m);
    g = m * r; h = 0.5 * r;
    r = fma(-g, h, 0.5); g = fma(g, r, g); h = fma(h, r, h);
    r = fma(-g, h, 0.5); g = fma(g, r, g); h = fma(h, r, h);
    g = fma(fma(-g, g, m), h, g);
    return g * as_double((ulong)((e >> 1) + 1023) << 52);
}
#endif

/* ---- integers ---- */

#define ALLINT(X) X(char, uchar, i8, 8) X(uchar, uchar, u8, 8) X(short, ushort, i16, 16) X(ushort, ushort, u16, 16) \
    X(int, uint, i32, 32) X(uint, uint, u32, 32) X(long, ulong, i64, 64) X(ulong, ulong, u64, 64)
#define X(T, U, S, B) \
    U __rh_abs_##S(T x) { return x < 0 ? (U)0 - (U)x : (U)x; } \
    U __rh_abs_diff_##S(T a, T b) { return a > b ? (U)a - (U)b : (U)b - (U)a; } \
    T __rh_hadd_##S(T a, T b) { return (a & b) + ((a ^ b) >> 1); } \
    T __rh_rhadd_##S(T a, T b) { return (a | b) - ((a ^ b) >> 1); } \
    T __rh_ctz_##S(T x) { U u = (U)x; u = (U)((u & ((U)0 - u)) - 1); return (T)popcount(u); } \
    T __rh_mad_hi_##S(T a, T b, T c) { return mul_hi(a, b) + c; } \
    T __rh_rotate_##S(T x, T n) { U u = (U)x; n &= B - 1; return (T)(U)((u << n) | (u >> (B - n))); } \
    T __rh_min_##S(T a, T b) { return b < a ? b : a; } \
    T __rh_max_##S(T a, T b) { return a < b ? b : a; } \
    T __rh_clamp_##S(T x, T a, T b) { x = x < a ? a : x; return x > b ? b : x; } \
    T __rh_bitselect_##S(T a, T b, T c) { return (a & ~c) | (b & c); }
ALLINT(X)
#undef X
#define X(T, S, W, MIN, MAX) \
    T __rh_add_sat_##S(T a, T b) { W r = (W)a + (W)b; return r > (W)MAX ? (T)MAX : r < (W)MIN ? (T)MIN : (T)r; } \
    T __rh_sub_sat_##S(T a, T b) { W r = (W)a - (W)b; return r > (W)MAX ? (T)MAX : r < (W)MIN ? (T)MIN : (T)r; }
X(char, i8, int, -128, 127) X(uchar, u8, int, 0, 255) X(short, i16, int, -32768, 32767) X(ushort, u16, int, 0, 65535)
X(int, i32, long, -0x80000000L, 0x7fffffffL) X(uint, u32, long, 0, 0xffffffffL)
#undef X
#define X(T, S, W, MIN, MAX) \
    T __rh_mad_sat_##S(T a, T b, T c) { W r = (W)a * (W)b + (W)c; return r > (W)MAX ? (T)MAX : r < (W)MIN ? (T)MIN : (T)r; }
X(char, i8, int, -128, 127) X(uchar, u8, int, 0, 255) X(short, i16, long, -32768, 32767) X(ushort, u16, long, 0, 65535)
X(int, i32, long, -0x80000000L, 0x7fffffffL) X(uint, u32, ulong, 0, 0xffffffffL)
#undef X
long __rh_add_sat_i64(long a, long b) { long r = (long)((ulong)a + (ulong)b); return ((a ^ r) & (b ^ r)) < 0 ? (a < 0 ? (long)(1UL << 63) : (long)(~0UL >> 1)) : r; }
long __rh_sub_sat_i64(long a, long b) { long r = (long)((ulong)a - (ulong)b); return ((a ^ b) & (a ^ r)) < 0 ? (a < 0 ? (long)(1UL << 63) : (long)(~0UL >> 1)) : r; }
ulong __rh_add_sat_u64(ulong a, ulong b) { ulong r = a + b; return r < a ? ~0UL : r; }
ulong __rh_sub_sat_u64(ulong a, ulong b) { return a < b ? 0 : a - b; }
ulong __rh_mad_sat_u64(ulong a, ulong b, ulong c) { return mul_hi(a, b) ? ~0UL : __rh_add_sat_u64(a * b, c); }
long __rh_mad_sat_i64(long a, long b, long c) {
    long h = mul_hi(a, b);
    ulong l = (ulong)a * (ulong)b, s = l + (ulong)c;
    h += (c >> 63) + (s < l);
    return h == (long)s >> 63 ? (long)s : h < 0 ? (long)(1UL << 63) : (long)(~0UL >> 1);
}
int __rh_mad24_i32(int a, int b, int c) { return a * b + c; }
uint __rh_mad24_u32(uint a, uint b, uint c) { return a * b + c; }
int __rh_mul24_i32(int a, int b) { return a * b; }
uint __rh_mul24_u32(uint a, uint b) { return a * b; }
short __rh_upsample_i8(char h, uchar l) { return (short)(((short)h << 8) | l); }
ushort __rh_upsample_u8(uchar h, uchar l) { return (ushort)(((ushort)h << 8) | l); }
int __rh_upsample_i16(short h, ushort l) { return (int)(((uint)h << 16) | l); }
uint __rh_upsample_u16(ushort h, ushort l) { return ((uint)h << 16) | l; }
long __rh_upsample_i32(int h, uint l) { return (long)(((ulong)h << 32) | l); }
ulong __rh_upsample_u32(uint h, uint l) { return ((ulong)h << 32) | l; }

#define X(T, S, I) T __rh_select_##S(T a, T b, I c) { return c < 0 ? b : a; }
X(char, i8, char) X(uchar, u8, char) X(short, i16, short) X(ushort, u16, short) X(int, i32, int) X(uint, u32, int)
X(long, i64, long) X(ulong, u64, long) X(float, f32, int) X(double, f64, long)
#undef X

/* ---- floating point: what is the same for float and double ---- */

#define BIG_f32 0x1p100f
#define BIG_f64 0x1p1000
#define X(T, S, I, U, ASI, ASF, MANT, EXPM, BIAS, QNAN, LIT) \
    T __rh_bitselect_##S(T a, T b, T c) { return ASF((ASI(a) & ~ASI(c)) | (ASI(b) & ASI(c))); } \
    int __rh_isequal_##S(T a, T b) { return a == b; } \
    int __rh_isnotequal_##S(T a, T b) { return a != b; } \
    int __rh_isgreater_##S(T a, T b) { return a > b; } \
    int __rh_isgreaterequal_##S(T a, T b) { return a >= b; } \
    int __rh_isless_##S(T a, T b) { return a < b; } \
    int __rh_islessequal_##S(T a, T b) { return a <= b; } \
    int __rh_islessgreater_##S(T a, T b) { return a < b || a > b; } \
    int __rh_isordered_##S(T a, T b) { return a == a && b == b; } \
    int __rh_isunordered_##S(T a, T b) { return a != a || b != b; } \
    int __rh_isnan_##S(T a) { return a != a; } \
    int __rh_isinf_##S(T a) { return (ASI(a) & (I)(~(U)0 >> 1)) == (I)(2 * BIAS + 1) << MANT; } \
    int __rh_isfinite_##S(T a) { return ((ASI(a) >> MANT) & (2 * BIAS + 1)) != 2 * BIAS + 1; } \
    int __rh_isnormal_##S(T a) { I e = (ASI(a) >> MANT) & (2 * BIAS + 1); return e != 2 * BIAS + 1 && e != 0; } \
    int __rh_signbit_##S(T a) { return ASI(a) < 0; } \
    T __rh_min_##S(T a, T b) { return b < a ? b : a; } \
    T __rh_max_##S(T a, T b) { return a < b ? b : a; } \
    T __rh_clamp_##S(T x, T a, T b) { return fmin(fmax(x, a), b); } \
    T __rh_mad_##S(T a, T b, T c) { return a * b + c; } \
    T __rh_degrees_##S(T x) { return x * (T)57.295779513082320877; } \
    T __rh_radians_##S(T x) { return x * (T)0.017453292519943295769; } \
    T __rh_mix_##S(T a, T b, T t) { return a + (b - a) * t; } \
    T __rh_step_##S(T e, T x) { return x < e ? (T)0 : (T)1; } \
    T __rh_smoothstep_##S(T a, T b, T x) { T t = clamp((x - a) / (b - a), (T)0, (T)1); return t * t * ((T)3 - (T)2 * t); } \
    T __rh_sign_##S(T x) { return x > 0 ? (T)1 : x < 0 ? (T)-1 : x == 0 ? x : (T)0; } \
    T __rh_fdim_##S(T a, T b) { return a != a || b != b ? a + b : a > b ? a - b : (T)0; } \
    T __rh_maxmag_##S(T a, T b) { T p, q; a = FZ_##S(a); b = FZ_##S(b); p = fabs(a); q = fabs(b); return p > q ? a : q > p ? b : fmax(a, b); } \
    T __rh_minmag_##S(T a, T b) { T p, q; a = FZ_##S(a); b = FZ_##S(b); p = fabs(a); q = fabs(b); return p < q ? a : q < p ? b : fmin(a, b); } \
    T __rh_divide_##S(T a, T b) { return a / b; } \
    T __rh_recip_##S(T a) { return (T)1 / a; } \
    T __rh_rsqrt_##S(T a) { return (T)1 / sqrt(a); } \
    T __rh_round_##S(T x) { T t = trunc(x); return copysign(fabs(x - t) >= (T)0.5 ? t + copysign((T)1, x) : t, x); } \
    T __rh_modf_##S(T x, T *p) { T t = trunc(x); *p = t; return copysign(isinf(x) ? (T)0 : x - t, x); } \
    T __rh_fract_##S(T x, T *p) { \
        T f, r; \
        x = FZ_##S(x); f = floor(x); r = x - f; \
        *p = f; \
        return isnan(x) ? x : isinf(x) ? copysign((T)0, x) : x == 0 ? x : fmin(r, ASF((I)(((U)BIAS << MANT) - 1))); \
    } \
    T __rh_nextafter_##S(T x, T y) { \
        const I sign = (I)((U)1 << (sizeof(T) * 8 - 1)); \
        I i = ASI(x), j = ASI(y), a = i & ~sign, b = j & ~sign, less; \
        if (x != x || y != y) return x + y; \
        if (i == j || (a == 0 && b == 0)) return y; \
        if (a == 0) return ASF((j & sign) | 1); /* only integers: the target may take small numbers for 0 */ \
        less = i < 0 ? (j >= 0 || a > b) : (j >= 0 && a < b); \
        return ASF(less == (i > 0) ? i + 1 : i - 1); \
    } \
    int __rh_ilogb_##S(T x) { \
        I i = ASI(x) & (I)(~(U)0 >> 1); \
        int e = (int)(i >> MANT); \
        if (i == 0) return -0x7fffffff - 1; \
        if (e == 2 * BIAS + 1) return x != x ? -0x7fffffff - 1 : 0x7fffffff; \
        if (e == 0) return (int)(sizeof(T) * 8) - (int)clz(i) - BIAS - MANT; \
        return e - BIAS; \
    } \
    T __rh_logb_##S(T x) { return x == 0 ? -(T)INFINITY : isinf(x) ? (T)INFINITY : x != x ? x : (T)ilogb(x); } \
    T __rh_ldexp_##S(T x, int n) { \
        T up = ASF((I)(2 * BIAS) << MANT), down = ASF((I)(MANT + 1) << MANT); /* 2^BIAS, 2^(MANT + 1 - BIAS): no double rounding */ \
        if (n > BIAS) { x *= up; n -= BIAS; if (n > BIAS) { x *= up; n -= BIAS; if (n > BIAS) n = BIAS; } } \
        else if (n < 1 - BIAS) { x *= down; n += BIAS - 1 - MANT; if (n < 1 - BIAS) { x *= down; n += BIAS - 1 - MANT; if (n < 1 - BIAS) n = 1 - BIAS; } } \
        return x * ASF((I)(n + BIAS) << MANT); \
    } \
    T __rh_frexp_##S(T x, int *p) { \
        const I sign = (I)((U)1 << (sizeof(T) * 8 - 1)); \
        I a = ASI(x) & ~sign; \
        int e = (int)(a >> MANT), n; \
        *p = 0; \
        if (a == 0 || e == 2 * BIAS + 1) return x; \
        if (!e) { n = (int)clz(a) - (int)(sizeof(T) * 8 - 1 - MANT); a <<= n; e = 1 - n; } \
        *p = e - (BIAS - 1); \
        return ASF((ASI(x) & sign) | (a & (((I)1 << MANT) - 1)) | (I)(BIAS - 1) << MANT); \
    } \
    /* exact, by long division; *q gets the low bits of the quotient; near: rounded to the nearest, else towards 0 */ \
    T __rh_modq_##S(T x, T y, int *q, int near) { \
        I a = ASI(x) & (I)(~(U)0 >> 1), b = ASI(y) & (I)(~(U)0 >> 1); \
        int ea = (int)(a >> MANT), eb = (int)(b >> MANT), n = 0; \
        *q = 0; \
        if (b == 0 || ea == 2 * BIAS + 1 || y != y) return (T)NAN; \
        if (a < b && (!near || eb == 2 * BIAS + 1)) return x; \
        if (ea) a = (a & (((I)1 << MANT) - 1)) | ((I)1 << MANT); \
        else { n = (int)clz(a) - (int)(sizeof(T) * 8 - 1 - MANT); a <<= n; ea = 1 - n; } \
        if (eb == 2 * BIAS + 1) return x; \
        if (eb) b = (b & (((I)1 << MANT) - 1)) | ((I)1 << MANT); \
        else { n = (int)clz(b) - (int)(sizeof(T) * 8 - 1 - MANT); b <<= n; eb = 1 - n; } \
        n = 0; \
        if (ea + 1 < eb) return x; /* less than half of y */ \
        if (ea < eb) { b <<= 1; eb = ea; } \
        for (; ea > eb; ea--) { n <<= 1; if (a >= b) { a -= b; n |= 1; } a <<= 1; } \
        n <<= 1; \
        if (a >= b) { a -= b; n |= 1; } \
        if (near && (a > b - a || (a == b - a && (n & 1)))) { a = b - a; n++; x = ASF(ASI(x) ^ (I)((U)1 << (sizeof(T) * 8 - 1))); } \
        *q = n; \
        if (a == 0) return copysign((T)0, x); \
        { \
            I s = ASI(x) & (I)((U)1 << (sizeof(T) * 8 - 1)); \
            int k = (int)clz(a) - (int)(sizeof(T) * 8 - 1 - MANT); /* a has at most MANT + 1 bits */ \
            if (ea - k > 0) return ASF(s | (((I)(ea - k) << MANT) + ((a << k) - ((I)1 << MANT)))); \
            return ASF(s | (ea > 0 ? a << (ea - 1) : a >> (1 - ea))); /* below 2^(1 - BIAS) */ \
        } \
    } \
    T __rh_fmod_##S(T x, T y) { int q; return __rh_modq_##S(x, y, &q, 0); } \
    T __rh_remquo_##S(T x, T y, int *p) { \
        int q; \
        T r = __rh_modq_##S(x, y, &q, 1); \
        *p = 0; \
        if (r != r) return r; \
        q &= 127; \
        *p = (ASI(x) ^ ASI(y)) < 0 ? -q : q; \
        return r; \
    } \
    T __rh_remainder_##S(T x, T y) { int q; return __rh_remquo_##S(x, y, &q); }
#define NAN (as_float(0x7fc00000))
#define INFINITY (as_float(0x7f800000))
X(float, f32, int, uint, as_int, as_float, 23, 255, 127, 0, f)
X(double, f64, long, ulong, as_long, as_double, 52, 2047L, 1023, 0, )
#undef X
#undef NAN
#undef INFINITY

/* one step towards zero, up or down, if r is not x rounded that way */
#define STEP(T, S, I, ASI, ASF) \
    T __rh_dir_##S(T r, int neg, int gt, int lt, int m) { \
        if (m == 2) m = neg ? 3 : 4; \
        if (m == 3 && lt) return nextafter(r, (T)as_float(0x7f800000)); \
        if (m == 4 && gt) return nextafter(r, -(T)as_float(0x7f800000)); \
        return r; \
    }
STEP(float, f32, int, as_int, as_float)
STEP(double, f64, long, as_long, as_double)
float __rh_rndf_i32(int x, int m) { float r = (float)x; return __rh_dir_f32(r, x < 0, (long)r > (long)x, (long)r < (long)x, m); }
float __rh_rndf_u32(uint x, int m) { float r = (float)x; return __rh_dir_f32(r, 0, (long)r > (long)x, (long)r < (long)x, m); }
float __rh_rndf_f64(double x, int mode) { /* like __rh_f2h_f64: exact for small results too, which the target may take for 0 */
    ulong b = as_ulong(x), m = b & 0xfffffffffffffUL, rest, half_;
    uint s = (uint)(b >> 32) & 0x80000000u, r;
    int e = (int)(b >> 52) & 2047, sh = 29;
    if (e == 2047) return as_float(s | 0x7f800000u | (m ? 0x400000u | (uint)(m >> 29) : 0));
    if ((b << 1) == 0) return as_float(s);
    e -= 896;
    if (mode == 2) mode = 0; else if (mode == 3) mode = s ? 0 : 2; else if (mode == 4) mode = s ? 2 : 0; /* 0 down, 1 nearest, 2 up */
    if (e >= 255) return as_float(s | (mode ? 0x7f800000u : 0x7f7fffffu));
    m |= 1UL << 52;
    if (e <= 0) { sh += 1 - e; e = 0; if (sh > 62) sh = 62; }
    else m ^= 1UL << 52;
    r = ((uint)e << 23) + (uint)(m >> sh);
    rest = m & ((1UL << sh) - 1);
    half_ = 1UL << (sh - 1);
    if (mode == 2 ? rest != 0 : mode == 1 && (rest > half_ || (rest == half_ && (r & 1)))) r++;
    return as_float(s | r);
}
#define RI(T, S, F) \
    T __rh_##F##_i64(long x, int m) { T r = (T)x; int big = r >= (T)0x1p63; return __rh_dir_##S(r, x < 0, big || (long)r > x, !big && (long)r < x, m); } \
    T __rh_##F##_u64(ulong x, int m) { T r = (T)x; int big = r >= (T)0x1p64; return __rh_dir_##S(r, 0, big || (ulong)r > x, !big && (ulong)r < x, m); }
RI(float, f32, rndf)
RI(double, f64, rndd)

/* ---- half ---- */

float __rh_h2f_f32(ushort h) {
    uint s = (uint)(h & 0x8000) << 16, e = (h >> 10) & 31, m = h & 1023;
    if (e == 31) return as_float(s | 0x7f800000 | (m ? 0x400000 : 0) | m << 13);
    if (e) return as_float(s | (e + 112) << 23 | m << 13);
    return as_float(as_uint((float)m * 0x1p-24f) | s);
}
ushort __rh_f2h_f64(double x, int mode) {
    ulong b = as_ulong(x), m = b & 0xfffffffffffffUL, rest, half_;
    uint s = (uint)(b >> 48) & 0x8000, r;
    int e = (int)(b >> 52) & 2047, sh = 42;
    if (e == 2047) return (ushort)(s | 0x7c00 | (m ? 0x200 | (uint)(m >> 42) : 0));
    e -= 1008;
    if (mode == 2) mode = 0; else if (mode == 3) mode = s ? 0 : 2; else if (mode == 4) mode = s ? 2 : 0; /* 0 down, 1 nearest, 2 up */
    if (e >= 31) return (ushort)(s | (mode ? 0x7c00 : 0x7bff));
    m |= 1UL << 52;
    if (e <= 0) { sh += 1 - e; e = 0; if (sh > 62) sh = 62; }
    else m ^= 1UL << 52;
    if ((b << 1) == 0) return (ushort)s;
    r = ((uint)e << 10) + (uint)(m >> sh);
    rest = m & ((1UL << sh) - 1);
    half_ = 1UL << (sh - 1);
    if (mode == 2 ? rest != 0 : mode == 1 && (rest > half_ || (rest == half_ && (r & 1)))) r++;
    return (ushort)(s | r);
}
ushort __rh_f2h_f32(float x, int mode) { /* the same with a float */
    uint b = as_uint(x), m = b & 0x7fffff, rest, half_, s = b >> 16 & 0x8000, r;
    int e = (int)(b >> 23) & 255, sh = 13;
    if (e == 255) return (ushort)(s | 0x7c00 | (m ? 0x200 | m >> 13 : 0));
    e -= 112;
    if (mode == 2) mode = 0; else if (mode == 3) mode = s ? 0 : 2; else if (mode == 4) mode = s ? 2 : 0;
    if (e >= 31) return (ushort)(s | (mode ? 0x7c00 : 0x7bff));
    if ((b << 1) == 0) return (ushort)s;
    if (e > -112) m |= 1u << 23; /* below it is a denormal number, less than all of half */
    if (e <= 0) { sh += 1 - e; e = 0; if (sh > 30) sh = 30; }
    else m ^= 1u << 23;
    r = ((uint)e << 10) + (m >> sh);
    rest = m & ((1u << sh) - 1);
    half_ = 1u << (sh - 1);
    if (mode == 2 ? rest != 0 : mode == 1 && (rest > half_ || (rest == half_ && (r & 1)))) r++;
    return (ushort)(s | r);
}

/* ---- float ---- */

float __rh_scale_f32(float x, int n) { int a = n >> 1; return x * as_float((a + 127) << 23) * as_float((n - a + 127) << 23); }
float __rh_em1_f32(float r) { /* e^r - 1 for |r| < 0.35 */
    float p = fma(fma(fma(fma(fma(1.98412698e-4f, r, 1.38888889e-3f), r, 8.33333333e-3f), r, 4.16666667e-2f), r, 1.66666667e-1f), r, 0.5f);
    return fma(p * r, r, r);
}
float __rh_exp2x_f32(float x, float lo) { /* e^(x + lo) */
    float n = rint(x * 1.44269504f), r;
    if (x > 89.0f) return as_float(0x7f800000);
    if (x < -104.0f) return 0.0f;
    r = fma(n, -0x1.62e43p-1f, x);
    r = fma(n, 1.90465430e-9f, r) + lo;
    return __rh_scale_f32(1.0f + __rh_em1_f32(r), (int)n);
}
float __rh_exp_f32(float x) { return x != x ? x : __rh_exp2x_f32(x, 0.0f); }
float __rh_exp2_f32(float x) {
    float n = rint(x);
    if (x != x) return x;
    if (x >= 128.0f) return as_float(0x7f800000);
    if (x < -150.0f) return 0.0f;
    return __rh_scale_f32(1.0f + __rh_em1_f32((x - n) * 0.693147181f), (int)n);
}
float __rh_exp10_f32(float x) {
    float n = rint(x * 3.32192809f), r;
    if (x != x) return x;
    if (x > 38.6f) return as_float(0x7f800000);
    if (x < -45.5f) return 0.0f;
    r = fma(n, -0.301025391f, x);
    r = fma(n, -4.60503907e-6f, r);
    return __rh_scale_f32(1.0f + __rh_em1_f32(fma(r, 2.30258512f, r * -3.19925e-8f)), (int)n);
}
float __rh_expm1_f32(float x) {
    float n = rint(x * 1.44269504f), r, s;
    if (x != x || x == 0) return x;
    if (x > 20.0f) return __rh_exp2x_f32(x, 0.0f);
    if (x < -18.0f) return -1.0f;
    r = fma(n, -0x1.62e43p-1f, x);
    r = fma(n, 1.90465430e-9f, r);
    s = as_float(((int)n + 127) << 23);
    return n == 0 ? __rh_em1_f32(r) : fma(s, __rh_em1_f32(r), s - 1.0f);
}
/* log(x) as a sum of two floats, for x > 0 */
float2 __rh_logx_f32(float x) {
    int i = as_int(x), e = 0;
    float m, t, u, ul, s, sl, z, p, h, l, k;
    if (i < 0x800000) { i = as_int(x * 0x1p25f); e = -25; }
    i += 0x3f800000 - 0x3f3504f3;
    e += (i >> 23) - 127;
    m = as_float((i & 0x7fffff) + 0x3f3504f3);
    k = (float)e;
    t = m - 1.0f;
    u = m + 1.0f;
    ul = m - (u - 1.0f);
    s = t / u;
    sl = (fma(-s, u, t) - s * ul) / u;
    z = s * s;
    p = fma(fma(fma(fma(fma(0.153846154f, z, 0.181818182f), z, 0.222222222f), z, 0.285714286f), z, 0.4f), z, 0.666666667f) * z * s;
    h = 2.0f * s;
    l = 2.0f * sl + p;
    t = k * 0.693145752f; /* exact */
    u = t + h;
    ul = k == 0 ? 0.0f : h - (u - t);
    l += ul + k * 1.42860677e-6f;
    h = k == 0 ? h : u;
    u = h + l;
    return (float2)(u, l - (u - h));
}
int __rh_logspecial_f32(float x) { return !(x > 0) || isinf(x); }
float __rh_logspec_f32(float x) { return x == 0 ? -as_float(0x7f800000) : x > 0 ? x : as_float(0x7fc00000); }
float __rh_log_f32(float x) { float2 r; if (__rh_logspecial_f32(x)) return __rh_logspec_f32(x); r = __rh_logx_f32(x); return r.x + r.y; }
float __rh_logc_f32(float x, float c, float cl) {
    float2 r;
    float h;
    if (__rh_logspecial_f32(x)) return __rh_logspec_f32(x);
    r = __rh_logx_f32(x);
    h = r.x * c;
    return h + (fma(r.x, c, -h) + r.x * cl + r.y * c);
}
float __rh_log2_f32(float x) { return __rh_logc_f32(x, 1.44269502f, 1.92596303e-8f); }
float __rh_log10_f32(float x) { return __rh_logc_f32(x, 0.434294492f, -1.01030116e-8f); }
float __rh_log1p_f32(float x) {
    float u = 1.0f + x, c;
    float2 r;
    if (x != x || x == 0 || x == as_float(0x7f800000)) return x;
    if (!(x > -1.0f)) return x == -1.0f ? -as_float(0x7f800000) : as_float(0x7fc00000);
    if (fabs(x) < 0x1p-24f) return x;
    c = (x >= 1.0f ? 1.0f - (u - x) : x - (u - 1.0f)) / u;
    r = __rh_logx_f32(u);
    return r.x + (r.y + c);
}
float __rh_powx_f32(float x, float y, float yl) { /* x^(y + yl) for finite x > 0 */
    float2 l = __rh_logx_f32(x);
    float h = y * l.x;
    if (h > 89.0f || h < -104.0f || h != h) return h > 0 ? as_float(0x7f800000) : 0.0f;
    return __rh_exp2x_f32(h, fma(y, l.x, -h) + y * l.y + yl * l.x);
}

/* 2/pi, for the reduction of large angles */
__constant uint __rh_2opi[40] = {
    0xA2F9836E, 0x4E441529, 0xFC2757D1, 0xF534DDC0, 0xDB629599, 0x3C439041, 0xFE5163AB, 0xDEBBC561, 0xB7246E3A, 0x424DD2E0,
    0x06492EEA, 0x09D1921C, 0xFE1DEB1C, 0xB129A73E, 0xE88235F5, 0x2EBB4484, 0xE99C7026, 0xB45F7E41, 0x3991D639, 0x835339F4,
    0x9C845F8B, 0xBDF9283B, 0x1FF897FF, 0xDE05980F, 0xEF2F118B, 0x5A0A6D1F, 0x6D367ECF, 0x27CB09B7, 0x4F463F66, 0x9E5FEA2D,
    0x7527BAC7, 0xEBE5F17B, 0x3D0739F7, 0x8A5292EA, 0x6BFB5FB1, 0x1F8D5D08, 0x56033046, 0xFC7B6BAB, 0xF0CFBC20, 0x9AF4361D};
ulong __rh_2opi64(int bit) { /* 64 bits of it from a bit position, which may be negative */
    int w, s;
    uint a, b, c;
    if (bit <= -64) return 0;
    w = bit >> 5; s = bit & 31;
    a = w < 0 ? 0 : __rh_2opi[w]; b = w < -1 ? 0 : __rh_2opi[w + 1]; c = w < -2 ? 0 : __rh_2opi[w + 2];
    return s ? ((ulong)a << 32 | b) << s | c >> (32 - s) : (ulong)a << 32 | b;
}
float __rh_reduce_f32(float x, int *q) { /* x - q pi/2 */
    float k, r;
    if (fabs(x) < 50000.0f) {
        k = rint(x * 0.636619772f);
        *q = (int)k;
        r = fma(k, -0x1.921fb6p+0f, x);
        r = fma(k, 0x1.777a5cp-25f, r);
        return fma(k, 0x1.ee59dap-50f, r);
    } else {
        int i = as_int(x), e = ((i >> 23) & 255) - 150;      /* x = m 2^e */
        ulong m = (ulong)((i & 0x7fffff) | 0x800000), hi, lo, p;
        long f;
        /* the bits before e - 2 only give multiples of 4 */
        hi = __rh_2opi64(e - 2);
        lo = __rh_2opi64(e + 62);
        p = m * hi + mul_hi(m, lo);                          /* 2 bits of q, then the fraction */
        *q = (int)(p >> 62);
        f = (long)(p << 2);                                  /* to [-1/2, 1/2) */
        if (f < 0) (*q)++;
#ifdef NO_DOUBLE
        f >>= 2;
        k = (float)f;                                        /* f = k + the rest, times pi/2 in two parts */
        r = k * 0x1.921fb6p-62f;
        r += fma(k, 0x1.921fb6p-62f, -r) + (k * -0x1.777a5cp-87f + (float)(f - (long)k) * 0x1.921fb6p-62f);
#else
        r = (float)((double)f * 0x1.921fb54442d18p-64);
#endif
        if (i < 0) { *q = -*q; r = -r; }
        return r;
    }
}
float __rh_ksin_f32(float r) { float z = r * r; return fma(fma(fma(-1.95152959e-4f, z, 8.33216087e-3f), z, -1.66666546e-1f) * z, r, r); }
float __rh_kcos_f32(float r) { float z = r * r; return fma(fma(fma(2.44331571e-5f, z, -1.38873163e-3f), z, 4.16666457e-2f), z * z, fma(z, -0.5f, 1.0f)); }

/* ---- double ---- */

double __rh_scale_f64(double x, int n) { int a = n >> 1; return x * as_double((long)(a + 1023) << 52) * as_double((long)(n - a + 1023) << 52); }
double __rh_em1_f64(double r) {
    double p = 1.0 / 6227020800.0;
    p = fma(p, r, 1.0 / 479001600.0); p = fma(p, r, 1.0 / 39916800.0); p = fma(p, r, 1.0 / 3628800.0); p = fma(p, r, 1.0 / 362880.0);
    p = fma(p, r, 1.0 / 40320.0); p = fma(p, r, 1.0 / 5040.0); p = fma(p, r, 1.0 / 720.0); p = fma(p, r, 1.0 / 120.0);
    p = fma(p, r, 1.0 / 24.0); p = fma(p, r, 1.0 / 6.0); p = fma(p, r, 0.5);
    return fma(p * r, r, r);
}
double __rh_exp2x_f64(double x, double lo) {
    double n = rint(x * 1.4426950408889634), r;
    if (x > 710.0) return as_double(0x7ff0000000000000L);
    if (x < -746.0) return 0.0;
    r = fma(n, -6.93147180369123816490e-01, x);
    r = fma(n, -1.90821492927058770002e-10, r) + lo;
    return __rh_scale_f64(1.0 + __rh_em1_f64(r), (int)n);
}
double __rh_exp_f64(double x) { return x != x ? x : __rh_exp2x_f64(x, 0.0); }
double __rh_exp2_f64(double x) {
    double n = rint(x), r = x - n;
    if (x != x) return x;
    if (x >= 1024.0) return as_double(0x7ff0000000000000L);
    if (x < -1076.0) return 0.0;
    return __rh_scale_f64(1.0 + __rh_em1_f64(fma(r, 0.69314718055994530942, r * 2.3190468138462996e-17)), (int)n);
}
double __rh_exp10_f64(double x) {
    double n = rint(x * 3.3219280948873623479), r;
    if (x != x) return x;
    if (x > 308.3) return as_double(0x7ff0000000000000L);
    if (x < -324.0) return 0.0;
    r = fma(n, -0x1.34413509f79ffp-2, x);
    r = fma(n, 0x1.9dc1da994fd21p-59, r);
    return __rh_scale_f64(1.0 + __rh_em1_f64(fma(r, 2.302585092994045684, r * -2.1707562233822494e-16)), (int)n);
}
double __rh_expm1_f64(double x) {
    double n = rint(x * 1.4426950408889634), r, s;
    if (x != x || x == 0) return x;
    if (x > 40.0) return __rh_exp2x_f64(x, 0.0);
    if (x < -38.0) return -1.0;
    r = fma(n, -6.93147180369123816490e-01, x);
    r = fma(n, -1.90821492927058770002e-10, r);
    s = as_double((long)((int)n + 1023) << 52);
    return n == 0 ? __rh_em1_f64(r) : fma(s, __rh_em1_f64(r), s - 1.0);
}
double2 __rh_logx_f64(double x) {
    long i = as_long(x);
    int e = 0;
    double m, t, u, ul, s, sl, z, zl, p, h, l, k, c, cl;
    if (i < 0x10000000000000L) { i = as_long(x * 0x1p54); e = -54; }
    i += 0x3ff0000000000000L - 0x3fe6a09e667f3bcdL;
    e += (int)(i >> 52) - 1023;
    m = as_double((i & 0xfffffffffffffL) + 0x3fe6a09e667f3bcdL);
    k = (double)e;
    t = m - 1.0;
    u = m + 1.0;
    ul = m - (u - 1.0);
    s = t / u;
    sl = (fma(-s, u, t) - s * ul) / u;
    z = s * s;
    zl = fma(s, s, -z) + 2.0 * s * sl;
    p = 2.0 / 27.0;
    p = fma(p, z, 2.0 / 25.0); p = fma(p, z, 2.0 / 23.0); p = fma(p, z, 2.0 / 21.0); p = fma(p, z, 2.0 / 19.0); p = fma(p, z, 2.0 / 17.0);
    p = fma(p, z, 2.0 / 15.0); p = fma(p, z, 2.0 / 13.0); p = fma(p, z, 2.0 / 11.0); p = fma(p, z, 2.0 / 9.0); p = fma(p, z, 2.0 / 7.0); p = fma(p, z, 2.0 / 5.0);
    /* c + cl = z (2/3 + z p), then times s */
    c = 0.66666666666666662966; cl = fma(z, p, 3.7007434154171884e-17);
    t = c + cl; cl = cl - (t - c); c = t;
    h = z * c; l = fma(z, c, -h) + z * cl + zl * c;
    c = s * h; cl = fma(s, h, -c) + s * l + sl * h;
    h = 2.0 * s;
    t = h + c;
    l = c - (t - h) + cl + 2.0 * sl;
    h = t;
    t = k * 6.93147180369123816490e-01; /* exact */
    u = t + h;
    ul = k == 0 ? 0.0 : h - (u - t);
    l += ul + k * 1.90821492927058770002e-10;
    h = k == 0 ? h : u;
    u = h + l;
    return (double2)(u, l - (u - h));
}
int __rh_logspecial_f64(double x) { return !(x > 0) || isinf(x); }
double __rh_logspec_f64(double x) { return x == 0 ? -as_double(0x7ff0000000000000L) : x > 0 ? x : as_double(0x7ff8000000000000L); }
double __rh_log_f64(double x) { double2 r; if (__rh_logspecial_f64(x)) return __rh_logspec_f64(x); r = __rh_logx_f64(x); return r.x + r.y; }
double __rh_logc_f64(double x, double c, double cl) {
    double2 r;
    double h;
    if (__rh_logspecial_f64(x)) return __rh_logspec_f64(x);
    r = __rh_logx_f64(x);
    h = r.x * c;
    return h + (fma(r.x, c, -h) + r.x * cl + r.y * c);
}
double __rh_log2_f64(double x) { return __rh_logc_f64(x, 1.4426950408889633870, 2.0355273740931033e-17); }
double __rh_log10_f64(double x) { return __rh_logc_f64(x, 0.43429448190325181667, 1.0983196502167651e-17); }
double __rh_log1p_f64(double x) {
    double u = 1.0 + x, c;
    double2 r;
    if (x != x || x == 0 || isinf(x) && x > 0) return x;
    if (!(x > -1.0)) return x == -1.0 ? -as_double(0x7ff0000000000000L) : as_double(0x7ff8000000000000L);
    if (fabs(x) < 0x1p-53) return x;
    c = (x >= 1.0 ? 1.0 - (u - x) : x - (u - 1.0)) / u;
    r = __rh_logx_f64(u);
    return r.x + (r.y + c);
}
double __rh_powx_f64(double x, double y, double yl) {
    double2 l = __rh_logx_f64(x);
    double h = y * l.x;
    if (h > 710.0 || h < -746.0 || h != h) return h > 0 ? as_double(0x7ff0000000000000L) : 0.0;
    return __rh_exp2x_f64(h, fma(y, l.x, -h) + y * l.y + yl * l.x);
}
double __rh_reduce_f64(double x, int *q) {
    double k, r, t, w;
    if (fabs(x) < 1e5) {
        k = rint(x * 0.63661977236758138);
        *q = (int)k;
        r = fma(k, -1.5707963267948965580e+00, x);
        t = k * -6.1232339957367660359e-17;
        w = r + t;
        t = (r - w + t) + fma(k, -6.1232339957367660359e-17, -t) + k * 1.4973849048591833e-33;
        return w + t;
    } else {
        long i = as_long(x), f;
        int e = (int)((i >> 52) & 2047) - 1075;
        ulong m = (ulong)(i & 0xfffffffffffffL) | 1UL << 52, a = __rh_2opi64(e - 2), b = __rh_2opi64(e + 62), c = __rh_2opi64(e + 126), hi, lo, t2;
        hi = m * a + mul_hi(m, b);
        lo = m * b;
        t2 = lo + mul_hi(m, c);
        if (t2 < lo) hi++;
        lo = t2;
        *q = (int)(hi >> 62);
        f = (long)(hi << 2 | lo >> 62);
        lo <<= 2;
        if (f < 0) (*q)++;
        /* the fraction f:lo as a double, exact enough even after cancellation */
        if (f < 0) { f = ~f; lo = ~lo; w = -1.0; } else w = 1.0;
        if (f == 0) r = (double)lo * 0x1p-128;
        else { int n = (int)clz(f); ulong g = n ? (ulong)f << n | lo >> (64 - n) : (ulong)f; r = ldexp((double)g, -64 - n); }
        r = r * w * 1.5707963267948965580;
        if (i < 0) { *q = -*q; r = -r; }
        return r;
    }
}
double __rh_ksin_f64(double x) {
    double z = x * x, r = 1.58969099521155010221e-10;
    r = fma(r, z, -2.50507602534068634195e-08); r = fma(r, z, 2.75573137070700676789e-06); r = fma(r, z, -1.98412698298579493134e-04);
    r = fma(r, z, 8.33333333332248946124e-03); r = fma(r, z, -1.66666666666666324348e-01);
    return fma(r * z, x, x);
}
double __rh_kcos_f64(double x) {
    double z = x * x, r = -1.13596475577881948265e-11, h, w;
    r = fma(r, z, 2.08757232129817482790e-09); r = fma(r, z, -2.75573143513906633035e-07); r = fma(r, z, 2.48015872894767294178e-05);
    r = fma(r, z, -1.38888888888741095749e-03); r = fma(r, z, 4.16666666666666019037e-02);
    h = 0.5 * z;
    w = 1.0 - h;
    return w + (((1.0 - w) - h) + z * z * r);
}

/* ---- both again: made from the parts above ---- */

float __rh_atan_f32(float x); float __rh_asin_f32(float x); float __rh_acos_f32(float x);
double __rh_atan_f64(double x); double __rh_asin_f64(double x); double __rh_acos_f64(double x);

#define INF_f32 as_float(0x7f800000)
#define INF_f64 as_double(0x7ff0000000000000L)
#define NAN_f32 as_float(0x7fc00000)
#define NAN_f64 as_double(0x7ff8000000000000L)
#define X(T, S, BIGX, HALFX, EPS) \
    T __rh_sin_##S(T x) { \
        int q; T r, v; \
        if (!isfinite(x)) return NAN_##S; \
        if (x == 0) return x; \
        r = __rh_reduce_##S(x, &q); \
        v = q & 1 ? __rh_kcos_##S(r) : __rh_ksin_##S(r); \
        return q & 2 ? -v : v; \
    } \
    T __rh_cos_##S(T x) { \
        int q; T r, v; \
        if (!isfinite(x)) return NAN_##S; \
        r = __rh_reduce_##S(x, &q); \
        v = q & 1 ? __rh_ksin_##S(r) : __rh_kcos_##S(r); \
        return (q + 1) & 2 ? -v : v; \
    } \
    T __rh_sincos_##S(T x, T *c) { *c = cos(x); return sin(x); } \
    T __rh_tan_##S(T x) { \
        int q; T r, s, c; \
        if (!isfinite(x)) return NAN_##S; \
        if (x == 0) return x; \
        r = __rh_reduce_##S(x, &q); \
        s = __rh_ksin_##S(r); c = __rh_kcos_##S(r); \
        return q & 1 ? -c / s : s / c; \
    } \
    T __rh_redpi_##S(T x, int *q) { /* x mod 2 as q / 2 + r */ \
        T k, y = x - (T)2 * trunc(x * (T)0.5); \
        k = rint(y * (T)2); \
        *q = (int)k; \
        return y - k * (T)0.5; \
    } \
    T __rh_sinpi_##S(T x) { \
        int q; T r, v; \
        if (!isfinite(x)) return NAN_##S; \
        r = __rh_redpi_##S(x, &q); \
        if (r == 0 && !(q & 1)) return copysign((T)0, x); \
        r *= (T)3.14159265358979323846; \
        v = q & 1 ? __rh_kcos_##S(r) : __rh_ksin_##S(r); \
        return q & 2 ? -v : v; \
    } \
    T __rh_cospi_##S(T x) { \
        int q; T r, v; \
        if (!isfinite(x)) return NAN_##S; \
        r = __rh_redpi_##S(x, &q); \
        if (r == 0 && (q & 1)) return (T)0; \
        r *= (T)3.14159265358979323846; \
        v = q & 1 ? __rh_ksin_##S(r) : __rh_kcos_##S(r); \
        return (q + 1) & 2 ? -v : v; \
    } \
    T __rh_tanpi_##S(T x) { \
        T k, r, s, c; int odd; \
        if (!isfinite(x)) return NAN_##S; \
        r = __rh_redpi_##S(x, &odd); \
        if (r == 0) { \
            if (odd & 1) return (odd == 1 || odd == -3) ? INF_##S : -INF_##S; \
            return odd & 2 ? copysign((T)0, -x) : copysign((T)0, x); \
        } \
        r *= (T)3.14159265358979323846; \
        s = __rh_ksin_##S(r); c = __rh_kcos_##S(r); \
        return odd & 1 ? -c / s : s / c; \
    } \
    T __rh_powr_##S(T x, T y) { \
        if (x != x || y != y || x < 0) return NAN_##S; \
        if (x == 0) return y == 0 ? NAN_##S : y < 0 ? INF_##S : (T)0; \
        if (isinf(x)) return y == 0 ? NAN_##S : y < 0 ? (T)0 : INF_##S; \
        if (x == (T)1) return isinf(y) ? NAN_##S : (T)1; \
        if (isinf(y)) return (x > (T)1) == (y > 0) ? INF_##S : (T)0; \
        return __rh_powx_##S(x, y, (T)0); \
    } \
    T __rh_powi_##S(T x, T y, T yl, int odd) { /* for any x, where y is an integer */ \
        T a = fabs(x), r; \
        if (x != x) return x; \
        if (a == 0) r = y < 0 ? INF_##S : (T)0; \
        else if (isinf(a)) r = y < 0 ? (T)0 : INF_##S; \
        else r = a == (T)1 ? a : __rh_powx_##S(a, y, yl); \
        return odd && signbit(x) ? -r : r; \
    } \
    T __rh_pow_##S(T x, T y) { \
        T a = fabs(x), t; \
        if (y == 0 || x == (T)1) return (T)1; \
        if (x != x || y != y) return x + y; \
        if (isinf(y)) return a == (T)1 ? (T)1 : (a > (T)1) == (y > 0) ? INF_##S : (T)0; \
        t = trunc(y); \
        if (t != y) { \
            if (x < 0 && !isinf(x)) return NAN_##S; \
            return __rh_powi_##S(a, y, (T)0, 0); \
        } \
        return __rh_powi_##S(x, y, (T)0, trunc(y * (T)0.5) * (T)2 != y); \
    } \
    T __rh_pown_##S(T x, int n) { T y = (T)n; return n == 0 ? (T)1 : __rh_powi_##S(x, y, (T)((long)n - (long)y), n & 1); } \
    T __rh_rootn_##S(T x, int n) { \
        T y = (T)1 / (T)n; \
        if (n == 0 || (x < 0 && !(n & 1))) return NAN_##S; \
        return __rh_powi_##S(x, y, fma(-y, (T)n, (T)1) * y, n & 1); \
    } \
    T __rh_sinh_##S(T x) { \
        T a = fabs(x), h = copysign((T)0.5, x), t; \
        if (!isfinite(x) || x == 0) return x; \
        if (a > BIGX) { t = exp((T)0.5 * a); return h * t * t; } \
        t = expm1(a); \
        return a < (T)1 ? h * ((T)2 * t - t * t / (t + (T)1)) : h * (t + t / (t + (T)1)); \
    } \
    T __rh_cosh_##S(T x) { \
        T a = fabs(x), t; \
        if (a > BIGX) { t = exp((T)0.5 * a); return (T)0.5 * t * t; } \
        t = exp(a); \
        return (T)0.5 * t + (T)0.5 / t; \
    } \
    T __rh_tanh_##S(T x) { \
        T a = fabs(x), t; \
        if (x != x || x == 0) return x; \
        if (a > (T)22) return copysign((T)1, x); \
        if (a >= (T)1) { t = expm1((T)2 * a); t = (T)1 - (T)2 / (t + (T)2); } \
        else { t = expm1((T)-2 * a); t = -t / (t + (T)2); } \
        return copysign(t, x); \
    } \
    T __rh_asinh_##S(T x) { \
        T a = fabs(x), t; \
        if (!isfinite(x) || x == 0) return x; \
        if (a > HALFX) t = log(a) + (T)0.69314718055994530942; \
        else if (a > (T)2) t = log((T)2 * a + (T)1 / (sqrt(a * a + (T)1) + a)); \
        else { t = a * a; t = log1p(a + t / ((T)1 + sqrt((T)1 + t))); } \
        return copysign(t, x); \
    } \
    T __rh_acosh_##S(T x) { \
        T t; \
        if (!(x >= (T)1)) return NAN_##S; \
        if (isinf(x)) return x; \
        if (x > HALFX) return log(x) + (T)0.69314718055994530942; \
        if (x > (T)2) return log((T)2 * x - (T)1 / (x + sqrt(x * x - (T)1))); \
        t = x - (T)1; \
        return log1p(t + sqrt((T)2 * t + t * t)); \
    } \
    T __rh_atanh_##S(T x) { \
        T a = fabs(x), t; \
        if (!(a <= (T)1)) return NAN_##S; \
        if (a == (T)1) return copysign(INF_##S, x); \
        if (a < EPS) return x; \
        t = a + a; \
        t = a < (T)0.5 ? (T)0.5 * log1p(t + t * a / ((T)1 - a)) : (T)0.5 * log1p(t / ((T)1 - a)); \
        return copysign(t, x); \
    } \
    T __rh_atan2_##S(T y, T x) { \
        T a = fabs(x), b = fabs(y), r; \
        if (x != x || y != y) return x + y; \
        if (b == 0) r = (T)0; \
        else if (a == 0 || (isinf(b) && !isinf(a))) r = (T)1.57079632679489661923; \
        else if (isinf(a)) r = isinf(b) ? (T)0.78539816339744830962 : (T)0; \
        else r = b > a ? (T)1.57079632679489661923 - atan(a / b) : atan(b / a); \
        if (signbit(x)) r = (T)3.14159265358979323846 - r; \
        return copysign(r, y); \
    } \
    T __rh_acospi_##S(T x) { return acos(x) * (T)0.31830988618379067154; } \
    T __rh_asinpi_##S(T x) { return asin(x) * (T)0.31830988618379067154; } \
    T __rh_atanpi_##S(T x) { return atan(x) * (T)0.31830988618379067154; } \
    T __rh_atan2pi_##S(T y, T x) { return atan2(y, x) * (T)0.31830988618379067154; } \
    /* s is a sum of squares, m the largest absolute value */ \
    T __rh_dot_##S(T a, T b) { return a * b; } \
    T __rh_dot_##S##_1(T a, T b) { return a * b; } \
    T __rh_dot_##S##_2(T##2 a, T##2 b) { return a.x * b.x + a.y * b.y; } \
    T __rh_dot_##S##_3(T##3 a, T##3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; } \
    T __rh_dot_##S##_4(T##4 a, T##4 b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; } \
    T##3 __rh_cross_##S##_3(T##3 a, T##3 b) { return (T##3)(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); } \
    T##4 __rh_cross_##S##_4(T##4 a, T##4 b) { return (T##4)(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, (T)0); } \
    T __rh_maxabs_##S##_1(T a) { return fabs(a); } \
    T __rh_maxabs_##S##_2(T##2 a) { return fmax(fabs(a.x), fabs(a.y)); } \
    T __rh_maxabs_##S##_3(T##3 a) { return fmax(fmax(fabs(a.x), fabs(a.y)), fabs(a.z)); } \
    T __rh_maxabs_##S##_4(T##4 a) { return fmax(fmax(fabs(a.x), fabs(a.y)), fmax(fabs(a.z), fabs(a.w))); }
X(float, f32, 40.0f, 0x1p20f, 0x1p-13f)
X(double, f64, 300.0, 0x1p40, 0x1p-28)
#undef X
#define X(T, V, S, N, LO, HI, UP, DOWN) \
    T __rh_length_##S##_##N(V a) { \
        T s = __rh_dot_##S##_##N(a, a), m; \
        if (s > LO && s < HI) return sqrt(s); \
        m = __rh_maxabs_##S##_##N(a); \
        if (m == 0 || isinf(m)) return m; \
        if (m < (T)1) { a *= UP; return sqrt(__rh_dot_##S##_##N(a, a)) * DOWN; } \
        a *= DOWN; \
        return sqrt(__rh_dot_##S##_##N(a, a)) * UP; \
    } \
    T __rh_distance_##S##_##N(V a, V b) { return __rh_length_##S##_##N(a - b); } \
    V __rh_normalize_##S##_##N(V a) { \
        T s = __rh_dot_##S##_##N(a, a), m; \
        if (s > LO && s < HI) return a * rsqrt(s); \
        m = __rh_maxabs_##S##_##N(a); \
        if (m == 0 || s != s) return a; \
        if (isinf(m)) { a = select((V)0, copysign((V)1, a), isinf(a)); m = (T)1; } \
        if (m > (T)1) return a * rsqrt(__rh_dot_##S##_##N(a * DOWN, a * DOWN)) * DOWN; /* small elements must not vanish before the end */ \
        if (m < (T)1) a *= UP; \
        return a * rsqrt(__rh_dot_##S##_##N(a, a)); \
    } \
    T __rh_fast_length_##S##_##N(V a) { return sqrt(__rh_dot_##S##_##N(a, a)); } \
    T __rh_fast_distance_##S##_##N(V a, V b) { return __rh_fast_length_##S##_##N(a - b); } \
    V __rh_fast_normalize_##S##_##N(V a) { T s = __rh_dot_##S##_##N(a, a); return s == 0 ? a : a * rsqrt(s); }
#define Y(N, V, W) X(float, V, f32, N, 0x1p-100f, 0x1p100f, 0x1p100f, 0x1p-100f) X(double, W, f64, N, 0x1p-900, 0x1p900, 0x1p600, 0x1p-600)
Y(2, float2, double2) Y(3, float3, double3) Y(4, float4, double4)
#undef X
#undef Y
#define X(T, S) \
    T __rh_length_##S##_1(T a) { return fabs(a); } T __rh_fast_length_##S##_1(T a) { return fabs(a); } \
    T __rh_distance_##S##_1(T a, T b) { return fabs(a - b); } T __rh_fast_distance_##S##_1(T a, T b) { return fabs(a - b); } \
    T __rh_normalize_##S##_1(T a) { return sign(a); } T __rh_fast_normalize_##S##_1(T a) { return sign(a); }
X(float, f32) X(double, f64)
#undef X

float __rh_atan_f32(float x) {
    float a = fabs(x), y = 0.0f, z;
    if (x != x) return x;
    if (a > 2.41421356f) { y = 1.57079633f; a = -1.0f / a; }
    else if (a > 0.414213562f) { y = 0.785398163f; a = (a - 1.0f) / (a + 1.0f); }
    z = a * a;
    a = fma(fma(fma(fma(8.05374450e-2f, z, -1.38776856e-1f), z, 1.99777106e-1f), z, -3.33329492e-1f) * z, a, a);
    return copysign(y + a, x);
}
float __rh_kasin_f32(float x) { /* |x| <= 1/2 */
    float z = x * x;
    return fma(fma(fma(fma(fma(4.21631990e-2f, z, 2.41813111e-2f), z, 4.54700260e-2f), z, 7.49530027e-2f), z, 1.66667524e-1f) * z, x, x);
}
float __rh_asin_f32(float x) {
    float a = fabs(x);
    if (!(a <= 1.0f)) return as_float(0x7fc00000);
    return a <= 0.5f ? __rh_kasin_f32(x) : copysign(1.57079633f - 2.0f * __rh_kasin_f32(sqrt(0.5f * (1.0f - a))), x);
}
float __rh_acos_f32(float x) {
    float a = fabs(x), t;
    if (!(a <= 1.0f)) return as_float(0x7fc00000);
    if (a <= 0.5f) return 1.57079633f - (__rh_kasin_f32(x) + 4.37113883e-8f);
    t = 2.0f * __rh_kasin_f32(sqrt(0.5f * (1.0f - a)));
    return x > 0 ? t : 3.14159274f - (t + 8.74227766e-8f);
}
float __rh_cbrt_f32(float x) {
    float a, t, u, r, s = 1.0f;
    x = FZ_f32(x);
    a = fabs(x);
    if (x == 0 || !isfinite(x)) return x;
    if (a < 0x1p-126f) { a *= 0x1p24f; s = 0x1p-8f; }
    t = as_float(as_int(a) / 3 + 709958130);
    t = t - (t - a / (t * t)) * 0.333333333f;
    t = t - (t - a / (t * t)) * 0.333333333f;
    t = t - (t - a / (t * t)) * 0.333333333f;
    u = t * t;
    r = fma(u, t, -a) + fma(t, t, -u) * t;
    return copysign((t - r / (3.0f * u)) * s, x);
}
float __rh_hypot_f32(float x, float y) {
    float a = fmax(fabs(x), fabs(y)), b = fmin(fabs(x), fabs(y)), s = 1.0f;
    if (isinf(x) || isinf(y)) return as_float(0x7f800000);
    if (x != x || y != y) return x + y;
    if (a > 0x1p60f) { s = 0x1p70f; a *= 0x1p-70f; b *= 0x1p-70f; }
    else if (a < 0x1p-40f) { s = 0x1p-100f; a *= 0x1p100f; b *= 0x1p100f; } /* so that no square is denormal */
    return sqrt(fma(a, a, b * b)) * s;
}
double __rh_atan_f64(double x) {
    double a = fabs(x), hi = 0.0, lo = 0.0, z, w, s;
    if (x != x) return x;
    if (a >= 2.4375) { if (a > 0x1p66) return copysign(1.57079632679489661923, x); hi = 1.57079632679489655800e+00; lo = 6.12323399573676603587e-17; a = -1.0 / a; }
    else if (a >= 1.1875) { hi = 9.82793723247329054082e-01; lo = 1.39033110312309984516e-17; a = (a - 1.5) / (1.0 + 1.5 * a); }
    else if (a >= 0.6875) { hi = 7.85398163397448278999e-01; lo = 3.06161699786838301793e-17; a = (a - 1.0) / (a + 1.0); }
    else if (a >= 0.4375) { hi = 4.63647609000806093515e-01; lo = 2.26987774529616870924e-17; a = (2.0 * a - 1.0) / (2.0 + a); }
    z = a * a;
    s = 1.62858201153657823623e-02;
    s = fma(s, z, -3.65315727442169155270e-02); s = fma(s, z, 4.97687799461593236017e-02); s = fma(s, z, -5.83357013379057348645e-02);
    s = fma(s, z, 6.66107313738753120669e-02); s = fma(s, z, -7.69187620504482999495e-02); s = fma(s, z, 9.09088713343650656196e-02);
    s = fma(s, z, -1.11111104054623557880e-01); s = fma(s, z, 1.42857142725034663711e-01); s = fma(s, z, -1.99999999998764832476e-01);
    s = fma(s, z, 3.33333333333329318027e-01);
    w = a * z * s;
    return copysign(hi == 0 ? a - w : hi - ((w - lo) - a), x);
}
double __rh_rasin_f64(double z) {
    double p = 3.47933107596021167570e-05, q = 7.70381505559019352791e-02;
    p = fma(p, z, 7.91534994289814532176e-04); p = fma(p, z, -4.00555345006794114027e-02); p = fma(p, z, 2.01212532134862925881e-01);
    p = fma(p, z, -3.25565818622400915405e-01); p = fma(p, z, 1.66666666666666657415e-01);
    q = fma(q, z, -6.88283971605453293030e-01); q = fma(q, z, 2.02094576023350569471e+00); q = fma(q, z, -2.40339491173441421878e+00); q = fma(q, z, 1.0);
    return z * p / q;
}
double __rh_asin_f64(double x) {
    double a = fabs(x), z, s, w;
    if (!(a <= 1.0)) return as_double(0x7ff8000000000000L);
    if (a <= 0.5) return a < 0x1p-27 ? x : x + x * __rh_rasin_f64(x * x);
    z = 0.5 * (1.0 - a);
    s = sqrt(z);
    w = s == 0 ? 0.0 : fma(-s, s, z) / (2.0 * s);
    s = 1.57079632679489655800e+00 - (2.0 * (s + (s * __rh_rasin_f64(z) + w)) - 6.12323399573676603587e-17);
    return copysign(s, x);
}
double __rh_acos_f64(double x) {
    double a = fabs(x), z, s, w;
    if (!(a <= 1.0)) return as_double(0x7ff8000000000000L);
    if (a <= 0.5) return 1.57079632679489655800e+00 - (x - (6.12323399573676603587e-17 - x * __rh_rasin_f64(x * x)));
    z = 0.5 * (1.0 - a);
    s = sqrt(z);
    w = s == 0 ? 0.0 : fma(-s, s, z) / (2.0 * s);
    w = s * __rh_rasin_f64(z) + w;
    return x > 0 ? 2.0 * (s + w) : 3.14159265358979311600e+00 - 2.0 * (s + (w - 6.12323399573676603587e-17));
}
double __rh_cbrt_f64(double x) {
    double a = fabs(x), t, u, r, s = 1.0;
    int i;
    if (x == 0 || !isfinite(x)) return x;
    if (a < 0x1p-1022) { a *= 0x1p54; s = 0x1p-18; }
    t = as_double((long)(((ulong)as_long(a) >> 32) / 3 + 715094163) << 32);
    for (i = 0; i < 4; i++) t = t - (t - a / (t * t)) * 0.33333333333333333333;
    u = t * t;
    r = fma(u, t, -a) + fma(t, t, -u) * t;
    return copysign((t - r / (3.0 * u)) * s, x);
}
double __rh_hypot_f64(double x, double y) {
    double a = fmax(fabs(x), fabs(y)), b = fmin(fabs(x), fabs(y)), s = 1.0;
    if (isinf(x) || isinf(y)) return as_double(0x7ff0000000000000L);
    if (x != x || y != y) return x + y;
    if (a > 0x1p500) { s = 0x1p600; a *= 0x1p-600; b *= 0x1p-600; }
    else if (a < 0x1p-450) { s = 0x1p-600; a *= 0x1p600; b *= 0x1p600; }
    return sqrt(fma(a, a, b * b)) * s;
}

/* the error function, after Sun's fdlibm */
double __rh_poly(double x, __constant double *c, int n) { double r = c[n - 1]; int i; for (i = n - 2; i >= 0; i--) r = fma(r, x, c[i]); return r; }
__constant double __rh_erf_pp[5] = {1.28379167095512558561e-01, -3.25042107247001499370e-01, -2.84817495755985104766e-02, -5.77027029648944159157e-03, -2.37630166566501626084e-05};
__constant double __rh_erf_qq[6] = {1.0, 3.97917223959155352819e-01, 6.50222499887672944485e-02, 5.08130628187576562776e-03, 1.32494738004321644526e-04, -3.96022827877536812320e-06};
__constant double __rh_erf_pa[7] = {-2.36211856075265944077e-03, 4.14856118683748331666e-01, -3.72207876035701323847e-01, 3.18346619901161753674e-01, -1.10894694282396677476e-01, 3.54783043256182359371e-02, -2.16637559486879084300e-03};
__constant double __rh_erf_qa[7] = {1.0, 1.06420880400844228286e-01, 5.40397917702171048937e-01, 7.18286544141962662868e-02, 1.26171219808761642112e-01, 1.36370839120290507362e-02, 1.19844998467991074170e-02};
__constant double __rh_erf_ra[8] = {-9.86494403484714822705e-03, -6.93858572707181764372e-01, -1.05586262253232909814e+01, -6.23753324503260060396e+01, -1.62396669462573470355e+02, -1.84605092906711035994e+02, -8.12874355063065934246e+01, -9.81432934416914548592e+00};
__constant double __rh_erf_sa[9] = {1.0, 1.96512716674392571292e+01, 1.37657754143519042600e+02, 4.34565877475229228821e+02, 6.45387271733267880336e+02, 4.29008140027567833386e+02, 1.08635005541779435134e+02, 6.57024977031928170135e+00, -6.04244152148580987438e-02};
__constant double __rh_erf_rb[7] = {-9.86494292470009928597e-03, -7.99283237680523006574e-01, -1.77579549177547519889e+01, -1.60636384855821916062e+02, -6.37566443368389627722e+02, -1.02509513161107724954e+03, -4.83519191608651397019e+02};
__constant double __rh_erf_sb[8] = {1.0, 3.03380607434824582924e+01, 3.25792512996573918826e+02, 1.53672958608443695994e+03, 3.19985821950859553908e+03, 2.55305040643316442583e+03, 4.74528541206955367215e+02, -2.24409524465858183362e+01};
double __rh_erfcx(double x) { /* erfc for x >= 0.84375 */
    double s, z, r;
    if (x < 1.25) { s = x - 1.0; return 1.0 - 8.45062911510467529297e-01 - __rh_poly(s, __rh_erf_pa, 7) / __rh_poly(s, __rh_erf_qa, 7); }
    if (x > 28.0) return 0.0;
    s = 1.0 / (x * x);
    r = x < 1.0 / 0.35 ? __rh_poly(s, __rh_erf_ra, 8) / __rh_poly(s, __rh_erf_sa, 9) : __rh_poly(s, __rh_erf_rb, 7) / __rh_poly(s, __rh_erf_sb, 8);
    z = as_double(as_long(x) & (long)0xffffffff00000000UL);
    return exp(-z * z - 0.5625) * exp((z - x) * (z + x) + r) / x;
}
double __rh_erf_f64(double x) {
    double a = fabs(x), z;
    if (x != x) return x;
    if (a < 0.84375) { z = x * x; return a < 0x1p-28 ? x + x * 1.28379167095512586316e-01 : x + x * (__rh_poly(z, __rh_erf_pp, 5) / __rh_poly(z, __rh_erf_qq, 6)); }
    return copysign(a > 6.0 ? 1.0 : 1.0 - __rh_erfcx(a), x);
}
double __rh_erfc_f64(double x) {
    double a = fabs(x), z, y;
    if (x != x) return x;
    if (a < 0.84375) {
        z = x * x;
        y = __rh_poly(z, __rh_erf_pp, 5) / __rh_poly(z, __rh_erf_qq, 6);
        return x < 0.25 ? 1.0 - (x + x * y) : 0.5 - (x - 0.5 + x * y);
    }
    return x > 0 ? __rh_erfcx(a) : 2.0 - __rh_erfcx(a);
}
/* ---- float only ----
   for GPUs without double; the constants are Chebyshev fits */

#ifdef NO_DOUBLE
__constant float __rh_erf_c[8] = {1.128379167e+00f, -3.761263848e-01f, 1.128378262e-01f, -2.686543831e-02f, 5.221053413e-03f, -8.484396551e-04f, 1.126825389e-04f, -9.673590811e-06f};
__constant float __rh_erfc_c[12] = {6.265040291e-01f, -6.781055300e-02f, -2.378114678e-02f, 6.482257468e-02f, -5.963684499e-02f, 3.415411777e-02f, -1.188509539e-02f, 1.263699787e-03f, 9.434414500e-04f, -3.852598682e-04f, -5.021174831e-05f, 5.192743089e-05f};
__constant float __rh_gam_c[13] = {9.999999998e-01f, -5.772155984e-01f, 9.890521181e-01f, -9.073895576e-01f, 9.806417430e-01f, -9.740218555e-01f, 9.547031353e-01f, -8.673792683e-01f, 6.871419475e-01f, -4.353099711e-01f, 1.995653119e-01f, -5.749988317e-02f, 7.711878457e-03f};
__constant float __rh_lgam_c[12] = {4.831289413e-01f, -1.459598563e-01f, 6.291255866e-02f, -3.131041665e-02f, 1.677378576e-02f, -9.399033177e-03f, 5.615771003e-03f, -3.366808183e-03f, 1.382374435e-03f, -7.394935389e-04f, 1.452392383e-03f, -9.572054523e-04f};
float __rh_polyf(float x, __constant float *c, int n) { float r = c[n - 1]; int i; for (i = n - 2; i >= 0; i--) r = fma(r, x, c[i]); return r; }
float __rh_erfcpos(float a) { /* erfc for a >= 0.75 */
    float z = a * a, e = fma(a, a, -z);
    if (a > 10.5f) return 0.0f;
    return __rh_exp2x_f32(-z, -e) * (__rh_polyf((a - 3.0f) / (a + 3.0f), __rh_erfc_c, 12) / (a + 0.5f));
}
float __rh_erf_f32(float x) {
    float a = fabs(x);
    if (x != x) return x;
    if (a < 1.0f) return x * __rh_polyf(x * x, __rh_erf_c, 8);
    return copysign(a > 4.0f ? 1.0f : 1.0f - __rh_erfcpos(a), x);
}
float __rh_erfc_f32(float x) {
    if (x != x) return x;
    if (fabs(x) < 0.75f) return 1.0f - x * __rh_polyf(x * x, __rh_erf_c, 8);
    return x < 0 ? 2.0f - __rh_erfcpos(-x) : __rh_erfcpos(x);
}
float __rh_tgamma_f32(float x) { /* gamma of a number from 1 to 2, times or divided by the steps from there to x */
    float p = 1.0f, l = 0.0f, h, s = 1.0f, y = x;
    if (x != x || x == as_float(0x7f800000)) return x;
    if (x == 0) return copysign(as_float(0x7f800000), x);
    if (x < 0 && x == floor(x)) return as_float(0x7fc00000);
    if (x > 35.05f) return as_float(0x7f800000);
    if (x < -43.0f) return ((int)floor(x) & 1) ? -0.0f : 0.0f;
    if (x >= 1.0f) {
        p = 0x1p-10f; /* it may be too large when the result is not */
        while (y >= 2.0f) { y -= 1.0f; h = p * y; l = l * y + fma(p, y, -h); p = h; }
        h = __rh_polyf(y - 1.0f, __rh_gam_c, 13);
        return fma(h, p, h * l) * 0x1p10f;
    }
    if (x < -30.0f) p = s = 0x1p-40f;
    while (y < 1.0f) { h = p * y; l = l * y + fma(p, y, -h); p = h; y += 1.0f; }
    return __rh_polyf(y - 1.0f, __rh_gam_c, 13) / (p + l) * s;
}
float __rh_lgampos(float x) {
    float p = 1.0f;
    if (x >= 8.0f) { float r = 1.0f / x; return x > 1e8f ? x * (log(x) - 1.0f) : fma(x - 0.5f, log(x), -x) + 0.918938533f + r * fma(r * r, -0.00277777778f, 0.0833333333f); }
    if (x < 0.75f) { p = -log(x); x += 1.0f; return p + (x - 1.0f) * (x - 2.0f) * __rh_polyf(x - 1.5f, __rh_lgam_c, 12); }
    while (x > 2.25f) { x -= 1.0f; p *= x; }
    p = p == 1.0f ? 0.0f : log(p);
    return p + (x - 1.0f) * (x - 2.0f) * __rh_polyf(x - 1.5f, __rh_lgam_c, 12);
}
float __rh_lgamma_r_f32(float x, int *s) {
    float a = fabs(x), t;
    *s = 1;
    if (x != x) return x;
    if (a == as_float(0x7f800000)) return a;
    if (x == 0) { if (as_int(x) < 0) *s = -1; return as_float(0x7f800000); }
    if (x > 0) return __rh_lgampos(x);
    if (x == floor(x)) { *s = 0; return as_float(0x7f800000); }
    if ((int)floor(x) & 1) *s = -1;
    if (a < 1e-7f) return -log(a);
    t = fabs(sinpi(x));
    return 1.14472989f - log(a * t) - __rh_lgampos(a);
}
float __rh_lgamma_f32(float x) { int s; return __rh_lgamma_r_f32(x, &s); }
/* the bits of the double, for printf */
#define Y(N) ulong##N __rh_widen_f32_##N(float##N x) { \
    uint##N u = as_uint##N(x), e = u >> 23 & 255; ulong##N r = convert_ulong##N(u & 0x7fffffff) << 29; \
    r += convert_ulong##N(select(select((uint##N)896u, (uint##N)1792u, e == 255u), (uint##N)0u, e == 0u)) << 52; r = select(r, (ulong##N)0ul, convert_long##N(e == 0u)); return r | convert_ulong##N(u >> 31) << 63; }
ulong __rh_widen_f32_1(float x) {
    uint u = as_uint(x), e = u >> 23 & 255;
    if (e == 0) return (ulong)(u >> 31) << 63;
    return (ulong)(u >> 31) << 63 | (((ulong)(u & 0x7fffffff) << 29) + ((ulong)(e == 255 ? 1792 : 896) << 52));
}
Y(2) Y(3) Y(4) Y(8) Y(16)
#undef Y
#else
float __rh_erf_f32(float x) { return (float)__rh_erf_f64((double)x); }
float __rh_erfc_f32(float x) { return (float)__rh_erfc_f64((double)x); }
#endif

/* the gamma function, after Lanczos with the coefficients of Boost and musl */
__constant double __rh_gam_n[13] = {23531376880.410759688572007674451636754734846804940, 42919803642.649098768957899047001988850926355848959, 35711959237.355668049440185451547166705960488635843,
    17921034426.037209699919755754458931112671403265390, 6039542586.3520280050642916443072979210699388420708, 1439720407.3117216736632230727949123939715485786372,
    248874557.86205415651146038641322942321632125127801, 31426415.585400194380614231628318205362874684987640, 2876370.6289353724412254090516208496135991145378768,
    186056.26539522349504029498971604569928220784236328, 8071.6720023658162106380029022722506138218516325024, 210.82427775157934587250973392071336271166969580291, 2.5066282746310002701649081771338373386264310793408};
__constant double __rh_gam_d[13] = {0, 39916800, 120543840, 150917976, 105258076, 45995730, 13339535, 2637558, 357423, 32670, 1925, 66, 1};
double __rh_gam_s(double x) {
    double n = 0, d = 0;
    int i;
    if (x < 8.0) for (i = 12; i >= 0; i--) { n = n * x + __rh_gam_n[i]; d = d * x + __rh_gam_d[i]; }
    else for (i = 0; i <= 12; i++) { n = n / x + __rh_gam_n[i]; d = d / x + __rh_gam_d[i]; }
    return n / d;
}
double __rh_tgamma_f64(double x) {
    double a = fabs(x), y, dy, z, r;
    if (x != x || x == as_double(0x7ff0000000000000L)) return x;
    if (x == 0) return copysign(as_double(0x7ff0000000000000L), x);
    if (x == floor(x)) { if (x < 0) return as_double(0x7ff8000000000000L); if (x <= 23) { for (r = 1.0, y = 2.0; y < x; y += 1.0) r *= y; return r; } }
    if (a < 0x1p-54) return 1.0 / x;
    if (a >= 184.0) return x < 0 ? (floor(x * 0.5) * 2.0 != floor(x) ? -0.0 : 0.0) : as_double(0x7ff0000000000000L);
    y = a + 5.524680040776729583740234375;
    if (a > 5.524680040776729583740234375) { dy = y - a; dy -= 5.524680040776729583740234375; } else { dy = y - 5.524680040776729583740234375; dy -= a; }
    z = a - 0.5;
    r = __rh_gam_s(a) * exp(-y);
    if (x < 0) { r = -3.14159265358979323846 / (sinpi(a) * a * r); dy = -dy; z = -z; }
    r += dy * (6.024680040776729583740234375) * r / y;
    z = pow(y, 0.5 * z);
    return r * z * z;
}
double __rh_lgamma_r_f64(double x, int *p) {
    double a = fabs(x), r, s;
    *p = signbit(x) ? -1 : 1;
    if (x != x) return x;
    if (isinf(x)) return as_double(0x7ff0000000000000L);
    if (a < 0x1p-54) return -log(a);
    if (x < 0 && x == floor(x)) { *p = 0; return as_double(0x7ff0000000000000L); }
    if (x == 1.0 || x == 2.0) return 0.0;
    *p = 1;
    if (a < 20.0) { r = tgamma(x); if (r < 0) *p = -1; return log(fabs(r)); }
    s = 1.0 / (a * a);
    r = (a - 0.5) * (log(a) - 1.0) + 0.41893853320467274178 + (1.0 / 12.0 - s * (1.0 / 360.0 - s * (1.0 / 1260.0 - s * (1.0 / 1680.0 - s * (1.0 / 1188.0))))) / a;
    if (x < 0) { s = a * sinpi(a); if (s > 0) *p = -1; r = log(3.14159265358979323846 / fabs(s)) - r; }
    return r;
}
double __rh_lgamma_f64(double x) { int s; return __rh_lgamma_r_f64(x, &s); }
#ifndef NO_DOUBLE
float __rh_tgamma_f32(float x) { return (float)__rh_tgamma_f64((double)x); }
float __rh_lgamma_r_f32(float x, int *p) { return (float)__rh_lgamma_r_f64((double)x, p); }
float __rh_lgamma_f32(float x) { int s; return (float)__rh_lgamma_r_f64((double)x, &s); }
#endif

#undef ALLINT
#undef STEP
#undef RI
#undef BIG_f32
#undef BIG_f64
#undef INF_f32
#undef INF_f64
#undef NAN_f32
#undef NAN_f64

/* Other functions of half are those of float, rounded; see bi_elem in builtin.c. */
half __rh_select_f16(half a, half b, short c) { return c < 0 ? b : a; }
half __rh_bitselect_f16(half a, half b, half c) { return as_half((ushort)((as_ushort(a) & ~as_ushort(c)) | (as_ushort(b) & as_ushort(c)))); }
int __rh_isnormal_f16(half a) { float x = fabs((float)a); return x >= 0x1p-14f && x <= 65504.0f; }
half __rh_nextafter_f16(half x, half y) {
    int i = as_ushort(x), a = i & 0x7fff;
    if (x != x || y != y) return x + y;
    if (x == y) return y;
    if (a == 0) return as_half((ushort)(y < 0 ? 0x8001 : 1));
    return as_half((ushort)((x < y) == (i < 0x8000) ? i + 1 : i - 1));
}
half __rh_modf_f16(half x, half *p) { float t; half r = modf((float)x, &t); *p = t; return r; }
half __rh_fract_f16(half x, half *p) { float t, r = fract((float)x, &t); *p = t; return r > 0x1.ffcp-1f ? 0x1.ffcp-1f : r; }
half __rh_sincos_f16(half x, half *c) { *c = cos((float)x); return sin((float)x); }
half __rh_fma_f16(half a, half b, half c) { /* the product is exact; a sum that is not ends in a 1, so that rounding it again is right */
    float p = (float)a * b, s = p + c, t = s - p, e = (p - (s - t)) + (c - t);
    int i = as_int(s);
    if (isfinite(s) && e != 0 && !(i & 1)) s = as_float(i + ((e > 0) == (s > 0) ? 1 : -1));
    return s;
}
#ifdef WEAK_DIV
half __rh_div_f16(half a, half b) { /* the quotient in float may be off a little: too much where it is near the middle of two halves */
    float x = a, y = b, q = native_divide(x, y);
    return isfinite(q) && q != 0 && isfinite(y) ? q + native_divide(fma(-q, y, x), y) : q;
}
#endif
