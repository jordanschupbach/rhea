/* Sums of elements that lie near each other, in every order, with the work-items one or several elements apart: what compilers
   like to read and write together. Each kernel is compared with a plain loop. */
#include "test.h"

enum { N = 96, NK = 40, EDGE = 12, MOST = 2 * (4 * N + 2 * EDGE) };
typedef struct { int n, stride, at[6], w[6], stores, to[3], way; } Case;
static unsigned seed = 7;
static int pick(int n) { seed = seed * 1664525u + 1013904223u; return (int)((seed >> 8) % (unsigned)n); }

static const struct { const char *name; int size; } types[] = {{"int", 4}, {"float", 4}, {"double", 8}, {"long", 8}, {"short", 2}, {"uchar", 1}};
static double get_(int t, const void *p, int i) { return t == 0 ? ((const int *)p)[i] : t == 1 ? ((const float *)p)[i] : t == 2 ? ((const double *)p)[i] : t == 3 ? (double)((const long *)p)[i] : t == 4 ? ((const short *)p)[i] : ((const unsigned char *)p)[i]; }
static void put_(int t, void *p, int i, double v) { switch (t) { case 0: ((int *)p)[i] = (int)v; break; case 1: ((float *)p)[i] = (float)v; break; case 2: ((double *)p)[i] = v; break; case 3: ((long *)p)[i] = (long)v; break; case 4: ((short *)p)[i] = (short)v; break; default: ((unsigned char *)p)[i] = (unsigned char)v; } }

static void test_type(int t) {
    static Case c[NK];
    static char text[NK * 900];
    static double in[MOST], got[MOST], want[MOST]; /* room for any type */
    size_t global = N, local = 16, o = 0, bytes = (size_t)MOST * 8;
    cl_program p;
    cl_mem a, b;
    int k, i, j, s;
    if (types[t].name[0] == 'd') o += (size_t)sprintf(text + o, "#pragma OPENCL EXTENSION cl_khr_fp64 : enable\n");
    for (k = 0; k < NK; k++) {
        Case *q = &c[k];
        q->n = 2 + pick(5); q->stride = k < NK / 2 ? 1 : 1 + pick(4); q->way = pick(3); q->stores = 1 + pick(q->stride < 3 ? q->stride : 3);
        for (j = 0; j < q->n; j++) { q->at[j] = j && pick(2) ? q->at[j - 1] + 1 - 2 * pick(2) * pick(2) : pick(7) - 3; q->w[j] = 1 + pick(3); if (q->at[j] > EDGE - 4) q->at[j] = 0; }
        for (j = 0; j < q->stores; j++) q->to[j] = j;
        /* the place: known to go up by the stride, or through memory, so that it only turns out at run time; or only some items take part */
        o += (size_t)sprintf(text + o, "kernel void k%d(global const %s *v, global %s *y, global const int *g) { %s i = %s * %d + %d; %s%s r = ", k, types[t].name, types[t].name, k % 4 ? "ulong" : "int", q->way == 1 ? "g[get_global_id(0)]" : "get_global_id(0)", q->stride, EDGE,
            q->way == 2 ? "if (get_global_id(0) % 5 != 2) { " : "", types[t].name);
        for (j = 0; j < q->n; j++) o += (size_t)sprintf(text + o, "%s%d * v[i + %d]", j ? " + " : "", q->w[j], q->at[j]);
        o += (size_t)sprintf(text + o, ";");
        for (s = 0; s < q->stores; s++) o += (size_t)sprintf(text + o, " y[i + %d] = r + %d;", q->to[s], s);
        o += (size_t)sprintf(text + o, "%s }\n", q->way == 2 ? " }" : "");
    }
    p = build(text, "");
    for (i = 0; i < MOST; i++) put_(t, in, i, pick(types[t].size == 1 ? 8 : 100));
    a = buffer(bytes, in); b = buffer(bytes, NULL);
    { int id[N]; cl_mem g; for (i = 0; i < N; i++) id[i] = i; g = buffer(sizeof id, id);
      for (k = 0; k < NK; k++) {
        const Case *q = &c[k];
        char name[16];
        cl_kernel f;
        int bad = 0, at = 0;
        sprintf(name, "k%d", k);
        f = kernel(p, name);
        memset(got, 0, sizeof got); memset(want, 0, sizeof want);
        OK(clEnqueueWriteBuffer(Q, b, CL_TRUE, 0, bytes, got, 0, NULL, NULL));
        OK(clSetKernelArg(f, 0, sizeof a, &a)); OK(clSetKernelArg(f, 1, sizeof b, &b)); OK(clSetKernelArg(f, 2, sizeof g, &g));
        OK(clEnqueueNDRangeKernel(Q, f, 1, NULL, &global, &local, 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, bytes, got, 0, NULL, NULL));
        for (i = 0; i < N; i++) if (q->way != 2 || i % 5 != 2) {
            double r = 0;
            int e = i * q->stride + EDGE;
            for (j = 0; j < q->n; j++) r += q->w[j] * get_(t, in, e + q->at[j]);
            for (s = 0; s < q->stores; s++) put_(t, want, e + q->to[s], r + s);
        }
        for (i = 0; i < (int)(bytes / (size_t)types[t].size); i++) if (get_(t, got, i) != get_(t, want, i) && !bad++) at = i;
        checks++;
        if (bad) {
            failures++;
            if (failures < 20) { printf("%s, %d apart, way %d, %d stores:", types[t].name, q->stride, q->way, q->stores); for (j = 0; j < q->n; j++) printf(" %d*[%d]", q->w[j], q->at[j]); printf(": %d wrong, the first %d is %g, not %g\n", bad, at, get_(t, got, at), get_(t, want, at)); }
        }
        clReleaseKernel(f);
      }
      clReleaseMemObject(g); }
    clReleaseMemObject(a); clReleaseMemObject(b); clReleaseProgram(p);
}

int main(void) {
    cl_device_fp_config dbl = 0;
    int t, round;
    start();
    clGetDeviceInfo(D, CL_DEVICE_DOUBLE_FP_CONFIG, sizeof dbl, &dbl, NULL);
    for (round = 0; round < 4; round++) for (t = 0; t < 6; t++) if (t != 2 || dbl) test_type(t);
    return finish();
}
