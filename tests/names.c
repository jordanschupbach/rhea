/* Programs whose own names are those that our built-in functions use inside. These functions are only read when a program needs them,
   in the middle of its code, and have to mean the same there. */
#include "test.h"

static const char src[] =
    "#define T 7\n#define x0 nothing\n#define trunc(v) 1000\n#define copysign broken(\n#define fmin(a, b) 2000\n#define S 3\n#define __constant wrong\n#define return_ 1\n"
    "typedef struct { int a; } sign;\n"
    "inline float floor_(float t) { return t; }\n"
    "kernel void a(global float *r, float x) {\n"
    "  int fabs = 5, as_int = 6, popcount = 7, fma = 8, clamp = 9; uint uchar2_ = 1;\n"
    "  { { r[0] = round(x); } r[1] = fract(x, (private float *)&x); }\n"        /* first used inside of two blocks */
    "  for (int clz = 0; clz < 2; clz++) { struct q { int e; } s = {clz}; switch (s.e) { case 1: r[2] = smoothstep(0.0f, 10.0f, 2.5f); break; default: r[2] = -1; } }\n"
    "  r[3] = fabs + as_int + popcount + fma + clamp + T + S;\n"
    "}\n"
    "#undef trunc\n#undef fmin\n#undef copysign\n"
    "float mix_(float a, float b) { float isinf = 1, n = 2, q = 3; return fmod(a, b) + isinf + n + q; }\n" /* in a function that is not a kernel */
    "kernel void b(global float *r, float x) {\n"
    "  typedef int ulong; ulong k = 3; float rint = 4;\n"                          /* even types */
    "  r[0] = round(x); r[1] = mix_(17.5f, 5.0f); r[2] = smoothstep(0.0f, 10.0f, 2.5f); r[3] = (float)sizeof(ulong) + rint + k; r[4] = tgamma(5.0f); r[5] = nextafter(1.0f, 2.0f);\n"
    "  { int again = hadd(3, 6); r[6] = again + rotate(1, 4) + add_sat(0x7fffffff, 1) / 0x40000000; }\n"
    "}\n"
    "kernel void c(global float *r, float x) { r[0] = fmod(x, 2.0f); r[1] = round(x); goto popcount; popcount: r[2] = max(x, hypot(3.0f, 4.0f)); }\n";

static void run(cl_program p, const char *name, float x, const float *want, int n) {
    float got[8] = {0};
    size_t one = 1;
    cl_kernel k = kernel(p, name);
    cl_mem b = buffer(sizeof got, got);
    int i;
    OK(clSetKernelArg(k, 0, sizeof b, &b));
    OK(clSetKernelArg(k, 1, sizeof x, &x));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, NULL, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, sizeof got, got, 0, NULL, NULL));
    for (i = 0; i < n; i++) { checks++; if (fabsf(got[i] - want[i]) > 1e-5f * fabsf(want[i])) { failures++; printf("%s: r[%d] is %g, not %g\n", name, i, got[i], want[i]); } }
    clReleaseMemObject(b); clReleaseKernel(k);
}

int main(void) {
    static const char *const order[2] = {"abc", "cba"};
    cl_program p;
    int i, j;
    start();
    p = build(src, "-cl-std=CL1.2");
    for (i = 0; i < 2; i++) for (j = 0; j < 3; j++) switch (order[i][j]) {
    case 'a': { static const float w[] = {3, 0.75f, 0.15625f, 45}; run(p, "a", 2.75f, w, 4); break; }
    case 'b': { static const float w[] = {-3, 8.5f, 0.15625f, 11, 24, 1.00000012f, 21}; run(p, "b", -2.5f, w, 7); break; }
    default: { static const float w[] = {1.5f, 8, 7.5f}; run(p, "c", 7.5f, w, 3); }
    }
    clReleaseProgram(p);
    return finish();
}
