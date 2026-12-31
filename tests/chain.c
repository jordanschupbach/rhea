/* Long chains of commands that depend on each other, which the library may hand to a
   device many at a time: their order, their events and callbacks, and what is between. */
#include "test.h"
#include <stdatomic.h>
#include <time.h>

enum { N = 1000 };
static const char *src =
    "kernel void step(global uint *x, uint k) { size_t i = get_global_id(0); x[i] = x[i] * 3 + k + (uint)i; }\n"
    /* too many arguments for push constants */
    "kernel void wide(global uint *x, ulong16 a, ulong16 b, uint k) { size_t i = get_global_id(0); x[i] = x[i] * 5 + (uint)(a.s0 + a.sf + b.s3 + b.sf) + k; }\n"
    "kernel void near(global const uint *x, global uint *y) { size_t i = get_global_id(0); y[i] = x[i] + 7 * x[(i + 1) % 1000]; }\n";
static atomic_int done;
static void CL_CALLBACK count(cl_event e, cl_int s, void *u) { (void)e; (void)u; if (s == CL_COMPLETE) atomic_fetch_add(&done, 1); }

static uint32_t x[N], y[N], z[N];
static void h_step(uint32_t k) { uint32_t i; for (i = 0; i < N; i++) x[i] = x[i] * 3 + k + i; }

int main(void) {
    size_t global = N;
    cl_program p;
    cl_kernel step, wide, near;
    cl_mem a, b;
    cl_event e[2] = {NULL, NULL};
    cl_ulong w1[16], w2[16];
    uint32_t i, j, r, zero = 0;
    int bad = 0;
    start();
    p = build(src, "");
    step = kernel(p, "step"); wide = kernel(p, "wide"); near = kernel(p, "near");
    a = buffer(sizeof x, NULL); b = buffer(sizeof y, NULL);
    for (r = 0; r < 20; r++) {
        for (i = 0; i < N; i++) x[i] = i * r;
        MUST(clEnqueueWriteBuffer(Q, a, CL_FALSE, 0, sizeof x, x, 0, NULL, NULL));
        MUST(clFinish(Q));
        atomic_store(&done, 0);
        for (i = 0; i < 200; i++) {
            MUST(clSetKernelArg(step, 0, sizeof a, &a)); MUST(clSetKernelArg(step, 1, 4, &i));
            /* every step waits for the one before, and has an event of its own */
            MUST(clEnqueueNDRangeKernel(Q, step, 1, NULL, &global, NULL, e[0] ? 1 : 0, e[0] ? e : NULL, &e[1]));
            MUST(clSetEventCallback(e[1], CL_COMPLETE, count, NULL));
            if (e[0]) clReleaseEvent(e[0]);
            e[0] = e[1];
            h_step(i);
            if (i % 7 == 3) {
                for (j = 0; j < 16; j++) { w1[j] = i + j; w2[j] = i * j; }
                MUST(clSetKernelArg(wide, 0, sizeof a, &a)); MUST(clSetKernelArg(wide, 1, 128, w1)); MUST(clSetKernelArg(wide, 2, 128, w2)); MUST(clSetKernelArg(wide, 3, 4, &r));
                MUST(clEnqueueNDRangeKernel(Q, wide, 1, NULL, &global, NULL, 0, NULL, NULL));
                for (j = 0; j < N; j++) x[j] = x[j] * 5 + (uint32_t)(i + i + 15 + i * 3 + i * 15) + r;
            }
            if (i % 31 == 30) { /* to the other buffer and back, with other commands in between */
                MUST(clSetKernelArg(near, 0, sizeof a, &a)); MUST(clSetKernelArg(near, 1, sizeof b, &b));
                MUST(clEnqueueNDRangeKernel(Q, near, 1, NULL, &global, NULL, 0, NULL, NULL));
                for (j = 0; j < N; j++) y[j] = x[j] + 7 * x[(j + 1) % N];
                MUST(clEnqueueCopyBuffer(Q, b, a, 0, 0, sizeof x / 2, 0, NULL, NULL));
                memcpy(x, y, sizeof x / 2);
                MUST(clEnqueueFillBuffer(Q, a, &zero, 4, 2000, 400, 0, NULL, NULL));
                memset((char *)x + 2000, 0, 400);
            }
            if (i % 50 == 49) { memset(z, 1, sizeof z); MUST(clEnqueueReadBuffer(Q, a, CL_TRUE, 0, sizeof z, z, 0, NULL, NULL)); bad += memcmp(x, z, sizeof x) != 0; }
        }
        MUST(clWaitForEvents(1, e));
        { cl_int s = 1; MUST(clGetEventInfo(e[0], CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof s, &s, NULL)); IS(s, CL_COMPLETE); }
        clReleaseEvent(e[0]);
        e[0] = NULL;
        MUST(clFinish(Q));
        for (i = 0; i < 1000 && atomic_load(&done) < 200; i++) { struct timespec t = {0, 1000000}; nanosleep(&t, NULL); }
        IS(atomic_load(&done), 200);
    }
    IS(bad, 0);
    clReleaseMemObject(a); clReleaseMemObject(b);
    clReleaseKernel(step); clReleaseKernel(wide); clReleaseKernel(near); clReleaseProgram(p);
    return finish();
}
