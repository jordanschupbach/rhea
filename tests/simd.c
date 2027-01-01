/* What is hard when work-items run in step: branches that they take differently, loops
   that they leave at different times, private arrays, barriers, odd group sizes. On the
   CPU it also checks that they do run in step, unless RHEA_SIMD is set. */
#include "test.h"

/* Both halves of a pair, which are read and written together. */
#define PAIRS(NAME, T2, T, OP) \
"kernel void near" NAME "(global const " T2 " *x, global " T2 " *y, uint n) { size_t i = get_global_id(0); " T2 " v = x[i], w = x[i + n]; y[i] = (" T2 ")(v.y " OP " w.x, w.y); }\n" \
"kernel void far" NAME "(global const " T2 " *x, global " T2 " *y, uint n) { uint i = get_global_id(0); " T2 " v = x[(i * 7) % 1000]; y[(i * 3) % 1000] = (" T2 ")(v.x, v.y " OP " (" T ")n); }\n" \
"kernel void some" NAME "(global const " T2 " *x, global " T2 " *y, uint n) { size_t i = get_global_id(0); if (i % 3 != n) { " T2 " v = x[i]; if (v.x > (" T ")20) y[i] = v.yx; else y[999 - i].y = v.x; } }\n" \
"kernel void over" NAME "(global " T2 " *x, global " T2 " *y, uint n) { size_t i = get_global_id(0); " T2 " v = x[i]; v += v.yx; x[i] = v; y[i].y = x[i].y; y[i].x = x[i].x; }\n"

static const char src[] =
"kernel void branches(global const int *x, global int *y) {\n"
"  int i = get_global_id(0), v = x[i], r = 0;\n"
"  if (v & 1) { if (v & 2) r = v * 3; else r = v - 7; } else if (v > 500) { r = v / 3; } else r = -v;\n"
"  switch (v % 5) { case 0: r += 100; break; case 1: r ^= 0x55; case 2: r += 7; break; default: r -= v % 7; }\n"
"  y[i] = r; }\n"
"kernel void loops(global const int *x, global int *y) {\n"
"  int i = get_global_id(0), n = x[i], s = 0, j, k;\n"
"  for (j = 0; j < n; j++) { if (j % 3 == 1) continue; if (s > 5000) break; for (k = 0; k < (j & 3); k++) s += j * k + i; s++; }\n"
"  while (n > 1) { n = n & 1 ? 3 * n + 1 : n / 2; s++; }\n"
"  y[i] = s + j; }\n"
"kernel void arrays(global const int *x, global int *y, uint n) {\n"
"  uint i = get_global_id(0), j; int a[8]; char b[12]; long c[4];\n"
"  for (j = 0; j < 8; j++) a[j] = x[(i + j) % n]; for (j = 0; j < 12; j++) b[j] = (char)(a[j & 7] >> (j & 3)); for (j = 0; j < 4; j++) c[j] = (long)a[j] * a[7 - j];\n"
"  a[x[i] & 7] += 1000; y[i] = a[0] + a[x[i] >> 1 & 7] + b[x[i] % 12] + (int)c[x[i] & 3]; }\n"
"typedef struct { char t; float f; short s[3]; } S;\n"
"kernel void structs(global const S *p, global S *q, global const ushort *w, global uchar *o) {\n"
"  size_t i = get_global_id(0); S v = p[i]; S *r = &v; r->f = r->f * 2 + r->t; r->s[i % 3] += w[i]; q[i] = v; o[i] = (uchar)(w[i] >> 3); }\n"
"kernel void sums(global const int *x, global int *y, local int *t) {\n" /* the shape of most reductions, and scans */
"  uint l = get_local_id(0), L = get_local_size(0), s; int a = 0; uint i;\n"
"  for (i = l; i < 1000; i += L) a += x[i];\n"
"  t[l] = a; barrier(CLK_LOCAL_MEM_FENCE);\n"
"  for (s = 1; s < L; s *= 2) { int v = l >= s ? t[l - s] : 0; barrier(CLK_LOCAL_MEM_FENCE); t[l] += v; barrier(CLK_LOCAL_MEM_FENCE); }\n"
"  y[get_global_id(0)] = t[l] + a * 1000003; }\n"
PAIRS("f", "float2", "float", "+") PAIRS("d", "double2", "double", "+") PAIRS("i", "int2", "int", "^") PAIRS("l", "long2", "long", "^")
"kernel void twos(global const int *x, global int *y, uint n) {\n" /* by powers of 2: of the group, and of the lane */
"  uint g = get_group_id(0) * 77 + n, i = get_global_id(0), v = (uint)x[i]; ulong w = (ulong)g * 123456789012345ul, z = (ulong)v * 98765432109ul; int s = x[i] - 300, h = (int)g - 5000;\n"
"  y[i] = (int)(g / 16 + g % 8 * 32 + v / 64 + v % 32 * 4096 + v / 1 + v % 1 + (uint)(w / 1024 + w % 65536 * 4) + (uint)(z / 4096 + z % 128 * 16) + (uint)(z / 0x80000000ul) + v / 0x80000000u + v % 0x80000000u) + s / 8 + s % 8 + h / 16 + h % 4 + s * 8 + h * 2; }\n"
"kernel void complexes(global const float2 *x, global float2 *y, global const double2 *z, global double2 *w, int step) {\n"
"  int i = get_global_id(0); float2 a = x[i], b = x[i * step]; y[i] = (float2)(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); w[i] = z[i].yx * 2; }\n"
"kernel void counts(global const int *x, volatile global int *h, volatile local int *t, global int *y) {\n"
"  int v = x[get_global_id(0)]; if (get_local_id(0) == 0) *t = 0; barrier(CLK_LOCAL_MEM_FENCE);\n"
"  if (v & 1) atomic_inc(&h[v & 15]); else atomic_max(&h[16], v); atomic_add(t, v); barrier(CLK_LOCAL_MEM_FENCE); y[get_global_id(0)] = *t; }\n"
"kernel void wide(global const long *x, global long *y) {\n"
"  size_t i = get_global_id(0); long v = x[i]; ulong u = (ulong)v; double d = v; float f = v;\n"
"  y[i] = (v / 1001 + v % 17) ^ (long)(u / 77) ^ mul_hi(v, 0x123456789abcdefL) ^ (long)clz(u) ^ (long)popcount(u) << 9 ^ (v >> 5) ^ (long)(d * 0.5) ^ (long)f ^ (v < 0 ? 1 : 2); }\n"
"kernel void planes(global int *y) { size_t a = get_global_id(0), b = get_global_id(1), c = get_global_id(2);\n"
"  y[(c * get_global_size(1) + b) * get_global_size(0) + a] = (int)(get_local_id(0) + 10 * get_local_id(1) + 100 * get_local_id(2) + 1000 * get_group_id(0)); }\n";

enum { N = 1000 };
static int has_avx512(void) { /* what the back end needs */
    char line[8192]; int r = 0; FILE *f = fopen("/proc/cpuinfo", "r");
    while (f && !r && fgets(line, sizeof line, f)) if (!strncmp(line, "flags", 5)) { r = strstr(line, "avx512f") && strstr(line, "avx512dq") && strstr(line, "avx512bw") && strstr(line, "avx512vl") && strstr(line, "avx512_vpopcntdq") && strstr(line, "bmi2"); break; }
    if (f) fclose(f);
    return r;
}
static cl_long mulhi(cl_long a, cl_long b) {
    cl_ulong x = (cl_ulong)a, y = (cl_ulong)b, xl = (cl_uint)x, xh = x >> 32, yl = (cl_uint)y, yh = y >> 32, t = xl * yl, u = xh * yl + (t >> 32), v = xl * yh + (cl_uint)u;
    return (cl_long)(xh * yh + (u >> 32) + (v >> 32) - (a < 0 ? y : 0) - (b < 0 ? x : 0));
}
typedef struct { signed char t; float f; short s[3]; } S;
static int x[N], y[N], want[N];

static void go(cl_kernel k, size_t local) { size_t n = N; OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, local ? &local : NULL, 0, NULL, NULL)); }
static void args(cl_kernel k, int n, const cl_mem *m) { int i; for (i = 0; i < n; i++) OK(clSetKernelArg(k, (cl_uint)i, sizeof *m, &m[i])); }
static void compare(const char *name, cl_mem m, size_t local) {
    int i, bad = 0;
    OK(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, sizeof y, y, 0, NULL, NULL));
    for (i = 0; i < N; i++) if (y[i] != want[i] && !bad++) printf("%s, groups of %d: at %d %d, not %d\n", name, (int)local, i, y[i], want[i]);
    checks++; failures += bad > 0;
}

static int races(int i) { int j = 999 - i; return i % 3 != 1 && j % 3 != 1; } /* two work-items may write the second half of element i */

/* Elements next to each other, at the same distance for each work-item: whole blocks of them
   are read and written, and turned around in registers. n elements of size sz, `apart` from
   item to item; what is between the blocks must stay as it is. The third kernel does what
   Fourier transforms do: fill a private array, and write it out in blocks. */
static void blocks(void) {
    static const struct { const char *t; int sz, n, apart; } c[] = {
        {"int", 4, 4, 4}, {"int", 4, 4, 5}, {"int", 4, 8, 8}, {"int", 4, 8, 11}, {"int", 4, 16, 16}, {"int", 4, 16, 40}, {"int", 4, 13, 16}, {"int", 4, 24, 24}, {"int", 4, 3, 3},
        {"long", 8, 2, 3}, {"long", 8, 4, 4}, {"long", 8, 8, 8}, {"long", 8, 8, 21}, {"long", 8, 11, 12}, {"short", 2, 8, 8}, {"int2", 4, 16, 64}, {"int2", 4, 8, 10}, {"long2", 8, 8, 64}};
    static const size_t locals[] = {16, 48, 7};
    enum { ITEMS = 336 };
    size_t t, l;
    int i, j, k, dir;
    for (t = 0; t < sizeof c / sizeof *c; t++) {
        int pair = strchr(c[t].t, '2') != NULL, n = c[t].n, apart = c[t].apart, total = ITEMS * apart + 8, step = n % 5 ? 5 : 7;
        char *s = malloc(20000), *q = s;
        cl_long *in = malloc((size_t)total * 8), *out = malloc((size_t)total * 8);
        void *raw = malloc((size_t)total * 8);
        cl_program p;
        cl_mem v[2];
        for (dir = 0; dir < 2; dir++) { /* 1: written in another order */
            q += sprintf(q, "kernel void k%d(global const %s *x, global %s *y) { size_t i = get_global_id(0) * %d;\n", dir, pair ? (c[t].sz == 4 ? "int" : "long") : c[t].t, pair ? (c[t].sz == 4 ? "int" : "long") : c[t].t, apart);
            for (j = 0; j < n; j++) q += sprintf(q, "%s v%d = x[i + %d];\n", c[t].sz == 8 ? "long" : c[t].sz == 4 ? "int" : "short", j, 3 + (dir ? n - 1 - j : j));
            for (j = 0; j < n; j++) q += sprintf(q, "%s w%d = v%d * 3 + %d;\n", c[t].sz == 8 ? "long" : c[t].sz == 4 ? "int" : "short", j, j, j);
            for (j = 0; j < n; j++) { k = dir ? j * step % n : j; q += sprintf(q, "y[i + %d] = w%d;\n", 3 + k, k); }
            q += sprintf(q, "}\n");
        }
        /* n is a multiple of 8 for pairs: elements of the private array are pairs */
        if (pair) {
            q += sprintf(q, "kernel void k2(global const %s *x, global %s *y) { ulong i = get_global_id(0), g = get_group_id(0), b, at = i * %d; %s a[%d];\n", c[t].t, c[t].t, apart / 2, c[t].t, n / 2);
            q += sprintf(q, "for (b = 0; b < %d; b++) for (ulong e = 0; e < 2; e++) a[b + e * %d] = x[at + b + e * %d] * 3 - (int)g;\n", n / 4, n / 4, n / 4);
            q += sprintf(q, "for (b = 0; b < %d; b += 4) { %s p0 = a[b], p1 = a[b + 1], p2 = a[b + 2], p3 = a[b + 3]; y[at + b] = p0; y[at + (b + 1)] = p1; y[at + b + 2] = p2; y[at + (b + 4) - 1] = p3; } }\n", n / 2, c[t].t);
        }
        p = build(s, "");
        for (i = 0; i < total; i++) in[i] = (i * 2654435761ll) >> 7;
#define PUT(i, x) (c[t].sz == 8 ? (void)(((cl_long *)raw)[i] = (x)) : c[t].sz == 4 ? (void)(((int *)raw)[i] = (int)(x)) : (void)(((short *)raw)[i] = (short)(x)))
#define GET(i) (c[t].sz == 8 ? ((cl_long *)raw)[i] : c[t].sz == 4 ? ((int *)raw)[i] : ((short *)raw)[i])
        for (i = 0; i < total; i++) PUT(i, in[i]);
        for (i = 0; i < total; i++) in[i] = GET(i);
        v[0] = buffer((size_t)(total * c[t].sz), raw);
        for (dir = 0; dir < 2 + pair; dir++) for (l = 0; l < 3; l++) {
            char name[8];
            cl_kernel f;
            size_t g = ITEMS;
            int bad = 0;
            sprintf(name, "k%d", dir);
            f = kernel(p, name);
            for (i = 0; i < total; i++) { PUT(i, -5 - i); out[i] = GET(i); }
            v[1] = buffer((size_t)(total * c[t].sz), raw);
            for (i = 0; i < ITEMS; i++) for (j = 0; j < n; j++) {
                if (dir < 2) out[i * apart + 3 + j] = in[i * apart + 3 + (dir ? n - 1 - j : j)] * 3 + j;
                else out[i * apart + j] = in[i * apart + j] * 3 - i / (int)locals[l];
            }
            for (i = 0; i < total; i++) { PUT(i, out[i]); out[i] = GET(i); }
            args(f, 2, v);
            OK(clEnqueueNDRangeKernel(Q, f, 1, NULL, &g, &locals[l], 0, NULL, NULL));
            OK(clEnqueueReadBuffer(Q, v[1], CL_TRUE, 0, (size_t)(total * c[t].sz), raw, 0, NULL, NULL));
            for (i = 0; i < total; i++) if (GET(i) != out[i] && !bad++) printf("%d of %s, %d apart, kernel %d, groups of %d: at %d %lld, not %lld\n", n, c[t].t, apart, dir, (int)locals[l], i, (long long)GET(i), (long long)out[i]);
            IS(bad, 0);
            clReleaseMemObject(v[1]); clReleaseKernel(f);
        }
#undef PUT
#undef GET
        clReleaseMemObject(v[0]); clReleaseProgram(p);
        free(s); free(in); free(out); free(raw);
    }
}

/* Addresses with constants in them, which move into the instructions: that must not change numbers of 32 bits that wrap around. */
static const char wrapsrc[] =
"kernel void wraps(global const int *x, global int *y, uint n, int m) { size_t i = get_global_id(0); uint u = (uint)i; int s = (int)i; int a[16]; ulong b = i & 7;\n"
"  for (int j = 0; j < 16; j++) a[j] = x[j] + s;\n"
"  int r = x[(u + 0xfffffff0u) + 16u] + x[(u - n) + n] * 3 + x[((u + 1u) * 2u - 2u) / 2u] * 5;\n"
"  r += a[b] * 7 + a[b + 1] * 11 + a[(b + 2) * 2 - b - 2] * 13 + a[8 + b] * 17 + a[15 - b] * 19 + x[((i + 3) << 1) - i - i] + x[(i + 1) * 4 - i * 4 + m];\n"
"  y[i] = r; }\n";
static void wraps(cl_mem bx, cl_mem by) {
    static const size_t locals[] = {8, 40, 5};
    cl_program p = build(wrapsrc, "");
    cl_uint n = 4000000000u;
    int i, m = -3, t;
    for (t = 0; t < 3; t++) {
        cl_kernel q = kernel(p, "wraps");
        OK(clSetKernelArg(q, 0, sizeof bx, &bx)); OK(clSetKernelArg(q, 1, sizeof by, &by)); OK(clSetKernelArg(q, 2, 4, &n)); OK(clSetKernelArg(q, 3, 4, &m));
        go(q, locals[t]);
#define A(k) (x[k] + i)
        for (i = 0; i < N; i++) { int b = i & 7; want[i] = x[i] + x[i] * 3 + x[i] * 5 + A(b) * 7 + A(b + 1) * 11 + A(b + 2) * 13 + A(8 + b) * 17 + A(15 - b) * 19 + x[6] + x[1]; }
#undef A
        compare("wraps", by, locals[t]); clReleaseKernel(q);
    }
    clReleaseProgram(p);
}

int main(void) {
    static const size_t locals[] = {1, 4, 8, 20, 40, 125, 200};
    cl_program p;
    cl_mem bx, by, m[4];
    cl_device_type type;
    const char *simd = getenv("RHEA_SIMD");
    size_t t;
    int i, j, k;
    start();
    p = build(src, "");
    for (i = 0; i < N; i++) x[i] = (int)((unsigned)i * 2654435761u >> 22);
    bx = buffer(sizeof x, x); by = buffer(sizeof y, NULL);
    m[0] = bx; m[1] = by;
    OK(clGetDeviceInfo(D, CL_DEVICE_TYPE, sizeof type, &type, NULL));
    if (type == CL_DEVICE_TYPE_CPU && !simd && has_avx512()) {
        static const char *const names[] = {"branches", "loops", "arrays", "structs", "sums", "complexes", "counts", "wide", "planes"};
        for (i = 0; i < 9; i++) {
            cl_kernel q = kernel(p, names[i]);
            size_t w = 0;
            OK(clGetKernelWorkGroupInfo(q, D, CL_KERNEL_PREFERRED_WORK_GROUP_SIZE_MULTIPLE, sizeof w, &w, NULL));
            if (w != 16) printf("%s does not run in step\n", names[i]);
            IS(w, 16);
            clReleaseKernel(q);
        }
    }
    for (t = 0; t < sizeof locals / sizeof *locals; t++) {
        size_t L = locals[t];
        cl_kernel q = kernel(p, "branches");
        args(q, 2, m); go(q, L);
        for (i = 0; i < N; i++) {
            int v = x[i], r = 0;
            if (v & 1) { if (v & 2) r = v * 3; else r = v - 7; } else if (v > 500) r = v / 3; else r = -v;
            switch (v % 5) { case 0: r += 100; break; case 1: r ^= 0x55; /* fall through */ case 2: r += 7; break; default: r -= v % 7; }
            want[i] = r;
        }
        compare("branches", by, L); clReleaseKernel(q);

        q = kernel(p, "loops"); args(q, 2, m); go(q, L);
        for (i = 0; i < N; i++) {
            int n = x[i], s = 0;
            for (j = 0; j < n; j++) { if (j % 3 == 1) continue; if (s > 5000) break; for (k = 0; k < (j & 3); k++) s += j * k + i; s++; }
            while (n > 1) { n = n & 1 ? 3 * n + 1 : n / 2; s++; }
            want[i] = s + j;
        }
        compare("loops", by, L); clReleaseKernel(q);

        q = kernel(p, "arrays"); args(q, 2, m); { cl_uint n = N; OK(clSetKernelArg(q, 2, 4, &n)); } go(q, L);
        for (i = 0; i < N; i++) {
            int a[8]; signed char b[12]; long long c[4];
            for (j = 0; j < 8; j++) a[j] = x[(i + j) % N];
            for (j = 0; j < 12; j++) b[j] = (signed char)(a[j & 7] >> (j & 3));
            for (j = 0; j < 4; j++) c[j] = (long long)a[j] * a[7 - j];
            a[x[i] & 7] += 1000; want[i] = a[0] + a[x[i] >> 1 & 7] + b[x[i] % 12] + (int)c[x[i] & 3];
        }
        compare("arrays", by, L); clReleaseKernel(q);

        q = kernel(p, "sums"); args(q, 2, m); OK(clSetKernelArg(q, 2, L * 4, NULL)); go(q, L);
        for (i = 0; i < N; i++) {
            int l = i % (int)L, a = 0, b = 0;
            for (j = l; j < 1000; j += (int)L) a += x[j];
            for (k = 0; k <= l; k++) for (j = k; j < 1000; j += (int)L) b += x[j];
            want[i] = (int)((unsigned)b + (unsigned)a * 1000003u);
        }
        compare("sums", by, L); clReleaseKernel(q);
        {
            static S a[N], b[N]; static unsigned short w[N]; static unsigned char o[N];
            cl_mem v[4];
            int bad = 0;
            q = kernel(p, "structs");
            for (i = 0; i < N; i++) { a[i].t = (signed char)(i % 50 - 20); a[i].f = (float)i / 4; for (j = 0; j < 3; j++) a[i].s[j] = (short)(i * j); w[i] = (unsigned short)(i * 77); }
            v[0] = buffer(sizeof a, a); v[1] = buffer(sizeof b, NULL); v[2] = buffer(sizeof w, w); v[3] = buffer(sizeof o, NULL);
            args(q, 4, v); go(q, L);
            OK(clEnqueueReadBuffer(Q, v[1], CL_TRUE, 0, sizeof b, b, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, v[3], CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
            for (i = 0; i < N; i++) { bad += b[i].t != a[i].t || b[i].f != a[i].f * 2 + a[i].t || o[i] != (unsigned char)(w[i] >> 3); for (j = 0; j < 3; j++) bad += b[i].s[j] != (short)(a[i].s[j] + (j == i % 3 ? w[i] : 0)); }
            IS(bad, 0);
            for (i = 0; i < 4; i++) clReleaseMemObject(v[i]);
            clReleaseKernel(q);
        }
        {
            static float a[2 * N], b[2 * N]; static double c[2 * N], d[2 * N];
            cl_mem v[4];
            int step = 0, bad = 0;
            q = kernel(p, "complexes");
            for (i = 0; i < 2 * N; i++) { a[i] = (float)(i % 17 - 8); c[i] = i % 23 - 11; }
            v[0] = buffer(sizeof a, a); v[1] = buffer(sizeof b, NULL); v[2] = buffer(sizeof c, c); v[3] = buffer(sizeof d, NULL);
            args(q, 4, v);
            for (step = 0; step < 2; step++) {
                OK(clSetKernelArg(q, 4, 4, &step)); go(q, L);
                OK(clEnqueueReadBuffer(Q, v[1], CL_TRUE, 0, sizeof b, b, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, v[3], CL_TRUE, 0, sizeof d, d, 0, NULL, NULL));
                for (i = 0; i < N; i++) { float *e = &a[2 * i], *f = &a[2 * i * step]; bad += b[2 * i] != e[0] * f[0] - e[1] * f[1] || b[2 * i + 1] != e[0] * f[1] + e[1] * f[0] || d[2 * i] != 2 * c[2 * i + 1] || d[2 * i + 1] != 2 * c[2 * i]; }
            }
            IS(bad, 0);
            for (i = 0; i < 4; i++) clReleaseMemObject(v[i]);
            clReleaseKernel(q);
        }
        {
            int h[17] = {0}, g[17] = {0}, zero = 0;
            cl_mem b = buffer(sizeof h, NULL);
            q = kernel(p, "counts");
            OK(clEnqueueFillBuffer(Q, b, &zero, 4, 0, sizeof h, 0, NULL, NULL));
            OK(clSetKernelArg(q, 0, sizeof bx, &bx)); OK(clSetKernelArg(q, 1, sizeof b, &b)); OK(clSetKernelArg(q, 2, 4, NULL)); OK(clSetKernelArg(q, 3, sizeof by, &by));
            go(q, L);
            for (i = 0; i < N; i++) { if (x[i] & 1) g[x[i] & 15]++; else if (x[i] > g[16]) g[16] = x[i]; for (want[i] = 0, j = i / (int)L * (int)L; j < (i / (int)L + 1) * (int)L; j++) want[i] += x[j]; }
            compare("counts", by, L);
            OK(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, sizeof h, h, 0, NULL, NULL));
            CHECK(!memcmp(h, g, sizeof h));
            clReleaseMemObject(b); clReleaseKernel(q);
        }
    }
    {
        static cl_long a[N], b[N];
        cl_mem v[2];
        cl_kernel q = kernel(p, "wide");
        int bad = 0;
        for (i = 0; i < N; i++) a[i] = (cl_long)((cl_ulong)i * 0x9e3779b97f4a7c15u) >> i % 60;
        v[0] = buffer(sizeof a, a); v[1] = buffer(sizeof b, NULL);
        args(q, 2, v); go(q, 40);
        OK(clEnqueueReadBuffer(Q, v[1], CL_TRUE, 0, sizeof b, b, 0, NULL, NULL));
        for (i = 0; i < N; i++) {
            cl_long s = a[i], r; cl_ulong u = (cl_ulong)s; float f = (float)s;
            r = (s / 1001 + s % 17) ^ (cl_long)(u / 77) ^ mulhi(s, 0x123456789abcdefLL) ^ (u ? __builtin_clzll(u) : 64) ^ (cl_long)__builtin_popcountll(u) << 9 ^ (s >> 5) ^ (cl_long)((double)s * 0.5) ^ (s < 0 ? 1 : 2);
            if (fabsf(f) < 9e18f) r ^= (cl_long)f; else continue;
            if (r != b[i] && !bad++) printf("wide: at %d %llx, not %llx\n", i, (long long)b[i], (long long)r);
        }
        IS(bad, 0);
        clReleaseMemObject(v[0]); clReleaseMemObject(v[1]); clReleaseKernel(q);
    }
#define PAIR(NAME, T, OP) do { \
        static T a[4 * N], b[2 * N], c[2 * N], o[4 * N]; \
        static const char *const names[] = {"near" NAME, "far" NAME, "some" NAME, "over" NAME}; \
        size_t L; cl_uint n; int m; \
        for (L = 1; L <= 40; L = L == 1 ? 8 : L == 8 ? 40 : 100) for (m = 0; m < 4; m++) { \
            cl_mem v[2]; cl_kernel q = kernel(p, names[m]); int bad = 0; \
            n = m == 0 ? N : 1; \
            for (i = 0; i < 4 * N; i++) o[i] = a[i] = (T)(i * 37 % 101); \
            for (i = 0; i < 2 * N; i++) c[i] = b[i] = (T)(-i); \
            v[0] = buffer(sizeof a, a); v[1] = buffer(sizeof b, b); \
            args(q, 2, v); OK(clSetKernelArg(q, 2, 4, &n)); go(q, L); \
            for (i = 0; i < N; i++) { \
                if (m == 0) { c[2 * i] = a[2 * i + 1] OP a[2 * (i + N)]; c[2 * i + 1] = a[2 * (i + N) + 1]; } \
                if (m == 1) { j = i * 3 % 1000; c[2 * j] = a[2 * (i * 7 % 1000)]; c[2 * j + 1] = a[2 * (i * 7 % 1000) + 1] OP (T)n; } \
                if (m == 2 && i % 3 != (int)n && a[2 * i] > (T)20) { c[2 * i] = a[2 * i + 1]; c[2 * i + 1] = a[2 * i]; } \
                if (m == 3) { o[2 * i] = o[2 * i + 1] = c[2 * i] = c[2 * i + 1] = a[2 * i] + a[2 * i + 1]; } \
            } \
            if (m == 2) for (i = 0; i < N; i++) if (i % 3 != (int)n && a[2 * i] <= (T)20) c[2 * (999 - i) + 1] = a[2 * i]; \
            OK(clEnqueueReadBuffer(Q, v[1], CL_TRUE, 0, sizeof b, b, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, v[0], CL_TRUE, 0, sizeof a, a, 0, NULL, NULL)); \
            for (i = 0; i < 2 * N; i++) if (b[i] != c[i] && !(m == 2 && i % 2 == 1 && races(i / 2)) && !bad++) printf("%s, groups of %d: at %d %g, not %g\n", names[m], (int)L, i, (double)b[i], (double)c[i]); \
            for (i = 0; i < 4 * N; i++) if (a[i] != o[i] && !bad++) printf("%s, groups of %d: the input at %d is %g, not %g\n", names[m], (int)L, i, (double)a[i], (double)o[i]); \
            IS(bad, 0); \
            clReleaseMemObject(v[0]); clReleaseMemObject(v[1]); clReleaseKernel(q); \
        } \
    } while (0)
    PAIR("f", float, +); PAIR("d", double, +); PAIR("i", int, ^); PAIR("l", cl_long, ^);
    {
        cl_uint n = 12345;
        cl_kernel q = kernel(p, "twos");
        OK(clSetKernelArg(q, 0, sizeof bx, &bx)); OK(clSetKernelArg(q, 1, sizeof by, &by)); OK(clSetKernelArg(q, 2, 4, &n));
        go(q, 40);
        for (i = 0; i < N; i++) {
            cl_uint g = (cl_uint)(i / 40) * 77 + n, v = (cl_uint)x[i]; cl_ulong w = (cl_ulong)g * 123456789012345ul, z = (cl_ulong)v * 98765432109ul; int s = x[i] - 300, h = (int)g - 5000;
            want[i] = (int)(g / 16 + g % 8 * 32 + v / 64 + v % 32 * 4096 + v / 1 + v % 1 + (cl_uint)(w / 1024 + w % 65536 * 4) + (cl_uint)(z / 4096 + z % 128 * 16) + (cl_uint)(z / 0x80000000ul) + v / 0x80000000u + v % 0x80000000u) + s / 8 + s % 8 + h / 16 + h % 4 + s * 8 + h * 2;
        }
        compare("twos", by, 40); clReleaseKernel(q);
    }
    {
        size_t g[3] = {20, 10, 5}, l[3] = {5, 2, 5};
        cl_kernel q = kernel(p, "planes");
        OK(clSetKernelArg(q, 0, sizeof by, &by));
        OK(clEnqueueNDRangeKernel(Q, q, 3, NULL, g, l, 0, NULL, NULL));
        for (i = 0; i < N; i++) { int a = i % 20, b = i / 20 % 10, c = i / 200; want[i] = a % 5 + 10 * (b % 2) + 100 * (c % 5) + 1000 * (a / 5); }
        compare("planes", by, 5); clReleaseKernel(q);
    }
    wraps(bx, by);
    blocks();
    clReleaseMemObject(bx); clReleaseMemObject(by); clReleaseProgram(p);
    return finish();
}
