/* Programs in SPIR-V: two modules made here word by word, one with a function
   that the other needs, specialization constants, and damaged copies. */
#include "test.h"
#include <stdarg.h>

typedef struct { uint32_t w[2048]; int n; } Module;
static Module *M;
static void word(uint32_t x) { M->w[M->n++] = x; }
static void op(int code, int n, ...) {
    va_list ap;
    word((uint32_t)(n + 1) << 16 | (uint32_t)code);
    va_start(ap, n);
    while (n-- > 0) word(va_arg(ap, uint32_t));
    va_end(ap);
}
static void ops(int code, int n, uint32_t a, uint32_t b, uint32_t c, const char *s, int last) { /* n operands, a string, and one more if last >= 0 */
    int len = (int)strlen(s) / 4 + 1, i;
    word((uint32_t)(1 + n + len + (last >= 0)) << 16 | (uint32_t)code);
    if (n > 0) word(a);
    if (n > 1) word(b);
    if (n > 2) word(c);
    for (i = 0; i < len; i++) { uint32_t v = 0; memcpy(&v, s + i * 4, strlen(s + i * 4) < 4 ? strlen(s + i * 4) : 4); word(v); }
    if (last >= 0) word((uint32_t)last);
}

enum { /* numbers of results */
    EXT = 1, VOID_, U32, U64, U3, BOOL_, GP, V3P, GID, FTK, FT1, FTW, LP, C0, C1, C3, C7, C31, SPEC, LC0, LC2, LC30, LC32, FTG, C2, SEM,
    F_LOOP = 40, F_TWICE, F_SHIFT, F_WAYS, P0, P1, P2, L0 = 60, V0 = 100, BOUND = 200
};
#define V(n) (V0 + (n))
#define L(n) (L0 + (n))

static void head(void) {
    M->n = 0;
    word(0x07230203); word(0x00010000); word(0); word(BOUND); word(0);
    op(17, 1, 4); op(17, 1, 5); op(17, 1, 6); op(17, 1, 11);     /* Addresses, Linkage, Kernel, Int64 */
    ops(11, 1, EXT, 0, 0, "OpenCL.std", -1);
    op(14, 2, 2, 2);                                              /* 64 bits, OpenCL */
}
static void types(void) {
    op(19, 1, VOID_); op(21, 3, U32, 32, 0); op(21, 3, U64, 64, 0); op(20, 1, BOOL_); op(23, 3, U3, U64, 3);
    op(32, 3, GP, 5, U32); op(32, 3, LP, 4, U32); op(32, 3, V3P, 1, U3);
    op(33, 3, FTK, VOID_, GP); op(33, 3, FT1, U32, U32); op(33, 4, FTW, VOID_, GP, LP); op(33, 4, FTG, VOID_, GP, GP);
    op(43, 3, U32, C0, 0); op(43, 3, U32, C1, 1); op(43, 3, U32, C3, 3); op(43, 3, U32, C7, 7); op(43, 3, U32, C31, 31);
    op(43, 4, U64, LC0, 0, 0); op(43, 4, U64, LC2, 2, 0); op(43, 4, U64, LC30, 30, 0); op(43, 4, U64, LC32, 32, 0);
    op(43, 3, U32, C2, 2); op(43, 3, U32, SEM, 0x110);            /* a work-group; its local memory */
    op(50, 3, U32, SPEC, 5);
    op(59, 3, V3P, GID, 1);
}

static void mainmodule(void) {
    head();
    ops(15, 2, 6, F_LOOP, 0, "loop", GID); ops(15, 2, 6, F_SHIFT, 0, "shift", GID); ops(15, 2, 6, F_WAYS, 0, "ways", GID);
    op(71, 3, GID, 11, 28);                                       /* BuiltIn GlobalInvocationId */
    op(71, 3, SPEC, 1, 77);                                       /* SpecId 77 */
    ops(71, 2, F_TWICE, 41, 0, "twice", 1);                       /* from another module */
    types();
    op(54, 4, U32, F_TWICE, 0, FT1); op(55, 2, U32, V(0)); op(56, 0);

    /* out[i] = twice(0 + 1 + .. + i - 1) + SPEC */
    op(54, 4, VOID_, F_LOOP, 0, FTK); op(55, 2, GP, P0);
    op(248, 1, L(0)); op(61, 3, U3, V(1), GID); op(81, 4, U64, V(2), V(1), 0); op(113, 3, U32, V(3), V(2)); op(249, 1, L(1));
    op(248, 1, L(1)); op(245, 6, U32, V(4), C0, L(0), V(7), L(2)); op(245, 6, U32, V(5), C0, L(0), V(6), L(2));
    op(176, 4, BOOL_, V(8), V(4), V(3)); op(250, 3, V(8), L(2), L(3));
    op(248, 1, L(2)); op(128, 4, U32, V(6), V(5), V(4)); op(128, 4, U32, V(7), V(4), C1); op(249, 1, L(1));
    op(248, 1, L(3)); op(57, 4, U32, V(9), F_TWICE, V(5)); op(128, 4, U32, V(10), V(9), SPEC);
    op(70, 4, GP, V(11), P0, V(2)); op(62, 2, V(11), V(10)); op(253, 0); op(56, 0);

    /* out[i] = in[i] >> 1 (signed); the address is made from (i << 32) >> 30, which a driver got wrong */
    op(54, 4, VOID_, F_SHIFT, 0, FTG); op(55, 2, GP, P1); op(55, 2, GP, P2);
    op(248, 1, L(4)); op(61, 3, U3, V(12), GID); op(81, 4, U64, V(13), V(12), 0); op(196, 4, U64, V(14), V(13), LC32); op(195, 4, U64, V(15), V(14), LC30);
    op(117, 3, U64, V(16), P1); op(128, 4, U64, V(17), V(16), V(15)); op(120, 3, GP, V(18), V(17)); op(61, 3, U32, V(19), V(18));
    op(195, 4, U32, V(20), V(19), C1); op(70, 4, GP, V(21), P2, V(13)); op(62, 2, V(21), V(20)); op(253, 0); op(56, 0);

    /* a loop that is entered in two places and left after a different number of rounds; then the neighbour's result is read */
    op(54, 4, VOID_, F_WAYS, 0, FTW); op(55, 2, GP, V(30)); op(55, 2, LP, V(31));
    op(248, 1, L(5)); op(61, 3, U3, V(32), GID); op(81, 4, U64, V(33), V(32), 0); op(113, 3, U32, V(34), V(33)); op(199, 4, U32, V(35), V(34), C1);
    op(170, 4, BOOL_, V(36), V(35), C0); op(250, 3, V(36), L(6), L(7));
    op(248, 1, L(6)); op(245, 6, U32, V(37), V(34), L(5), V(41), L(7)); op(132, 4, U32, V(38), V(37), C3); op(249, 1, L(7));
    op(248, 1, L(7)); op(245, 6, U32, V(40), V(34), L(5), V(38), L(6)); op(128, 4, U32, V(41), V(40), C7);
    op(199, 4, U32, V(42), V(41), C31); op(176, 4, BOOL_, V(43), V(42), C7); op(250, 3, V(43), L(8), L(6));
    op(248, 1, L(8)); op(199, 4, U32, V(44), V(34), C31); op(70, 4, LP, V(45), V(31), V(44)); op(62, 2, V(45), V(41));
    op(224, 3, C2, C2, SEM);                                      /* the barrier */
    op(128, 4, U32, V(46), V(44), C1); op(199, 4, U32, V(47), V(46), C31); op(70, 4, LP, V(48), V(31), V(47)); op(61, 3, U32, V(49), V(48));
    op(70, 4, GP, V(50), V(30), V(33)); op(62, 2, V(50), V(49)); op(253, 0); op(56, 0);
}
static uint32_t ways(uint32_t i) {
    uint32_t x = i;
    if (!(i & 1)) x *= 3;
    for (;;) { x += 7; if ((x & 31) < 7) return x; x *= 3; }
}

static void library(void) {
    head();
    ops(71, 2, F_TWICE, 41, 0, "twice", 0);
    op(21, 3, U32, 32, 0); op(33, 3, FT1, U32, U32);
    op(54, 4, U32, F_TWICE, 0, FT1); op(55, 2, U32, V(0)); op(248, 1, L(0)); op(128, 4, U32, V(1), V(0), V(0)); op(254, 1, V(1)); op(56, 0);
}

static cl_program load(const Module *m) { cl_int e; cl_program p = clCreateProgramWithIL(C, m->w, (size_t)m->n * 4, &e); MUST(e); return p; }
static cl_program linked(cl_program a, cl_program b) {
    cl_program in[2], p;
    cl_int e;
    in[0] = a; in[1] = b;
    p = clLinkProgram(C, 0, NULL, "", 2, in, NULL, NULL, &e);
    if (e && p) { char log[4000] = ""; clGetProgramBuildInfo(p, D, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL); puts(log); }
    MUST(e);
    return p;
}
static void compiled(cl_program p) {
    cl_int e = clCompileProgram(p, 0, NULL, "", 0, NULL, NULL, NULL, NULL);
    if (e) { char log[4000] = ""; clGetProgramBuildInfo(p, D, CL_PROGRAM_BUILD_LOG, sizeof log, log, NULL); puts(log); }
    MUST(e);
}

static void run(cl_program p, uint32_t spec) {
    enum { N = 64 };
    int32_t in[N], out[N];
    cl_mem a, b = buffer(sizeof out, NULL);
    cl_kernel k;
    size_t n = N, l = 32;
    int i, bad;
    for (i = 0; i < N; i++) in[i] = (i - 30) * 1000003;
    a = buffer(sizeof in, in);
    k = kernel(p, "loop"); OK(clSetKernelArg(k, 0, sizeof b, &b));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL)); OK(clReleaseKernel(k));
    for (bad = i = 0; i < N; i++) bad += (uint32_t)out[i] != (uint32_t)(i * (i - 1)) + spec;
    IS(bad, 0);
    k = kernel(p, "shift"); OK(clSetKernelArg(k, 0, sizeof a, &a)); OK(clSetKernelArg(k, 1, sizeof b, &b));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL)); OK(clReleaseKernel(k));
    for (bad = i = 0; i < N; i++) bad += out[i] != in[i] >> 1;
    IS(bad, 0);
    k = kernel(p, "ways"); OK(clSetKernelArg(k, 0, sizeof b, &b)); OK(clSetKernelArg(k, 1, 32 * 4, NULL));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, &l, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, sizeof out, out, 0, NULL, NULL)); OK(clReleaseKernel(k));
    for (bad = i = 0; i < N; i++) bad += (uint32_t)out[i] != ways((uint32_t)((i & 32) | ((i + 1) & 31)));
    IS(bad, 0);
    OK(clReleaseMemObject(a)); OK(clReleaseMemObject(b));
}

static uint64_t seed = 88172645463325252ull;
static unsigned rnd(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)(seed >> 20) % n; }

int main(void) {
    static Module m, lib, bad;
    cl_program a, b, c;
    cl_uint spec = 1000;
    size_t n;
    cl_int e;
    int i, j, good = 0;
    char ver[256] = "";
    start();
    (void)build;
    M = &m; mainmodule(); M = &lib; library();

    OK(clGetDeviceInfo(D, CL_DEVICE_IL_VERSION, sizeof ver, ver, NULL));
    CHECK(strstr(ver, "SPIR-V_1.0") != NULL);
    a = load(&m); b = load(&lib);
    OK(clGetProgramInfo(a, CL_PROGRAM_IL, 0, NULL, &n)); IS(n, m.n * 4);
    OK(clGetProgramInfo(a, CL_PROGRAM_IL, sizeof bad.w, bad.w, NULL)); CHECK(!memcmp(bad.w, m.w, n));
    OK(clGetProgramInfo(a, CL_PROGRAM_SOURCE, 0, NULL, &n)); CHECK(n <= 1);
    compiled(a); compiled(b);
    c = linked(a, b); run(c, 5); OK(clReleaseProgram(c));

    IS(clSetProgramSpecializationConstant(a, 78, sizeof spec, &spec), CL_INVALID_SPEC_ID);
    IS(clSetProgramSpecializationConstant(a, 77, 1, &spec), CL_INVALID_VALUE);
    OK(clSetProgramSpecializationConstant(a, 77, sizeof spec, &spec));
    compiled(a);
    c = linked(a, b); run(c, 1000); OK(clReleaseProgram(c));
    IS(clBuildProgram(a, 0, NULL, "", NULL, NULL), CL_BUILD_PROGRAM_FAILURE); /* it needs the other one */
    OK(clReleaseProgram(a)); OK(clReleaseProgram(b));

    CHECK(!clCreateProgramWithIL(C, "not a module", 12, &e)); IS(e, CL_INVALID_VALUE);
    for (i = 0; i < 300; i++) { /* whatever is in it, there must be an answer */
        bad = m;
        for (j = (int)rnd(3) + 1; j--; ) { int at = (int)rnd((unsigned)m.n - 5) + 5; bad.w[at] = rnd(2) ? rnd(300) : bad.w[at] ^ 1u << rnd(32); }
        a = clCreateProgramWithIL(C, bad.w, (size_t)m.n * 4, &e);
        if (!a) continue;
        good += clCompileProgram(a, 0, NULL, "", 0, NULL, NULL, NULL, NULL) == 0;
        OK(clReleaseProgram(a));
    }
    CHECK(good < 300);
    return finish();
}
