/* The API: objects, errors, buffers, events, queues, programs. */
#include "test.h"
#include <pthread.h>

static const char src[] =
"kernel void add(global int *a, int x) { a[get_global_id(0)] += x; }\n"
"kernel void copy(global const int *a, global int *b, local int *t) { t[0] = a[get_global_id(0)]; b[get_global_id(0)] = t[0]; }\n"
"kernel void slow(global uint *a) { uint i, x = get_global_id(0) + 1; for (i = 0; i < 20000; i++) x = x * 1664525u + 1013904223u; a[get_global_id(0)] = x; }\n";
enum { N = 1024 };

static cl_int ndrange(cl_command_queue q, cl_kernel k, size_t n, cl_uint nw, const cl_event *w, cl_event *e) { return clEnqueueNDRangeKernel(q, k, 1, NULL, &n, NULL, nw, w, e); }
static int filled(const int *v, int n, int want) { int i; for (i = 0; i < n; i++) if (v[i] != want) return 0; return 1; }

static void t_info(void) {
    char s[4096];
    size_t n = 0, sizes[3];
    cl_uint u = 0;
    cl_device_id d;
    cl_platform_id p;
    cl_ulong l;
    OK(clGetPlatformInfo(P, CL_PLATFORM_VERSION, sizeof s, s, &n)); CHECK(!strncmp(s, "OpenCL 3.0 ", 11)); IS(n, strlen(s) + 1);
    IS(clGetPlatformInfo(P, CL_PLATFORM_NAME, 2, s, NULL), CL_INVALID_VALUE);
    IS(clGetPlatformInfo(P, 0x1234, sizeof s, s, NULL), CL_INVALID_VALUE);
    IS(clGetPlatformIDs(0, NULL, NULL), CL_INVALID_VALUE);
    OK(clGetDeviceIDs(P, CL_DEVICE_TYPE_ALL, 0, NULL, &u)); CHECK(u >= 1);
    OK(clGetDeviceIDs(P, CL_DEVICE_TYPE_DEFAULT, 1, &d, NULL));
    IS(clGetDeviceIDs(P, CL_DEVICE_TYPE_ACCELERATOR, 1, &d, NULL), CL_DEVICE_NOT_FOUND);
    IS(clGetDeviceIDs(P, 0x100, 1, &d, NULL), CL_INVALID_DEVICE_TYPE);
    OK(clGetDeviceInfo(D, CL_DEVICE_PLATFORM, sizeof p, &p, NULL)); CHECK(p == P);
    OK(clGetDeviceInfo(D, CL_DEVICE_MAX_WORK_ITEM_SIZES, sizeof sizes, sizes, NULL)); CHECK(sizes[0] >= 1024 && sizes[2] >= 1);
    OK(clGetDeviceInfo(D, CL_DEVICE_LOCAL_MEM_SIZE, sizeof l, &l, NULL)); CHECK(l >= 32768);
    OK(clGetDeviceInfo(D, CL_DEVICE_GLOBAL_MEM_SIZE, sizeof l, &l, NULL)); CHECK(l >= 1u << 30);
    OK(clGetDeviceInfo(D, CL_DEVICE_EXTENSIONS, sizeof s, s, NULL)); CHECK(strstr(s, "cl_khr_fp64") != NULL);
    { cl_bool no = 1, yes = 0; OK(clGetDeviceInfo(D, CL_DEVICE_NON_UNIFORM_WORK_GROUP_SUPPORT, sizeof no, &no, NULL)); OK(clGetDeviceInfo(D, CL_DEVICE_WORK_GROUP_COLLECTIVE_FUNCTIONS_SUPPORT, sizeof yes, &yes, NULL)); CHECK(!no && yes); }
    IS(clGetDeviceInfo(NULL, CL_DEVICE_NAME, sizeof s, s, NULL), CL_INVALID_DEVICE);
    IS(clRetainContext(NULL), CL_INVALID_CONTEXT);
    OK(clRetainContext(C)); OK(clGetContextInfo(C, CL_CONTEXT_REFERENCE_COUNT, sizeof u, &u, NULL)); CHECK(u >= 2); OK(clReleaseContext(C));
    CHECK(clGetExtensionFunctionAddressForPlatform(P, "clIcdGetPlatformIDsKHR") != NULL); CHECK(clGetExtensionFunctionAddressForPlatform(P, "clNothing") == NULL);
}

static void t_buffers(void) {
    static int a[N], b[N], h[N];
    int i, seven = 7, *p, bad;
    cl_int e;
    cl_uint u;
    cl_mem m, m2, s, us;
    cl_buffer_region r = {512, 1024};
    size_t bo[3] = {8, 2, 1}, ho[3] = {0, 0, 0}, reg[3] = {16, 3, 2};
    for (i = 0; i < N; i++) a[i] = i;
    clCreateBuffer(C, 0, 0, NULL, &e); IS(e, CL_INVALID_BUFFER_SIZE);
    clCreateBuffer(C, CL_MEM_COPY_HOST_PTR, 4, NULL, &e); IS(e, CL_INVALID_HOST_PTR);
    clCreateBuffer(C, CL_MEM_READ_ONLY | CL_MEM_WRITE_ONLY, 4, NULL, &e); IS(e, CL_INVALID_VALUE);
    clCreateBuffer(NULL, 0, 4, NULL, &e); IS(e, CL_INVALID_CONTEXT);
    m = buffer(sizeof a, a); m2 = buffer(sizeof a, NULL);
    IS(clEnqueueReadBuffer(Q, m, CL_TRUE, 4, sizeof a, b, 0, NULL, NULL), CL_INVALID_VALUE);
    IS(clEnqueueReadBuffer(Q, NULL, CL_TRUE, 0, 4, b, 0, NULL, NULL), CL_INVALID_MEM_OBJECT);
    IS(clEnqueueReadBuffer(NULL, m, CL_TRUE, 0, 4, b, 0, NULL, NULL), CL_INVALID_COMMAND_QUEUE);
    OK(clEnqueueCopyBuffer(Q, m, m2, 0, 0, sizeof a, 0, NULL, NULL));
    OK(clEnqueueFillBuffer(Q, m2, &seven, 4, 16, 64, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, m2, CL_TRUE, 0, sizeof b, b, 0, NULL, NULL));
    CHECK(b[3] == 3 && filled(b + 4, 16, 7) && b[20] == 20 && b[N - 1] == N - 1);
    IS(clEnqueueFillBuffer(Q, m2, &seven, 3, 0, 6, 0, NULL, NULL), CL_INVALID_VALUE);
    IS(clEnqueueCopyBuffer(Q, m, m, 0, 4, 16, 0, NULL, NULL), CL_MEM_COPY_OVERLAP);
    /* the box of 16 bytes x 3 x 2 at (8, 2, 1), with rows of 32 bytes and slices of 8 rows */
    OK(clEnqueueReadBufferRect(Q, m, CL_TRUE, bo, ho, reg, 32, 256, 0, 0, b, 0, NULL, NULL));
    for (bad = i = 0; i < 24; i++) bad += b[i] != (i / 12 + 1) * 64 + (i / 4 % 3 + 2) * 8 + 2 + i % 4;
    IS(bad, 0);
    OK(clEnqueueCopyBufferRect(Q, m, m2, bo, ho, reg, 32, 256, 16, 48, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, m2, CL_TRUE, 0, 96, h, 0, NULL, NULL)); CHECK(!memcmp(h, b, 96));
    memset(h, 0, sizeof h);
    OK(clEnqueueWriteBufferRect(Q, m2, CL_TRUE, bo, ho, reg, 32, 256, 0, 0, h, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, m2, CL_TRUE, 0, sizeof b, b, 0, NULL, NULL)); CHECK(filled(b + 82, 4, 0) && b[86] == 86 && b[81] == 81 && filled(b + 82 + 64 + 16, 4, 0));
    /* parts of a buffer share its contents */
    s = clCreateSubBuffer(m, 0, CL_BUFFER_CREATE_TYPE_REGION, &r, &e); OK(e);
    OK(clEnqueueFillBuffer(Q, s, &seven, 4, 0, 1024, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, sizeof b, b, 0, NULL, NULL)); CHECK(b[127] == 127 && filled(b + 128, 256, 7) && b[384] == 384);
    r.origin = 4; clCreateSubBuffer(m, 0, CL_BUFFER_CREATE_TYPE_REGION, &r, &e); IS(e, CL_MISALIGNED_SUB_BUFFER_OFFSET);
    clCreateSubBuffer(s, 0, CL_BUFFER_CREATE_TYPE_REGION, &r, &e); IS(e, CL_INVALID_MEM_OBJECT);
    /* mapping */
    p = clEnqueueMapBuffer(Q, m, CL_TRUE, CL_MAP_READ | CL_MAP_WRITE, 512, 16, 0, NULL, NULL, &e); OK(e);
    IS(p[0], 7); p[0] = 1234;
    OK(clGetMemObjectInfo(m, CL_MEM_MAP_COUNT, sizeof u, &u, NULL)); IS(u, 1);
    IS(clEnqueueUnmapMemObject(Q, m, p + 1, 0, NULL, NULL), CL_INVALID_VALUE);
    OK(clEnqueueUnmapMemObject(Q, m, p, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, s, CL_TRUE, 0, 4, b, 0, NULL, NULL)); IS(b[0], 1234);
    /* the program's own memory */
    memset(h, 0, sizeof h);
    us = clCreateBuffer(C, CL_MEM_USE_HOST_PTR, sizeof h, h, &e); OK(e);
    OK(clEnqueueFillBuffer(Q, us, &seven, 4, 0, sizeof h, 0, NULL, NULL));
    p = clEnqueueMapBuffer(Q, us, CL_TRUE, CL_MAP_READ, 0, sizeof h, 0, NULL, NULL, &e); OK(e); CHECK(p == h && filled(h, N, 7));
    OK(clEnqueueUnmapMemObject(Q, us, p, 0, NULL, NULL));
    OK(clReleaseMemObject(s)); OK(clReleaseMemObject(m)); OK(clReleaseMemObject(m2)); OK(clFinish(Q)); OK(clReleaseMemObject(us));
    m = clCreateBuffer(C, CL_MEM_HOST_NO_ACCESS, 64, NULL, &e); OK(e);
    IS(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, 4, b, 0, NULL, NULL), CL_INVALID_OPERATION); OK(clReleaseMemObject(m));
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int called[4];
static void CL_CALLBACK on_event(cl_event e, cl_int s, void *u) { (void)e; pthread_mutex_lock(&lock); called[*(int *)u] = s == CL_COMPLETE ? 1 : s; pthread_mutex_unlock(&lock); }
static void CL_CALLBACK on_free(cl_mem m, void *u) { (void)m; *(int *)u = 5; }

static void t_events(cl_kernel add) {
    static int a[N];
    static int zero = 0, one = 1;
    cl_int e, st;
    cl_event user, e1, e2, e3, bad;
    cl_command_queue ooo, prof;
    cl_queue_properties pp[] = {CL_QUEUE_PROPERTIES, CL_QUEUE_PROFILING_ENABLE, 0}, po[] = {CL_QUEUE_PROPERTIES, CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE, 0};
    cl_mem m = buffer(sizeof a, a);
    cl_ulong t[4];
    int i, x = 5, freed = 0;
    MUST(clSetKernelArg(add, 0, sizeof m, &m)); MUST(clSetKernelArg(add, 1, 4, &x));
    user = clCreateUserEvent(C, &e); OK(e);
    OK(ndrange(Q, add, N, 1, &user, &e1)); OK(clSetEventCallback(e1, CL_COMPLETE, on_event, &zero));
    x = 100; MUST(clSetKernelArg(add, 1, 4, &x)); /* does not change what is enqueued already */
    OK(clEnqueueReadBuffer(Q, m, CL_FALSE, 0, sizeof a, a, 0, NULL, &e2));
    OK(clGetEventInfo(e1, CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof st, &st, NULL)); CHECK(st == CL_QUEUED); IS(called[0], 0);
    OK(clSetUserEventStatus(user, CL_COMPLETE)); IS(clSetUserEventStatus(user, CL_COMPLETE), CL_INVALID_OPERATION);
    OK(clWaitForEvents(1, &e2)); CHECK(filled(a, N, 5));
    OK(clFinish(Q)); for (i = 0; i < 1000 && !called[0]; i++) usleep(1000); IS(called[0], 1);
    OK(clReleaseEvent(user)); OK(clReleaseEvent(e1)); OK(clReleaseEvent(e2));
    /* errors travel to commands that wait */
    bad = clCreateUserEvent(C, &e);
    OK(ndrange(Q, add, N, 1, &bad, &e1)); OK(clSetEventCallback(e1, CL_COMPLETE, on_event, &one));
    OK(clSetUserEventStatus(bad, -5)); IS(clWaitForEvents(1, &e1), CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST);
    OK(clGetEventInfo(e1, CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof st, &st, NULL)); CHECK(st < 0);
    OK(clFinish(Q)); for (i = 0; i < 1000 && !called[1]; i++) usleep(1000); CHECK(called[1] < 0);
    OK(clReleaseEvent(bad)); OK(clReleaseEvent(e1));
    /* out of order: the second command may pass the first */
    ooo = clCreateCommandQueueWithProperties(C, D, po, &e); OK(e);
    user = clCreateUserEvent(C, &e);
    OK(ndrange(ooo, add, N, 1, &user, &e1)); OK(clEnqueueFillBuffer(ooo, m, &x, 4, 0, 4, 0, NULL, &e2)); OK(clWaitForEvents(1, &e2));
    OK(clEnqueueBarrierWithWaitList(ooo, 0, NULL, NULL)); OK(clEnqueueReadBuffer(ooo, m, CL_FALSE, 0, 4, a, 0, NULL, &e3));
    usleep(2000); OK(clGetEventInfo(e3, CL_EVENT_COMMAND_EXECUTION_STATUS, sizeof st, &st, NULL)); IS(st, CL_QUEUED);
    OK(clSetUserEventStatus(user, CL_COMPLETE)); OK(clFinish(ooo)); IS(a[0], 200);
    OK(clReleaseEvent(user)); OK(clReleaseEvent(e1)); OK(clReleaseEvent(e2)); OK(clReleaseEvent(e3)); OK(clReleaseCommandQueue(ooo));
    prof = clCreateCommandQueueWithProperties(C, D, pp, &e); OK(e);
    OK(ndrange(prof, add, N, 0, NULL, &e1)); OK(clWaitForEvents(1, &e1));
    for (i = 0; i < 4; i++) OK(clGetEventProfilingInfo(e1, CL_PROFILING_COMMAND_QUEUED + (cl_uint)i, sizeof *t, &t[i], NULL));
    CHECK(t[0] && t[0] <= t[1] && t[1] <= t[2] && t[2] < t[3] && t[3] - t[0] < 10000000000u);
    OK(clReleaseEvent(e1)); OK(clReleaseCommandQueue(prof));
    OK(ndrange(Q, add, N, 0, NULL, &e1)); OK(clWaitForEvents(1, &e1)); IS(clGetEventProfilingInfo(e1, CL_PROFILING_COMMAND_START, sizeof *t, t, NULL), CL_PROFILING_INFO_NOT_AVAILABLE); OK(clReleaseEvent(e1));
    OK(clSetMemObjectDestructorCallback(m, on_free, &freed)); OK(clRetainMemObject(m)); OK(clReleaseMemObject(m)); IS(freed, 0); OK(clReleaseMemObject(m));
    MUST(clFinish(Q)); for (i = 0; i < 1000 && !freed; i++) usleep(1000); IS(freed, 5);
}

static void t_programs(cl_program p) {
    static const char *lib = "int twice(int x) { return x * 2; }", *mainsrc = "#include \"decl.h\"\nkernel void k(global int *a) { a[0] = twice(VALUE); }", *decl = "int twice(int);", *hn = "decl.h", *broken = "kernel void k( { }";
    cl_int e, st, v = 0;
    cl_program a, b, h, l, bin;
    cl_program parts[2];
    cl_kernel k, c;
    cl_mem m = buffer(4, NULL);
    size_t n, one = 1, sizes[1], wg[3];
    char s[256], *log;
    unsigned char *code;
    cl_uint u;
    a = clCreateProgramWithSource(C, 1, &broken, NULL, &e); IS(clBuildProgram(a, 0, NULL, NULL, NULL, NULL), CL_BUILD_PROGRAM_FAILURE);
    OK(clGetProgramBuildInfo(a, D, CL_PROGRAM_BUILD_STATUS, sizeof st, &st, NULL)); IS(st, CL_BUILD_ERROR);
    OK(clGetProgramBuildInfo(a, D, CL_PROGRAM_BUILD_LOG, 0, NULL, &n)); log = malloc(n); OK(clGetProgramBuildInfo(a, D, CL_PROGRAM_BUILD_LOG, n, log, NULL)); CHECK(strstr(log, "error") != NULL); free(log);
    clCreateKernel(a, "k", &e); IS(e, CL_INVALID_PROGRAM_EXECUTABLE); OK(clReleaseProgram(a));
    a = clCreateProgramWithSource(C, 1, &lib, NULL, &e); IS(clBuildProgram(a, 0, NULL, "-nonsense", NULL, NULL), CL_INVALID_BUILD_OPTIONS);
    /* separate compilation */
    b = clCreateProgramWithSource(C, 1, &mainsrc, NULL, &e); h = clCreateProgramWithSource(C, 1, &decl, NULL, &e);
    OK(clCompileProgram(a, 0, NULL, "", 0, NULL, NULL, NULL, NULL)); OK(clCompileProgram(b, 1, &D, "-DVALUE=21", 1, &h, &hn, NULL, NULL));
    parts[0] = b; parts[1] = a;
    l = clLinkProgram(C, 0, NULL, "", 2, parts, NULL, NULL, &e); OK(e);
    k = clCreateKernel(l, "k", &e); OK(e); OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(ndrange(Q, k, 1, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, 4, &v, 0, NULL, NULL)); IS(v, 42); OK(clReleaseKernel(k));
    { cl_program l2 = clLinkProgram(C, 0, NULL, "", 1, &b, NULL, NULL, &e); IS(e, CL_LINK_PROGRAM_FAILURE); if (l2) OK(clReleaseProgram(l2)); }
    /* binaries */
    OK(clGetProgramInfo(l, CL_PROGRAM_BINARY_SIZES, sizeof sizes, sizes, NULL)); CHECK(sizes[0] > 0);
    code = malloc(sizes[0]); OK(clGetProgramInfo(l, CL_PROGRAM_BINARIES, sizeof code, &code, NULL));
    bin = clCreateProgramWithBinary(C, 1, &D, sizes, (const unsigned char **)&code, &st, &e); OK(e); OK(st); OK(clBuildProgram(bin, 1, &D, NULL, NULL, NULL));
    k = clCreateKernel(bin, "k", &e); OK(e); v = 0; OK(clEnqueueWriteBuffer(Q, m, CL_TRUE, 0, 4, &v, 0, NULL, NULL)); OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(ndrange(Q, k, 1, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, 4, &v, 0, NULL, NULL)); IS(v, 42);
    OK(clReleaseKernel(k)); code[0] ^= 1; clCreateProgramWithBinary(C, 1, &D, sizes, (const unsigned char **)&code, &st, &e); IS(e, CL_INVALID_BINARY); free(code);
    OK(clReleaseProgram(a)); OK(clReleaseProgram(b)); OK(clReleaseProgram(h)); OK(clReleaseProgram(l)); OK(clReleaseProgram(bin));
    /* kernels */
    OK(clGetProgramInfo(p, CL_PROGRAM_KERNEL_NAMES, sizeof s, s, NULL)); CHECK(!strcmp(s, "add;copy;slow"));
    clCreateKernel(p, "nothing", &e); IS(e, CL_INVALID_KERNEL_NAME);
    k = kernel(p, "copy");
    IS(ndrange(Q, k, 1, 0, NULL, NULL), CL_INVALID_KERNEL_ARGS);
    IS(clSetKernelArg(k, 3, 4, &v), CL_INVALID_ARG_INDEX); IS(clSetKernelArg(k, 0, 4, &m), CL_INVALID_ARG_SIZE); IS(clSetKernelArg(k, 2, 4, &v), CL_INVALID_ARG_VALUE);
    OK(clGetKernelArgInfo(k, 0, CL_KERNEL_ARG_NAME, sizeof s, s, NULL)); CHECK(!strcmp(s, "a")); OK(clGetKernelArgInfo(k, 0, CL_KERNEL_ARG_TYPE_NAME, sizeof s, s, NULL)); CHECK(!strcmp(s, "int*"));
    OK(clGetKernelArgInfo(k, 2, CL_KERNEL_ARG_ADDRESS_QUALIFIER, sizeof u, &u, NULL)); IS(u, CL_KERNEL_ARG_ADDRESS_LOCAL);
    OK(clGetKernelWorkGroupInfo(k, D, CL_KERNEL_WORK_GROUP_SIZE, sizeof n, &n, NULL)); CHECK(n >= 1); OK(clGetKernelWorkGroupInfo(k, D, CL_KERNEL_COMPILE_WORK_GROUP_SIZE, sizeof wg, wg, NULL)); IS(wg[0], 0);
    OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clSetKernelArg(k, 1, sizeof m, &m)); OK(clSetKernelArg(k, 2, 4, NULL));
    c = clCloneKernel(k, &e); OK(e); OK(ndrange(Q, c, 1, 0, NULL, NULL)); OK(clReleaseKernel(c));
    IS(clEnqueueNDRangeKernel(Q, k, 4, NULL, &one, NULL, 0, NULL, NULL), CL_INVALID_WORK_DIMENSION); n = 3; one = 4;
    IS(clEnqueueNDRangeKernel(Q, k, 1, NULL, &one, &n, 0, NULL, NULL), CL_INVALID_WORK_GROUP_SIZE);
    OK(clReleaseKernel(k)); OK(clFinish(Q)); OK(clReleaseMemObject(m));
}

/* several threads, each with a queue */
static cl_program shared;
static void *user(void *arg) {
    static const int rounds = 50;
    int a[N] = {0}, i, x = (int)(size_t)arg + 1;
    cl_int e;
    cl_command_queue q = clCreateCommandQueueWithProperties(C, D, NULL, &e);
    cl_mem m = clCreateBuffer(C, CL_MEM_COPY_HOST_PTR, sizeof a, a, &e);
    cl_kernel k = clCreateKernel(shared, "add", &e);
    clSetKernelArg(k, 0, sizeof m, &m); clSetKernelArg(k, 1, 4, &x);
    for (i = 0; i < rounds; i++) ndrange(q, k, N, 0, NULL, NULL);
    e = clEnqueueReadBuffer(q, m, CL_TRUE, 0, sizeof a, a, 0, NULL, NULL);
    clReleaseMemObject(m); clReleaseKernel(k); clReleaseCommandQueue(q);
    return e || !filled(a, N, rounds * x) ? (void *)1 : NULL;
}
static void t_threads(cl_program p) {
    pthread_t t[8];
    size_t i;
    void *r;
    shared = p;
    for (i = 0; i < 8; i++) pthread_create(&t[i], NULL, user, (void *)i);
    for (i = 0; i < 8; i++) { pthread_join(t[i], &r); CHECK(!r); }
}

/* a buffer that is used by all devices in turn */
static void t_devices(void) {
    cl_device_id d[8];
    cl_uint n = 0, i;
    cl_int e, x = 1, v[N] = {0};
    const char *s = src;
    cl_context c;
    cl_command_queue q[8];
    cl_program p;
    cl_kernel k;
    cl_mem m;
    if (clGetDeviceIDs(P, CL_DEVICE_TYPE_ALL, 8, d, &n) || n < 2) return;
    c = clCreateContext(NULL, n, d, NULL, NULL, &e); MUST(e);
    p = clCreateProgramWithSource(c, 1, &s, NULL, &e); MUST(e); MUST(clBuildProgram(p, 0, NULL, "", NULL, NULL));
    m = clCreateBuffer(c, CL_MEM_COPY_HOST_PTR, sizeof v, v, &e); MUST(e);
    k = kernel(p, "add"); MUST(clSetKernelArg(k, 0, sizeof m, &m)); MUST(clSetKernelArg(k, 1, 4, &x));
    for (i = 0; i < n; i++) { q[i] = clCreateCommandQueueWithProperties(c, d[i], NULL, &e); MUST(e); }
    for (i = 0; i < 10; i++) { MUST(ndrange(q[i % n], k, N, 0, NULL, NULL)); MUST(clFinish(q[i % n])); }
    MUST(clEnqueueReadBuffer(q[0], m, CL_TRUE, 0, sizeof v, v, 0, NULL, NULL)); CHECK(filled(v, N, 10));
    printf("%u devices shared a buffer\n", n);
    for (i = 0; i < n; i++) clReleaseCommandQueue(q[i]);
    clReleaseMemObject(m); clReleaseKernel(k); clReleaseProgram(p); clReleaseContext(c);
}

/* Sizes at which a device has to do things in another way. */
static void t_large(void) {
    static const char big[] =
        "typedef struct { int v[70]; } Many;\n"
        "kernel void many(Many m, global int *out, int last) { size_t i = get_global_id(0); out[i] = m.v[i] * 2 + last; }\n"
        "kernel void where(global uint *out) { size_t x = get_global_id(0), y = get_global_id(1); out[y * get_global_size(0) + x] = (uint)(get_group_id(1) * 3 + get_group_id(0) + (get_num_groups(1) == get_global_size(1) ? 0 : 1000000)); }\n"
        "constant int table[4] = {3, 1, 4, 1}; constant char *constant words[2] = {\"ab\", \"cd\"};\n"
        "kernel void consts(global int *out) { size_t i = get_global_id(0); out[i] = table[i & 3] * 1000 + words[i & 1][i >> 1 & 1]; }\n";
    enum { BIG = 20 << 20, TALL = 70000 };
    cl_program p = build(big, "");
    cl_kernel k;
    cl_mem a, b;
    cl_int e;
    char *x = malloc(BIG), *y = malloc(BIG);
    cl_uint *u = malloc(TALL * 2 * 4);
    int i, bad, m[70], out[70];
    size_t g2[2] = {2, TALL}, one[2] = {1, 1}, g = 70, ps;
    /* more arguments than fit into push constants */
    for (i = 0; i < 70; i++) m[i] = i * i;
    a = buffer(sizeof out, NULL);
    k = kernel(p, "many");
    i = 5;
    OK(clSetKernelArg(k, 0, sizeof m, m)); OK(clSetKernelArg(k, 1, sizeof a, &a)); OK(clSetKernelArg(k, 2, 4, &i));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, a, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL));
    for (bad = i = 0; i < 70; i++) bad += out[i] != i * i * 2 + 5;
    IS(bad, 0);
    clReleaseKernel(k);
    /* constants of the program, with addresses in them */
    k = kernel(p, "consts");
    g = 8;
    OK(clSetKernelArg(k, 0, sizeof a, &a));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &g, NULL, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, a, CL_TRUE, 0, 32, out, 0, NULL, NULL));
    for (bad = i = 0; i < 8; i++) bad += out[i] != "\3\1\4\1"[i & 3] * 1000 + "abcd"[(i & 1) * 2 + (i >> 1 & 1)];
    IS(bad, 0);
    clReleaseKernel(k); clReleaseMemObject(a);
    /* more work-groups than one command can start */
    a = buffer(TALL * 2 * 4, NULL);
    k = kernel(p, "where");
    OK(clSetKernelArg(k, 0, sizeof a, &a));
    e = clEnqueueNDRangeKernel(Q, k, 2, NULL, g2, one, 0, NULL, NULL);
    if (!e) e = clEnqueueReadBuffer(Q, a, CL_TRUE, 0, TALL * 2 * 4, u, 0, NULL, NULL);
    { char s[64] = ""; clGetDeviceInfo(D, CL_DRIVER_VERSION, sizeof s, s, NULL); if (!strncmp(s, "CUDA", 4)) goto skip; } /* it has a limit of 65535 */
    OK(e);
    for (bad = i = 0; i < TALL * 2; i++) bad += u[i] != (cl_uint)(i / 2 * 3 + i % 2);
    IS(bad, 0);
skip:
    clReleaseKernel(k); clReleaseMemObject(a);
    /* transfers in several parts, from odd places */
    for (i = 0; i < BIG; i++) x[i] = (char)(i * 7 + (i >> 12));
    a = buffer(BIG, NULL); b = buffer(BIG, NULL);
    OK(clEnqueueWriteBuffer(Q, a, CL_FALSE, 3, BIG - 3, x + 3, 0, NULL, NULL));
    OK(clEnqueueWriteBuffer(Q, a, CL_FALSE, 0, 3, x, 0, NULL, NULL));
    OK(clEnqueueCopyBuffer(Q, a, b, 1, 5, BIG - 5, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 5, BIG - 5, y, 0, NULL, NULL));
    CHECK(!memcmp(y, x + 1, BIG - 5));
    /* fills of any size, on the device's copy */
    for (ps = 1; ps <= 128; ps *= 2) {
        size_t off = ps * 3, n = (BIG / 2 / ps - 5) * ps, j;
        char pat[128];
        for (j = 0; j < ps; j++) pat[j] = (char)(j * 11 + ps);
        OK(clEnqueueFillBuffer(Q, a, pat, ps, off, n, 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, a, CL_TRUE, 0, BIG, y, 0, NULL, NULL));
        for (bad = 0, j = 0; j < BIG; j++) { char want = j >= off && j < off + n ? pat[j % ps] : x[j]; bad += y[j] != want; x[j] = y[j]; }
        IS(bad, 0);
    }
    clReleaseMemObject(a); clReleaseMemObject(b); clReleaseProgram(p);
    free(x); free(y); free(u);
}

int main(void) {
    cl_program p;
    cl_kernel add;
    start();
    p = build(src, NULL);
    add = kernel(p, "add");
    t_info(); t_buffers(); t_events(add); 
    OK(clReleaseKernel(add));
    t_programs(p); t_threads(p); t_large(); t_devices();
    OK(clReleaseProgram(p));
    return finish();
}
