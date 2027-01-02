/* Launches in parts, as those that take too long for the driver: RHEA_PART_MS makes the parts short. Every work-item has to run
   once, with the right numbers, whichever dimension is divided. */
#include "test.h"

static const char *src =
    "kernel void f(global uint *n, global uint *bad, uint a, uint b, uint c, uint work) {\n"
    "  size_t x = get_global_id(0) - get_global_offset(0), y = get_global_id(1) - get_global_offset(1), z = get_global_id(2) - get_global_offset(2);\n"
    "  uint i, h = 1;\n"
    "  for (i = 0; i < work; i++) h = h * 1664525u + (uint)x;\n"
    "  atomic_inc(&n[x + a * (y + b * z)]);\n"
    "  if (get_global_size(0) != a || get_global_size(1) != b || get_global_size(2) != c || get_group_id(0) * get_local_size(0) + get_local_id(0) != x ||\n"
    "      get_group_id(1) * get_local_size(1) + get_local_id(1) != y || get_group_id(2) * get_local_size(2) + get_local_id(2) != z ||\n"
    "      get_num_groups(0) * get_local_size(0) != a || get_num_groups(2) * get_local_size(2) != c || (work && !h)) atomic_inc(bad);\n"
    "}\n";

int main(void) {
    static const struct { size_t g[3], l[3], o[3]; uint32_t work; } c[] = {
        {{1 << 16, 1, 1}, {16, 1, 1}, {0, 0, 0}, 20000}, {{1 << 16, 1, 1}, {64, 1, 1}, {5, 0, 0}, 20000}, {{1 << 20, 1, 1}, {64, 1, 1}, {0, 0, 0}, 0},
        {{64, 1024, 1}, {16, 2, 1}, {1, 2, 0}, 20000}, {{8, 16, 500}, {8, 4, 2}, {1, 2, 3}, 20000}, {{1, 1, 40}, {1, 1, 1}, {0, 0, 0}, 20000}, {{16, 1, 1}, {16, 1, 1}, {0, 0, 0}, 1000}};
    cl_program p;
    cl_kernel k;
    size_t i, j;
    int t;
    setenv("RHEA_PART_MS", "2", 0);
    start();
    p = build(src, "");
    for (t = 0; t < 2; t++) for (i = 0; i < sizeof c / sizeof *c; i++) { /* the second time the costs are known */
        size_t n = c[i].g[0] * c[i].g[1] * c[i].g[2], wrong = 0;
        uint32_t *x = calloc(n, 4), zero = 0, bad = 1, v[3];
        cl_mem a = buffer(n * 4, x), b = buffer(4, &zero);
        k = kernel(p, "f");
        MUST(clSetKernelArg(k, 0, sizeof a, &a)); MUST(clSetKernelArg(k, 1, sizeof b, &b));
        for (j = 0; j < 3; j++) { v[j] = (uint32_t)c[i].g[j]; MUST(clSetKernelArg(k, (cl_uint)(2 + j), 4, &v[j])); }
        MUST(clSetKernelArg(k, 5, 4, &c[i].work));
        MUST(clEnqueueNDRangeKernel(Q, k, 3, c[i].o, c[i].g, c[i].l, 0, NULL, NULL));
        MUST(clFinish(Q));
        MUST(clEnqueueReadBuffer(Q, a, CL_TRUE, 0, n * 4, x, 0, NULL, NULL));
        MUST(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, 4, &bad, 0, NULL, NULL));
        for (j = 0; j < n; j++) wrong += x[j] != 1;
        CHECK(!wrong); CHECK(!bad);
        if (wrong || bad) printf("case %zu, time %d: %zu did not run once, %u had wrong numbers\n", i, t, wrong, bad);
        MUST(clReleaseMemObject(a)); MUST(clReleaseMemObject(b)); MUST(clReleaseKernel(k));
        free(x);
    }
    MUST(clReleaseProgram(p));
    return finish();
}
