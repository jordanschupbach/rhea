/* Arithmetic with half (cl_khr_fp16). Every result is compared with one that is calculated in double
   and rounded once. All 65536 values are tried where there is one operand. */
#include "test.h"
#include <CL/cl_ext.h>

static const char src[] =
"#pragma OPENCL EXTENSION cl_khr_fp16 : enable\n"
"#ifndef cl_khr_fp16\n#error no cl_khr_fp16\n#endif\n"
"kernel void widen(global const half *a, global float *o) { size_t i = get_global_id(0); o[i] = a[i]; }\n"
"kernel void narrow(global const float *a, global half *o) { size_t i = get_global_id(0); o[i] = (half)a[i]; }\n"
"kernel void narrow4(global const float4 *a, global half4 *o) { size_t i = get_global_id(0); o[i] = convert_half4(a[i]); }\n"
"kernel void dirs(global const float *a, global half *o) { size_t i = get_global_id(0); o[i * 4] = convert_half_rte(a[i]); o[i * 4 + 1] = convert_half_rtz(a[i]); o[i * 4 + 2] = convert_half_rtp(a[i]); o[i * 4 + 3] = convert_half_rtn(a[i]); }\n"
"kernel void copy(global const half *a, global half *o) { size_t i = get_global_id(0); half x = a[i]; o[i] = x; }\n"
"kernel void bits(global const ushort *a, global ushort *o) { size_t i = get_global_id(0); o[i] = as_ushort(as_half(a[i])); }\n"
"kernel void one(global const half *a, global half *o) { size_t i = get_global_id(0); half x = a[i]; global half *p = o + i * 12;"
"  p[0] = -x; p[1] = sqrt(x); p[2] = x * x; p[3] = x + 1; p[4] = 1.0h / x; p[5] = fabs(x); p[6] = floor(x); p[7] = rint(x); p[8] = nextafter(x, (half)INFINITY); p[9] = x * 0.1h; p[10] = trunc(x); p[11] = x - 0x1p-24h; }\n"
"kernel void sorts(global const half *a, global int *o) { size_t i = get_global_id(0); half x = a[i];"
"  o[i] = isnan(x) | isinf(x) << 1 | isfinite(x) << 2 | isnormal(x) << 3 | (isnan(x) ? 0 : signbit(x) << 4) | (x > 1.5h) << 5 | (x == 0) << 6 | (x ? 1 : 0) << 7 | (x != x) << 8 | (!x) << 9; }\n"
"kernel void ints(global const half *a, global int *o) { size_t i = get_global_id(0); half x = a[i]; global int *p = o + i * 5;"
"  p[0] = convert_short_sat(x); p[1] = convert_uchar_sat(x); p[2] = convert_int_rte(x); p[3] = ilogb(x); p[4] = fabs(x) < 30000 ? (short)x : 0; }\n"
"kernel void toint(global const short *a, global half *o) { size_t i = get_global_id(0); o[i * 3] = a[i]; o[i * 3 + 1] = (half)((int)a[i] * 77); o[i * 3 + 2] = convert_half_rtz(a[i]); }\n"
"kernel void two(global const half *a, global const half *b, global half *o) { size_t i = get_global_id(0); half x = a[i], y = b[i]; global half *p = o + i * 8;"
"  p[0] = x + y; p[1] = x - y; p[2] = x * y; p[3] = x / y; p[4] = fma(x, y, a[i ^ 1]); p[5] = x * y + a[i ^ 1]; x += y; x *= y; p[6] = x; p[7] = fmax(a[i], y); }\n"
"kernel void two4(global const half4 *a, global const half4 *b, global half4 *o, global short4 *c) { size_t i = get_global_id(0); half4 x = a[i], y = b[i];"
"  o[i * 3] = x + y; o[i * 3 + 1] = x * y; o[i * 3 + 2] = select(x, y, x < y); c[i * 2] = x < y; c[i * 2 + 1] = isequal(x, x.yxwz); }\n"
"kernel void given(half a, half2 b, int n, half3 c, global half *o) { o[0] = a; o[1] = b.x; o[2] = b.y; o[3] = n; o[4] = c.x; o[5] = c.y; o[6] = c.z; }\n"
"typedef struct { char c; half h; half2 v; float f; } S;\n"
"constant half table[4] = {1.5h, -2, 0.1f, 65504}; constant half2 pairs[2] = {(half2)(1, 2), (half2)(3)};\n"
"half twice(half x) { return x + x; }\n"
"void add(half *p, half x) { *p += x; }\n"
"kernel void rest(global S *s, global half *o, local half *t, global float *f) { half q[3] = {1, 2, 3}, w, r; int e; half4 v = (half4)(1, 2, 3, 4); half3 u = vload3(0, o + 60);\n"
"  o[0] = s->h; o[1] = s->v.y; s->h = 7; s->v = (half2)(8, 9); s->f = sizeof(half) + 10 * sizeof(half3) + 100 * sizeof(S); o[2] = table[1]; o[3] = table[2]; o[4] = pairs[1].y; o[5] = twice(q[2]); add(q, 4); o[6] = q[0];\n"
"  t[1] = q[1]; o[7] = t[1]; o[8] = dot(v, v); o[9] = length((half2)(3, 4)); r = modf(-2.75h, &w); o[10] = r; o[11] = w; r = fract(-0.25h, &w); o[12] = r; o[13] = w; r = frexp(12.0h, &e); o[14] = r; o[15] = e;\n"
"  r = sincos(0.0h, &w); o[16] = r; o[17] = w; o[18] = clamp(5.0h, 0.0h, 2.0h); o[19] = mix(1.0h, 3.0h, 0.5h); o[20] = exp(1.0h); o[21] = pow(2.0h, 3.5h); o[22] = ldexp(1.5h, 3); o[23] = bitselect(1.0h, -2.0h, as_half((ushort)0x8000));\n"
"  o[24] = v.hi.x++; o[25] = v.z; o[26] = 1 ? 2.5h : 1; vstore4(v * 2, 7, o); vstore_half(0.1f, 32, o); f[0] = vload_half(0, o + 32); f[1] = 0.1h; f[2] = q[1] * 0.1f; f[3] = (float)sizeof(1.0h * 2) + 10 * sizeof(1.0h * 1.0f) + 100 * sizeof(-1.0h);\n"
"  o[33] = as_half2(as_int((half2)(5, 6))).y; o[34] = any(v > 3) + 2 * all(v > 3); o[35] = min(1.0h, 2.0h); o[36] = max(1.0h, 2.0h); o[37] = nan((ushort)1) != nan((ushort)1); o[38] = work_group_reduce_add(2.5h); o[39] = HALF_MAX; o[40] = HALF_EPSILON; o[41] = shuffle(v, (ushort4)(3, 2, 1, 0)).x; o[42] = u.y; o[43] = M_PI_H;\n"
"  o[44] = degrees(1.0h); o[45] = sign(-3.0h); o[46] = step(1.0h, 2.0h); o[47] = native_recip(4.0h); o[48] = (half)100000.0f; o[49] = (half)1e-9f; o[50] = as_half((short)-1024); o[51] = 3 > 2.5h; { event_t ev = async_work_group_copy(t, o + 60, 3, 0); wait_group_events(1, &ev); o[52] = t[2]; } printf(\"%g %v2hg\\n\", 0.5h, (half2)(1.5h, -2)); }\n"
"kernel void pixels(read_only image2d_t a, write_only image2d_t b) { int2 at = (int2)((int)get_global_id(0), 0); half4 x = read_imageh(a, at); write_imageh(b, at, x * 3); }\n";

static double h2f(unsigned h) {
    int s = h >> 15 & 1, e = h >> 10 & 31, m = h & 1023;
    double d = e == 31 ? (m ? NAN : INFINITY) : e ? ldexp(1024 + m, e - 25) : ldexp(m, -24);
    return s ? -d : d;
}
static unsigned f2h(double d, int mode) { /* 1 nearest, 2 to zero, 3 up, 4 down */
    unsigned s = signbit(d) ? 0x8000 : 0;
    double a = fabs(d), q, r;
    int e;
    if (d != d) return 0x7e00;
    if (isinf(d)) return s | 0x7c00;
    if (mode == 3) mode = s ? 2 : 5; else if (mode == 4) mode = s ? 5 : 2;
    if (a >= 65536) return s | (mode == 2 ? 0x7bff : 0x7c00);
    if (a == 0) return s;
    frexp(a, &e);
    e = e < -13 ? -13 : e; /* the leading bit has the value 2^(e - 1) */
    q = ldexp(a, 11 - e);
    r = floor(q);
    if (mode == 5 ? q > r : mode == 1 && (q - r > 0.5 || (q - r == 0.5 && fmod(r, 2) == 1))) r++;
    return s | (unsigned)((e + 13) * 1024 + (int)r); /* a carry goes into the exponent as it should */
}
static int same(unsigned got, unsigned want) { return got == want || ((got & 0x7fff) > 0x7c00 && (want & 0x7fff) > 0x7c00); }
static int near(unsigned got, unsigned want, int ulp) { return same(got, want) || (!((got ^ want) & 0x8000) && abs((int)got - (int)want) <= ulp); }
static double odd(double p, double c) { /* p + c, inexact results with a last bit that is 1: rounded again they are right */
    double s = p + c, b = s - p, e = (p - (s - b)) + (c - b);
    int64_t i;
    if (!isfinite(s) || e == 0) return s;
    memcpy(&i, &s, 8);
    if (!(i & 1)) i += (e > 0) == (s > 0) ? 1 : -1;
    memcpy(&s, &i, 8);
    return s;
}

enum { ALL = 65536 };
static cl_program p;
static uint16_t in[ALL], in2[ALL], out[ALL * 12];
static float flo[ALL];
static int num[ALL * 5];
static cl_mem mi, mo;

static void run(const char *name, size_t n, const void *a, size_t asize, const void *b, void *o, size_t osize) {
    cl_kernel k = kernel(p, name);
    cl_mem x = buffer(asize, a), y = b ? buffer(asize, b) : NULL;
    cl_uint i = 0;
    OK(clSetKernelArg(k, i++, sizeof x, &x)); if (y) OK(clSetKernelArg(k, i++, sizeof y, &y));
    OK(clSetKernelArg(k, i++, sizeof mo, &mo));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, osize, o, 0, NULL, NULL));
    OK(clReleaseMemObject(x)); if (y) OK(clReleaseMemObject(y));
    OK(clReleaseKernel(k));
}
#define COMPARE(what, got, want) do { unsigned g_ = (got), w_ = (want); checks++; if (!same(g_, w_)) { failures++; if (bad++ < 5) printf("%s of %04x (%g), %04x (%g) is %04x, not %04x\n", what, in[i], h2f(in[i]), in2[i], h2f(in2[i]), g_, w_); } } while (0)

static void conversions(void) {
    int i, j, k, bad = 0;
    static const float edge[] = {0, 65504, 65519.996f, 65520, 65536, 1e30f, 0x1p-25f, 0x1.000002p-25f, 0x1p-24f, 0x1.8p-24f, 0x1p-14f, 0x1.ffcp-15f, 0x1.ffep-15f, 1e-30f, 1e-40f, 1, 1.00048828125f, 1.0004883f, 1.00146484375f, INFINITY};
    run("widen", ALL, in, sizeof in, NULL, flo, sizeof flo);
    for (i = 0; i < ALL; i++) { double w = h2f(in[i]); checks++; if (!(flo[i] == w && !signbit(flo[i]) == !signbit(w)) && !(w != w && flo[i] != flo[i])) { failures++; if (bad++ < 5) printf("%04x is %g, not %g\n", in[i], flo[i], w); } }
    run("copy", ALL, in, sizeof in, NULL, out, sizeof in); for (i = 0; i < ALL; i++) COMPARE("copy", out[i], in[i]);
    run("bits", ALL, in, sizeof in, NULL, out, sizeof in); for (i = 0; i < ALL; i++) COMPARE("bits", out[i], in[i]);
    for (i = 0; i < ALL; i++) { /* the middle between two values, and what is next to it */
        int e = (i >> 2 & 0x7fff) + 1;
        flo[i] = (float)((h2f((unsigned)e & 0x7fff) + h2f((unsigned)(e - 1) & 0x7fff)) / 2);
        if (!isfinite(flo[i])) flo[i] = (float)i;
        if ((i & 3) == 1) flo[i] = nextafterf(flo[i], 0); else if ((i & 3) == 2) flo[i] = nextafterf(flo[i], INFINITY); else if (i & 3) flo[i] = -flo[i];
    }
    for (i = 0; i < (int)(sizeof edge / sizeof *edge); i++) { flo[i * 2] = edge[i]; flo[i * 2 + 1] = -edge[i]; }
    for (k = 0; k < 2; k++) { run(k ? "narrow4" : "narrow", k ? ALL / 4 : ALL, flo, sizeof flo, NULL, out, sizeof in); for (i = 0; i < ALL; i++) COMPARE("narrow", out[i], f2h(flo[i], 1)); }
    run("dirs", ALL, flo, sizeof flo, NULL, out, ALL * 8);
    for (i = 0; i < ALL; i++) if (!(flush && flo[i] != 0 && fabsf(flo[i]) < 0x1p-126f)) for (j = 0; j < 4; j++) COMPARE("narrow in a direction", out[i * 4 + j], f2h(flo[i], j + 1));
    run("toint", ALL, in, sizeof in, NULL, out, ALL * 6);
    for (i = 0; i < ALL; i++) { int x = (int16_t)in[i]; COMPARE("from short", out[i * 3], f2h(x, 1)); COMPARE("from int", out[i * 3 + 1], f2h(x * 77, 1)); COMPARE("from short, to zero", out[i * 3 + 2], f2h(x, 2)); }
}

static void single(void) {
    int i, bad = 0;
    run("one", ALL, in, sizeof in, NULL, out, sizeof out);
    for (i = 0; i < ALL; i++) {
        double x = h2f(in[i]);
        uint16_t *q = out + i * 12;
        unsigned next = x != x ? 0x7e00 : in[i] == 0x7c00 ? 0x7c00 : in[i] == 0x8000 || in[i] == 0 ? 1 : in[i] & 0x8000 ? in[i] - 1u : in[i] + 1u;
        COMPARE("minus", q[0], x != x ? 0x7e00 : in[i] ^ 0x8000u); COMPARE("sqrt", q[1], f2h(sqrt(x), 1)); COMPARE("square", q[2], f2h(x * x, 1)); COMPARE("x + 1", q[3], f2h(x + 1, 1));
        COMPARE("1 / x", q[4], f2h(1 / x, 1)); COMPARE("fabs", q[5], in[i] & 0x7fffu); COMPARE("floor", q[6], f2h(floor(x), 1)); COMPARE("rint", q[7], f2h(rint(x), 1)); COMPARE("nextafter", q[8], next);
        COMPARE("x * 0.1h", q[9], f2h(x * h2f(f2h(0.1, 1)), 1)); COMPARE("trunc", q[10], f2h(trunc(x), 1)); COMPARE("x - least", q[11], f2h(x - 0x1p-24, 1));
    }
    run("sorts", ALL, in, sizeof in, NULL, num, ALL * 4);
    for (i = 0; i < ALL; i++) {
        double x = h2f(in[i]);
        int e = in[i] >> 10 & 31, want = (x != x) | (isinf(x) ? 2 : 0) | (isfinite(x) ? 4 : 0) | (e && e < 31 ? 8 : 0) | (in[i] & 0x8000 && x == x ? 16 : 0) | (x > 1.5 ? 32 : 0) | (x == 0 ? 64 : 0) | (x != 0 ? 128 : 0) | (x != x ? 256 : 0) | (x == 0 ? 512 : 0);
        checks++; if (num[i] != want) { failures++; if (bad++ < 5) printf("tests of %04x: %x, not %x\n", in[i], num[i], want); }
    }
    run("ints", ALL, in, sizeof in, NULL, num, sizeof num);
    for (i = 0; i < ALL; i++) {
        double x = h2f(in[i]);
        int s = x != x ? 0 : x > 32767 ? 32767 : x < -32768 ? -32768 : (int)x, u = x != x ? 0 : x > 255 ? 255 : x < 0 ? 0 : (int)x;
        checks += 3;
        if (num[i * 5] != s || num[i * 5 + 1] != u || (isfinite(x) && num[i * 5 + 2] != (int)rint(x)) || (isfinite(x) && x != 0 && num[i * 5 + 3] != ilogb(x)) || (fabs(x) < 30000 && num[i * 5 + 4] != (int)x)) { failures++; if (bad++ < 5) printf("%g as integers: %d %d %d %d %d\n", x, num[i * 5], num[i * 5 + 1], num[i * 5 + 2], num[i * 5 + 3], num[i * 5 + 4]); }
    }
}

static void pairs(void) {
    static int16_t c[ALL * 2];
    int i, j, bad = 0;
    unsigned r = 12345;
    cl_mem mc, m2;
    cl_kernel k;
    size_t n = ALL / 4;
    for (i = 0; i < ALL; i++) { r = r * 1664525 + 1013904223; in2[i] = (uint16_t)(r >> 16); if (i % 3 == 0) in2[i] = (uint16_t)((in[i] & 0x7c00) ^ (in2[i] & 0x87ff)); }
    run("two", ALL, in, sizeof in, in2, out, ALL * 16);
    for (i = 0; i < ALL; i++) {
        double x = h2f(in[i]), y = h2f(in2[i]), z = h2f(in[i ^ 1]);
        uint16_t *q = out + i * 8;
        COMPARE("sum", q[0], f2h(x + y, 1)); COMPARE("difference", q[1], f2h(x - y, 1)); COMPARE("product", q[2], f2h(x * y, 1)); COMPARE("quotient", q[3], f2h(x / y, 1));
        COMPARE("fma", q[4], f2h(odd(x * y, z), 1));
        checks++; if (!same(q[5], f2h(h2f(f2h(x * y, 1)) + z, 1)) && !same(q[5], f2h(odd(x * y, z), 1))) { failures++; if (bad++ < 5) printf("%g * %g + %g: %04x\n", x, y, z, q[5]); }
        COMPARE("two steps", q[6], f2h(h2f(f2h(x + y, 1)) * y, 1));
        if (x != 0 || y != 0) COMPARE("fmax", q[7], f2h(fmax(x, y), 1));
    }
    mc = buffer(sizeof c, NULL);
    k = kernel(p, "two4");
    mi = buffer(sizeof in, in);
    OK(clSetKernelArg(k, 0, sizeof mi, &mi)); m2 = buffer(sizeof in2, in2); OK(clSetKernelArg(k, 1, sizeof m2, &m2));
    OK(clSetKernelArg(k, 2, sizeof mo, &mo)); OK(clSetKernelArg(k, 3, sizeof mc, &mc));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, ALL * 6, out, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mc, CL_TRUE, 0, sizeof c, c, 0, NULL, NULL));
    for (i = 0; i < ALL; i++) {
        double x = h2f(in[i]), y = h2f(in2[i]);
        int g = i / 4, l = i % 4;
        j = g * 12 + l;
        COMPARE("sum of vectors", out[j], f2h(x + y, 1)); COMPARE("product of vectors", out[j + 4], f2h(x * y, 1)); COMPARE("select", out[j + 8], x < y ? in2[i] : in[i]);
        checks++; if (c[g * 8 + l] != (x < y ? -1 : 0) || c[g * 8 + 4 + l] != (x == h2f(in[i ^ 1]) ? -1 : 0)) { failures++; if (bad++ < 5) printf("%g < %g: %d\n", x, y, c[g * 8 + l]); }
    }
    OK(clReleaseMemObject(mi)); OK(clReleaseMemObject(m2)); OK(clReleaseMemObject(mc)); OK(clReleaseKernel(k));
}

static void others(void) {
    uint16_t a = (uint16_t)f2h(1.5, 1), b[2] = {0x4000, 0xc200}, c[4] = {0x3c00, 0x4000, 0x4200, 0}, o[64] = {0};
    static const double want[] = {5, 6, -2, 0.1, 3, 6, 5, 2, 30, 5, -0.75, -2, 0.75, -1, 0.75, 4, 0, 1, 2, 2, 2.718281828, 11.3137, 12, -1, 3, 4, 2.5, 0, 2, 4, 8, 8, 0.1, 6, 1, 1, 2, 1, 2.5, 65504, 0x1p-10, 4, 21, 3.14159265, 57.29578, -1, 1, 0.25, INFINITY, 0, -INFINITY, 1, 22};
    struct { char c; uint16_t h, v[2]; float f; } s = {1, 0x4500, {0, 0x4600}, 0};
    float f[4];
    int n = -7, i;
    size_t one = 1;
    cl_kernel k = kernel(p, "given");
    cl_mem ms, mf;
    OK(clSetKernelArg(k, 0, 2, &a)); OK(clSetKernelArg(k, 1, 4, b)); OK(clSetKernelArg(k, 2, 4, &n)); OK(clSetKernelArg(k, 3, 8, c)); OK(clSetKernelArg(k, 4, sizeof mo, &mo));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, &one, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, 14, o, 0, NULL, NULL));
    IS(o[0], a); IS(o[1], b[0]); IS(o[2], b[1]); IS(o[3], 0xc700); IS(o[4], c[0]); IS(o[5], c[1]); IS(o[6], c[2]);
    OK(clReleaseKernel(k));
    k = kernel(p, "rest");
    for (i = 0; i < 64; i++) o[i] = (uint16_t)f2h(i - 40, 1);
    OK(clEnqueueWriteBuffer(Q, mo, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
    ms = buffer(sizeof s, &s); mf = buffer(sizeof f, NULL);
    OK(clSetKernelArg(k, 0, sizeof ms, &ms)); OK(clSetKernelArg(k, 1, sizeof mo, &mo)); OK(clSetKernelArg(k, 2, 8, NULL)); OK(clSetKernelArg(k, 3, sizeof mf, &mf));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, &one, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, ms, CL_TRUE, 0, sizeof s, &s, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mf, CL_TRUE, 0, sizeof f, f, 0, NULL, NULL));
    for (i = 0; i < (int)(sizeof want / sizeof *want); i++) if (i != 27) { checks++; if (!near(o[i], f2h(want[i], 1), i == 20 || i == 21 || i == 44 ? 2 : 0)) { failures++; printf("o[%d] is %g, not %g\n", i, h2f(o[i]), want[i]); } }
    IS(s.h, 0x4700); IS(s.v[0], 0x4800); IS(s.v[1], 0x4880); IS(s.f, 2 + 80 + 100 * (int)sizeof s);
    CHECK(f[0] == (float)h2f(f2h(0.1, 1))); CHECK(f[1] == (float)h2f(f2h(0.1, 1))); CHECK(f[2] == 0.2f); IS(f[3], 2 + 40 + 200);
    OK(clReleaseMemObject(ms)); OK(clReleaseMemObject(mf)); OK(clReleaseKernel(k));
}

static void images(void) {
    cl_image_format f = {CL_RGBA, CL_HALF_FLOAT};
    cl_image_desc d = {.image_type = CL_MEM_OBJECT_IMAGE2D, .image_width = 4, .image_height = 1};
    static const size_t at[3] = {0, 0, 0}, size[3] = {4, 1, 1};
    size_t n = 4;
    uint16_t a[16], b[16] = {0};
    cl_int e;
    int i;
    cl_kernel k = kernel(p, "pixels");
    cl_mem x, y;
    for (i = 0; i < 16; i++) a[i] = (uint16_t)f2h(i * 0.3 - 2, 1);
    x = clCreateImage(C, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, &f, &d, a, &e); MUST(e);
    y = clCreateImage(C, CL_MEM_WRITE_ONLY, &f, &d, NULL, &e); MUST(e);
    OK(clSetKernelArg(k, 0, sizeof x, &x)); OK(clSetKernelArg(k, 1, sizeof y, &y));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadImage(Q, y, CL_TRUE, at, size, 0, 0, b, 0, NULL, NULL));
    for (i = 0; i < 16; i++) IS(b[i], f2h(h2f(a[i]) * 3, 1));
    OK(clReleaseMemObject(x)); OK(clReleaseMemObject(y)); OK(clReleaseKernel(k));
}

int main(void) {
    char ext[4096];
    cl_device_fp_config c = 0;
    cl_uint w = 0;
    int i;
    start();
    OK(clGetDeviceInfo(D, CL_DEVICE_EXTENSIONS, sizeof ext, ext, NULL)); CHECK(strstr(ext, "cl_khr_fp16") != NULL);
    OK(clGetDeviceInfo(D, CL_DEVICE_HALF_FP_CONFIG, sizeof c, &c, NULL)); CHECK((c & (CL_FP_ROUND_TO_NEAREST | CL_FP_INF_NAN)) == (CL_FP_ROUND_TO_NEAREST | CL_FP_INF_NAN));
    OK(clGetDeviceInfo(D, CL_DEVICE_NATIVE_VECTOR_WIDTH_HALF, sizeof w, &w, NULL)); CHECK(w >= 1);
    p = build(src, "-cl-std=CL3.0");
    mo = buffer(sizeof out, NULL);
    for (i = 0; i < ALL; i++) in[i] = (uint16_t)i;
    conversions(); single(); pairs(); others(); images();
    OK(clReleaseMemObject(mo)); OK(clReleaseProgram(p));
    return finish();
}
