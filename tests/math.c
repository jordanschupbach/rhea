/* Accuracy of the math functions: float results are compared with the host's
   double functions, and double results with its long double functions. The
   limits are those of the OpenCL specification, in units in the last place. */
#include "test.h"
typedef long double L;
#define PI 3.14159265358979323846264338327950288L

/* Inputs: special values in all combinations, then random ones. */
enum { NS = 40, N = NS * NS + 40000 };
static float fx[N], fy[N], fz[N], fr[N];
static double dx[N], dy[N], dz[N], dr[N];
static cl_int iy[N];

static uint64_t seed = 88172645463325252ull;
static uint64_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed; }
static double uni(double a, double b) { return a + (b - a) * (double)(rnd() >> 11) * 0x1p-53; }

static void inputs(void) {
    static const double s[NS / 2] = {0, 1, 0.5, 2, 3, 1.5, 0.25, 0.75, 10, 100, 0.1, 1e-10, 1e10, 88.5, 7, 4, 1e30, 0.99999, 0, 0};
    double sd[NS]; float sf[NS];
    int i;
    for (i = 0; i < NS / 2; i++) { sd[i] = s[i]; sf[i] = (float)s[i]; }
    sd[17] = 0x1p-1074; sf[17] = 0x1p-149f; sd[18] = 0x1.fffffffffffffp1023; sf[18] = 0x1.fffffep127f; sd[19] = INFINITY; sf[19] = INFINITY;
    for (i = 0; i < NS / 2; i++) { sd[i + NS / 2] = -sd[i]; sf[i + NS / 2] = -sf[i]; }
    sd[NS / 2 + 13] = NAN; sf[NS / 2 + 13] = NAN;
    for (i = 0; i < N; i++) {
        if (i) { fx[i - 1] = flushed(fx[i - 1]); fy[i - 1] = flushed(fy[i - 1]); fz[i - 1] = flushed(fz[i - 1]); }
        iy[i] = (cl_int)(rnd() % 41) - 20;
        if (i < NS * NS) { fx[i] = sf[i % NS]; fy[i] = sf[i / NS]; fz[i] = sf[(i * 7 + i / NS) % NS]; dx[i] = sd[i % NS]; dy[i] = sd[i / NS]; dz[i] = sd[(i * 7 + i / NS) % NS]; }
        else if (i % 4 == 0) { /* any bits */
            uint32_t u = (uint32_t)rnd(), v = (uint32_t)rnd(), w = (uint32_t)rnd(); uint64_t a = rnd(), b = rnd(), c = rnd();
            memcpy(&fx[i], &u, 4); memcpy(&fy[i], &v, 4); memcpy(&fz[i], &w, 4); memcpy(&dx[i], &a, 8); memcpy(&dy[i], &b, 8); memcpy(&dz[i], &c, 8);
        } else {
            double r = i % 4 == 1 ? 1 : i % 4 == 2 ? 20 : 1000;
            dx[i] = uni(-r, r); dy[i] = uni(-r, r); dz[i] = uni(-r, r); fx[i] = (float)dx[i]; fy[i] = (float)dy[i]; fz[i] = (float)dz[i];
        }
    }
}

/* ---- references ---- */
static L r_sinpi(L x) { L r = remainderl(x, 2); if (isinf(x)) return NAN; if (x == rintl(x)) return copysignl(0, x); if (r > 0.5L) r = 1 - r; if (r < -0.5L) r = -1 - r; return sinl(PI * r); }
static L r_cospi(L x) { L r = fabsl(remainderl(x, 2)); return r < 0.25L ? cosl(PI * r) : sinl(PI * (0.5L - r)); }
static L r_tanpi(L x) { L r = fabsl(remainderl(x, 2)), s = r_sinpi(x), c = r_cospi(x); if (r == 0 || r == 1) return r == 0 ? copysignl(0, x) : -copysignl(0, x); return s / c; }
static L r_acospi(L x) { return acosl(x) / PI; }
static L r_asinpi(L x) { return asinl(x) / PI; }
static L r_atanpi(L x) { return atanl(x) / PI; }
static L r_atan2pi(L y, L x) { return atan2l(y, x) / PI; }
static L r_rsqrt(L x) { return 1 / sqrtl(x); }
static L r_exp10(L x) { return powl(10, x); }
static L r_div(L x, L y) { return x / y; }
static L r_pown(L x, int n) { return powl(x, n); }
static L r_rootn(L x, int n) {
    L r;
    if (n == 0) return NAN;
    if (x < 0 && !(n & 1)) return NAN;
    r = powl(fabsl(x), 1 / (L)n);
    return n & 1 ? copysignl(r, x) : r;
}
static L r_powr(L x, L y) { return x < 0 || isnan(x) || isnan(y) || (x == 0 && y == 0) || (isinf(x) && y == 0) || (x == 1 && isinf(y)) ? NAN : powl(fabsl(x), y); }
static L r_maxmag(L x, L y) { return fabsl(x) > fabsl(y) ? x : fabsl(y) > fabsl(x) ? y : fmaxl(x, y); }
static L r_minmag(L x, L y) { return fabsl(x) < fabsl(y) ? x : fabsl(y) < fabsl(x) ? y : fminl(x, y); }

static double ulpf(float g, L w) {
    L u;
    int e;
    if (isnan(w)) return isnan(g) ? 0 : 1e30;
    if (isnan(g)) return 1e30;
    if (flush && fabsl(w) <= 0x1p-126L && fabsf(g) <= 0x1p-126f) return 0;
    if ((float)w == g) return w == 0 && g == 0 && signbit((float)w) != signbit(g) ? 1e20 : 0;
    if (isinf(w)) return 1e30;
    if (isinf(g)) { if (fabsl(w) < 0x1.fffffcp127L) return 1e30; g = copysignf(0x1p127f, g); return fabs((double)(((L)g * 2 - w) / 0x1p104L)); }
    if (w == 0) return fabs((double)((L)g / 0x1p-149L));
    frexpl(w, &e);
    if (e < -125) e = -125;
    u = ldexpl(1, e - 24);
    return (double)fabsl(((L)g - w) / u);
}
static double ulpd(double g, L w) {
    L u;
    int e;
    if (isnan(w)) return isnan(g) ? 0 : 1e30;
    if (isnan(g)) return 1e30;
    if ((double)w == g) return w == 0 && g == 0 && signbit((double)w) != signbit(g) ? 1e20 : 0;
    if (isinf(w)) return 1e30;
    if (isinf(g)) return fabsl(w) < 0x1.ffffffffffff0p1023L ? 1e30 : (double)fabsl((copysignl(0x1p1024L, g) - w) / 0x1p971L);
    if (w == 0) return fabs((double)((L)g / 0x1p-1074L));
    frexpl(w, &e);
    if (e < -1021) e = -1021;
    u = ldexpl(1, e - 53);
    return (double)fabsl(((L)g - w) / u);
}

/* ---- the table: name, reference, limits for float and double ---- */
#define T1(X) \
    X(acos, acosl, 4, 4) X(acosh, acoshl, 4, 4) X(acospi, r_acospi, 5, 5) X(asin, asinl, 4, 4) X(asinh, asinhl, 4, 4) X(asinpi, r_asinpi, 5, 5) \
    X(atan, atanl, 5, 5) X(atanh, atanhl, 5, 5) X(atanpi, r_atanpi, 5, 5) X(cbrt, cbrtl, 2, 2) X(ceil, ceill, 0, 0) X(cos, cosl, 4, 4) X(cosh, coshl, 4, 4) \
    X(cospi, r_cospi, 4, 4) X(erf, erfl, 16, 16) X(erfc, erfcl, 16, 16) X(exp, expl, 3, 3) X(exp2, exp2l, 3, 3) X(exp10, r_exp10, 3, 3) X(expm1, expm1l, 3, 3) \
    X(fabs, fabsl, 0, 0) X(floor, floorl, 0, 0) X(log, logl, 3, 3) X(log2, log2l, 3, 3) X(log10, log10l, 3, 3) X(log1p, log1pl, 2, 2) X(rint, rintl, 0, 0) \
    X(round, roundl, 0, 0) X(rsqrt, r_rsqrt, 2, 2) X(sin, sinl, 4, 4) X(sinh, sinhl, 4, 4) X(sinpi, r_sinpi, 4, 4) X(sqrt, sqrtl, 0.5, 0.5) X(tan, tanl, 5, 5) \
    X(tanh, tanhl, 5, 5) X(tanpi, r_tanpi, 6, 6) X(tgamma, tgammal, 16, 16) X(trunc, truncl, 0, 0) X(logb, logbl, 0, 0)
#define T2(X) \
    X(atan2, atan2l, 6, 6) X(atan2pi, r_atan2pi, 6, 6) X(copysign, copysignl, 0, 0) X(fdim, fdiml, 0.5, 0.5) X(fmod, fmodl, 0, 0) X(hypot, hypotl, 4, 4) X(pow, powl, 16, 16) \
    X(powr, r_powr, 16, 16) X(remainder, remainderl, 0, 0) X(DIV, r_div, 0.5, 0.5) X(fmax, fmaxl, 0, 0) X(fmin, fminl, 0, 0) X(maxmag, r_maxmag, 0, 0) X(minmag, r_minmag, 0, 0)

typedef struct { const char *name; L (*f1)(L); L (*f2)(L, L); L (*fi)(L, int); double lf, ld; } Fn;
static const Fn fns[] = {
#define X(n, r, lf, ld) {#n, r, NULL, NULL, lf, ld},
    T1(X)
#undef X
#define X(n, r, lf, ld) {#n, NULL, r, NULL, lf, ld},
    T2(X)
#undef X
    {"pown", NULL, NULL, r_pown, 16, 16}, {"rootn", NULL, NULL, r_rootn, 16, 16},
};

/* NaN, zeros and signs where the specification lets the implementation choose */
static int anything(const char *f, L x, L y) {
    if ((!strcmp(f, "fmax") || !strcmp(f, "fmin") || !strcmp(f, "maxmag") || !strcmp(f, "minmag")) && x == 0 && y == 0) return 1;
    if (!strcmp(f, "tgamma") && x < 0 && x > -1e-30L) return 1; /* close to the pole both infinities are within the limit */
    return 0;
}

static void judge(const char *name, int dbl, double worst, int at, double limit) {
    checks++;
    if (worst > limit) {
        failures++;
        if (dbl) printf("%s(double): %.3g ulp, limit %g: x = %a, y = %a (%d): %a\n", name, worst, limit, dx[at], dy[at], iy[at], dr[at]);
        else printf("%s(float): %.3g ulp, limit %g: x = %a, y = %a (%d): %a\n", name, worst, limit, fx[at], fy[at], iy[at], fr[at]);
    } else if (getenv("VERBOSE")) printf("%-10s %s %.2f of %g ulp\n", name, dbl ? "double" : "float ", worst, limit);
}

static cl_mem bx, by, bz, bi, br;
static void call(cl_program p, const char *name, int dbl, void *out) {
    char s[64];
    cl_kernel k;
    size_t g = N;
    sprintf(s, "t_%s_%c", name, dbl ? 'd' : 'f');
    k = kernel(p, s);
    MUST(clSetKernelArg(k, 0, sizeof bx, &bx)); MUST(clSetKernelArg(k, 1, sizeof by, &by)); MUST(clSetKernelArg(k, 2, sizeof bz, &bz)); MUST(clSetKernelArg(k, 3, sizeof bi, &bi)); MUST(clSetKernelArg(k, 4, sizeof br, &br));
    MUST(clEnqueueNDRangeKernel(Q, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    MUST(clEnqueueReadBuffer(Q, br, CL_TRUE, 0, N * (dbl ? 8 : 4), out, 0, NULL, NULL));
    clReleaseKernel(k);
}

int main(void) {
    static char src[65536];
    char *s = src;
    size_t f, nf = sizeof fns / sizeof *fns;
    int dbl, i;
    cl_program p;
    start();
    inputs();
    s += sprintf(s, "#define DIV(x, y) ((x) / (y))\n#define ARGS(T) global const T *x, global const T *y, global const T *z, global const int *n, global T *r\n");
    for (dbl = 0; dbl < 2; dbl++) {
        const char *T = dbl ? "double" : "float";
        char c = dbl ? 'd' : 'f';
        for (f = 0; f < nf; f++) {
            const Fn *q = &fns[f];
            s += sprintf(s, "kernel void t_%s_%c(ARGS(%s)) { size_t i = get_global_id(0); r[i] = %s(x[i]%s); }\n", q->name, c, T, q->name, q->f1 ? "" : q->f2 ? ", y[i]" : ", n[i]");
        }
        s += sprintf(s, "kernel void t_fma_%c(ARGS(%s)) { size_t i = get_global_id(0); r[i] = fma(x[i], y[i], z[i]); }\n", c, T);
        s += sprintf(s, "kernel void t_nextafter_%c(ARGS(%s)) { size_t i = get_global_id(0); r[i] = nextafter(x[i], y[i]); }\n", c, T);
        s += sprintf(s, "kernel void t_fmin1_%c(ARGS(%s)) { size_t i = get_global_id(0); r[i] = fmin(x[i], (%s)%s); }\n", c, T, T, dbl ? "0x1.fffffffffffffp-1" : "0x1.fffffep-1f");
        s += sprintf(s, "kernel void t_ldexp_%c(ARGS(%s)) { size_t i = get_global_id(0); r[i] = ldexp(x[i], n[i] * 8); }\n", c, T);
        s += sprintf(s, "kernel void t_frexp_%c(ARGS(%s)) { size_t i = get_global_id(0); int e; %s m = frexp(x[i], &e); r[i] = i & 1 ? m : e; }\n", c, T, T);
        s += sprintf(s, "kernel void t_modf_%c(ARGS(%s)) { size_t i = get_global_id(0); %s w, m = modf(x[i], &w); r[i] = i & 1 ? m : w; }\n", c, T, T);
        s += sprintf(s, "kernel void t_fract_%c(ARGS(%s)) { size_t i = get_global_id(0); %s w, m = fract(x[i], &w); r[i] = i & 1 ? m : w; }\n", c, T, T);
        s += sprintf(s, "kernel void t_sincos_%c(ARGS(%s)) { size_t i = get_global_id(0); %s w, m = sincos(x[i], &w); r[i] = i & 1 ? m : w; }\n", c, T, T);
        s += sprintf(s, "kernel void t_ilogb_%c(ARGS(%s)) { size_t i = get_global_id(0); r[i] = ilogb(x[i]); }\n", c, T);
        s += sprintf(s, "kernel void t_lgamma_%c(ARGS(%s)) { size_t i = get_global_id(0); int g; %s v = lgamma_r(x[i], &g); r[i] = i & 1 ? v : (%s)g; }\n", c, T, T, T);
        s += sprintf(s, "kernel void t_remquo_%c(ARGS(%s)) { size_t i = get_global_id(0); int q; %s v = remquo(x[i], y[i], &q); r[i] = i & 1 ? v : (%s)(q & 7); }\n", c, T, T, T);
        s += sprintf(s, "kernel void t_vec_%c(ARGS(%s)) { size_t i = get_global_id(0); %s4 v = (%s4)(x[i], x[i] + 1, y[i], 2); r[i] = i & 1 ? sin(v).x : fmin(v, (%s)0.5).w; }\n", c, T, T, T, T);
    }
    s += sprintf(s, "kernel void t_half_f(ARGS(float)) { size_t i = get_global_id(0); float a = fabs(x[i]); r[i] = i %% 6 == 0 ? half_sin(x[i]) : i %% 6 == 1 ? half_exp(x[i]) : i %% 6 == 2 ? half_log(a) : i %% 6 == 3 ? half_rsqrt(a) : i %% 6 == 4 ? half_recip(x[i]) : half_sqrt(a); }\n");
    s += sprintf(s, "kernel void t_native_f(ARGS(float)) { size_t i = get_global_id(0); float a = fabs(x[i]); r[i] = i %% 6 == 0 ? native_sin(x[i]) : i %% 6 == 1 ? native_exp(x[i]) : i %% 6 == 2 ? native_log(a) : i %% 6 == 3 ? native_rsqrt(a) : i %% 6 == 4 ? native_recip(x[i]) : native_sqrt(a); }\n");
    p = build(src, "");
    bi = buffer(sizeof iy, iy);
    for (dbl = 0; dbl < 2; dbl++) {
        bx = dbl ? buffer(sizeof dx, dx) : buffer(sizeof fx, fx); by = dbl ? buffer(sizeof dy, dy) : buffer(sizeof fy, fy); bz = dbl ? buffer(sizeof dz, dz) : buffer(sizeof fz, fz);
        br = buffer(dbl ? sizeof dr : sizeof fr, NULL);
#define X_ (dbl ? (L)dx[i] : (L)fx[i])
#define Y_ (dbl ? (L)dy[i] : (L)fy[i])
#define ULP(w) (dbl ? ulpd(dr[i], (w)) : ulpf(fr[i], (w)))
#define RUN(name, limit, skip, want) do { double worst = 0; int at = 0; call(p, name, dbl, dbl ? (void *)dr : (void *)fr); \
        for (i = 0; i < N; i++) { L x = X_, y = Y_; double u; (void)x; (void)y; if (skip) continue; u = ULP(want); if (u > worst) { worst = u; at = i; } } \
        judge(name, dbl, worst, at, limit); } while (0)
        for (f = 0; f < nf; f++) {
            const Fn *q = &fns[f];
            RUN(q->name, dbl ? q->ld : loose && !strcmp(q->name, "DIV") ? 2.5 : loose && !strcmp(q->name, "sqrt") ? 3 : q->lf, anything(q->name, x, y), q->f1 ? q->f1(x) : q->f2 ? q->f2(x, y) : q->fi(x, iy[i]));
        }
        RUN("nextafter", 0, x == 0 && y == 0, dbl ? (L)nextafter(dx[i], dy[i]) : (L)nextafterf(fx[i], fy[i]));
        if (dbl) RUN("fma", 0, 0, (L)fma(dx[i], dy[i], dz[i])); else RUN("fma", 0, 0, (L)fmaf(fx[i], fy[i], fz[i]));
        RUN("ldexp", 0.5, 0, ldexpl(x, iy[i] * 8));
        { int e; RUN("frexp", 0, !isfinite(x) && !(i & 1), i & 1 ? frexpl(x, &e) : (frexpl(x, &e), (L)e)); }
        { L w; RUN("modf", 0, 0, i & 1 ? modfl(x, &w) : (modfl(x, &w), w)); }
        RUN("fract", 0, 0, i & 1 ? (isinf(x) ? copysignl(0, x) : isnan(x) ? x : fminl(x == 0 ? x : x - floorl(x), dbl ? 0x1.fffffffffffffp-1L : 0x1.fffffep-1L)) : floorl(x));
        RUN("sincos", 4, 0, i & 1 ? sinl(x) : cosl(x));
        RUN("ilogb", 0, 0, x == 0 || isnan(x) ? (L)(dbl ? (double)INT32_MIN : (double)INT32_MIN) + (isnan(x) && !dbl ? 0 : 0) : isinf(x) ? (L)(dbl ? (double)INT32_MAX : (double)(float)INT32_MAX) : logbl(x));
        { int q; RUN("remquo", 0, (flush && fabsl(y) < 0x1p-124L) || (!(i & 1) && (!isfinite(x) || isnan(y) || y == 0)), i & 1 ? remainderl(x, y) : ((void)remquol(x, y, &q), (L)(q & 7))); }
        RUN("fmin1", 0, 0, fminl(x, dbl ? 0x1.fffffffffffffp-1L : 0x1.fffffep-1L));
        RUN("vec", 4, 0, i & 1 ? sinl(x) : 0.5L);
        { int sg; double worst = 0; int at = 0; /* lgamma has zeros, near which only the absolute error is small */
          call(p, "lgamma", dbl, dbl ? (void *)dr : (void *)fr);
          for (i = 1; i < N; i += 2) { L x = X_, w = lgammal_r(x, &sg), g = dbl ? (L)dr[i] : (L)fr[i], d; double u; if (isnan(w) || isinf((dbl ? (double)w : (float)w))) { u = ULP(w); if (u > 1) u = 1e30; } else { d = fabsl(g - w); u = (double)(d / (fmaxl(fabsl(w), 1) * (dbl ? 0x1p-53L : 0x1p-24L))); if (isnan(g)) u = 1e30; } if (u > worst) { worst = u; at = i; } }
          judge("lgamma", dbl, worst, at, 16); }
        if (!dbl) {
#define SIX i % 6 == 0 ? sinl(x) : i % 6 == 1 ? expl(x) : i % 6 == 2 ? logl(fabsl(x)) : i % 6 == 3 ? 1 / sqrtl(fabsl(x)) : i % 6 == 4 ? 1 / x : sqrtl(fabsl(x))
            RUN("half", 8192, !isfinite(x) || x == 0 || fabsl(x) < 0x1p-100L || fabsl(x) > 80, SIX);
            RUN("native", 8192, !isfinite(x) || x == 0 || fabsl(x) < 0x1p-10L || fabsl(x) > 80 || (i % 6 == 0 && fabsl(x) > 3), SIX);
        }
        clReleaseMemObject(bx); clReleaseMemObject(by); clReleaseMemObject(bz); clReleaseMemObject(br);
    }
    clReleaseMemObject(bi);
    OK(clReleaseProgram(p));
    return finish();
}
