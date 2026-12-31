/* The OpenCL C language: every kernel writes numbers that are checked here. */
#include "test.h"

static const char src[] =
"typedef struct { char c; int i; float3 v; union { uint u; float f; } x; short s[3]; } S;\n"
"typedef struct __attribute__((packed)) { char a; int b; } Pk;\n"
"constant int table[2][3] = {{1, 2, 3}, {4, 5, 6}};\n"
"constant char text[] = \"abc\";\n"
"constant float4 vt = (float4)(1, 2, 3, 4);\n"
"__constant int *constant ptrs[] = {&table[1][0], table[0]};\n"
"enum { A = 3, B };\n"
"int fact(int n) { int r = 1; while (n > 1) r *= n--; return r; }\n"
"void swap(int *a, int *b) { int t = *a; *a = *b; *b = t; }\n"
"S make(int i) { S s = {.i = i, .s = {1, 2, 3}}; s.c = 'x'; s.v = (float3)(i, i + 1, i + 2); s.x.f = 1.0f; return s; }\n"
"#define PUT(x) out[n++] = (int)(x)\n"
"kernel void scalar(global int *out, int a, uint b, long c, float f, uchar u) {\n"
"  int n = 0, i, j;\n"
"  PUT(a / 3); PUT(a % 3); PUT(a >> 1); PUT(b / 3u); PUT(b >> 1); PUT(c >> 33); PUT(f * 2.5f); PUT(u + 1);\n"
"  PUT((char)300); PUT((uchar)300); PUT((short)70000); PUT(-7 / 2); PUT(-7 % 2); PUT(~5); PUT(!5); PUT(!0);\n"
"  for (i = 0, j = 0; i < 10; i++) { if (i == 3) continue; if (i == 8) break; j += i; } PUT(j);\n"
"  i = 0; do { i += 2; } while (i < 7); PUT(i);\n"
"  switch (a) { case 1: PUT(1); break; case -100: PUT(2); case 5: PUT(3); break; default: PUT(4); }\n"
"  PUT(fact(6)); i = 1; j = 2; swap(&i, &j); PUT(i * 10 + j);\n"
"  PUT(table[1][2]); PUT(text[1]); PUT(sizeof text); PUT(ptrs[0][1]); PUT(ptrs[1][1]); PUT(B);\n"
"  { int arr[4] = {1, 2}, *p = arr + 1; arr[3] = 9; PUT(*p + p[2] + arr[2]); PUT(&arr[3] - arr); }\n"
"  PUT(a < 0 && b > 5); PUT(a > 0 || f > 100.0f); PUT(a < 0 ? 11 : 22); PUT((i = 5, i + 1));\n"
"  i = 7; i += 3; i <<= 2; i ^= 1; i |= 64; i &= ~8; i -= 1; i /= 2; PUT(i); PUT(i++ + ++i);\n"
"  goto end; PUT(999); end: PUT(1.9f); PUT(-1.9); PUT(3000000000u > 1); PUT(1 << 33); PUT(5.0f / 2);\n"
"}\n"
"kernel void structs(global int *out, global S *g, S v) {\n"
"  int n = 0; S s = make(5), t; t = s; t.i++;\n"
"  PUT(sizeof(S)); PUT(sizeof(Pk)); PUT(s.i); PUT(t.i); PUT(t.v.z); PUT(t.x.u); PUT(t.s[2]); PUT(t.c);\n"
"  PUT(v.i); PUT(v.v.y); PUT(v.s[1]); g[1] = t; g[1].s[0] = 77; g[0].v = v.v * 2.0f; PUT(g[1].i);\n"
"  { Pk k = {1, 2}; PUT(k.a + k.b); } PUT(make(9).i); PUT((size_t)&((private S *)0)->x);\n"
"}\n"
"kernel void vectors(global int *out, global float4 *fv, global int3 *i3, int4 arg) {\n"
"  int n = 0; int4 a = (int4)(1, 2, 3, 4), b = a.wzyx, c = a + b * 2; float4 f = vt; char16 h; short8 w;\n"
"  PUT(b.x); PUT(b.w); PUT(c.x); PUT(c.s3); PUT(a.lo.y); PUT(a.hi.x); PUT(a.odd.y); PUT(a.even.y);\n"
"  a.xw = (int2)(9, 8); PUT(a.x); PUT(a.y); PUT(a.w); PUT(arg.z); c = a > b; PUT(c.x); PUT(c.z); PUT(any(c)); PUT(all(c));\n"
"  f = f * 2.0f + f.wzyx; PUT(f.x); PUT(f.w); PUT(dot(vt, vt)); fv[0] = f; fv[1].xy = f.zw; i3[1] = (int3)(4, 5, 6); PUT(i3[1].z);\n"
"  h = (char16)(1, 2, 3, 4, (char4)(5), (char8)(7)); PUT(h.s3); PUT(h.s7); PUT(h.sF); w = convert_short8(h.lo) * (short8)100; PUT(w.s7);\n"
"  PUT(vload4(1, out).x); vstore3((int3)(7, 8, 9), 20, out); PUT(shuffle(b, (uint4)(3, 2, 1, 0)).x); PUT(shuffle2(a, b, (uint4)(4, 5, 6, 7)).y);\n"
"  PUT(as_int(1.0f)); PUT(as_uchar4(0x01020304).s0); PUT(select(a, b, (int4)(-1, 0, -1, 0)).x); PUT(sizeof(int3)); PUT(sizeof(char16)); PUT((-a).y);\n"
"  a = b ? (int4)5 : b; PUT(a.x); a++; PUT(a.y); a = 3; PUT(a.z); PUT(((char2)(-1, 0) ? (char)7 : (char)9).y); PUT(vec_step(int3)); PUT(length((float2)(3, 4))); PUT(cross((float3)(1, 0, 0), (float3)(0, 1, 0)).z);\n"
"}\n"
"kernel void a_name_that_is_longer_than_the_driver_of_a_gpu_may_like_it_abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij(global int *o) { volatile private int x[2]; x[0] = 1; x[1] = o[0]; o[0] = x[0] + x[1]; }\n"
"kernel void ids(global uint *o) {\n"
"  size_t i = (get_global_id(2) - get_global_offset(2)) * get_global_size(1) * get_global_size(0) + (get_global_id(1) - get_global_offset(1)) * get_global_size(0) + get_global_id(0) - get_global_offset(0);\n"
"  o[i * 4] = get_local_id(0) + get_local_id(1) * 10 + get_local_id(2) * 100; o[i * 4 + 1] = get_group_id(0) + get_group_id(1) * 10 + get_group_id(2) * 100;\n"
"  o[i * 4 + 2] = get_local_size(0) * get_num_groups(1) + get_work_dim() * 100 + get_global_id(5) + get_global_size(5) * 1000; o[i * 4 + 3] = get_global_id(0) + get_global_id(1) * 100;\n"
"}\n"
"kernel void sums(global const int *in, global int *o, local int *tmp) {\n" /* barriers, local memory */
"  local int total; int l = get_local_id(0), n = get_local_size(0), s;\n"
"  if (l == 0) total = 0;\n"
"  tmp[l] = in[get_global_id(0)];\n"
"  barrier(CLK_LOCAL_MEM_FENCE);\n"
"  for (s = n / 2; s > 0; s >>= 1) { if (l < s) tmp[l] += tmp[l + s]; barrier(CLK_LOCAL_MEM_FENCE); }\n"
"  atomic_add(&total, in[get_global_id(0)]);\n"
"  barrier(CLK_LOCAL_MEM_FENCE | CLK_GLOBAL_MEM_FENCE);\n"
"  o[get_global_id(0)] = tmp[0] * 2 - total;\n"
"}\n"
"kernel void atomics(volatile global int *o, volatile global uint *u, volatile global long *l, volatile global float *f) {\n"
"  int i = get_global_id(0), old;\n"
"  atomic_inc(&o[0]); atomic_add(&o[1], i); atomic_sub(&o[2], i); atomic_max(&o[3], i); atomic_min(&o[4], -i); atomic_or(&o[5], 1 << (i & 31)); atomic_and(&o[6], ~(1 << (i & 31))); atomic_xor(&o[7], i); atomic_dec(&o[8]);\n"
"  do old = o[9]; while (atomic_cmpxchg(&o[9], old, old + 2) != old);\n"
"  atomic_umax_test: atomic_max(&u[0], 0x80000000u + i); atomic_min(&u[1], 0xffffffffu - i);\n"
"  atom_add(&l[0], (long)i << 32); atom_max(&l[1], (long)i << 33); if (i == 5) atomic_xchg(&f[0], 2.5f);\n"
"}\n"
"kernel void big(global long *o) {\n" /* private arrays across a barrier */
"  long a[64]; int i; long s = 0; for (i = 0; i < 64; i++) a[i] = get_global_id(0) * i; barrier(CLK_GLOBAL_MEM_FENCE); for (i = 0; i < 64; i++) s += a[i]; o[get_global_id(0)] = s;\n"
"}\n"
"kernel __attribute__((reqd_work_group_size(4, 2, 1))) void reqd(global int *o) { o[get_global_id(1) * 8 + get_global_id(0)] = get_local_size(0) * 10 + get_local_size(1); }\n"
"kernel void nullarg(global int *o, global int *p, constant int *c) { o[0] = p == 0; o[1] = c[1]; o[2] = c == 0; }\n"
"kernel void prints(global int *o, float4 v) { printf(\"i=%d %5.2f %s %%\\n\", 42, 1.5f, \"str\"); printf(\"%v4hld|%.1v4hlf|%c|%x|%lx\\n\", (int4)(1, -2, 3, 4), v, 'c', 255, 1L << 40); o[0] = printf(\"done\\n\"); }\n"
"int two_barriers(local int *t, int x) { t[0] = x; barrier(CLK_LOCAL_MEM_FENCE); return t[0]; }\n"
"kernel void contract(global float *o, global const float *a) { float2 v = (float2)(a[0], 3); o[0] = a[0] * a[1] - a[2]; o[1] = a[2] - a[0] * a[1]; o[2] = a[2]; o[2] += a[0] * 2.0f; o[3] = a[2]; o[3] -= a[0] * 2.0f; o[4] = (v * v + v).y; o[5] = 2 * a[0] + 1; }\n"
"kernel void calls(global int *o, local int *t) { int a = two_barriers(t, 7), b; barrier(CLK_LOCAL_MEM_FENCE); b = two_barriers(t, 9); o[get_global_id(0)] = a * 10 + b; }\n";

typedef struct { cl_char c; cl_int i; cl_float3 v; union { cl_uint u; cl_float f; } x; cl_short s[3]; } S;

static cl_program prog;

static void run(cl_kernel k, cl_uint dim, const size_t *g, const size_t *l) { MUST(clEnqueueNDRangeKernel(Q, k, dim, NULL, g, l, 0, NULL, NULL)); MUST(clFinish(Q)); }
static void get(cl_mem m, void *p, size_t n) { MUST(clEnqueueReadBuffer(Q, m, CL_TRUE, 0, n, p, 0, NULL, NULL)); }

static void expect(const char *what, const int *got, const int *want, int n) {
    int i;
    for (i = 0; i < n; i++) { checks++; if (got[i] != want[i]) { failures++; printf("%s: value %d is %d, not %d\n", what, i, got[i], want[i]); } }
}

static void t_scalar(void) {
    static const int want[] = {-33, -1, -50, 1333333333, 2000000000, 4, 7, 256, 44, 44, 4464, -3, -1, -6, 0, 1, 25, 8, 2, 3, 720, 21, 6, 'b', 4, 5, 2, 4,
        11, 3, 1, 0, 11, 6, 48, 98, 1, -1, 1, 2, 2};
    cl_kernel k = kernel(prog, "scalar");
    int out[64] = {0};
    cl_mem m = buffer(sizeof out, out);
    cl_int a = -100; cl_uint b = 4000000000u; cl_long c = 9LL << 32 | 5; cl_float f = 3.0f; cl_uchar u = 255;
    size_t one = 1;
    OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clSetKernelArg(k, 1, 4, &a)); OK(clSetKernelArg(k, 2, 4, &b)); OK(clSetKernelArg(k, 3, 8, &c)); OK(clSetKernelArg(k, 4, 4, &f)); OK(clSetKernelArg(k, 5, 1, &u));
    run(k, 1, &one, NULL);
    get(m, out, sizeof out);
    expect("scalar", out, want, (int)(sizeof want / sizeof *want));
    clReleaseMemObject(m); clReleaseKernel(k);
}

static void t_structs(void) {
    const int want[] = {(int)sizeof(S), 5, 5, 6, 7, 0x3f800000, 3, 'x', 50, 61, 8, 6, 3, 9, 32};
    cl_kernel k = kernel(prog, "structs");
    int out[64] = {0};
    S g[2], v;
    cl_mem m = buffer(sizeof out, out), mg;
    size_t one = 1;
    memset(g, 0, sizeof g); memset(&v, 0, sizeof v);
    v.i = 50; v.v.s[0] = 60; v.v.s[1] = 61; v.v.s[2] = 62; v.s[1] = 8;
    mg = buffer(sizeof g, g);
    OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clSetKernelArg(k, 1, sizeof mg, &mg)); OK(clSetKernelArg(k, 2, sizeof v, &v));
    run(k, 1, &one, NULL);
    get(m, out, sizeof out); get(mg, g, sizeof g);
    expect("structs", out, want, (int)(sizeof want / sizeof *want));
    IS(g[1].i, 6); IS(g[1].s[0], 77); IS(g[1].s[2], 3); IS(g[0].v.s[2], 124); IS(g[1].c, 'x');
    clReleaseMemObject(m); clReleaseMemObject(mg); clReleaseKernel(k);
}

static void t_vectors(void) {
    static const int want[] = {4, 1, 9, 6, 2, 3, 4, 3, 9, 2, 8, 30, -1, -1, 1, 0, 6, 9, 30, 6, 4, 5, 7, 500, 2, 1, 3, 0x3f800000, 4, 4, 16, 16, -2, 4, 4, 3, 9, 4, 5, 1};
    cl_kernel k = kernel(prog, "vectors");
    int out[128] = {0}, i3[8] = {0}, w[sizeof want / sizeof *want];
    float fv[8] = {0};
    cl_int4 arg = {{10, 20, 30, 40}};
    cl_mem m = buffer(sizeof out, out), a = buffer(sizeof fv, fv), b = buffer(sizeof i3, i3);
    size_t one = 1;
    memcpy(w, want, sizeof w);
    OK(clSetKernelArg(k, 0, sizeof m, &m)); OK(clSetKernelArg(k, 1, sizeof a, &a)); OK(clSetKernelArg(k, 2, sizeof b, &b)); OK(clSetKernelArg(k, 3, sizeof arg, &arg));
    run(k, 1, &one, NULL);
    get(m, out, sizeof out); get(a, fv, sizeof fv); get(b, i3, sizeof i3);
    expect("vectors", out, w, (int)(sizeof want / sizeof *want));
    IS(out[60], 7); IS(out[62], 9); IS(out[63], 0);
    IS(fv[1], 7); IS(fv[4], 8); IS(fv[5], 9); IS(i3[4], 4); IS(i3[6], 6); IS(i3[7], 0);
    clReleaseMemObject(m); clReleaseMemObject(a); clReleaseMemObject(b); clReleaseKernel(k);
}

static void t_ids(void) {
    size_t g[3] = {6, 4, 2}, l[3] = {3, 2, 1}, off[3] = {5, 7, 1}, x, y, z;
    cl_uint o[6 * 4 * 2 * 4];
    cl_mem m = buffer(sizeof o, NULL);
    cl_kernel k = kernel(prog, "ids");
    int bad = 0;
    OK(clSetKernelArg(k, 0, sizeof m, &m));
    OK(clEnqueueNDRangeKernel(Q, k, 3, off, g, l, 0, NULL, NULL));
    get(m, o, sizeof o);
    for (z = 0; z < 2; z++) for (y = 0; y < 4; y++) for (x = 0; x < 6; x++) {
        cl_uint *v = &o[((z * 4 + y) * 6 + x) * 4];
        bad += v[0] != x % 3 + y % 2 * 10 || v[1] != x / 3 + y / 2 * 10 + z * 100 || v[2] != 3 * 2 + 300 + 1000 || v[3] != x + 5 + (y + 7) * 100;
    }
    IS(bad, 0);
    clReleaseMemObject(m); clReleaseKernel(k);
}

static void t_groups(void) {
    enum { N = 4096 };
    static int in[N], o[N];
    static cl_long b[N];
    size_t g = N, l;
    int i, bad;
    cl_mem mi, mo = buffer(sizeof o, NULL), mb = buffer(sizeof b, NULL);
    cl_kernel k = kernel(prog, "sums"), kb = kernel(prog, "big"), kc = kernel(prog, "calls");
    for (i = 0; i < N; i++) in[i] = i * 7 % 101;
    mi = buffer(sizeof in, in);
    OK(clSetKernelArg(k, 0, sizeof mi, &mi)); OK(clSetKernelArg(k, 1, sizeof mo, &mo));
    for (l = 1; l <= 1024; l *= 4) {
        OK(clSetKernelArg(k, 2, l * 4, NULL));
        run(k, 1, &g, &l);
        get(mo, o, sizeof o);
        for (bad = i = 0; i < N; i++) { size_t j, s = i / l * l; int sum = 0; if (i % l) { bad += o[i] != o[s]; continue; } for (j = 0; j < l; j++) sum += in[s + j]; bad += o[i] != sum; }
        IS(bad, 0);
    }
    OK(clSetKernelArg(kb, 0, sizeof mb, &mb));
    run(kb, 1, &g, NULL);
    get(mb, b, sizeof b);
    for (bad = i = 0; i < N; i++) bad += b[i] != (cl_long)i * 2016;
    IS(bad, 0);
    l = 16;
    OK(clSetKernelArg(kc, 0, sizeof mo, &mo)); OK(clSetKernelArg(kc, 1, 4, NULL));
    run(kc, 1, &g, &l);
    get(mo, o, sizeof o);
    for (bad = i = 0; i < N; i++) bad += o[i] != 79;
    IS(bad, 0);
    clReleaseMemObject(mi); clReleaseMemObject(mo); clReleaseMemObject(mb); clReleaseKernel(k); clReleaseKernel(kb); clReleaseKernel(kc);
}

static void t_atomics(void) {
    enum { N = 10000 };
    int o[10] = {0}, i, x = 0;
    cl_uint u[2] = {0, 0xffffffffu};
    cl_long l[2] = {0, 0};
    float f = 0;
    size_t g = N;
    cl_mem mo, mu, ml, mf;
    cl_kernel k = kernel(prog, "atomics");
    o[6] = -1;
    mo = buffer(sizeof o, o); mu = buffer(sizeof u, u); ml = buffer(sizeof l, l); mf = buffer(4, &f);
    OK(clSetKernelArg(k, 0, sizeof mo, &mo)); OK(clSetKernelArg(k, 1, sizeof mu, &mu)); OK(clSetKernelArg(k, 2, sizeof ml, &ml)); OK(clSetKernelArg(k, 3, sizeof mf, &mf));
    run(k, 1, &g, NULL);
    get(mo, o, sizeof o); get(mu, u, sizeof u); get(ml, l, sizeof l); get(mf, &f, 4);
    for (i = 0; i < N; i++) x ^= i;
    IS(o[0], N); IS(o[1], N / 2 * (N - 1)); IS(o[2], -(N / 2 * (N - 1))); IS(o[3], N - 1); IS(o[4], -(N - 1)); IS(o[5], -1); IS(o[6], 0); IS(o[7], x); IS(o[8], -N); IS(o[9], 2 * N);
    IS(u[0], 0x80000000u + N - 1); IS(u[1], 0xffffffffu - (N - 1)); IS(l[0], (cl_long)(N / 2 * (N - 1)) << 32); IS(l[1], (cl_long)(N - 1) << 33); CHECK(f == 2.5f);
    clReleaseMemObject(mo); clReleaseMemObject(mu); clReleaseMemObject(ml); clReleaseMemObject(mf); clReleaseKernel(k);
}

static void t_misc(void) {
    int o[64] = {0}, c[2] = {5, 6}, i, bad = 0;
    size_t g[2] = {8, 4}, one = 1, l[2] = {8, 2};
    cl_float4 v = {{0.5f, 1, 1.5f, 2}};
    cl_mem m = buffer(sizeof o, o), mc = buffer(sizeof c, c), none = NULL;
    cl_kernel k = kernel(prog, "reqd"), n = kernel(prog, "nullarg"), p = kernel(prog, "prints");
    char out[256] = {0}, path[] = "printf.XXXXXX";
    int fd, save;
    OK(clSetKernelArg(k, 0, sizeof m, &m));
    IS(clEnqueueNDRangeKernel(Q, k, 2, NULL, g, l, 0, NULL, NULL), CL_INVALID_WORK_GROUP_SIZE);
    run(k, 2, g, NULL);
    get(m, o, sizeof o);
    for (i = 0; i < 32; i++) bad += o[i] != 42;
    IS(bad, 0);
    OK(clSetKernelArg(n, 0, sizeof m, &m)); OK(clSetKernelArg(n, 1, sizeof none, &none)); OK(clSetKernelArg(n, 2, sizeof mc, &mc));
    run(n, 1, &one, NULL);
    get(m, o, sizeof o);
    IS(o[0], 1); IS(o[1], 6); IS(o[2], 0);
    OK(clSetKernelArg(p, 0, sizeof m, &m)); OK(clSetKernelArg(p, 1, sizeof v, &v));
    fflush(stdout);
    fd = mkstemp(path); save = dup(1); dup2(fd, 1);
    run(p, 1, &one, NULL);
    fflush(stdout); dup2(save, 1); close(save);
    lseek(fd, 0, SEEK_SET);
    i = (int)read(fd, out, sizeof out - 1); (void)i;
    close(fd); unlink(path);
    if (strcmp(out, "i=42  1.50 str %\n1,-2,3,4|0.5,1.0,1.5,2.0|c|ff|10000000000\ndone\n")) { failures++; printf("printf printed:\n%s", out); }
    checks++;
    get(m, o, 4);
    IS(o[0], 0);
    { /* one rounding or two, unless the program asks for two */
        float a[3] = {1 + 0x1p-12f, 1 + 0x1p-12f, 1 + 0x1p-11f}, r[6];
        const char *off = "#pragma OPENCL FP_CONTRACT OFF\nkernel void f(global float *o, global const float *a) { o[0] = a[0] * a[1] - a[2]; o[1] = mad(a[0], 2.0f, 1.0f); }";
        cl_program q = build(off, "");
        cl_kernel f = kernel(q, "f"), g2 = kernel(prog, "contract");
        cl_mem ma = buffer(sizeof a, a);
        OK(clSetKernelArg(f, 0, sizeof m, &m)); OK(clSetKernelArg(f, 1, sizeof ma, &ma)); OK(clSetKernelArg(g2, 0, sizeof m, &m)); OK(clSetKernelArg(g2, 1, sizeof ma, &ma));
        run(f, 1, &one, NULL); get(m, r, 8); CHECK(r[0] == 0); CHECK(r[1] == 2 * a[0] + 1);
        run(g2, 1, &one, NULL); get(m, r, sizeof r);
        CHECK(r[0] == 0 || r[0] == 0x1p-24f); CHECK(r[1] == -r[0]); CHECK(r[2] == a[2] + 2 * a[0]); CHECK(r[3] == a[2] - 2 * a[0]); CHECK(r[4] == 12); CHECK(r[5] == 2 * a[0] + 1);
        clReleaseMemObject(ma); clReleaseKernel(f); clReleaseKernel(g2); clReleaseProgram(q);
    }
    clReleaseMemObject(m); clReleaseMemObject(mc); clReleaseKernel(k); clReleaseKernel(n); clReleaseKernel(p);
}

int main(void) {
    start();
    prog = build(src, "");
    t_scalar(); t_structs(); t_vectors(); t_ids(); t_groups(); t_atomics(); t_misc();
    OK(clReleaseProgram(prog));
    return finish();
}
