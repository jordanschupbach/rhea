/* Parts of one buffer that are used at the same time: by several threads with queues of their own, while others are mapped, and by several devices. */
#include "test.h"
#include <pthread.h>
#include <stdatomic.h>

enum { PARTS = 8, LEN = 65536, ROUNDS = 40 };
static const char src[] = "kernel void put(global int *a, int v) { size_t i = get_global_id(0); a[i] = v + (int)i; }\n"
    "kernel void both(global const int *a, global int *b) { size_t i = get_global_id(0); b[i] = a[i] + b[i]; }\n";
static cl_program p;
static cl_mem whole, part[PARTS];
static atomic_int wrong;

static void *thread(void *arg) {
    int t = (int)(size_t)arg, r, i;
    cl_command_queue q = clCreateCommandQueueWithProperties(C, D, NULL, NULL);
    cl_kernel k = clCreateKernel(p, "put", NULL);
    size_t n = LEN;
    for (r = 0; r < ROUNDS; r++) {
        cl_int v = t * 1000000 + r * 1000, fill = -5, e, *m;
        clSetKernelArg(k, 0, sizeof part[t], &part[t]); clSetKernelArg(k, 1, sizeof v, &v);
        if (clEnqueueFillBuffer(q, part[t], &fill, 4, 0, LEN * 4, 0, NULL, NULL) || clEnqueueNDRangeKernel(q, k, 1, NULL, &n, NULL, 0, NULL, NULL)) wrong++;
        m = clEnqueueMapBuffer(q, part[t], CL_TRUE, CL_MAP_READ | CL_MAP_WRITE, 0, LEN * 4, 0, NULL, NULL, &e);
        if (e) { wrong++; break; }
        for (i = 0; i < LEN; i++) if (m[i] != v + i) { wrong++; break; }
        for (i = 0; i < LEN; i++) m[i] = r;
        clEnqueueUnmapMemObject(q, part[t], m, 0, NULL, NULL);
        { cl_int back[LEN]; clEnqueueReadBuffer(q, part[t], CL_TRUE, 0, LEN * 4, back, 0, NULL, NULL); for (i = 0; i < LEN; i++) if (back[i] != r) { wrong++; break; } }
    }
    clReleaseKernel(k); clReleaseCommandQueue(q);
    return NULL;
}

int main(void) {
    static cl_int all[PARTS * LEN];
    pthread_t th[PARTS];
    cl_int e, *a, *b, i, bad, v = 100;
    cl_kernel k;
    size_t n = LEN;
    cl_platform_id pl;
    cl_device_id d[8];
    cl_uint nd = 0, j;
    start();
    p = build(src, "");
    whole = buffer(sizeof all, NULL);
    for (i = 0; i < PARTS; i++) { cl_buffer_region r = {(size_t)i * LEN * 4, LEN * 4}; part[i] = clCreateSubBuffer(whole, CL_MEM_READ_WRITE, CL_BUFFER_CREATE_TYPE_REGION, &r, &e); OK(e); }
    for (i = 0; i < PARTS; i++) CHECK(!pthread_create(&th[i], NULL, thread, (void *)(size_t)i));
    for (i = 0; i < PARTS; i++) pthread_join(th[i], NULL);
    IS(atomic_load(&wrong), 0);

    /* one part is mapped and written, and before it is unmapped another is used */
    k = kernel(p, "put");
    OK(clSetKernelArg(k, 0, sizeof part[1], &part[1])); OK(clSetKernelArg(k, 1, sizeof v, &v));
    a = clEnqueueMapBuffer(Q, part[0], CL_TRUE, CL_MAP_WRITE_INVALIDATE_REGION, 0, LEN * 4, 0, NULL, NULL, &e); OK(e);
    for (i = 0; i < LEN; i++) a[i] = 7 * i;
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
    b = clEnqueueMapBuffer(Q, part[1], CL_TRUE, CL_MAP_READ, 0, LEN * 4, 0, NULL, NULL, &e); OK(e);
    for (i = bad = 0; i < LEN; i++) bad += b[i] != 100 + i || a[i] != 7 * i;
    IS(bad, 0);
    OK(clEnqueueUnmapMemObject(Q, part[1], b, 0, NULL, NULL)); OK(clEnqueueUnmapMemObject(Q, part[0], a, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, whole, CL_TRUE, 0, sizeof all, all, 0, NULL, NULL));
    for (i = bad = 0; i < LEN; i++) bad += all[i] != 7 * i || all[LEN + i] != 100 + i || all[2 * LEN + i] != ROUNDS - 1;
    IS(bad, 0);
    OK(clReleaseKernel(k));
    /* two maps in one part of a buffer, and a write next to them */
    a = clEnqueueMapBuffer(Q, whole, CL_TRUE, CL_MAP_WRITE, 400, 40, 0, NULL, NULL, &e); OK(e);
    b = clEnqueueMapBuffer(Q, whole, CL_TRUE, CL_MAP_WRITE, 440, 40, 0, NULL, NULL, &e); OK(e);
    for (i = 0; i < 10; i++) { a[i] = -1; b[i] = -2; }
    v = -3; OK(clEnqueueWriteBuffer(Q, whole, CL_TRUE, 480, 4, &v, 0, NULL, NULL));
    OK(clEnqueueUnmapMemObject(Q, whole, a, 0, NULL, NULL)); OK(clEnqueueUnmapMemObject(Q, whole, b, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, whole, CL_TRUE, 0, 600, all, 0, NULL, NULL));
    for (i = bad = 0; i < 150; i++) bad += all[i] != (i < 100 ? 7 * i : i < 110 ? -1 : i < 120 ? -2 : i == 120 ? -3 : 7 * i);
    IS(bad, 0);
    for (i = 0; i < PARTS; i++) OK(clReleaseMemObject(part[i]));
    OK(clReleaseMemObject(whole)); OK(clReleaseProgram(p));

    /* the devices share the work */
    OK(clGetPlatformIDs(1, &pl, NULL)); OK(clGetDeviceIDs(pl, CL_DEVICE_TYPE_ALL, 8, d, &nd));
    if (nd > 1) {
        const char *s = src;
        cl_context c = clCreateContext(NULL, nd, d, NULL, NULL, &e);
        cl_command_queue q[8];
        cl_mem sub[8];
        cl_kernel put, both;
        OK(e);
        p = clCreateProgramWithSource(c, 1, &s, NULL, &e); OK(e); OK(clBuildProgram(p, 0, NULL, "", NULL, NULL));
        put = kernel(p, "put"); both = kernel(p, "both");
        whole = clCreateBuffer(c, CL_MEM_READ_WRITE, sizeof all, NULL, &e); OK(e);
        for (j = 0; j < nd; j++) {
            cl_buffer_region r = {(size_t)j * LEN * 4, LEN * 4};
            q[j] = clCreateCommandQueueWithProperties(c, d[j], NULL, &e); OK(e);
            sub[j] = clCreateSubBuffer(whole, CL_MEM_READ_WRITE, CL_BUFFER_CREATE_TYPE_REGION, &r, &e); OK(e);
        }
        for (j = 0; j < nd; j++) { v = (cl_int)j * 1000; OK(clSetKernelArg(put, 0, sizeof sub[j], &sub[j])); OK(clSetKernelArg(put, 1, sizeof v, &v)); OK(clEnqueueNDRangeKernel(q[j], put, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clFlush(q[j])); }
        for (j = 0; j < nd; j++) OK(clFinish(q[j]));
        /* every device adds the part of the one before */
        for (j = 1; j < nd; j++) { OK(clSetKernelArg(both, 0, sizeof sub[j], &sub[j - 1])); OK(clSetKernelArg(both, 1, sizeof sub[j], &sub[j])); OK(clEnqueueNDRangeKernel(q[j], both, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clFinish(q[j])); }
        OK(clEnqueueReadBuffer(q[0], whole, CL_TRUE, 0, nd * LEN * 4, all, 0, NULL, NULL));
        for (j = 0, v = 0, bad = 0; j < nd; j++) { v += (cl_int)j * 1000; for (i = 0; i < LEN; i++) bad += all[j * LEN + (cl_uint)i] != v + ((cl_int)j + 1) * i; }
        IS(bad, 0);
        for (j = 0; j < nd; j++) { OK(clReleaseMemObject(sub[j])); OK(clReleaseCommandQueue(q[j])); }
        OK(clReleaseMemObject(whole)); OK(clReleaseKernel(put)); OK(clReleaseKernel(both)); OK(clReleaseProgram(p)); OK(clReleaseContext(c));
    }
    return finish();
}
