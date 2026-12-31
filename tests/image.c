/* Images and samplers: reading with every kind of sampler, writing, the commands, the errors. */
#include "test.h"

static const char src[] =
"const sampler_t near = CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_CLAMP | CLK_FILTER_NEAREST;\n"
"kernel void sample(read_only image2d_t a, sampler_t s, global const float2 *at, global float4 *o) { size_t i = get_global_id(0); o[i] = read_imagef(a, s, at[i]); }\n"
"kernel void sample3(read_only image3d_t a, sampler_t s, global const float4 *at, global float4 *o) { size_t i = get_global_id(0); o[i] = read_imagef(a, s, at[i]); }\n"
"kernel void exact(read_only image2d_t a, global const int2 *at, global float4 *o) { size_t i = get_global_id(0); o[i] = read_imagef(a, near, at[i]); }\n"
"kernel void copyf(read_only image2d_t a, write_only image2d_t b) { int2 p = (int2)(get_global_id(0), get_global_id(1)); write_imagef(b, p, read_imagef(a, p)); }\n"
"kernel void copyi(read_only image2d_t a, write_only image2d_t b) { int2 p = (int2)(get_global_id(0), get_global_id(1)); write_imagei(b, p, read_imagei(a, p)); }\n"
"kernel void copyu(read_only image2d_t a, write_only image2d_t b) { int2 p = (int2)(get_global_id(0), get_global_id(1)); write_imageui(b, p, read_imageui(a, p)); }\n"
"kernel void layers(read_only image2d_array_t a, read_only image1d_array_t b, global uint *o) { int i = get_global_id(0); int2 d = get_image_dim(a);\n"
"  o[i] = read_imageui(a, (int4)(i % d.x, i / d.x % d.y, i / d.x / d.y, 0)).x + 1000 * read_imageui(b, near, (int2)(i % 3, i % 2)).x + 100000 * (uint)get_image_array_size(a) + 1000000 * (uint)get_image_array_size(b); }\n"
"kernel void line(read_only image1d_t a, read_only image1d_buffer_t b, global float *o) { int i = get_global_id(0); o[i] = read_imagef(a, near, i).x + read_imagef(b, i).y + get_image_width(b); }\n"
"kernel void both(read_write image2d_t a) { int2 p = (int2)(get_global_id(0), get_global_id(1)); write_imageui(a, p, read_imageui(a, p) * 2u + 1u); write_imageui(a, p - 100, 77); }\n"
"kernel void depth(read_only image2d_depth_t a, global float *o) { int2 p = (int2)(get_global_id(0), get_global_id(1)); o[p.y * get_image_width(a) + p.x] = read_imagef(a, near, p); }\n"
"kernel void info(read_only image3d_t a, global int *o) { o[0] = get_image_width(a); o[1] = get_image_height(a); o[2] = get_image_depth(a); o[3] = get_image_channel_order(a) == CLK_RGBA; o[4] = get_image_channel_data_type(a) == CLK_UNORM_INT8; o[5] = get_image_dim(a).z; }\n";
static cl_program prog;

static cl_mem image(cl_mem_flags f, cl_mem_object_type t, cl_channel_order o, cl_channel_type y, size_t w, size_t h, size_t n, const void *data) {
    cl_image_format m;
    cl_image_desc d;
    cl_int e;
    cl_mem r;
    memset(&d, 0, sizeof d);
    m.image_channel_order = o; m.image_channel_data_type = y;
    d.image_type = t; d.image_width = w; d.image_height = h;
    if (t == CL_MEM_OBJECT_IMAGE3D) d.image_depth = n; else d.image_array_size = n;
    r = clCreateImage(C, f | (data ? CL_MEM_COPY_HOST_PTR : 0), &m, &d, (void *)(uintptr_t)data, &e);
    OK(e);
    return r;
}
static void run2(cl_kernel k, size_t x, size_t y) { size_t g[2]; g[0] = x; g[1] = y; OK(clEnqueueNDRangeKernel(Q, k, 2, NULL, g, NULL, 0, NULL, NULL)); }
static void arg(cl_kernel k, cl_uint i, cl_mem m) { OK(clSetKernelArg(k, i, sizeof m, &m)); }

/* ---- samplers, against the formulas of the specification in double precision ---- */

enum { W = 7, H = 5, Z = 3, NP = 400 };
static float tex[Z][H][W][4];

static int wrap(int mode, int i, int n) { /* -1: the border */
    switch (mode) {
    case CL_ADDRESS_CLAMP: return i < 0 || i >= n ? -1 : i;
    case CL_ADDRESS_REPEAT: return ((i % n) + n) % n;
    default: return i < 0 ? 0 : i >= n ? n - 1 : i;
    }
}
static double place(int mode, int norm, double c, int n) {
    if (mode == CL_ADDRESS_REPEAT) return (c - floor(c)) * n;
    if (mode == CL_ADDRESS_MIRRORED_REPEAT) return fabs(c - 2 * rint(0.5 * c)) * n;
    return norm ? c * n : c;
}
static void want(int mode, int norm, int linear, int dims, const float *at, double *out) {
    int size[3] = {W, H, Z}, lo[3] = {0, 0, 0}, i, j, k;
    double f[3] = {0, 0, 0};
    for (i = 0; i < dims; i++) {
        double u = place(mode, norm, at[i], size[i]) - (linear ? 0.5 : 0);
        lo[i] = (int)floor(u);
        f[i] = linear ? u - floor(u) : 0;
    }
    for (i = 0; i < 4; i++) out[i] = 0;
    for (k = 0; k < (linear ? 1 << dims : 1); k++) {
        double part = 1;
        int p[3] = {0, 0, 0}, border = 0;
        for (j = 0; j < dims; j++) { part *= k >> j & 1 ? f[j] : 1 - f[j]; p[j] = wrap(mode, lo[j] + (k >> j & 1), size[j]); border |= p[j] < 0; }
        if (!border) for (i = 0; i < 4; i++) out[i] += part * tex[p[2]][p[1]][p[0]][i];
    }
}

static void t_samplers(void) {
    static const cl_addressing_mode modes[] = {CL_ADDRESS_CLAMP, CL_ADDRESS_CLAMP_TO_EDGE, CL_ADDRESS_REPEAT, CL_ADDRESS_MIRRORED_REPEAT};
    static float at[NP][4], got[NP][4];
    int m, norm, linear, dims, i, j, bad;
    cl_int e;
    unsigned x = 1;
    for (i = 0; i < Z * H * W * 4; i++) { x = x * 1664525u + 1013904223u; (&tex[0][0][0][0])[i] = (float)(x >> 20) / 64; }
    for (dims = 2; dims <= 3; dims++) {
        cl_mem a = image(CL_MEM_READ_ONLY, dims == 2 ? CL_MEM_OBJECT_IMAGE2D : CL_MEM_OBJECT_IMAGE3D, CL_RGBA, CL_FLOAT, W, H, dims == 2 ? 0 : Z, tex), o = buffer(sizeof got, NULL), c;
        cl_kernel k = kernel(prog, dims == 2 ? "sample" : "sample3");
        for (m = 0; m < 4; m++) for (norm = m >= 2; norm < 2; norm++) for (linear = 0; linear < 2; linear++) {
            cl_sampler s = clCreateSampler(C, (cl_bool)norm, modes[m], linear ? CL_FILTER_LINEAR : CL_FILTER_NEAREST, &e);
            size_t n = NP;
            float flat[NP][2];
            OK(e);
            for (i = 0; i < NP; i++) for (j = 0; j < 4; j++) { /* not close to the edge between two pixels, where rounding decides */
                int size = j == 0 ? W : j == 1 ? H : Z;
                x = x * 1664525u + 1013904223u;
                at[i][j] = (float)((int)(x >> 16) % (size * 3) - size) + 0.0625f + (float)(x >> 4 & 7) / 8;
                if (norm) at[i][j] /= (float)size;
                if (j < 2) flat[i][j] = at[i][j];
            }
            c = dims == 2 ? buffer(sizeof flat, flat) : buffer(sizeof at, at);
            arg(k, 0, a); OK(clSetKernelArg(k, 1, sizeof s, &s)); arg(k, 2, c); arg(k, 3, o);
            OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
            OK(clEnqueueReadBuffer(Q, o, CL_TRUE, 0, sizeof got, got, 0, NULL, NULL));
            for (bad = i = 0; i < NP; i++) {
                double w[4];
                want((int)modes[m], norm, linear, dims, at[i], w);
                for (j = 0; j < 4; j++) if (fabs(got[i][j] - w[j]) > (linear ? 0.01 : 0)) { if (!bad++) printf("  %dD, mode %d, norm %d, linear %d, at %g %g %g: %g, not %g\n", dims, m, norm, linear, at[i][0], at[i][1], at[i][2], got[i][j], w[j]); }
            }
            CHECK(!bad);
            OK(clReleaseMemObject(c)); OK(clReleaseSampler(s));
        }
        OK(clReleaseMemObject(a)); OK(clReleaseMemObject(o)); OK(clReleaseKernel(k));
    }
}

/* ---- every format, through a kernel and back ---- */

static void t_formats(void) {
    cl_image_format f[256];
    cl_uint n = 0, i;
    size_t org[3] = {0, 0, 0}, reg[3] = {16, 16, 1};
    OK(clGetSupportedImageFormats(C, CL_MEM_READ_WRITE, CL_MEM_OBJECT_IMAGE2D, 256, f, &n));
    CHECK(n >= 40 && n <= 256);
    for (i = 0; i < n; i++) {
        cl_channel_type t = f[i].image_channel_data_type;
        unsigned char in[4096], out[4096];
        size_t size, j;
        cl_mem a, b;
        cl_kernel k;
        unsigned x = i + 1;
        if (f[i].image_channel_order == CL_DEPTH) continue;
        for (j = 0; j < sizeof in; j++) { x = x * 1664525u + 1013904223u; in[j] = (unsigned char)(x >> 24); }
        if (t == CL_FLOAT || t == CL_HALF_FLOAT) for (j = 0; j < sizeof in; j++) in[j] = t == CL_FLOAT ? (j % 4 == 3 ? 0x40 : in[j]) : (j % 2 ? 0x44 : in[j]); /* no NaN */
        if (t == CL_SNORM_INT8 || t == CL_SNORM_INT16) for (j = 0; j < sizeof in; j++) if (in[j] == 0x80) in[j] = 0x81; /* -128 is -1 too */
        if (t == CL_UNORM_SHORT_555) for (j = 1; j < sizeof in; j += 2) in[j] &= 0x7f; /* the bits that mean nothing */
        if (t == CL_UNORM_INT_101010) for (j = 3; j < sizeof in; j += 4) in[j] &= 0x3f;
        a = image(CL_MEM_READ_ONLY, CL_MEM_OBJECT_IMAGE2D, f[i].image_channel_order, t, 16, 16, 0, in);
        b = image(CL_MEM_WRITE_ONLY, CL_MEM_OBJECT_IMAGE2D, f[i].image_channel_order, t, 16, 16, 0, NULL);
        k = kernel(prog, t >= CL_SIGNED_INT8 && t <= CL_SIGNED_INT32 ? "copyi" : t >= CL_UNSIGNED_INT8 && t <= CL_UNSIGNED_INT32 ? "copyu" : "copyf");
        arg(k, 0, a); arg(k, 1, b);
        run2(k, 16, 16);
        OK(clGetImageInfo(b, CL_IMAGE_ELEMENT_SIZE, sizeof size, &size, NULL));
        OK(clEnqueueReadImage(Q, b, CL_TRUE, org, reg, 0, 0, out, 0, NULL, NULL));
        if (memcmp(in, out, 256 * size)) { for (j = 0; in[j] == out[j]; j++) {} printf("  order %x, type %x: byte %d is %d, not %d\n", f[i].image_channel_order, t, (int)j, out[j], in[j]); CHECK(0); }
        OK(clReleaseMemObject(a)); OK(clReleaseMemObject(b)); OK(clReleaseKernel(k));
    }
}

/* ---- the other types of image ---- */

static void t_types(void) {
    unsigned short a[4][3][5], b[2][3];
    unsigned o[60];
    float l[8], r[8][2], g[8], dep[12], od[12];
    int i, bad, inf[6];
    size_t n = 60;
    cl_mem ma, mb, mo;
    cl_kernel k = kernel(prog, "layers");
    for (i = 0; i < 60; i++) a[0][0][i] = (unsigned short)i;
    for (i = 0; i < 6; i++) b[0][i] = (unsigned short)(i + 1);
    ma = image(CL_MEM_READ_ONLY, CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_R, CL_UNSIGNED_INT16, 5, 3, 4, a);
    mb = image(CL_MEM_READ_ONLY, CL_MEM_OBJECT_IMAGE1D_ARRAY, CL_R, CL_UNSIGNED_INT16, 3, 0, 2, b);
    mo = buffer(sizeof o, NULL);
    arg(k, 0, ma); arg(k, 1, mb); arg(k, 2, mo);
    IS(clSetKernelArg(k, 0, sizeof mb, &mb), CL_INVALID_MEM_OBJECT); IS(clSetKernelArg(k, 0, sizeof mo, &mo), CL_INVALID_MEM_OBJECT); IS(clSetKernelArg(k, 2, sizeof ma, &ma), CL_INVALID_MEM_OBJECT);
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof o, o, 0, NULL, NULL));
    for (bad = i = 0; i < 60; i++) bad += o[i] != (unsigned)(i + 1000 * b[i % 2][i % 3] + 400000 + 2000000);
    CHECK(!bad);
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mb)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k));

    { /* one dimension, and a buffer as an image */
        cl_image_format f = {CL_RG, CL_FLOAT};
        cl_image_desc d;
        cl_int e;
        cl_mem from, buf;
        n = 8;
        for (i = 0; i < 8; i++) { l[i] = (float)i; r[i][0] = -1; r[i][1] = (float)i * 100; }
        ma = image(CL_MEM_READ_ONLY, CL_MEM_OBJECT_IMAGE1D, CL_R, CL_FLOAT, 8, 0, 0, l);
        buf = buffer(sizeof r, r); mo = buffer(sizeof g, NULL);
        memset(&d, 0, sizeof d);
        d.image_type = CL_MEM_OBJECT_IMAGE1D_BUFFER; d.image_width = 8; d.mem_object = buf;
        mb = clCreateImage(C, CL_MEM_READ_ONLY, &f, &d, NULL, &e); OK(e);
        OK(clGetImageInfo(mb, CL_IMAGE_BUFFER, sizeof from, &from, NULL)); CHECK(from == buf);
        d.image_width = 9; clCreateImage(C, CL_MEM_READ_ONLY, &f, &d, NULL, &e); IS(e, CL_INVALID_IMAGE_DESCRIPTOR);
        k = kernel(prog, "line");
        arg(k, 0, ma); arg(k, 1, mb); arg(k, 2, mo);
        OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL));
        OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof g, g, 0, NULL, NULL));
        for (i = 0; i < 8; i++) CHECK(g[i] == (float)(i * 101 + 8));
        OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(buf)); OK(clReleaseMemObject(mb)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k));
    }

    for (i = 0; i < 12; i++) dep[i] = (float)i / 12;
    ma = image(CL_MEM_READ_ONLY, CL_MEM_OBJECT_IMAGE2D, CL_DEPTH, CL_FLOAT, 4, 3, 0, dep); mo = buffer(sizeof od, NULL);
    k = kernel(prog, "depth"); arg(k, 0, ma); arg(k, 1, mo); run2(k, 4, 3);
    OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof od, od, 0, NULL, NULL)); CHECK(!memcmp(dep, od, sizeof od));
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k));

    ma = image(CL_MEM_READ_ONLY, CL_MEM_OBJECT_IMAGE3D, CL_RGBA, CL_UNORM_INT8, 9, 8, 7, NULL); mo = buffer(sizeof inf, NULL);
    k = kernel(prog, "info"); arg(k, 0, ma); arg(k, 1, mo); n = 1;
    OK(clEnqueueNDRangeKernel(Q, k, 1, NULL, &n, NULL, 0, NULL, NULL)); OK(clEnqueueReadBuffer(Q, mo, CL_TRUE, 0, sizeof inf, inf, 0, NULL, NULL));
    CHECK(inf[0] == 9 && inf[1] == 8 && inf[2] == 7 && inf[3] == 1 && inf[4] == 1 && inf[5] == 7);
    OK(clReleaseMemObject(ma)); OK(clReleaseMemObject(mo)); OK(clReleaseKernel(k));
}

/* ---- commands ---- */

static void t_commands(void) {
    unsigned a[6][8], b[6][8], c[48], *p, fill[4] = {9, 0, 0, 0};
    int x, y, bad;
    size_t o0[3] = {0, 0, 0}, all[3] = {8, 6, 1}, o1[3] = {2, 1, 0}, r1[3] = {3, 4, 1}, o2[3] = {5, 2, 0}, far[3] = {7, 0, 0}, row, slice = 5;
    cl_mem i1, i2, buf;
    cl_kernel k;
    cl_int e;
    cl_image_format f = {CL_R, CL_UNSIGNED_INT32};
    cl_image_desc d;
    for (y = 0; y < 6; y++) for (x = 0; x < 8; x++) a[y][x] = (unsigned)(y * 100 + x);
    i1 = image(CL_MEM_READ_WRITE, CL_MEM_OBJECT_IMAGE2D, CL_R, CL_UNSIGNED_INT32, 8, 6, 0, NULL); i2 = image(CL_MEM_READ_WRITE, CL_MEM_OBJECT_IMAGE2D, CL_R, CL_UNSIGNED_INT32, 8, 6, 0, a);
    buf = buffer(sizeof c, NULL);
    OK(clEnqueueWriteImage(Q, i1, CL_TRUE, o0, all, 0, 0, a, 0, NULL, NULL));
    memset(b, 0, sizeof b);
    OK(clEnqueueReadImage(Q, i1, CL_TRUE, o1, r1, 32, 0, b, 0, NULL, NULL));
    for (bad = y = 0; y < 6; y++) for (x = 0; x < 8; x++) bad += b[y][x] != (x < 3 && y < 4 ? a[y + 1][x + 2] : 0);
    CHECK(!bad);
    OK(clEnqueueCopyImage(Q, i1, i2, o1, o2, r1, 0, NULL, NULL));
    OK(clEnqueueFillImage(Q, i2, fill, o0, r1, 0, NULL, NULL));
    OK(clEnqueueReadImage(Q, i2, CL_TRUE, o0, all, 0, 0, b, 0, NULL, NULL));
    for (bad = y = 0; y < 6; y++) for (x = 0; x < 8; x++) bad += b[y][x] != (x < 3 && y < 4 ? 9 : x >= 5 && y >= 2 ? a[y - 1][x - 3] : a[y][x]);
    CHECK(!bad);
    OK(clEnqueueCopyImageToBuffer(Q, i1, buf, o1, r1, 8, 0, NULL, NULL));
    OK(clEnqueueReadBuffer(Q, buf, CL_TRUE, 0, sizeof c, c, 0, NULL, NULL));
    for (bad = y = 0; y < 4; y++) for (x = 0; x < 3; x++) bad += c[2 + y * 3 + x] != a[y + 1][x + 2];
    CHECK(!bad);
    OK(clEnqueueCopyBufferToImage(Q, buf, i2, 8, o0, r1, 0, NULL, NULL));
    p = clEnqueueMapImage(Q, i2, CL_TRUE, CL_MAP_READ | CL_MAP_WRITE, o0, r1, &row, &slice, 0, NULL, NULL, &e); OK(e);
    CHECK(slice == 0 && row >= 32);
    if (p) { for (bad = y = 0; y < 4; y++) for (x = 0; x < 3; x++) { bad += p[(size_t)y * row / 4 + (size_t)x] != a[y + 1][x + 2]; p[(size_t)y * row / 4 + (size_t)x] = 1; } CHECK(!bad); OK(clEnqueueUnmapMemObject(Q, i2, p, 0, NULL, NULL)); }
    k = kernel(prog, "both"); arg(k, 0, i2); run2(k, 8, 6);
    OK(clEnqueueReadImage(Q, i2, CL_TRUE, o0, all, 0, 0, b, 0, NULL, NULL));
    CHECK(b[0][0] == 3 && b[3][2] == 3 && b[5][0] == 1001 && b[0][7] == 15);

    IS(clEnqueueReadImage(Q, i1, CL_TRUE, far, r1, 0, 0, b, 0, NULL, NULL), CL_INVALID_VALUE);
    IS(clEnqueueReadImage(Q, buf, CL_TRUE, o0, r1, 0, 0, b, 0, NULL, NULL), CL_INVALID_MEM_OBJECT);
    IS(clEnqueueReadBuffer(Q, i1, CL_TRUE, 0, 4, b, 0, NULL, NULL), CL_INVALID_MEM_OBJECT);
    IS(clEnqueueCopyImage(Q, i1, i1, o0, o1, r1, 0, NULL, NULL), CL_MEM_COPY_OVERLAP);
    memset(&d, 0, sizeof d);
    d.image_type = CL_MEM_OBJECT_IMAGE2D; d.image_width = 4;
    clCreateImage(C, 0, &f, &d, NULL, &e); IS(e, CL_INVALID_IMAGE_SIZE);
    d.image_height = 4; d.image_row_pitch = 3;
    clCreateImage(C, 0, &f, &d, NULL, &e); IS(e, CL_INVALID_IMAGE_DESCRIPTOR);
    d.image_row_pitch = 0; f.image_channel_order = CL_RGB;
    clCreateImage(C, 0, &f, &d, NULL, &e); IS(e, CL_INVALID_IMAGE_FORMAT_DESCRIPTOR);
    { /* the rows of the program's own memory, with gaps */
        cl_mem u;
        f.image_channel_order = CL_R; d.image_width = 5; d.image_height = 6; d.image_row_pitch = 32;
        u = clCreateImage(C, CL_MEM_USE_HOST_PTR, &f, &d, a, &e); OK(e);
        arg(k, 0, u); run2(k, 5, 6);
        p = clEnqueueMapImage(Q, u, CL_TRUE, CL_MAP_READ, o0, r1, &row, NULL, 0, NULL, NULL, &e); OK(e); CHECK(p == a[0] && row == 32);
        CHECK(a[1][2] == 205 && a[1][5] == 105 && a[5][4] == 1009);
        OK(clEnqueueUnmapMemObject(Q, u, p, 0, NULL, NULL)); OK(clFinish(Q)); OK(clReleaseMemObject(u));
    }
    OK(clReleaseMemObject(i1)); OK(clReleaseMemObject(i2)); OK(clReleaseMemObject(buf)); OK(clReleaseKernel(k));
}

int main(void) {
    start();
    prog = build(src, "-cl-std=CL3.0 -cl-kernel-arg-info");
    { cl_kernel k = kernel(prog, "both"); char s[64]; cl_kernel_arg_access_qualifier q; OK(clGetKernelArgInfo(k, 0, CL_KERNEL_ARG_TYPE_NAME, sizeof s, s, NULL)); CHECK(!strcmp(s, "image2d_t")); OK(clGetKernelArgInfo(k, 0, CL_KERNEL_ARG_ACCESS_QUALIFIER, sizeof q, &q, NULL)); CHECK(q == CL_KERNEL_ARG_ACCESS_READ_WRITE); OK(clReleaseKernel(k)); }
    t_samplers();
    t_formats();
    t_types();
    t_commands();
    OK(clReleaseProgram(prog));
    return finish();
}
