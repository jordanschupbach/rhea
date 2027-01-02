/* Helpers for tests. A test runs on the first device, which RHEA_DEVICES picks. */
#define CL_TARGET_OPENCL_VERSION 300
#define CL_USE_DEPRECATED_OPENCL_1_0_APIS
#define CL_USE_DEPRECATED_OPENCL_1_1_APIS
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#define _GNU_SOURCE
#include <CL/cl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures, checks;
static int flush, loose; /* float: denormal numbers may be 0; division and sqrt may be a little less accurate */
static cl_platform_id P;
static cl_device_id D;
static cl_context C;
static cl_command_queue Q;

#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x); } } while (0)
#define IS(x, want) do { long long g_ = (long long)(x), w_ = (long long)(want); checks++; if (g_ != w_) { failures++; printf("%s:%d: %s is %lld, not %lld\n", __FILE__, __LINE__, #x, g_, w_); } } while (0)
#define OK(x) do { cl_int e_ = (x); checks++; if (e_) { failures++; printf("%s:%d: error %d from %s\n", __FILE__, __LINE__, e_, #x); } } while (0)
#define MUST(x) do { cl_int e_ = (x); if (e_) { printf("%s:%d: error %d from %s\n", __FILE__, __LINE__, e_, #x); exit(1); } } while (0)

static void start(void) {
    char name[256];
    const char *want = getenv("RHEA_DEVICES");
    cl_int e;
    setvbuf(stdout, NULL, _IOLBF, 0);
    setenv("RHEA_CACHE", "0", 0); /* tests are for the compiler, not for what it once made; store.c is for that */
    MUST(clGetPlatformIDs(1, &P, NULL));
    e = clGetDeviceIDs(P, want && !strcmp(want, "gpu") ? CL_DEVICE_TYPE_GPU : CL_DEVICE_TYPE_ALL, 1, &D, NULL);
    if (e == CL_DEVICE_NOT_FOUND) { puts("skipped: there is no such device"); exit(77); }
    MUST(e);
    MUST(clGetDeviceInfo(D, CL_DEVICE_NAME, sizeof name, name, NULL));
    printf("device: %s\n", name);
    { cl_device_fp_config c; MUST(clGetDeviceInfo(D, CL_DEVICE_SINGLE_FP_CONFIG, sizeof c, &c, NULL)); flush = !(c & CL_FP_DENORM); loose = !(c & CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT); }
    C = clCreateContext(NULL, 1, &D, NULL, NULL, &e); MUST(e);
    Q = clCreateCommandQueueWithProperties(C, D, NULL, &e); MUST(e);
}

static inline float flushed(float f) { return flush && fabsf(f) < 0x1p-126f ? copysignf(0, f) : f; }

static int finish(void) {
    OK(clReleaseCommandQueue(Q));
    OK(clReleaseContext(C));
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}

static cl_program build(const char *src, const char *options) {
    cl_int e;
    cl_program p = clCreateProgramWithSource(C, 1, &src, NULL, &e);
    MUST(e);
    if ((e = clBuildProgram(p, 1, &D, options, NULL, NULL)) != 0) {
        size_t n = 0;
        char *log;
        clGetProgramBuildInfo(p, D, CL_PROGRAM_BUILD_LOG, 0, NULL, &n);
        log = calloc(n + 1, 1);
        clGetProgramBuildInfo(p, D, CL_PROGRAM_BUILD_LOG, n, log, NULL);
        printf("build error %d:\n%s\n", e, log);
        exit(1);
    }
    return p;
}

static cl_kernel kernel(cl_program p, const char *name) {
    cl_int e;
    cl_kernel k = clCreateKernel(p, name, &e);
    if (e) { printf("no kernel %s: error %d\n", name, e); exit(1); }
    return k;
}

static cl_mem buffer(size_t n, const void *data) {
    cl_int e;
    cl_mem m = clCreateBuffer(C, data ? CL_MEM_COPY_HOST_PTR : 0, n, (void *)(uintptr_t)data, &e);
    MUST(e);
    return m;
}
