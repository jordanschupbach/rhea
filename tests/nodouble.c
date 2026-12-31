/* Devices without double: what our own functions do with float only. Runs with RHEA_NO_DOUBLE=1. */
#include "test.h"

static const char src[] =
"#if defined(cl_khr_fp64) || defined(__opencl_c_fp64)\n#error it says that it has double\n#endif\n"
"#define F(n) kernel void k_##n(global const float *a, global float *o) { size_t i = get_global_id(0); o[i] = n(a[i]); }\n"
"F(erf) F(erfc) F(tgamma) F(lgamma) F(sin) F(cos) F(exp) F(log)\n"
"kernel void signs(global const float *a, global float *o) { int s; size_t i = get_global_id(0); lgamma_r(a[i], &s); o[i] = s; }\n"
"kernel void halves(global const float *a, global half *o) { size_t i = get_global_id(0); vstore_half_rte(a[i], i * 5, o); vstore_half_rtz(a[i], i * 5 + 1, o); vstore_half_rtp(a[i], i * 5 + 2, o); vstore_half_rtn(a[i], i * 5 + 3, o); vstore_half(a[i], i * 5 + 4, o); }\n"
"kernel void ints(global const int *a, global float *o) { size_t i = get_global_id(0); o[i * 6] = convert_float_rtz(a[i]); o[i * 6 + 1] = convert_float_rtp(a[i]); o[i * 6 + 2] = convert_float_rtn(a[i]); o[i * 6 + 3] = convert_float_rtz((uint)a[i]); o[i * 6 + 4] = convert_float_rtp((uint)a[i]); o[i * 6 + 5] = 0.1 * a[i]; }\n"
"kernel void say(float x) { printf(\"%.6f %g %v2g %g %g\\n\", x, -x * 2, (float2)(x, 0.5f), 1 / (x - x), 1.0e-30f); }\n";
enum { N = 20000 };
static cl_program p;

static double gap(double w) { /* the distance of floats at w */
    int e;
    if (w == 0) return 0x1p-149;
    frexp(w, &e);
    return ldexp(1, e - 24 < -149 ? -149 : e - 24);
}

static void function(const char *name, double (*f)(double), double ulps, double from, double to, double slack) {
    static float a[N], o[N];
    char k_[32];
    cl_mem ma, mo = buffer(sizeof o, NULL);
    cl_kernel k;
    size_t n = N;
    int i, bad = 0;
    double worst = 0, at = 0;
    for (i = 0; i < N; i++) a[i] = (float)(from + (to - from) * i / (N - 1));
    a[0] = NAN;
    ma = buffer(sizeof a, a);
    sprintf(k_, "k_%s", name);
    k = kernel(p, k_);
    OK(clSetKernelArg(k, 0, sizeof ma, &ma)); OK(clSetKernelArg(k, 1, sizeof mo, &mo));
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
    CHECK(o[0] != o[0]);
    for (i = 1; i < N; i++) {
        double w = f(a[i]), e;
        if (isinf((float)w) || w != w) { bad += !(w != w ? o[i] != o[i] : o[i] == (float)w || (fabsf(o[i]) > 3.4e38f)); continue; }
        if (fabs(w) < 0x1p-126 && (o[i] == 0 || flush)) continue;
        e = fmax(fabs(o[i] - w) - slack, 0) / gap(w);
        if (!(e <= worst)) { worst = e; at = a[i]; }
    }
    if (bad || !(worst <= ulps)) printf("  %s: %d wrong, %.1f ulp at %.9g\n", name, bad, worst, at);
    CHECK(!bad && worst <= ulps);
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k));
}

int main(void) {
    static cl_int ia[6] = {0, 16777217, -16777217, 2147483647, -2147483647 - 1, 100000001};
    static const float ha[8] = {1.00048828125f, 65520.0f, 1e-7f, -3.0000001e-8f, 2.9802322e-8f, 100000.0f, -0.0f, 5.9e-5f};
    static const unsigned short hw[8][3] = {{0x3c00, 0x3c00, 0x3c01}, {0x7c00, 0x7bff, 0x7c00}, {2, 1, 2}, {0x8001, 0x8000, 0x8000}, {0, 0, 1}, {0x7c00, 0x7bff, 0x7c00}, {0x8000, 0x8000, 0x8000}, {0x3de, 0x3dd, 0x3de}};
    float o[36];
    unsigned short h[40];
    cl_device_fp_config c = 1;
    const char *bad = "kernel void f(global double *a) { a[0] = 1; }";
    char text[4096];
    cl_mem m, mo;
    cl_kernel k;
    cl_int e;
    size_t n, i;
    int j;
    cl_program q;
    start();
    OK(clGetDeviceInfo(D, CL_DEVICE_DOUBLE_FP_CONFIG, sizeof c, &c, NULL)); IS(c, 0);
    p = build(src, "");
    function("erf", erf, 16, -5, 5, 0); function("erf", erf, 16, -1e-3, 1e-3, 0); function("erfc", erfc, 16, -5, 10, 0);
    function("tgamma", tgamma, 16, -36.003, 36, 0); function("tgamma", tgamma, 16, -2, 3, 0); function("tgamma", tgamma, 16, -1e-5, 1e-5, 0);
    function("lgamma", lgamma, 16, -20.003, 40, 2e-6); function("lgamma", lgamma, 16, 0.01, 4, 1e-6); function("lgamma", lgamma, 16, 1e5, 1e12, 0);
    function("sin", sin, 4, -1e9, 1e9, 0); function("cos", cos, 4, -1e30, 1e30, 0); function("sin", sin, 4, -100, 100, 0); function("exp", exp, 3, -80, 80, 0); function("log", (double (*)(double))log, 3, 1e-3, 1e3, 0);

    m = buffer(sizeof ha, ha); mo = buffer(sizeof h + 8, NULL);
    k = kernel(p, "halves"); OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clSetKernelArg(k, 1, sizeof mo, &mo));
    n = 8; OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof h, h, 0, NULL, NULL));
    for (i = 0; i < 8; i++) { /* to nearest, to zero, away from it */
        int neg = hw[i][0] >> 15;
        IS(h[i * 5], hw[i][0]); IS(h[i * 5 + 1], i == 3 ? 0x8000 : hw[i][1]); IS(h[i * 5 + 4], hw[i][0]);
        if (i != 3) { IS(h[i * 5 + 2], neg ? hw[i][1] : hw[i][2]); IS(h[i * 5 + 3], neg ? hw[i][2] : hw[i][1]); } else { IS(h[17], 0x8000); IS(h[18], 0x8001); }
    }
    OK(clReleaseKernel(k)); OK(clReleaseMemObject(m)); OK(clReleaseMemObject(mo));

    m = buffer(sizeof ia, ia); mo = buffer(sizeof o, NULL);
    k = kernel(p, "ints"); OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clSetKernelArg(k, 1, sizeof mo, &mo));
    n = 6; OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
    for (i = 0; i < 6; i++) for (j = 0; j < 5; j++) {
        double x = j < 3 ? (double)ia[i] : (double)(cl_uint)ia[i];
        float r = (float)x;
        if ((j == 0 || j == 3) && fabs(r) > fabs(x)) r = nextafterf(r, 0);
        if ((j == 1 || j == 4) && r < x) r = nextafterf(r, INFINITY);
        if (j == 2 && r > x) r = nextafterf(r, -INFINITY);
        if (o[i * 6 + (size_t)j] != r) printf("  int %d, way %d: %.9g, not %.9g\n", (int)ia[i], j, o[i * 6 + (size_t)j], r);
        CHECK(o[i * 6 + (size_t)j] == r);
    }
    OK(clReleaseKernel(k)); OK(clReleaseMemObject(m)); OK(clReleaseMemObject(mo));

    k = kernel(p, "say"); { float x = 1.5f; OK(clSetKernelArg(k, 0, 4, &x)); }
    n = 1;
    { /* printf goes to stdout */
        FILE *t = tmpfile();
        char s[200] = "";
        int keep;
        fflush(stdout); keep = dup(1); dup2(fileno(t), 1);
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clFinish(Q));
        fflush(stdout); dup2(keep, 1); close(keep);
        rewind(t); if (!fgets(s, sizeof s, t)) s[0] = 0; fclose(t);
        if (strcmp(s, "1.500000 -3 1.5,0.5 inf 1e-30\n")) printf("  printf: %s", s);
        CHECK(!strcmp(s, "1.500000 -3 1.5,0.5 inf 1e-30\n"));
    }
    OK(clReleaseKernel(k));

    q = clCreateProgramWithSource(C, 1, &bad, NULL, &e); OK(e);
    IS(clBuildProgram(q, 1, &D, "", NULL, NULL), CL_BUILD_PROGRAM_FAILURE);
    OK(clGetProgramBuildInfo(q, D, CL_PROGRAM_BUILD_LOG, sizeof text, text, NULL)); CHECK(strstr(text, "no double") != NULL);
    OK(clReleaseProgram(q)); OK(clReleaseProgram(p));
    return finish();
}
