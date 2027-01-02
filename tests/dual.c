/* Derivatives (rhea_dual, rhea_part) against central differences of the same code in double. Each expression has up to three
   variables; the program for the differences has no derivatives in it, and so is made without them. */
#include "test.h"

typedef struct { const char *code; double a0, a1, b0, b1, tol; } Case; /* y = code of a, b and c; a and b in these ranges, c as b; tol: 0 is 1e-6 */
static const Case cases[] = {
    /* arithmetic */
    {"y = a + b - c;", -2, 2, -2, 2, 0}, {"y = a * b + c;", -2, 2, -2, 2, 0}, {"y = a * b * c - a * a;", -2, 2, -2, 2, 0}, {"y = a / b;", -2, 2, 1, 3, 0}, {"y = -a / (b * c) + 3;", -2, 2, 1, 3, 0},
    {"y = a; y *= y; y += b; y /= c; y -= a;", -2, 2, 1, 3, 0}, {"y = 5;", -2, 2, 1, 3, 0}, {"y = (T)(int)a + b;", 0.1, 0.9, 1, 3, 0},
    {"y = (float)a * 2 + b;", -2, 2, 1, 3, 2}, {"T t = a; t++; ++t; y = t-- * b; y += t;", -2, 2, 1, 3, 0},
    /* control flow */
    {"y = a > 0 ? a * b : c;", -2, 2, -2, 2, 0}, {"if (a > 0) y = a * b; else if (b > 0) y = b * b * c; else y = sin(a);", -2, 2, -2, 2, 0},
    {"y = 1; for (int i = 0; i < 5; i++) y = y * a + b;", -1, 1, -2, 2, 0}, {"y = a; int i = 0; while (1) { y = sin(y) + c; if (++i > 3) break; if (y > b) continue; y *= 2; }", -2, 2, -2, 2, 1e-5},
    {"y = 0; switch ((int)(3 * a)) { case 0: y = a; break; case 1: y = a * b; case 2: y += c * c; break; default: y = b; }", 0.05, 1.3, 1, 2, 0},
    {"y = a > 0 && b > 0 ? a * b : a < 0 || c > 0 ? c * c * b : b;", -2, 2, -2, 2, 0}, {"y = a; if (b > 0) goto out; y *= c; out: y += b * b;", -2, 2, -2, 2, 0},
    /* memory of the work-item */
    {"T t[4] = {a, b, c, 2}; y = 0; for (int i = 0; i < 4; i++) y += t[i] * t[3 - i];", -2, 2, -2, 2, 0}, {"T t[3]; t[0] = a * b; t[1] = t[0] * c; t[0] = 3; y = t[1] + t[0] * a;", -2, 2, -2, 2, 0},
    {"T t[8]; for (int i = 0; i < 8; i++) t[i] = i & 1 ? a : b; for (int i = 1; i < 8; i++) t[i] += t[i - 1] * c; y = t[7];", -1, 1, -1, 1, 1e-5},
    {"struct { T u; int n; T v[2]; } s = {a, 3, {b, c}}, q = s; q.v[1] *= q.u; y = q.v[1] + q.n * q.v[0] + s.v[1];", -2, 2, -2, 2, 0}, {"T t = a, *p = &t; *p *= b; p = &y; y = 0; *p += t * c;", -2, 2, -2, 2, 0},
    {"T t[2] = {a, b}, *p = a > 0 ? t : t + 1; y = *p * c; *p = 1; y += t[0] * t[1];", -2, 2, -2, 2, 0}, {"T t[2][3] = {{a, b, c}, {c, a, b}}; y = t[0][0] * t[1][1] + t[1][2] * t[0][2];", -2, 2, -2, 2, 0},
    {"T u[2] = {a, b}; T *p[2] = {u + 1, u}; y = *p[0] * *p[0] * *p[1] + c;", -2, 2, -2, 2, 0}, {"y = sum3(a, b, c) * twice(a); bump(&y, b);", -2, 2, -2, 2, 0},
    /* vectors */
    {"T4 v = (T4)(a, b, c, 1); v = v * v.wzyx + v.x; y = v.x + v.y * v.z + v.w;", -2, 2, -2, 2, 0}, {"T2 v = (T2)(a, b), w = v.yx * c; w.x += v.y; y = dot(v, w);", -2, 2, -2, 2, 0}, {"y = length((T3)(a, b, c));", 1, 2, 1, 2, 0},
    {"T4 v = normalize((T4)(a, b, c, 1)); y = v.x + 2 * v.z;", 1, 2, 1, 2, 0}, {"T3 v = cross((T3)(a, b, c), (T3)(1, 2, a)); y = v.x * v.y + v.z + distance((T2)(a, b), (T2)(c, 9));", -1, 1, 1, 2, 0},
    {"T2 v = sin((T2)(a, b)); y = v.x * v.y * c; y += max(v, v.yx).x;", 0.1, 0.5, 0.6, 1, 0},
    /* one argument */
#define F(f, lo, hi) {"y = " f "(a) * b;", lo, hi, 1, 2, 0}
    F("sqrt", 0.1, 4), F("rsqrt", 0.1, 4), F("cbrt", -4, -0.1), F("fabs", 0.1, 2), F("fabs", -2, -0.1), F("exp", -2, 2), F("exp2", -2, 2), F("exp10", -1, 1), F("expm1", -1, 2), F("log", 0.1, 4), F("log2", 0.1, 4), F("log10", 0.1, 4),
    F("log1p", -0.5, 4), F("sin", -9, 9), F("cos", -9, 9), F("tan", -1, 1), F("sinpi", -3, 3), F("cospi", -3, 3), F("tanpi", -0.3, 0.3), F("asin", -0.9, 0.9), F("acos", -0.9, 0.9), F("atan", -3, 3), F("asinpi", -0.9, 0.9),
    F("acospi", -0.9, 0.9), F("atanpi", -3, 3), F("sinh", -2, 2), F("cosh", -2, 2), F("tanh", -2, 2), F("asinh", -3, 3), F("acosh", 1.2, 4), F("atanh", -0.9, 0.9), F("erf", -2, 2), F("erfc", -2, 2), F("lgamma", 0.3, 20), F("lgamma", -2.9, -2.1),
    F("tgamma", 0.3, 5), F("tgamma", -1.9, -1.1), F("degrees", -2, 2), F("radians", -2, 2), F("floor", 0.1, 0.9), F("ceil", 0.1, 0.9), F("trunc", 0.1, 0.9), F("rint", 0.1, 0.4), F("round", 0.1, 0.4), F("sign", 0.1, 2), F("logb", 1.1, 1.9),
    {"y = half_sin((float)a) + native_exp((float)b) + half_recip((float)b);", -1, 1, 1, 2, 2}, {"y = native_divide((float)a, (float)b) + native_sqrt((float)b) + half_powr((float)b, (float)a);", 1, 2, 1, 2, 2},
    /* more of them */
    {"y = atan2(a, b);", -2, 2, -3, -1, 0}, {"y = atan2pi(a, b);", 0.5, 2, 1, 3, 0}, {"y = hypot(a, b);", -2, 2, 1, 3, 0}, {"y = pow(a, b);", 0.2, 3, -2, 3, 0}, {"y = powr(a, b);", 0.2, 3, -2, 3, 0}, {"y = pown(a, 3) + pown(b, -2) + pown(c, 0);", -2, -1, 1, 2, 0},
    {"y = rootn(a, 3) + rootn(b, -4);", 1, 3, 1, 2, 0}, {"y = ldexp(a, 3) + ldexp(b, -2);", -2, 2, 1, 2, 0}, {"y = fmod(a, b) * c;", 2.1, 2.9, 1.0, 1.04, 0}, {"y = remainder(a, b);", 2.1, 2.4, 1.0, 1.04, 0},
    {"y = fmax(a, b) * fmin(a, c);", -2, 2, -2, 2, 0}, {"y = max(a, b) * min(a, c) + clamp(a, b, (T)2.5);", -2, 2, -2, 2, 0}, {"y = clamp(c, (T)-1, a * b);", 1, 2, 1, 2, 0}, {"y = maxmag(a, b) + minmag(a, c) * 2;", -2, 2, -2, 2, 0},
    {"y = fdim(a, b) * c;", -2, 2, -2, 2, 0}, {"y = copysign(a, b) * c;", 0.1, 2, -2, 2, 0}, {"y = fma(a, b, c) + mad(a, a, b);", -2, 2, -2, 2, 0}, {"y = mix(a, b, c);", -2, 2, 0, 1, 0}, {"y = smoothstep(a, (T)2, b * c) + step(a, b);", -1, -0.5, 0.1, 1.2, 0},
    {"T s, k; s = sincos(a * b, &k); y = s * c + k;", -2, 2, -2, 2, 0}, {"T w; y = fract(a, &w) * b + w;", 0.1, 0.9, 1, 2, 0}, {"T w; y = modf(a, &w) * b + w;", 1.1, 1.9, 1, 2, 0}, {"int e; y = frexp(a, &e) * b + e;", 1.1, 1.9, 1, 2, 0},
    {"int e; y = lgamma_r(a, &e) * b + e;", 1.1, 1.9, 1, 2, 0}, {"int q; y = remquo(a, b, &q);", 2.1, 2.4, 1.0, 1.04, 0}, {"y = select(a, b, (I)(c > 0)) * c;", -2, 2, -2, 2, 0},
    /* much at once: backwards, where there are no loops */
    {"y = log(a * a + 1) * exp(-b * b) + sin(a * b * c) / (c * c + 2) + tanh(a - b);", -2, 2, -2, 2, 0}, {"T t = a * b; if (c > 0) t = exp(-t * t) * c; y = t * t + a; if (y > 1) y = log(y) * b;", -2, 2, -2, 2, 0}};
enum { NC = sizeof cases / sizeof *cases, N = 256 };
static const char head[] = "#if D\n#define T double\n#define T2 double2\n#define T3 double3\n#define T4 double4\n#define I long\n#else\n#define T float\n#define T2 float2\n#define T3 float3\n#define T4 float4\n#define I int\n#endif\n"
    "T twice(T x) { return x + x; }\nT sum3(T a, T b, T c) { if (a > b) return a * c; return a + b + c; }\nvoid bump(T *p, T x) { *p = *p * x + 1; }\n";

static double rnd(unsigned *s) { *s = *s * 1664525u + 1013904223u; return (*s >> 8) * 0x1p-24; }
static char text[1 << 18];

static void test_cases(int d) {
    static double in[3][N];
    static float fin[3][N];
    static double val[7][NC * N], got[4][NC * N], h = 0x1p-17;
    static float fgot[NC * N];
    size_t size = d ? 8 : 4, n = N;
    char *o = text;
    cl_program p, q;
    cl_kernel k;
    int c, i, j, dir;
    unsigned seed = 7;
    cl_mem x[3], y[4], yd;
    o += sprintf(o, "%s", head);
    for (c = 0; c < NC; c++) o += sprintf(o, "kernel void k%d(global const T *A, global const T *B, global const T *C, global T *Y, global T *G0, global T *G1, global T *G2) { size_t i_ = get_global_id(0), o_ = i_ + %d;"
        " T a = rhea_dual(A[i_], (T)1, 0), b = rhea_dual(B[i_], (T)1, 1), c = rhea_dual(C[i_], (T)1, 2), y; { %s } Y[o_] = y; G0[o_] = rhea_part(y, 0); G1[o_] = rhea_part(y, 1); G2[o_] = rhea_part(y, 2); }\n", c, c * N, cases[c].code);
    p = build(text, d ? "-DD=1" : "-DD=0");
    o = text + sprintf(text, "%s", head);
    for (c = 0; c < NC; c++) o += sprintf(o, "kernel void k%d(global const double *A, global const double *B, global const double *C, global double *Y, double h) { size_t i_ = get_global_id(0);"
        " for (int w = 0; w < 7; w++) { T a = A[i_] + (w == 1 ? h : w == 2 ? -h : 0), b = B[i_] + (w == 3 ? h : w == 4 ? -h : 0), c = C[i_] + (w == 5 ? h : w == 6 ? -h : 0), y; { %s } Y[i_ + N * (%d + K * w)] = y; } }\n", c, cases[c].code, c);
    { char opts[80]; sprintf(opts, "-DD=1 -DN=%d -DK=%d", N, NC); q = build(text, opts); }
    for (i = 0; i < 4; i++) y[i] = clCreateBuffer(C, CL_MEM_READ_WRITE, NC * N * size, NULL, NULL);
    yd = clCreateBuffer(C, CL_MEM_READ_WRITE, sizeof val, NULL, NULL);
    for (i = 0; i < 3; i++) x[i] = clCreateBuffer(C, CL_MEM_READ_ONLY, N * 8, NULL, NULL);
    for (c = 0; c < NC; c++) {
        char name[16];
        cl_kernel kd;
        sprintf(name, "k%d", c);
        for (i = 0; i < 3; i++) for (j = 0; j < N; j++) { double lo = i ? cases[c].b0 : cases[c].a0, hi = i ? cases[c].b1 : cases[c].a1; fin[i][j] = (float)(lo + (hi - lo) * rnd(&seed)); in[i][j] = fin[i][j]; }
        k = kernel(p, name); kd = kernel(q, name);
        for (i = 0; i < 3; i++) OK(clSetKernelArg(k, (cl_uint)i, sizeof(cl_mem), &x[i]));
        for (i = 0; i < 4; i++) OK(clSetKernelArg(k, 3 + (cl_uint)i, sizeof(cl_mem), &y[i]));
        for (i = 0; i < 3; i++) { OK(clEnqueueWriteBuffer(Q, x[i], CL_TRUE, 0, N * size, d ? (void *)in[i] : (void *)fin[i], 0, NULL, NULL)); }
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
        for (i = 0; i < 3; i++) { OK(clEnqueueWriteBuffer(Q, x[i], CL_TRUE, 0, N * 8, in[i], 0, NULL, NULL)); OK(clSetKernelArg(kd, (cl_uint)i, sizeof(cl_mem), &x[i])); }
        OK(clSetKernelArg(kd, 3, sizeof(cl_mem), &yd)); OK(clSetKernelArg(kd, 4, 8, &h));
        OK(clEnqueueNDRangeKernel(Q, kd, 1, NULL, &n, NULL, 0, NULL, NULL));
        clReleaseKernel(k); clReleaseKernel(kd);
    }
    OK(clEnqueueReadBuffer(Q, yd, CL_TRUE, 0, sizeof val, val, 0, NULL, NULL));
    for (i = 0; i < 4; i++) {
        OK(clEnqueueReadBuffer(Q, y[i], CL_TRUE, 0, NC * N * size, d ? (void *)got[i] : (void *)fgot, 0, NULL, NULL));
        if (!d) for (j = 0; j < NC * N; j++) got[i][j] = fgot[j];
    }
    for (c = 0; c < NC; c++) for (dir = 0; dir < 4; dir++) { /* 0: the value */
        double tol = cases[c].tol > 0 && cases[c].tol < 1 ? cases[c].tol : 1e-6, worst = 0;
        int bad = 0, at = -1;
        if (!d || cases[c].tol == 2) tol = 2e-4;
        for (j = 0; j < N; j++) {
            size_t e = (size_t)(c * N + j);
            double plus = dir ? val[2 * dir - 1][e] : 0, minus = dir ? val[2 * dir][e] : 0, want = dir ? (plus - minus) / (2 * h) : val[0][e], err;
            if (cases[c].tol == 2 && dir) { /* too rough for differences in float: a wide step */ if (fabs(got[dir][e] - want) < 0.05 * (1 + fabs(want))) continue; }
            if (dir && fabs(val[0][e] - (plus + minus) / 2) > 1e-7 * (1 + fabs(val[0][e]) + fabs(want))) continue; /* a jump or a corner is near */
            err = fabs(got[dir][e] - want) / (1 + fabs(want) + (d ? 0 : fabs(val[0][e])));
            if (!(err <= tol)) { bad++; if (!(err <= worst)) { worst = err; at = j; } }
        }
        checks++;
        if (bad) { failures++; if (failures < 30) printf("%s %s: %s %d is wrong for %d of %d: %.10g at %g %g %g\n", d ? "double" : "float", cases[c].code, dir ? "derivative" : "value", dir - 1, bad, N, got[dir][c * N + at], in[0][at], in[1][at], in[2][at]); }
    }
    for (i = 0; i < 4; i++) clReleaseMemObject(y[i]);
    for (i = 0; i < 3; i++) clReleaseMemObject(x[i]);
    clReleaseMemObject(yd); clReleaseProgram(p); clReleaseProgram(q);
}

/* many directions, several results, a Jacobian in a loop, directions that are shared, and derivatives that are given */
static const char more[] =
    "#define A(i) rhea_dual(a[i], 1.0f, i)\n"
    "kernel void many(global const float *a, global float *o) { float x[20], y = 0; x[0]=A(0);x[1]=A(1);x[2]=A(2);x[3]=A(3);x[4]=A(4);x[5]=A(5);x[6]=A(6);x[7]=A(7);x[8]=A(8);x[9]=A(9);x[10]=A(10);x[11]=A(11);x[12]=A(12);x[13]=A(13);x[14]=A(14);x[15]=A(15);x[16]=A(16);x[17]=A(17);x[18]=A(18);x[19]=A(19);\n"
    "  y = x[0]*x[1]; y = y*x[2]+x[3]; y = y*x[4]+x[5]; y = y*x[6]+x[7]; y = sin(y)*x[8]+x[9]; y = y*x[10]+x[11]; y = y*x[12]+x[13]; y = y*x[14]+x[15]; y = y*x[16]+x[17]; if (y > a[20]) y = y*x[18]+x[19]; else y = x[19]*y;\n"
    "#define P(i) o[i] = rhea_part(y, i);\n P(0) P(1) P(2) P(3) P(4) P(5) P(6) P(7) P(8) P(9) P(10) P(11) P(12) P(13) P(14) P(15) P(16) P(17) P(18) P(19) P(63) o[20] = y; }\n"
    "kernel void host(global const float *a, global float *o) { float x[20], y; for (int i = 0; i < 20; i++) x[i] = a[i];\n"
    "  y = x[0]*x[1]; y = y*x[2]+x[3]; y = y*x[4]+x[5]; y = y*x[6]+x[7]; y = sin(y)*x[8]+x[9]; y = y*x[10]+x[11]; y = y*x[12]+x[13]; y = y*x[14]+x[15]; y = y*x[16]+x[17]; if (y > a[20]) y = y*x[18]+x[19]; else y = x[19]*y; o[0] = y; }\n"
    "kernel void loop(global const float *a, global float *o, int n) { float s = 0; for (int i = 0; i < n; i++) { float x = rhea_dual(a[i], 1.0f, 0), y = rhea_dual(a[i + 1], 1.0f, 1), z = rhea_dual(a[i + 2], 1.0f, 2), w = x * y * z; s += w; o[3 * i] = rhea_part(w, 0); o[3 * i + 1] = rhea_part(w, 1); o[3 * i + 2] = rhea_part(w, 2); } o[3 * n] = s; }\n"
    "kernel void along(global const float *a, global float *o) { float x = rhea_dual(a[0], a[2], 5), y = rhea_dual(a[1], a[3], 5), z = rhea_dual(x * x, 7.0f, 6); x = rhea_dual(x, 9.0f, 5); o[0] = rhea_part(x * y, 5); o[1] = rhea_part(z * y, 5); o[2] = rhea_part(z * y, 6); o[3] = rhea_part(x, 0); o[4] = rhea_part(a[0], 5); float2 v = rhea_dual((float2)(a[0], a[1]), (float2)(1, 2), 1); v *= v; o[5] = rhea_part(v, 1).y; }\n"
    "kernel void sums(global const float *a, global float *o) { float s = 0; for (int i = 0; i < 4; i++) { float x = rhea_dual(a[i], 1.0f, 0); s += x * x; o[i] = rhea_part(s, 0); } }\n"; /* the sum keeps what earlier rounds gave it */
static void test_more(void) {
    cl_program p = build(more, "");
    cl_kernel k;
    float a[24], o[64], w;
    size_t one = 1;
    int i, n = 5, turn;
    double want[21];
    cl_mem in = clCreateBuffer(C, CL_MEM_READ_WRITE, sizeof a, NULL, NULL), out = clCreateBuffer(C, CL_MEM_READ_WRITE, sizeof o, NULL, NULL);
#define RUN(name) do { k = kernel(p, name); OK(clSetKernelArg(k, 0, sizeof in, &in)); OK(clSetKernelArg(k, 1, sizeof out, &out)); OK(clEnqueueWriteBuffer(Q, in, CL_TRUE, 0, sizeof a, a, 0, NULL, NULL)); \
        if (!strcmp(name, "loop")) { OK(clSetKernelArg(k, 2, 4, &n)); } OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, out, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL)); clReleaseKernel(k); } while (0)
#define CLOSE(x, y) CHECK(fabs((double)(x) - (double)(y)) <= 1e-5 * (1 + fabs((double)(y))))
    for (turn = 0; turn < 2; turn++) {
        double pre[24], y = 0, d = 1;
        for (i = 0; i < 24; i++) a[i] = 0.5f + (float)((i * 7) % 11) * 0.1f;
        a[20] = turn ? 1e9f : -1e9f;
        y = a[0] * (double)a[1]; /* y_k = y_(k-1) * x[2k] + x[2k+1]; back from the end */
        for (i = 1; i < 10; i++) { pre[i] = y; if (i == 4) y = sin(y); if (i == 9 && turn) y = a[19] * y; else y = y * a[2 * i] + a[2 * i + 1]; }
        for (i = 9; i > 0; i--) {
            double in_ = i == 4 ? sin(pre[i]) : pre[i];
            if (i == 9 && turn) { want[18] = 0; want[19] = in_; d = a[19]; }
            else { want[2 * i] = d * in_; want[2 * i + 1] = d; d *= a[2 * i]; }
            if (i == 4) d *= cos(pre[i]);
        }
        want[0] = d * a[1]; want[1] = d * a[0];
        RUN("host"); w = o[0];
        RUN("many");
        CHECK(o[20] == w); CHECK(o[63] == 0);
        for (i = 0; i < 20; i++) CLOSE(o[i], want[i]);
    }
    RUN("loop");
    { double s = 0; for (i = 0; i < n; i++) { CLOSE(o[3 * i], a[i + 1] * a[i + 2]); CLOSE(o[3 * i + 1], a[i] * a[i + 2]); CLOSE(o[3 * i + 2], a[i + 1] * a[i]); s += a[i] * a[i + 1] * a[i + 2]; } CLOSE(o[3 * n], s); }
    RUN("along");
    CLOSE(o[0], 9 * a[1] + a[0] * a[3]); CLOSE(o[1], 2 * a[0] * a[2] * a[1] + a[0] * a[0] * a[3]); CLOSE(o[2], 7 * a[1]); CHECK(o[3] == 0); CHECK(o[4] == 0); CLOSE(o[5], 4 * a[1]);
    RUN("sums");
    { double s = 0; for (i = 0; i < 4; i++) { s += 2 * a[i]; CLOSE(o[i], s); } }
    clReleaseMemObject(in); clReleaseMemObject(out); clReleaseProgram(p);
}

/* where a slope is infinite, but what comes in or goes out does not change */
static void test_zeros(void) {
    static const char *const text = "kernel void zeros(global float *o) { float a = rhea_dual(o[0], 1.0f, 0), b = rhea_dual(o[1], 1.0f, 1), y;\n"
        "#define OUT(i, e) y = e; o[3 * i] = y; o[3 * i + 1] = rhea_part(y, 0); o[3 * i + 2] = rhea_part(y, 1);\n"
        "CASE }";
    static const struct { const char *code; float y, da, db; } c[] = {{"OUT(0, sqrt(a * a) + b)", 2, 0, 1}, {"OUT(0, a != 0 ? sin(a) / a : b)", 2, 0, 1}, {"OUT(0, a > 0 ? sqrt(a) * b : a + b)", 2, 1, 1}, {"OUT(0, a > 0 ? a * log(a) : a + b)", 2, 1, 1},
        {"OUT(0, pow(a * a, 0.25f) + b)", 2, 0, 1}, {"float q = 1 / a, l = log(a); OUT(0, a == 0 ? b : q + l)", 2, 0, 1}, {"float x = 0, z = b + 2, l; for (int i = 0; i < 3; i++) { l = sqrt(x) * sqrt(z); x = (x + l) / 4; z = (z + l) / 4; } OUT(0, x + z)", 0.0625f, 0, 0.015625f}};
    size_t i, one = 1;
    for (i = 0; i < sizeof c / sizeof *c; i++) {
        char opts[600];
        float o[3] = {0, 2, 0};
        cl_mem b = clCreateBuffer(C, CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, sizeof o, o, NULL);
        cl_program p;
        cl_kernel k;
        sprintf(opts, "\"-DCASE=%s\"", c[i].code);
        p = build(text, opts); k = clCreateKernel(p, "zeros", NULL);
        OK(clSetKernelArg(k, 0, sizeof b, &b)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
        checks++; if (o[0] != c[i].y || o[1] != c[i].da || o[2] != c[i].db) { failures++; printf("%s: %g, %g %g, not %g, %g %g\n", c[i].code, o[0], o[1], o[2], c[i].y, c[i].da, c[i].db); }
        clReleaseMemObject(b); clReleaseKernel(k); clReleaseProgram(p);
    }
    { /* options longer than any buffer: 20000 letters and a number */
        static char opts[40000];
        cl_program p; cl_kernel k; cl_mem b = clCreateBuffer(C, CL_MEM_READ_WRITE, 4, NULL, NULL);
        int got = 0;
        size_t n = (size_t)sprintf(opts, "\"-DCASE=0");
        while (n < 30000) n += (size_t)sprintf(opts + n, " + 1");
        sprintf(opts + n, "\" -DLAST=7");
        p = build("kernel void f(global int *o) { o[0] = CASE + LAST; }", opts); k = clCreateKernel(p, "f", NULL);
        OK(clSetKernelArg(k, 0, sizeof b, &b)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, 4, &got, 0, NULL, NULL));
        CHECK(got == (int)(n - 9) / 4 + 7);
        clReleaseMemObject(b); clReleaseKernel(k); clReleaseProgram(p);
    }
}

static void test_errors(void) { /* messages, not wrong numbers */
    static const struct { const char *body, *say; } bad[] = {{"o[0] = rhea_part(o[0], 64);", "constant from 0 to 63"}, {"int k = 1; o[0] = rhea_part(o[0], k);", "constant from 0 to 63"}, {"o[0] = rhea_dual(o[0], 1.0f);", "takes 3 arguments"},
        {"o[0] = rhea_part(1, 0);", "takes float or double"}, {"float x = rhea_dual(o[0], 1.0f, 0); o[0] = rhea_part(bitselect(x, 1.0f, x), 0);", "derivative of 'bitselect' is not known"}};
    size_t i;
    for (i = 0; i < sizeof bad / sizeof *bad; i++) {
        char src_[512], log[4096] = "";
        const char *s = src_;
        cl_int e;
        cl_program p;
        sprintf(src_, "kernel void f(global float *o) { %s }", bad[i].body);
        p = clCreateProgramWithSource(C, 1, &s, NULL, &e);
        MUST(e);
        CHECK(clBuildProgram(p, 1, &D, "", NULL, NULL) == CL_BUILD_PROGRAM_FAILURE);
        clGetProgramBuildInfo(p, D, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL);
        checks++; if (!strstr(log, bad[i].say)) { failures++; printf("the message for %s is %s\n", bad[i].body, log); }
        clReleaseProgram(p);
    }
    clReleaseProgram(build("#ifndef cl_rhea_derivatives\n#error none\n#endif\nkernel void f(global float *o) { float x = rhea_dual(o[0], 1.0f, 0); o[0] = bitselect(o[0], 1.0f, 2.0f) + x; }", "")); /* not of x */
    { /* code that comes with the options, and the name in two parts */
        cl_program p = build("#define PART_(a) rhea_##a\n#define PART(a) PART_(a)\nkernel void f(global float *o) { float x; CODE; o[0] = x * x; o[1] = PART(part)(x * x, 0); }", "-DCODE=x=rhea_dual(3.0f,2.0f,0)");
        cl_kernel k = clCreateKernel(p, "f", NULL);
        cl_mem b = clCreateBuffer(C, CL_MEM_READ_WRITE, 8, NULL, NULL);
        size_t one = 1;
        float r[2] = {0, 0};
        OK(clSetKernelArg(k, 0, sizeof b, &b)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, 8, r, 0, NULL, NULL));
        CHECK(r[0] == 9); CHECK(r[1] == 12);
        clReleaseMemObject(b); clReleaseKernel(k); clReleaseProgram(p);
    }
}

int main(void) {
    char ext[4096];
    cl_device_fp_config dbl = 0;
    start();
    OK(clGetDeviceInfo(D, CL_DEVICE_EXTENSIONS, sizeof ext, ext, NULL));
    CHECK(strstr(ext, "cl_rhea_derivatives"));
    clGetDeviceInfo(D, CL_DEVICE_DOUBLE_FP_CONFIG, sizeof dbl, &dbl, NULL);
    if (dbl) { test_cases(0); test_cases(1); }
    test_more();
    test_zeros();
    test_errors();
    return finish();
}
