/* Sub-groups as the device has them: on a GPU several in a work-group, on the CPU one. What the
   kernels say about who is in which sub-group is what their results are checked with. */
#include "test.h"

static const char src[] =
"kernel void who(global uint *o) { uint i = get_global_linear_id(); global uint *p = o + i * 5;"
"  p[0] = get_sub_group_id(); p[1] = get_sub_group_local_id(); p[2] = get_sub_group_size(); p[3] = get_num_sub_groups(); p[4] = get_max_sub_group_size(); }\n"
"#define X(T) kernel void f_##T(global const T *a, global T *o) { size_t i = get_global_linear_id(); T x = a[i]; global T *p = o + i * 13;"
"  p[0] = sub_group_reduce_add(x); p[1] = sub_group_reduce_min(x); p[2] = sub_group_reduce_max(x);"
"  p[3] = sub_group_scan_inclusive_add(x); p[4] = sub_group_scan_inclusive_min(x); p[5] = sub_group_scan_inclusive_max(x);"
"  p[6] = sub_group_scan_exclusive_add(x); p[7] = sub_group_scan_exclusive_min(x); p[8] = sub_group_scan_exclusive_max(x);"
"  p[9] = sub_group_broadcast(x, get_sub_group_size() - 1); p[10] = work_group_reduce_add(x); p[11] = work_group_reduce_min(x); p[12] = work_group_reduce_max(x); }\n"
"X(int) X(uint) X(long) X(ulong) X(float) X(double)\n"
"kernel void truth(global const int *a, global int *o) { size_t i = get_global_linear_id(); o[i] = sub_group_all(a[i] > 5) + 2 * sub_group_any(a[i] > 95); }\n"
/* only some sub-groups come here, and each as often as it likes */
"kernel void alone(global const int *a, global int *o, local int *t) { size_t i = get_global_linear_id(), l = get_local_linear_id(); int x = a[i], n = 0, k; uint s = get_sub_group_id();\n"
"  if (s % 2 == 0) { for (k = 0; k <= (int)s; k++) { n += sub_group_reduce_add(x + k); sub_group_barrier(CLK_LOCAL_MEM_FENCE); } }\n"
"  else { t[l] = x; sub_group_barrier(CLK_LOCAL_MEM_FENCE); n = t[l - get_sub_group_local_id()]; }\n"
"  barrier(CLK_LOCAL_MEM_FENCE); o[i] = n + sub_group_reduce_max(x); }\n";
static cl_program p;
enum { MOST = 1024 };
static unsigned who[MOST][5];

static void get(cl_mem m, size_t n, void *to) { OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, n, to, 0, NULL, NULL)); }
static int same(int i, int j, int n) { return i / n == j / n && who[i][0] == who[j][0]; }

static void members(size_t n, size_t l) {
    cl_kernel k = kernel(p, "who");
    cl_mem m = buffer(sizeof who, NULL);
    size_t v, i, j, bad = 0;
    OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL));
    get(m, n * sizeof *who, who);
    for (i = 0; i < n; i++) {
        size_t c = 0;
        for (j = 0; j < n; j++) if (same((int)i, (int)j, (int)l)) { c++; bad += j != i && who[j][1] == who[i][1]; }
        bad += c != who[i][2] || who[i][1] >= c || who[i][0] >= who[i][3] || who[i][3] != who[0][3] || who[i][2] > who[i][4];
        bad += who[i][0] != i % l / who[i][4] || who[i][1] != i % l % who[i][4]; /* not promised by OpenCL, but by us */
    }
    CHECK(!bad);
    OK(clGetKernelSubGroupInfo(k, D, CL_KERNEL_MAX_SUB_GROUP_SIZE_FOR_NDRANGE, sizeof l, &l, sizeof v, &v, NULL)); IS(v, who[0][4]);
    OK(clGetKernelSubGroupInfo(k, D, CL_KERNEL_SUB_GROUP_COUNT_FOR_NDRANGE, sizeof l, &l, sizeof v, &v, NULL)); IS(v, who[0][3]);
    OK(clReleaseMemObject(m)); OK(clReleaseKernel(k));
}

#define TYPE(T, name, LOW, HIGH) static void t_##name(size_t n, size_t l) { \
    static T a[MOST], o[MOST][13]; \
    int i, j, c, q, bad = 0; \
    cl_mem ma, mo = buffer(sizeof o, NULL); \
    cl_kernel k = kernel(p, "f_" #name); \
    for (i = 0; i < (int)n; i++) a[i] = (T)((i * 37 + 11) % 101); \
    ma = buffer(sizeof a, a); \
    OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mo, &mo)); \
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL)); \
    get(mo, n * sizeof *o, o); \
    for (i = 0; i < (int)n; i++) { \
        T w[13] = {0, HIGH, LOW, 0, HIGH, LOW, 0, HIGH, LOW, 0, 0, HIGH, LOW}; \
        for (j = 0; j < (int)n; j++) for (c = 0; c < 4; c++) { \
            static const int to[] = {0, 3, 6, 10}; \
            if (c == 3 ? i / (int)l != j / (int)l : !same(i, j, (int)l)) continue; \
            if ((c == 1 && who[j][1] > who[i][1]) || (c == 2 && who[j][1] >= who[i][1])) continue; \
            w[to[c]] += a[j]; if (a[j] < w[to[c] + 1]) w[to[c] + 1] = a[j]; if (a[j] > w[to[c] + 2]) w[to[c] + 2] = a[j]; \
            if (!c && who[j][1] == who[i][2] - 1) w[9] = a[j]; \
        } \
        for (q = 0; q < 13; q++) if (o[i][q] != w[q] && !bad++) printf("  " #name ", groups of %d: item %d, result %d is %g, not %g\n", (int)l, i, q, (double)o[i][q], (double)w[q]); \
    } \
    CHECK(!bad); \
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k)); }
TYPE(cl_int, int, INT32_MIN, INT32_MAX)
TYPE(cl_uint, uint, 0, UINT32_MAX)
TYPE(cl_long, long, INT64_MIN, INT64_MAX)
TYPE(cl_ulong, ulong, 0, UINT64_MAX)
TYPE(cl_float, float, -INFINITY, INFINITY)
TYPE(cl_double, double, -INFINITY, INFINITY)

static void others(size_t n, size_t l) {
    static int a[MOST], o[MOST];
    cl_mem ma, mo = buffer(sizeof o, NULL);
    cl_kernel k = kernel(p, "truth");
    int i, j, q, bad = 0;
    for (i = 0; i < (int)n; i++) a[i] = (i * 37 + 11) % 101;
    ma = buffer(sizeof a, a);
    OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mo, &mo)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL));
    get(mo, n * sizeof *o, o);
    for (i = 0; i < (int)n; i++) { int all = 1, any = 0; for (j = 0; j < (int)n; j++) if (same(i, j, (int)l)) { all &= a[j] > 5; any |= a[j] > 95; } bad += o[i] != all + 2 * any; }
    CHECK(!bad);
    OK(clReleaseKernel(k));
    k = kernel(p, "alone");
    OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mo, &mo)); OK(clSetKernelArg(k, 2, l * 4, NULL)); OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL));
    get(mo, n * sizeof *o, o);
    for (bad = i = 0; i < (int)n; i++) {
        int sum = 0, most = 0, first = 0, want = 0, s = (int)who[i][0], c = (int)who[i][2];
        for (j = 0; j < (int)n; j++) if (same(i, j, (int)l)) { sum += a[j]; if (a[j] > most) most = a[j]; if (!who[j][1]) first = a[j]; }
        if (s % 2) want = first; else for (q = 0; q <= s; q++) want += sum + q * c;
        bad += o[i] != want + most;
    }
    CHECK(!bad);
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k));
}

int main(void) {
    static const size_t sizes[][2] = {{256, 128}, {256, 256}, {64, 16}, {200, 100}, {99, 33}, {7, 7}, {64, 1}}; /* also some that are no multiple of a sub-group */
    size_t i;
    cl_uint most = 0;
    start();
    p = build(src, "-cl-std=CL3.0");
    OK(clGetDeviceInfo(D, CL_DEVICE_MAX_NUM_SUB_GROUPS, sizeof most, &most, NULL)); CHECK(most >= 1);
    for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        size_t n = sizes[i][0], l = sizes[i][1], can;
        cl_kernel k = kernel(p, "who");
        OK(clGetKernelWorkGroupInfo(k, D, CL_KERNEL_WORK_GROUP_SIZE, sizeof can, &can, NULL)); OK(clReleaseKernel(k));
        if (l > can) continue;
        members(n, l);
        t_int(n, l); t_uint(n, l); t_long(n, l); t_ulong(n, l); t_float(n, l); t_double(n, l);
        others(n, l);
    }
    OK(clReleaseProgram(p));
    return finish();
}
