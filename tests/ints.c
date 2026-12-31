/* Integer functions and all conversions, against simple versions here. Integers
   are kept in a sign and magnitude form that holds every 64-bit type. */
#include "test.h"
typedef long double L; /* 64 bits of precision: exact for all types */

enum { N = 4096 };
typedef struct { const char *name; int size, sgn, flt; } Ty;
static const Ty ty[] = {{"char", 1, 1, 0}, {"uchar", 1, 0, 0}, {"short", 2, 1, 0}, {"ushort", 2, 0, 0}, {"int", 4, 1, 0}, {"uint", 4, 0, 0}, {"long", 8, 1, 0}, {"ulong", 8, 0, 0}, {"float", 4, 1, 1}, {"double", 8, 1, 1}};

static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }

static union { char c[N * 8]; cl_char b[N]; cl_short s[N]; cl_int i[N]; cl_long l[N]; float f[N]; double d[N]; } A, B, Z, R;

static L get(const Ty *t, const void *base, int i) { /* element i as a number */
    const char *p = (const char *)base + i * t->size;
    float f; double d; uint64_t u = 0;
    if (t->flt) { if (t->size == 4) { memcpy(&f, p, 4); return f; } memcpy(&d, p, 8); return d; }
    memcpy(&u, p, (size_t)t->size);
    if (t->sgn) return (L)((int64_t)(u << (64 - t->size * 8)) >> (64 - t->size * 8));
    return (L)u;
}
static uint64_t bits(const Ty *t, const void *base, int i) { uint64_t u = 0; memcpy(&u, (const char *)base + i * t->size, (size_t)t->size); return u; }
static L tmin(const Ty *t) { return t->sgn ? -ldexpl(1, t->size * 8 - 1) : 0; }
static L tmax(const Ty *t) { return ldexpl(1, t->size * 8 - t->sgn) - 1; }
static uint64_t mask(const Ty *t) { return ~0ull >> (64 - t->size * 8); }

static void inputs(const Ty *t, void *base) {
    int i;
    for (i = 0; i < N; i++) {
        uint64_t u = rnd();
        char *p = (char *)base + i * t->size;
        if (t->flt) {
            static const double s[] = {0, -0.0, 0.5, -0.5, 1.5, 2.5, -1.5, -2.5, 127.5, 128, 255.5, 256, -128.5, -129, 32767.5, 65535.5, 2147483647.0, 2147483648.0, -2147483648.0, 4294967295.0, 4294967296.0, 9223372036854775808.0, 18446744073709551616.0, -9223372036854775808.0, 1e30, -1e30, INFINITY, -INFINITY, NAN, 0.49999999999999994, 1e-40, 1e-310, 16777217.0, 3e38, 3.5e38};
            double d = i < (int)(sizeof s / sizeof *s) ? s[i] : (double)(int64_t)u * ldexp(1, -(int)(rnd() % 64));
            float f = flushed((float)d);
            if (t->size == 4) memcpy(p, &f, 4); else memcpy(p, &d, 8);
        } else {
            if (i % 4 == 0) u = rnd() % 5 - 2; else if (i % 4 == 1) u = (1ull << (t->size * 8 - 1)) + rnd() % 5 - 2; else if (i % 4 == 2) u >>= rnd() % 64;
            memcpy(p, &u, (size_t)t->size);
        }
    }
}

static cl_program prog;
static cl_mem ma, mb, mz, mr;
static void call(const char *name) {
    cl_kernel k = kernel(prog, name);
    size_t g = N;
    MUST(clEnqueueWriteBuffer(Q, ma, CL_FALSE, 0, sizeof A, &A, 0, NULL, NULL)); MUST(clEnqueueWriteBuffer(Q, mb, CL_FALSE, 0, sizeof B, &B, 0, NULL, NULL)); MUST(clEnqueueWriteBuffer(Q, mz, CL_FALSE, 0, sizeof Z, &Z, 0, NULL, NULL));
    MUST(clSetKernelArg(k, 0, sizeof ma, &ma)); MUST(clSetKernelArg(k, 1, sizeof mb, &mb)); MUST(clSetKernelArg(k, 2, sizeof mz, &mz)); MUST(clSetKernelArg(k, 3, sizeof mr, &mr));
    MUST(clEnqueueNDRangeKernel(Q, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    MUST(clEnqueueReadBuffer(Q, mr, CL_TRUE, 0, sizeof R, &R, 0, NULL, NULL));
    clReleaseKernel(k);
}

/* ---- conversions ---- */

static float down32(L x, int mode) { /* 0 nearest, 1 to zero, 2 up, 3 down */
    float f = flushed((float)x);
    if (isnan(x) || isinf(x) || mode == 0) return f;
    if (mode == 1) mode = x < 0 ? 2 : 3;
    if (mode == 2 && f < x) f = nextafterf(f, INFINITY);
    if (mode == 3 && f > x) f = nextafterf(f, -INFINITY);
    return f;
}
static double down64(L x, int mode) {
    double f = (double)x;
    if (isnan(x) || isinf(x) || mode == 0) return f;
    if (mode == 1) mode = x < 0 ? 2 : 3;
    if (mode == 2 && f < x) f = nextafter(f, INFINITY);
    if (mode == 3 && f > x) f = nextafter(f, -INFINITY);
    return f;
}

static void conversions(void) {
    static const char *const modes[] = {"", "_rte", "_rtz", "_rtp", "_rtn"};
    static char src[200000];
    char *s = src, name[64];
    int a, b, m, sat, i;
    for (a = 0; a < 10; a++) for (b = 0; b < 10; b++) for (m = 0; m < 5; m++) for (sat = 0; sat < (ty[b].flt ? 1 : 2); sat++)
        s += sprintf(s, "kernel void c%d_%d_%d_%d(global const %s *a, global int *b, global int *c, global %s *r) { size_t i = get_global_id(0); r[i] = convert_%s%s%s(a[i]); }\n", a, b, m, sat, ty[a].name, ty[b].name, ty[b].name, sat ? "_sat" : "", modes[m]);
    prog = build(src, "");
    for (a = 0; a < 10; a++) {
        inputs(&ty[a], &A);
        for (b = 0; b < 10; b++) for (m = 0; m < 5; m++) for (sat = 0; sat < (ty[b].flt ? 1 : 2); sat++) {
            const Ty *f = &ty[a], *t = &ty[b];
            int mode = m == 0 ? (t->flt ? 0 : 1) : m - 1, bad = 0;
            sprintf(name, "c%d_%d_%d_%d", a, b, m, sat);
            call(name);
            for (i = 0; i < N; i++) {
                L x = get(f, &A, i), w;
                int ok;
                if (t->flt) {
                    if (t->size == 4) { float e = flushed(down32(x, mode)), g = flushed(R.f[i]); ok = !memcmp(&e, &g, 4) || (isnan(e) && isnan(R.f[i])); }
                    else { double e = down64(x, mode); ok = !memcmp(&e, &R.d[i], 8) || (isnan(e) && isnan(R.d[i])); }
                } else {
                    w = mode == 0 ? rintl(x) : mode == 1 ? truncl(x) : mode == 2 ? ceill(x) : floorl(x);
                    if (sat) { if (isnan(w)) w = 0; if (w < tmin(t)) w = tmin(t); if (w > tmax(t)) w = tmax(t); ok = get(t, &R, i) == w; }
                    else if (f->flt) { if (!(w >= tmin(t) && w <= tmax(t))) continue; /* undefined */ ok = get(t, &R, i) == w; }
                    else ok = bits(t, &R, i) == ((f->sgn ? (uint64_t)(int64_t)x : (uint64_t)x) & mask(t));
                }
                if (!ok && !bad++) printf("convert_%s%s%s(%s %.20Lg) is %.20Lg\n", t->name, sat ? "_sat" : "", modes[m], f->name, x, get(t, &R, i));
            }
            checks++;
            if (bad) { failures++; printf("   %d values wrong\n", bad); }
        }
    }
    clReleaseProgram(prog);
}

/* ---- integer functions ---- */

enum { F_ABS, F_ABS_DIFF, F_ADD_SAT, F_SUB_SAT, F_HADD, F_RHADD, F_CLZ, F_POPCOUNT, F_MUL_HI, F_MAD_HI, F_MAD_SAT, F_ROTATE, F_MIN, F_MAX, F_CLAMP, F_BITSELECT, F_MUL24, F_MAD24, F_UPSAMPLE, F_DIV, F_REM, F_SHL, F_SHR, F_END };
static const struct { const char *name, *code; } fn[] = {{"abs", "abs(a[i])"}, {"abs_diff", "abs_diff(a[i], b[i])"}, {"add_sat", "add_sat(a[i], b[i])"}, {"sub_sat", "sub_sat(a[i], b[i])"}, {"hadd", "hadd(a[i], b[i])"}, {"rhadd", "rhadd(a[i], b[i])"},
    {"clz", "clz(a[i])"}, {"popcount", "popcount(a[i])"}, {"mul_hi", "mul_hi(a[i], b[i])"}, {"mad_hi", "mad_hi(a[i], b[i], c[i])"}, {"mad_sat", "mad_sat(a[i], b[i], c[i])"}, {"rotate", "rotate(a[i], b[i])"}, {"min", "min(a[i], b[i])"}, {"max", "max(a[i], b[i])"},
    {"clamp", "clamp(a[i], min(b[i], c[i]), max(b[i], c[i]))"}, {"bitselect", "bitselect(a[i], b[i], c[i])"}, {"mul24", "mul24(a[i], b[i])"}, {"mad24", "mad24(a[i], b[i], c[i])"}, {"upsample", "upsample(a[i], b[i])"},
    {"div", "a[i] / (b[i] ? b[i] : (T)1)"}, {"rem", "a[i] % (b[i] ? b[i] : (T)1)"}, {"shl", "a[i] << b[i]"}, {"shr", "a[i] >> b[i]"}};

typedef struct { uint64_t hi, lo; } W; /* 128 bits, two's complement */
static W w_of(const Ty *t, uint64_t u) { W w; w.lo = u; w.hi = t->sgn && (int64_t)u < 0 ? ~0ull : 0; return w; }
static W w_add(W a, W b) { W r; r.lo = a.lo + b.lo; r.hi = a.hi + b.hi + (r.lo < a.lo); return r; }
static W w_neg(W a) { W r; r.lo = ~a.lo + 1; r.hi = ~a.hi + !r.lo; return r; }
static W w_mul(W a, W b) {
    W r = {0, 0};
    int i;
    for (i = 0; i < 128; i++) { if ((i < 64 ? b.lo >> i : b.hi >> (i - 64)) & 1) r = w_add(r, a); a.hi = a.hi << 1 | a.lo >> 63; a.lo <<= 1; }
    return r;
}
static W w_shr1(W a) { W r; r.lo = a.lo >> 1 | a.hi << 63; r.hi = (uint64_t)((int64_t)a.hi >> 1); return r; }
static uint64_t w_shr(W a, int n) { return n == 64 ? a.hi : a.lo >> n | a.hi << (64 - n); }
static int w_lt(W a, W b) { return a.hi != b.hi ? (int64_t)a.hi < (int64_t)b.hi : a.lo < b.lo; }
static uint64_t w_sat(const Ty *t, W a) {
    W lo = w_of(t, t->sgn ? ~0ull << (t->size * 8 - 1) : 0), hi;
    hi.hi = 0; hi.lo = mask(t) >> t->sgn;
    return w_lt(a, lo) ? lo.lo : w_lt(hi, a) ? hi.lo : a.lo;
}

static uint64_t want(int f, const Ty *t, uint64_t a, uint64_t b, uint64_t c) { /* extended to 64 bits */
    int n = t->size * 8, i, k = 0;
    W x = w_of(t, a), y = w_of(t, b), z = w_of(t, c), one = {0, 1}, d;
    uint64_t m = mask(t);
    int s = (int)(b & (uint64_t)(n - 1));
    switch (f) {
    case F_ABS: return (int64_t)x.hi < 0 ? 0 - a : a;
    case F_ABS_DIFF: d = w_add(x, w_neg(y)); return (int64_t)d.hi < 0 ? w_neg(d).lo : d.lo;
    case F_ADD_SAT: return w_sat(t, w_add(x, y));
    case F_SUB_SAT: return w_sat(t, w_add(x, w_neg(y)));
    case F_HADD: return w_shr1(w_add(x, y)).lo;
    case F_RHADD: return w_shr1(w_add(w_add(x, y), one)).lo;
    case F_CLZ: for (i = n - 1; i >= 0 && !(a >> i & 1); i--) k++; return (uint64_t)k;
    case F_POPCOUNT: for (i = 0; i < n; i++) k += (int)(a >> i & 1); return (uint64_t)k;
    case F_MUL_HI: return w_shr(w_mul(x, y), n);
    case F_MAD_HI: return w_shr(w_mul(x, y), n) + c;
    case F_MAD_SAT: d = w_add(w_mul(x, y), z); if (!t->sgn && (d.hi || d.lo > m)) return m; return w_sat(t, w_add(w_mul(x, y), z));
    case F_ROTATE: a &= m; return s ? a << s | a >> (n - s) : a;
    case F_MIN: return w_lt(y, x) ? b : a;
    case F_MAX: return w_lt(x, y) ? b : a;
    case F_CLAMP: { W lo = w_lt(z, y) ? z : y, hi = w_lt(z, y) ? y : z; return w_lt(x, lo) ? lo.lo : w_lt(hi, x) ? hi.lo : a; }
    case F_BITSELECT: return (a & ~c) | (b & c);
    case F_MUL24: return a * b;
    case F_MAD24: return a * b + c;
    case F_UPSAMPLE: return (a & m) << n | (b & m);
    case F_DIV: if (!b) b = 1; return t->sgn ? b == ~0ull ? 0 - a : (uint64_t)((int64_t)a / (int64_t)b) : a / b;
    case F_REM: if (!b) b = 1; return t->sgn ? b == ~0ull ? 0 : (uint64_t)((int64_t)a % (int64_t)b) : a % b;
    case F_SHL: return a << (n < 32 ? (int)(b & 31) : s);
    case F_SHR: s = n < 32 ? (int)(b & 31) : s; return t->sgn ? (uint64_t)((int64_t)a >> s) : (a & m) >> s;
    }
    return 0;
}
static uint64_t ext(const Ty *t, uint64_t u) { int s = 64 - t->size * 8; return t->sgn ? (uint64_t)((int64_t)(u << s) >> s) : u; }

static void functions(void) {
    static char src[100000];
    char *s = src, name[64];
    int f, a, i;
    for (a = 0; a < 8; a++) for (f = 0; f < F_END; f++) {
        const char *T = ty[a].name, *rt = f == F_ABS || f == F_ABS_DIFF ? ty[a | 1].name : f == F_UPSAMPLE ? (a < 6 ? ty[a + 2].name : "long") : T;
        if ((f == F_MUL24 || f == F_MAD24) && (a >> 1) != 2) continue;
        if (f == F_UPSAMPLE && a > 5) continue;
        s += sprintf(s, "#undef T\n#define T %s\nkernel void f%d_%d(global const T *a, global const %s *b, global const T *c, global %s *r) { size_t i = get_global_id(0); r[i] = %s; }\n", T, f, a, f == F_UPSAMPLE ? ty[a | 1].name : T, rt, fn[f].code);
    }
    prog = build(src, "");
    for (a = 0; a < 8; a++) for (f = 0; f < F_END; f++) {
        const Ty *t = &ty[a], *rt = f == F_UPSAMPLE ? &ty[a + 2 < 8 ? a + 2 : 7] : t;
        int bad = 0;
        if ((f == F_MUL24 || f == F_MAD24) && (a >> 1) != 2) continue;
        if (f == F_UPSAMPLE && a > 5) continue;
        inputs(t, &A); inputs(t, &B); inputs(t, &Z);
        if (f == F_MUL24 || f == F_MAD24) for (i = 0; i < N; i++) { A.i[i] = t->sgn ? A.i[i] % 0x800000 : A.i[i] & 0xffffff; B.i[i] = t->sgn ? B.i[i] % 0x800000 : B.i[i] & 0xffffff; }
        sprintf(name, "f%d_%d", f, a);
        call(name);
        for (i = 0; i < N; i++) {
            uint64_t x = bits(t, &A, i), y = bits(t, &B, i), z = bits(t, &Z, i), w = want(f, t, ext(t, x), ext(t, y), ext(t, z)) & mask(rt), g = bits(rt, &R, i);
            if (g != w && !bad++) printf("%s(%s): %llx %llx %llx gives %llx, not %llx\n", fn[f].name, t->name, (unsigned long long)x, (unsigned long long)y, (unsigned long long)z, (unsigned long long)g, (unsigned long long)w);
        }
        checks++;
        if (bad) { failures++; printf("   %d values wrong\n", bad); }
    }
    clReleaseProgram(prog);
}

/* ---- other functions, with a few values each ---- */

static const char others[] =
"#define P(x) r[n++] = (x)\n"
"kernel void others(global const float *a, global const int *b, global uchar *c, global float *r) {\n"
"  int n = 0; float f[2] = {1.5f, -2.25f}; double d; uchar u[8]; int2 i2; \n"
"  P(clamp(5.0f, 0.0f, 2.0f)); P(degrees(3.14159265f)); P(radians(180.0f)); P(mix(1.0f, 3.0f, 0.25f)); P(sign(-3.0f)); P(sign(0.0f)); P(smoothstep(0.0f, 1.0f, 0.5f)); P(step(1.0f, 0.5f)); P(step(1.0f, 1.0f));\n"
"  P(max((float2)(1, 5), 3.0f).x); P(min((float2)(1, 5), 3.0f).y); P(distance((float2)(1, 1), (float2)(4, 5))); P(normalize((float2)(3, 4)).x); P(fast_length((float2)(3, 4))); P(cross((float4)(1, 2, 3, 0), (float4)(4, 5, 6, 0)).y); P(dot((float3)(1, 2, 3), (float3)(1, 1, 1)));\n"
"  P(isnan(as_float(0x7fc00000))); P(isnan((float2)(as_float(0x7fc00000), 1)).x); P(isinf(1.0f / 0.0f)); P(isfinite(1.0f)); P(isnormal(1e-40f)); P(signbit(-0.0f)); P(isequal(1.0f, 1.0f)); P(isless((float2)(1, 2), (float2)(2, 1)).x); P(isunordered(1.0f, as_float(0x7fc00000))); P(islessgreater(1.0f, 2.0f)); P(isgreaterequal(1.0, 2.0)); P(isnotequal((double2)(1, 2), (double2)(1, 3)).y);\n"
"  vstore_half(1.5f, 0, (global half *)c); P(vload_half(0, (global half *)c)); P(c[1]); vstore_half4_rtz((float4)(65519.0f, 1e-9f, -2, 0.333333f), 1, (global half *)c); P(vload_half4(1, (global half *)c).x); P(vload_half4(1, (global half *)c).y); P(vload_half4(1, (global half *)c).w); vstore_half_rtp(1e-9f, 3, (global half *)c); P(vload_half(3, (global half *)c)); vstore_half(1e6f, 2, (global half *)c); P(vload_half(2, (global half *)c)); vstorea_half3((float3)(1, 2, 3), 1, (global half *)c); P(vloada_half3(1, (global half *)c).z);\n"
"  P(vload2(0, f).y); vstore2((uchar2)(3, 4), 1, u); P(u[3]); P(select(1.0f, 2.0f, 1)); P(select((float2)(1, 2), (float2)(3, 4), (int2)(1, -1)).x); P(select((float2)(1, 2), (float2)(3, 4), (int2)(1, -1)).y); P(any((int2)(1, 2))); P(any((char2)(0, -1))); P(bitselect(1.0f, -2.0f, as_float(0x80000000)));\n"
"  i2 = as_int2(1.0); P(i2.y == 0x3ff00000); P(as_double((ulong)0x4000000000000000)); P(as_uint(as_short2(0x00010002)) == 0x10002); P(as_char3((uint)0x030201).z); P(nan(0u) != nan(0u)); P(FLT_MAX > 3.4e38f); P(M_PI_F); P(INT_MAX == 2147483647); P(shuffle((float4)(1, 2, 3, 4), (uint2)(3, 6)).y); P(convert_int2((float2)(1.9f, -1.9f)).y);\n"
"}\n";

static void rest(void) {
    static const float w[] = {2, 180, 3.14159265f, 1.5f, -1, 0, 0.5f, 0, 1, 3, 3, 5, 0.6f, 5, 6, 6,
        1, -1, 1, 1, 0, 1, 1, -1, 1, 1, 0, -1,
        1.5f, 0x3e, 65504, 0, 0.33325195f, 5.9604645e-8f, INFINITY, 3,
        -2.25f, 4, 2, 1, 4, 0, 1, -1,
        1, 2, 1, 3, 1, 1, 3.14159274f, 1, 3, -1};
    int i;
    prog = build(others, "");
    memset(&B, 0, sizeof B);
    { cl_kernel k = kernel(prog, "others"); size_t one = 1; cl_mem half = buffer(64, NULL);
      MUST(clSetKernelArg(k, 0, sizeof ma, &ma)); MUST(clSetKernelArg(k, 1, sizeof mb, &mb)); MUST(clSetKernelArg(k, 2, sizeof half, &half)); MUST(clSetKernelArg(k, 3, sizeof mr, &mr));
      MUST(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, NULL, 0, NULL, NULL)); MUST(clEnqueueReadBuffer(Q, mr, CL_TRUE, 0, sizeof R, &R, 0, NULL, NULL)); clReleaseKernel(k); clReleaseMemObject(half); }
    for (i = 0; i < (int)(sizeof w / sizeof *w); i++) { checks++; if (R.f[i] != w[i] && !(fabsf(R.f[i] - w[i]) <= 2e-7f * fabsf(w[i]))) { failures++; printf("others: value %d is %.9g, not %.9g\n", i, R.f[i], w[i]); } }
    clReleaseProgram(prog);
}

int main(void) {
    start();
    ma = buffer(sizeof A, NULL); mb = buffer(sizeof A, NULL); mz = buffer(sizeof A, NULL); mr = buffer(sizeof A, NULL);
    conversions(); functions(); rest();
    clReleaseMemObject(ma); clReleaseMemObject(mb); clReleaseMemObject(mz); clReleaseMemObject(mr);
    return finish();
}
