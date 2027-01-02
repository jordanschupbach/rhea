/* cl_ext_float_atomics: sums, least and largest of float and double, in global and local memory. */
#include "test.h"
#include <CL/cl_ext.h>

static const char src[] =
"#pragma OPENCL EXTENSION cl_ext_float_atomics : enable\n"
"#if !defined(cl_ext_float_atomics) || !defined(__opencl_c_ext_fp32_global_atomic_add) || !defined(__opencl_c_ext_fp32_local_atomic_min_max)\n#error not there\n#endif\n"
"#define ALL(F, A) kernel void sums_##F(global A *a, global F *o) { size_t i = get_global_id(0); F x = (F)(i % 100) * (F)0.25;\\\n"
"  atomic_fetch_add_explicit(&a[0], x, memory_order_relaxed); atomic_fetch_sub(&a[1], x); atomic_fetch_min(&a[2], -x); atomic_fetch_max_explicit(&a[3], x, memory_order_relaxed, memory_scope_device);\\\n"
"  atomic_fetch_max(&a[3], i % 9 ? x : (F)NAN); atomic_fetch_min(&a[13], x);  atomic_fetch_add_explicit(&a[4 + i % 7], (F)1, memory_order_relaxed);\\\n"
"  o[i] = atomic_fetch_add(&a[11], (F)1);\\\n"                                                           /* what was there before */
"  if (i % 3 == 0) atomic_fetch_max_explicit(&a[12], x, memory_order_relaxed); }\\\n"                 /* not all work-items */
"kernel void group_##F(global F *o, local A *l) { size_t i = get_local_id(0), g = get_group_id(0);\\\n"
"  if (i < 4) atomic_init(&l[i], i == 2 ? (F)1e6 : i == 3 ? (F)-1e6 : (F)0); barrier(CLK_LOCAL_MEM_FENCE);\\\n"
"  atomic_fetch_add_explicit(&l[0], (F)i, memory_order_relaxed, memory_scope_work_group); atomic_fetch_sub_explicit(&l[1], (F)1, memory_order_relaxed); atomic_fetch_min(&l[2], (F)(i * g)); atomic_fetch_max(&l[3], (F)(i * g));\\\n"
"  barrier(CLK_LOCAL_MEM_FENCE); if (i < 4) o[g * 4 + i] = atomic_load(&l[i]); }\n"
"#define HOT(F, A) kernel void hot_##F(global A *a) { size_t i = get_global_id(0); atomic_fetch_add_explicit(&a[i % 3], (F)1, memory_order_relaxed); atomic_fetch_max_explicit(&a[3], (F)i, memory_order_relaxed); }\n"
"HOT(float, atomic_float)\n"
"ALL(float, atomic_float)\n"
"#ifdef cl_khr_fp64\nHOT(double, atomic_double)\nALL(double, atomic_double)\n#endif\n";
enum { N = 6400 };

int main(void) {
    cl_program p;
    cl_ulong caps = 0;
    char ext[4000];
    int dbl, i, bad;
    start();
    OK(clGetDeviceInfo(D, CL_DEVICE_EXTENSIONS, sizeof ext, ext, NULL)); CHECK(strstr(ext, "cl_ext_float_atomics") != NULL);
    OK(clGetDeviceInfo(D, CL_DEVICE_SINGLE_FP_ATOMIC_CAPABILITIES_EXT, sizeof caps, &caps, NULL)); CHECK(caps == 0x70007);
    p = build(src, "-cl-std=CL3.0");
    for (dbl = 0; dbl < 2; dbl++) {
        size_t s = dbl ? 8 : 4, n = N, l = 64;
        double a[14], sum = 0;
        float af[14];
        static double od[N]; static float of[N]; static char seen[N];
        cl_mem ma, mo;
        cl_kernel k;
        if (dbl && !strstr(ext, "cl_khr_fp64")) break;
        for (i = 0; i < 14; i++) af[i] = 0;
        for (i = 0; i < 14; i++) a[i] = 0;
        for (i = 0; i < N; i++) sum += (i % 100) * 0.25;
        a[13] = af[13] = NAN; ma = buffer(14 * s, dbl ? (void *)a : af); mo = buffer(N * s, NULL);
        k = kernel(p, dbl ? "sums_double" : "sums_float"); OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mo, &mo));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, ma, CL_TRUE, 0, 14 * s, dbl ? (void *)a : af, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, N * s, dbl ? (void *)od : of, 0, NULL, NULL));
        if (!dbl) { for (i = 0; i < 14; i++) a[i] = af[i]; for (i = 0; i < N; i++) od[i] = of[i]; }
        CHECK(a[0] == sum); CHECK(a[1] == -sum); CHECK(a[2] == -24.75); CHECK(a[3] == 24.75); CHECK(a[11] == N); CHECK(a[12] == 24.75); CHECK(a[13] == 0);
        for (i = 0; i < 7; i++) CHECK(a[4 + i] == (N + 6 - i) / 7);
        memset(seen, 0, sizeof seen);
        for (bad = i = 0; i < N; i++) if (od[i] >= 0 && od[i] < N) bad += seen[(int)od[i]]++; else bad++;
        CHECK(!bad);
        OK(clReleaseKernel(k));
        k = kernel(p, dbl ? "group_double" : "group_float"); OK(clSetKernelArg(k, 0, sizeof mo, &mo)); OK(clSetKernelArg(k, 1, 4 * s, NULL));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, N / 16 * s, dbl ? (void *)od : of, 0, NULL, NULL));
        if (!dbl) for (i = 0; i < N / 16; i++) od[i] = of[i];
        for (bad = i = 0; i < N / 64; i++) bad += od[4 * i] != 2016 || od[4 * i + 1] != -64 || od[4 * i + 2] != 0 || od[4 * i + 3] != 63 * i;
        CHECK(!bad);
        OK(clReleaseKernel(k));
        /* a million for three places: takes seconds, and then the driver stops it, if the work-items only get in each other's way */
        k = kernel(p, dbl ? "hot_double" : "hot_float"); OK(clSetKernelArg(k, 0, sizeof mo, &mo)); n = 1 << 20;
        for (i = 0; i < 4; i++) { od[i] = 0; of[i] = 0; }
        OK(clEnqueueWriteBuffer(Q, mo, CL_TRUE, 0, 4 * s, dbl ? (void *)od : of, 0, NULL, NULL));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, 4 * s, dbl ? (void *)od : of, 0, NULL, NULL));
        if (!dbl) for (i = 0; i < 4; i++) od[i] = of[i];
        CHECK(od[0] == 349526 && od[1] == 349525 && od[2] == 349525 && od[3] == (1 << 20) - 1);
        OK(clReleaseKernel(k)); OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo));
    }
    OK(clReleaseProgram(p));
    return finish();
}
