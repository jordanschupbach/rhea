/* An ordinary OpenCL program: cc bench.c -lOpenCL -lm
   It runs three kernels on every device, checks the results and prints times. */
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *src =
"kernel void mandel(global int *out, int w, int h) {\n"
"  int x = get_global_id(0), y = get_global_id(1), n = 0;\n"
"  float cx = -2.0f + 3.0f * x / w, cy = -1.5f + 3.0f * y / h, a = 0, b = 0;\n"
"  while (n < 1000 && a * a + b * b < 4.0f) { float t = a * a - b * b + cx; b = 2.0f * a * b + cy; a = t; n++; }\n"
"  out[y * w + x] = n;\n"
"}\n"
"kernel void nbody(global const float4 *p, global float4 *f, int n) {\n"
"  float4 me = p[get_global_id(0)], sum = 0; int i;\n"
"  for (i = 0; i < n; i++) { float4 d = p[i] - me; float r = d.x * d.x + d.y * d.y + d.z * d.z + 0.01f, k = rsqrt(r); sum += d * (p[i].w * k * k * k); }\n"
"  f[get_global_id(0)] = sum;\n"
"}\n"
"kernel void scan(global const uint *in, global uint *out, local uint *t) {\n" /* prefix sums within each group */
"  uint l = get_local_id(0), n = get_local_size(0), s, v = in[get_global_id(0)];\n"
"  for (s = 1; s < n; s *= 2) { t[l] = v; barrier(CLK_LOCAL_MEM_FENCE); if (l >= s) v += t[l - s]; barrier(CLK_LOCAL_MEM_FENCE); }\n"
"  out[get_global_id(0)] = v;\n"
"}\n";

static void check(cl_int e, const char *what) { if (e) { printf("error %d: %s\n", e, what); exit(1); } }
#define DO(x) check((x), #x)

static double run(cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *g, const size_t *l) {
    double best = 1e30;
    int i;
    for (i = 0; i < 5; i++) {
        cl_event e;
        cl_ulong a, b;
        DO(clEnqueueNDRangeKernel(q, k, dim, NULL, g, l, 0, NULL, &e));
        DO(clWaitForEvents(1, &e));
        DO(clGetEventProfilingInfo(e, CL_PROFILING_COMMAND_START, sizeof a, &a, NULL));
        DO(clGetEventProfilingInfo(e, CL_PROFILING_COMMAND_END, sizeof b, &b, NULL));
        clReleaseEvent(e);
        if ((double)(b - a) * 1e-6 < best) best = (double)(b - a) * 1e-6;
    }
    return best;
}

int main(void) {
    enum { W = 1024, N = 16384, M = 1 << 20, G = 256 };
    static int image[W * W];
    static float p[N][4], f[N][4];
    static cl_uint in[M], out[M];
    cl_platform_id plat;
    cl_device_id dev[8];
    cl_uint nd, d, i, bad = 0;
    cl_int e, w = W, n = N;
    DO(clGetPlatformIDs(1, &plat, NULL));
    DO(clGetDeviceIDs(plat, CL_DEVICE_TYPE_ALL, 8, dev, &nd));
    for (i = 0; i < N; i++) { p[i][0] = sinf((float)i); p[i][1] = cosf((float)i * 1.7f); p[i][2] = sinf((float)i * 0.3f); p[i][3] = 1.0f / N; }
    for (i = 0; i < M; i++) in[i] = i * 2654435761u >> 20;
    for (d = 0; d < nd; d++) {
        char name[256];
        size_t g2[2] = {W, W}, gn = N, gm = M, lm = G;
        double t1, t2, t3, x = 0, y = 0, z = 0;
        cl_context c = clCreateContext(NULL, 1, &dev[d], NULL, NULL, &e);
        cl_command_queue q = clCreateCommandQueue(c, dev[d], CL_QUEUE_PROFILING_ENABLE, &e);
        cl_program prog = clCreateProgramWithSource(c, 1, &src, NULL, &e);
        cl_kernel k;
        cl_mem a, b;
        DO(clGetDeviceInfo(dev[d], CL_DEVICE_NAME, sizeof name, name, NULL));
        DO(clBuildProgram(prog, 1, &dev[d], "", NULL, NULL));

        k = clCreateKernel(prog, "mandel", &e); check(e, "mandel");
        a = clCreateBuffer(c, CL_MEM_WRITE_ONLY, sizeof image, NULL, &e); check(e, "buffer");
        DO(clSetKernelArg(k, 0, sizeof a, &a)); DO(clSetKernelArg(k, 1, sizeof w, &w)); DO(clSetKernelArg(k, 2, sizeof w, &w));
        t1 = run(q, k, 2, g2, NULL);
        DO(clEnqueueReadBuffer(q, a, CL_TRUE, 0, sizeof image, image, 0, NULL, NULL));
        if (image[W / 2 * W + W * 2 / 3] != 1000 || image[0] > 3) { puts("mandel is wrong"); bad = 1; } /* 0 is in the set, -2-1.5i is not */
        clReleaseMemObject(a); clReleaseKernel(k);

        k = clCreateKernel(prog, "nbody", &e); check(e, "nbody");
        a = clCreateBuffer(c, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof p, p, &e); b = clCreateBuffer(c, 0, sizeof f, NULL, &e); check(e, "buffer");
        DO(clSetKernelArg(k, 0, sizeof a, &a)); DO(clSetKernelArg(k, 1, sizeof b, &b)); DO(clSetKernelArg(k, 2, sizeof n, &n));
        t2 = run(q, k, 1, &gn, NULL);
        DO(clEnqueueReadBuffer(q, b, CL_TRUE, 0, sizeof f, f, 0, NULL, NULL));
        for (i = 0; i < N; i++) { double dx = p[i][0] - p[7][0], dy = p[i][1] - p[7][1], dz = p[i][2] - p[7][2], r = dx * dx + dy * dy + dz * dz + 0.01, s = p[i][3] / (r * sqrt(r)); x += dx * s; y += dy * s; z += dz * s; }
        if (fabs(f[7][0] - x) + fabs(f[7][1] - y) + fabs(f[7][2] - z) > 1e-3) { printf("nbody is wrong: %g %g %g, not %g %g %g\n", f[7][0], f[7][1], f[7][2], x, y, z); bad = 1; }
        clReleaseMemObject(a); clReleaseMemObject(b); clReleaseKernel(k);

        k = clCreateKernel(prog, "scan", &e); check(e, "scan");
        a = clCreateBuffer(c, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof in, in, &e); b = clCreateBuffer(c, 0, sizeof out, NULL, &e); check(e, "buffer");
        DO(clSetKernelArg(k, 0, sizeof a, &a)); DO(clSetKernelArg(k, 1, sizeof b, &b)); DO(clSetKernelArg(k, 2, G * 4, NULL));
        t3 = run(q, k, 1, &gm, &lm);
        DO(clEnqueueReadBuffer(q, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
        { cl_uint sum = 0; for (i = 0; i < M; i++) { sum = i % G ? sum + in[i] : in[i]; if (out[i] != sum) { printf("scan is wrong at %u\n", i); bad = 1; break; } } }
        clReleaseMemObject(a); clReleaseMemObject(b); clReleaseKernel(k);

        printf("%-42s mandelbrot %8.2f ms   n-body %8.2f ms   scan with barriers %8.2f ms\n", name, t1, t2, t3);
        clReleaseProgram(prog); clReleaseCommandQueue(q); clReleaseContext(c);
    }
    return (int)bad;
}
