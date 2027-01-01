/* Several threads that use one queue, and wait for it in every way there is. Whoever waits may
   run what is still in the queue: the order and the results must not depend on who does it. */
#include "test.h"
#include <pthread.h>
#include <stdatomic.h>

enum { N = 64, THREADS = 4, ROUNDS = 300 };
static const char *src =
    "kernel __attribute__((reqd_work_group_size(16, 1, 1))) void step(global uint *x, uint k) { size_t i = get_global_id(0); x[i] = x[i] * 3 + k; }\n"
    "kernel void odd(global uint *x, uint k) { size_t i = get_global_id(0); uint a[600]; for (uint j = 0; j < 600; j++) a[j] = j * k; x[i] = x[i] * 3 + a[(x[i] + k) % 600] / (k ? k : 1) * 0 + k; }\n";
static cl_program p;
static atomic_int called, bad;
static cl_command_queue other; /* out of order */

static void CL_CALLBACK count(cl_event e, cl_int s, void *u) { (void)e; if (s == CL_COMPLETE) atomic_fetch_add((atomic_int *)u, 1); }

static void *work(void *arg) {
    unsigned id = (unsigned)(size_t)arg, seed = id * 77 + 5, x[N], y[N];
    size_t g = N, l = 16;
    cl_kernel k[2];
    cl_mem m;
    cl_int e;
    cl_uint i, r, j, n;
    k[0] = clCreateKernel(p, "step", &e); k[1] = clCreateKernel(p, "odd", &e);
    m = clCreateBuffer(C, CL_MEM_READ_WRITE, sizeof x, NULL, &e);
    for (i = 0; i < N; i++) x[i] = i;
    e |= clEnqueueWriteBuffer(Q, m, CL_TRUE, 0, sizeof x, x, 0, NULL, NULL);
    for (r = 0; r < ROUNDS; r++) {
        cl_event last = NULL, user = NULL, w = NULL;
        n = (seed = seed * 1103515245 + 12345) >> 16 & 7;
        if (r % 16 == 9) user = clCreateUserEvent(C, &e);
        for (j = 0; j < n; j++) {
            cl_uint a = r + j;
            cl_kernel f = k[(seed >> (8 + j)) % 5 == 0];
            e |= clSetKernelArg(f, 0, sizeof m, &m) | clSetKernelArg(f, 1, 4, &a);
            if (last) clReleaseEvent(last);
            last = NULL;
            e |= clEnqueueNDRangeKernel(Q, f, 1, NULL, &g, &l, user && !j ? 1 : 0, user && !j ? &user : NULL, &last);
            if (j == 2) { atomic_fetch_add(&called, 1); e |= clSetEventCallback(last, CL_COMPLETE, count, &called); }
            for (i = 0; i < N; i++) x[i] = x[i] * 3 + a;
        }
        if (user) { e |= clSetUserEventStatus(user, CL_COMPLETE); clReleaseEvent(user); }
        switch (seed >> 20 & 3) {
        case 0: e |= clFinish(Q); break;
        case 1: if (last) e |= clWaitForEvents(1, &last); break;
        case 2: e |= clEnqueueMarkerWithWaitList(Q, 0, NULL, &w); e |= clWaitForEvents(1, &w); clReleaseEvent(w); break;
        }
        if (last) { cl_int s = CL_COMPLETE; if ((seed >> 20 & 3) == 0) { e |= clGetEventInfo(last, CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof s, &s, NULL); if (s != CL_COMPLETE) atomic_fetch_add(&bad, 1); } clReleaseEvent(last); }
        e |= clEnqueueReadBuffer(Q, m, CL_TRUE, 0, sizeof y, y, 0, NULL, NULL);
        if (e || memcmp(x, y, sizeof x)) { if (!atomic_fetch_add(&bad, 1)) printf("thread %u, round %u: error %d, %u, not %u\n", id, r, e, y[0], x[0]); break; }
        if (r % 32 == 7) { /* the same buffer in the other queue */
            cl_uint a = 5;
            e |= clSetKernelArg(k[0], 1, 4, &a) | clSetKernelArg(k[0], 0, sizeof m, &m) | clEnqueueNDRangeKernel(other, k[0], 1, NULL, &g, &l, 0, NULL, &w);
            e |= clEnqueueReadBuffer(other, m, CL_TRUE, 0, sizeof y, y, 1, &w, NULL);
            clReleaseEvent(w);
            for (i = 0; i < N; i++) x[i] = x[i] * 3 + a;
            if (e || memcmp(x, y, sizeof x)) atomic_fetch_add(&bad, 1);
        }
    }
    clReleaseMemObject(m); clReleaseKernel(k[0]); clReleaseKernel(k[1]);
    return NULL;
}

int main(void) {
    pthread_t t[THREADS];
    cl_queue_properties ooo[] = {CL_QUEUE_PROPERTIES, CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE, 0};
    cl_int e;
    size_t i;
    int r;
    start();
    p = build(src, "");
    other = clCreateCommandQueueWithProperties(C, D, ooo, &e); MUST(e);
    work((void *)(size_t)9); /* alone */
    for (i = 0; i < THREADS; i++) pthread_create(&t[i], NULL, work, (void *)i);
    for (i = 0; i < THREADS; i++) pthread_join(t[i], NULL);
    MUST(clFinish(Q));
    for (r = 0; r < 2000 && atomic_load(&called) & 1; r++) usleep(1000);
    IS(atomic_load(&bad), 0);
    CHECK(atomic_load(&called) > 0);
    clReleaseCommandQueue(other); clReleaseProgram(p);
    return finish();
}
