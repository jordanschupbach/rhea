/* Contexts one after another, and at the same time, on one device: the library may close
   the device between them. */
#include "test.h"

static const char *src = "kernel void f(global uint *x, uint k) { size_t i = get_global_id(0); x[i] = x[i] * k + (uint)i; }";

static void once(cl_context c, uint32_t k) {
    uint32_t x[100], i, bad = 0;
    size_t global = 100;
    cl_int e;
    cl_command_queue q = clCreateCommandQueueWithProperties(c, D, NULL, &e);
    cl_program p;
    cl_kernel f;
    cl_mem b;
    MUST(e);
    C = c; Q = q;
    p = build(src, "");
    f = kernel(p, "f");
    for (i = 0; i < 100; i++) x[i] = i + k;
    b = buffer(sizeof x, x);
    MUST(clSetKernelArg(f, 0, sizeof b, &b)); MUST(clSetKernelArg(f, 1, 4, &k));
    MUST(clEnqueueNDRangeKernel(q, f, 1, NULL, &global, NULL, 0, NULL, NULL));
    MUST(clEnqueueReadBuffer(q, b, CL_TRUE, 0, sizeof x, x, 0, NULL, NULL));
    for (i = 0; i < 100; i++) bad += x[i] != (i + k) * k + i;
    CHECK(!bad);
    MUST(clReleaseMemObject(b)); MUST(clReleaseKernel(f)); MUST(clReleaseProgram(p)); MUST(clReleaseCommandQueue(q));
}

int main(void) {
    cl_context a, b;
    cl_int e;
    uint32_t k;
    start();
    MUST(clReleaseCommandQueue(Q)); MUST(clReleaseContext(C)); /* none is left */
    for (k = 0; k < 6; k++) {
        a = clCreateContext(NULL, 1, &D, NULL, NULL, &e); MUST(e);
        once(a, k);
        b = clCreateContext(NULL, 1, &D, NULL, NULL, &e); MUST(e);
        once(b, k + 10);
        MUST(clReleaseContext(k & 1 ? a : b));
        once(k & 1 ? b : a, k + 20); /* the other goes on */
        MUST(clReleaseContext(k & 1 ? b : a));
    }
    C = clCreateContext(NULL, 1, &D, NULL, NULL, &e); MUST(e); /* finish releases these */
    Q = clCreateCommandQueueWithProperties(C, D, NULL, &e); MUST(e);
    return finish();
}
