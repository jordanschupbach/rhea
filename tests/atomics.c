/* The atomic functions of OpenCL C 2.0 and later. */
#include "test.h"

static const char src[] =
"kernel void count(global atomic_int *a, global atomic_uint *b, global atomic_long *c) { int i = (int)get_global_id(0);\n"
"  atomic_fetch_add(&a[0], i); atomic_fetch_sub_explicit(&a[1], i, memory_order_relaxed); atomic_fetch_max(&a[2], i); atomic_fetch_min_explicit(&a[3], -i, memory_order_relaxed, memory_scope_device);\n"
"  atomic_fetch_or(&b[0], 1u << (i & 31)); atomic_fetch_and(&b[1], ~(1u << (i & 15))); atomic_fetch_xor(&b[2], (uint)i); atomic_fetch_add(&c[0], (long)i << 20); }\n"
"kernel void loop(global atomic_int *a, global atomic_float *f) { int old = atomic_load(&a[0]); float g = atomic_load_explicit(f, memory_order_relaxed);\n"
"  while (!atomic_compare_exchange_weak(&a[0], &old, old + 3)) {}\n"
"  while (!atomic_compare_exchange_strong_explicit(f, &g, g + 0.5f, memory_order_acq_rel, memory_order_acquire, memory_scope_device)) {} }\n"
"kernel void swap(global atomic_int *a, global int *seen) { seen[get_global_id(0)] = atomic_exchange(&a[0], (int)get_global_id(0) + 1); }\n"
"kernel void group(global int *o, local atomic_int *l, local int *data) { size_t i = get_local_id(0);\n"
"  if (!i) atomic_init(l, 5); barrier(CLK_LOCAL_MEM_FENCE); atomic_fetch_add_explicit(l, 1, memory_order_relaxed, memory_scope_work_group); data[i] = (int)i; atomic_work_item_fence(CLK_LOCAL_MEM_FENCE, memory_order_acq_rel, memory_scope_work_group);\n"
"  barrier(CLK_LOCAL_MEM_FENCE); o[get_global_id(0)] = atomic_load(l) + data[(i + 1) % get_local_size(0)]; }\n"
"kernel void flag(global atomic_flag *f, global atomic_int *won) { if (!atomic_flag_test_and_set(f)) atomic_fetch_add(won, 1); }\n"
"kernel void clear(global atomic_flag *f, global atomic_int *a) { atomic_flag_clear(f); atomic_store(a, 42); atomic_store_explicit(a + 1, 43, memory_order_release); }\n";
enum { N = 4096 };

static void run(cl_kernel k, size_t n, size_t l) { OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, l ? &l : NULL, 0, NULL, NULL)); }
static void get(cl_mem m, size_t n, void *p) { OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, n, p, 0, NULL, NULL)); }

int main(void) {
    static int seen[N], o[N];
    int a[4] = {0, 0, -1, 1}, i, bad;
    unsigned b[3] = {0, ~0u, 0}, x = 0;
    cl_long c = 0;
    float f = 0;
    char *once;
    cl_mem ma, mb, mc, ms;
    cl_program p;
    cl_kernel k;
    start();
    p = build(src, "-cl-std=CL3.0");

    ma = buffer(sizeof a, a); mb = buffer(sizeof b, b); mc = buffer(sizeof c, &c);
    k = kernel(p, "count"); OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mb, &mb)); OK(clSetKernelArg(k, 2, sizeof mc, &mc));
    run(k, N, 0); get(ma, sizeof a, a); get(mb, sizeof b, b); get(mc, sizeof c, &c);
    for (i = 0; i < N; i++) x ^= (unsigned)i;
    IS(a[0], N / 2 * (N - 1)); IS(a[1], -(N / 2 * (N - 1))); IS(a[2], N - 1); IS(a[3], -(N - 1));
    CHECK(b[0] == ~0u && b[1] == 0xffff0000u && b[2] == x && c == (cl_long)(N / 2 * (N - 1)) << 20);
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mc)); OK(clReleaseKernel(k));

    a[0] = 0; ma = buffer(sizeof a, a); mc = buffer(sizeof f, &f);
    k = kernel(p, "loop"); OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mc, &mc));
    run(k, N, 0); get(ma, sizeof a, a); get(mc, sizeof f, &f);
    IS(a[0], 3 * N); CHECK(f == N / 2);
    OK(clReleaseMemObject(ma)); OK(clReleaseKernel(k));

    a[0] = 0; ma = buffer(sizeof a, a); ms = buffer(sizeof seen, NULL);
    k = kernel(p, "swap"); OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof ms, &ms));
    run(k, N, 0); get(ma, sizeof a, a); get(ms, sizeof seen, seen);
    once = calloc(N + 1, 1); /* each value was there once: in one of the places or still in a[0] */
    for (bad = i = 0; i < N; i++) { if (seen[i] < 0 || seen[i] > N) { bad++; continue; } bad += once[seen[i]]++; }
    CHECK(!bad && a[0] > 0 && a[0] <= N && !once[a[0]]);
    free(once);
    OK(clReleaseKernel(k));

    k = kernel(p, "group"); OK(clSetKernelArg(k, 0, sizeof ms, &ms)); OK(clSetKernelArg(k, 1, 4, NULL)); OK(clSetKernelArg(k, 2, 64 * 4, NULL));
    run(k, N, 64); get(ms, sizeof o, o);
    for (bad = i = 0; i < N; i++) bad += o[i] != 69 + (i + 1) % 64;
    CHECK(!bad);
    OK(clReleaseKernel(k)); OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mb));

    a[0] = 0; a[1] = 0; ma = buffer(sizeof a, a); mb = buffer(sizeof a, a);
    k = kernel(p, "flag"); OK(clSetKernelArg(k, 0, sizeof mb, &mb)); OK(clSetKernelArg(k, 1, sizeof ma, &ma));
    run(k, N, 0); get(ma, sizeof a, a); IS(a[0], 1);
    OK(clReleaseKernel(k));
    k = kernel(p, "clear"); OK(clSetKernelArg(k, 0, sizeof mb, &mb)); OK(clSetKernelArg(k, 1, sizeof ma, &ma));
    run(k, 1, 0); get(ma, sizeof a, a); IS(a[0], 42); IS(a[1], 43); get(mb, sizeof a, a); IS(a[0], 0);
    OK(clReleaseKernel(k)); OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mb)); OK(clReleaseMemObject(mc)); OK(clReleaseMemObject(ms));
    OK(clReleaseProgram(p));
    return finish();
}
