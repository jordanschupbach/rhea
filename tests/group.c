/* What OpenCL C 3.0 may have in addition: functions of whole work-groups, sub-groups, and variables that belong to the program. */
#include "test.h"

static const char src[] =
"#if !defined(__opencl_c_work_group_collective_functions) || !defined(__opencl_c_subgroups) || !defined(__opencl_c_program_scope_global_variables)\n#error missing\n#endif\n"
"#define X(T) kernel void f_##T(global const T *a, global T *o) { size_t i = get_global_linear_id(); T x = a[i]; global T *p = o + i * 12;"
"  p[0] = work_group_reduce_add(x); p[1] = work_group_reduce_min(x); p[2] = work_group_reduce_max(x);"
"  p[3] = work_group_scan_inclusive_add(x); p[4] = work_group_scan_inclusive_min(x); p[5] = work_group_scan_inclusive_max(x);"
"  p[6] = work_group_scan_exclusive_add(x); p[7] = work_group_scan_exclusive_min(x); p[8] = work_group_scan_exclusive_max(x);"
"  p[9] = work_group_broadcast(x, 2, 1); p[10] = sub_group_reduce_add(x); p[11] = sub_group_broadcast(x, 3); }\n"
"X(int) X(uint) X(long) X(ulong) X(float) X(double)\n"
"kernel void truth(global const int *a, global int *o) { size_t i = get_global_id(0); int x = a[i]; o[i] = work_group_all(x > 0) + 2 * work_group_any(x > 90) + 4 * (work_group_all(x) != 0) + 8 * sub_group_any(0); }\n"
"kernel void ids(global uint *o) { size_t i = get_global_id(0); o[i] = get_sub_group_size() * 1000 + get_sub_group_local_id() + 100000 * get_num_sub_groups() + get_sub_group_id(); sub_group_barrier(CLK_LOCAL_MEM_FENCE); }\n"
"typedef struct { int a; float f[3]; } S;\n"
"global int counter = 5; int plain; global S table[4] = {{1, {2, 3, 4}}, {5, {6}}}; global int *global where = &counter; constant int fixed = 100; global float4 vec = (float4)(1, 2, 3, 4); const int seven = 7;\n"
"void bump(int n) { atomic_add(&counter, n); }\n"
"kernel void write(int x) { static int calls = 3; bump(x); calls++; plain = calls; table[2].f[1] = x + vec.w; vec.w += 1; *where += 1000; }\n"
"kernel void read(global float *o) { o[0] = counter; o[1] = plain; o[2] = table[2].f[1]; o[3] = table[0].f[2]; o[4] = table[1].a; o[5] = vec.w; o[6] = fixed + seven; o[7] = where == &counter; o[8] = table[3].a; }\n";
enum { GX = 6, GY = 3, N = GX * GY * 4 };
static cl_program p;

static void get(cl_mem m, size_t n, void *to) { OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, n, to, 0, NULL, NULL)); }

#define TYPE(T, name, LOW, HIGH) static void t_##name(void) { \
    T a[N], o[N][12]; \
    size_t g[2] = {GX * 2, GY * 2}, l[2] = {GX, GY}, n = GX * GY; \
    int x, y, i, j, bad = 0; \
    cl_mem ma, mo = buffer(sizeof o, NULL); \
    cl_kernel k = kernel(p, "f_" #name); \
    for (i = 0; i < N; i++) a[i] = (T)((i * 37 + 11) % 101); \
    ma = buffer(sizeof a, a); \
    OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mo, &mo)); \
    OK(clEnqueueNDRangeKernel(Q, k, 2, NULL, g, l, 0, NULL, NULL)); \
    get(mo, sizeof o, o); \
    for (y = 0; y < 2; y++) for (x = 0; x < 2; x++) { \
        T v[GX * GY], sum = 0, lo = HIGH, hi = LOW, all = 0, low = HIGH, high = LOW; \
        size_t at[GX * GY]; \
        for (i = 0; i < (int)n; i++) { at[i] = (size_t)((y * GY + i / GX) * GX * 2 + x * GX + i % GX); v[i] = a[at[i]]; all += v[i]; if (v[i] < low) low = v[i]; if (v[i] > high) high = v[i]; } \
        for (i = 0; i < (int)n; i++) { \
            T w[12]; \
            w[0] = w[10] = all; w[1] = low; w[2] = high; w[6] = sum; w[7] = lo; w[8] = hi; w[9] = v[GX + 2]; w[11] = v[3]; \
            sum += v[i]; if (v[i] < lo) lo = v[i]; if (v[i] > hi) hi = v[i]; \
            w[3] = sum; w[4] = lo; w[5] = hi; \
            for (j = 0; j < 12; j++) if (o[at[i]][j] != w[j] && !bad++) printf("  " #name ": item %d of group %d,%d, result %d is %g, not %g\n", i, x, y, j, (double)o[at[i]][j], (double)w[j]); \
        } \
    } \
    CHECK(!bad); \
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k)); }
TYPE(cl_int, int, INT32_MIN, INT32_MAX)
TYPE(cl_uint, uint, 0, UINT32_MAX)
TYPE(cl_long, long, INT64_MIN, INT64_MAX)
TYPE(cl_ulong, ulong, 0, UINT64_MAX)
TYPE(cl_float, float, -INFINITY, INFINITY)
TYPE(cl_double, double, -INFINITY, INFINITY)

static void t_truth(void) {
    int a[48], o[48], i, bad = 0;
    unsigned id[48];
    size_t n = 48, l = 16, v = 0, w[3] = {0, 0, 0};
    cl_mem ma, mo = buffer(sizeof o, NULL);
    cl_kernel k = kernel(p, "truth");
    for (i = 0; i < 48; i++) a[i] = i < 16 ? i : i < 32 ? 1 : i * 2; /* one 0; all 1; all, and some over 90 */
    ma = buffer(sizeof a, a);
    OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mo, &mo));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL));
    get(mo, sizeof o, o);
    for (i = 0; i < 48; i++) bad += o[i] != (i < 16 ? 0 : i < 32 ? 5 : 7);
    CHECK(!bad);
    OK(clReleaseKernel(k));
    k = kernel(p, "ids");
    OK(clSetKernelArg(k, 0, sizeof mo, &mo)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL));
    get(mo, sizeof id, id);
    for (bad = i = 0; i < 48; i++) bad += id[i] != (unsigned)(116000 + i % 16);
    CHECK(!bad);
    OK(clGetKernelSubGroupInfo(k, D, CL_KERNEL_MAX_SUB_GROUP_SIZE_FOR_NDRANGE, sizeof l, &l, sizeof v, &v, NULL)); IS(v, 16);
    OK(clGetKernelWorkGroupInfo(k, D, CL_KERNEL_WORK_GROUP_SIZE, sizeof v, &v, NULL)); CHECK(v >= 128);
    OK(clGetKernelSubGroupInfo(k, D, CL_KERNEL_SUB_GROUP_COUNT_FOR_NDRANGE, sizeof l, &l, sizeof v, &v, NULL)); IS(v, 1);
    OK(clGetKernelSubGroupInfo(k, D, CL_KERNEL_LOCAL_SIZE_FOR_SUB_GROUP_COUNT, sizeof v, &v, sizeof w, w, NULL)); CHECK(w[0] > 1 && w[1] == 1 && w[2] == 1);
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k));
}

static void t_vars(void) {
    static const float want[9] = {5 + 7 + 1000 + 8 + 1000, 5, 13, 4, 5, 6, 107, 1, 0};
    float o[9];
    size_t one = 1, n = 0;
    int x = 7, i;
    cl_mem m = buffer(sizeof o, NULL);
    cl_kernel w = kernel(p, "write"), r = kernel(p, "read");
    OK(clGetProgramBuildInfo(p, D, CL_PROGRAM_BUILD_GLOBAL_VARIABLE_TOTAL_SIZE, sizeof n, &n, NULL)); CHECK(n >= 96);
    OK(clSetKernelArg(w, 0, sizeof x, &x)); OK(clEnqueueNDRangeKernel(Q, w, 1, NULL, &one, NULL, 0, NULL, NULL));
    x = 8;
    OK(clSetKernelArg(w, 0, sizeof x, &x)); OK(clEnqueueNDRangeKernel(Q, w, 1, NULL, &one, NULL, 0, NULL, NULL));
    OK(clSetKernelArg(r, 0, sizeof m, &m)); OK(clEnqueueNDRangeKernel(Q, r, 1, NULL, &one, NULL, 0, NULL, NULL));
    get(m, sizeof o, o);
    for (i = 0; i < 9; i++) if (o[i] != want[i]) { printf("  value %d is %g, not %g\n", i, o[i], want[i]); CHECK(0); }
    OK(clReleaseMemObject(m)); OK(clReleaseKernel(w)); OK(clReleaseKernel(r));
}

static void sizes(void) { /* local memory of any size up to all that there is, to its last byte */
    cl_program p = build("kernel void fill_(global uint *bad, local uint *a, uint n, uint seed) {\n"
                         "    uint l = (uint)get_local_id(0), i, wrong = 0;\n"
                         "    for (i = l; i < n; i += 16) a[i] = i * seed + (uint)get_group_id(0);\n"
                         "    barrier(CLK_LOCAL_MEM_FENCE);\n"
                         "    for (i = l; i < n; i += 16) wrong += a[n - 1 - i] != (n - 1 - i) * seed + (uint)get_group_id(0);\n"
                         "    if (wrong) atomic_add(bad, wrong);\n"
                         "}", "");
    cl_kernel k = kernel(p, "fill_");
    cl_uint bad = 0, n, seed = 77;
    cl_mem m = buffer(4, &bad);
    cl_ulong most;
    size_t g = 64, l = 16;
    OK(clGetDeviceInfo(D, CL_DEVICE_LOCAL_MEM_SIZE, sizeof most, &most, NULL));
    OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clSetKernelArg(k, 3, 4, &seed));
    for (n = 1; n * 4 <= most; n = n == most / 4 ? n + 1 : n + n / 3 + 1 > most / 4 ? (cl_uint)(most / 4) : n + n / 3 + 1) {
        OK(clSetKernelArg(k, 1, n * 4, NULL)); OK(clSetKernelArg(k, 2, 4, &n));
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &g, &l, 0, NULL, NULL));
    }
    OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, 4, &bad, 0, NULL, NULL)); CHECK(!bad);
    OK(clSetKernelArg(k, 1, most + 4, NULL)); CHECK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &g, &l, 0, NULL, NULL) == CL_OUT_OF_RESOURCES);
    clReleaseMemObject(m); clReleaseKernel(k); clReleaseProgram(p);
}

int main(void) {
    start();
    sizes();
    p = build(src, "-cl-std=CL3.0");
    t_int(); t_uint(); t_long(); t_ulong(); t_float(); t_double(); t_truth(); t_vars();
    OK(clReleaseProgram(p));
    return finish();
}
