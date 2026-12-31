/* Images. An image2d_t and the like is a pointer to its description, which the runtime
   library makes; the pixels are in ordinary memory. The compiler turns the calls of
   the program into those of the functions here: kind says which type of image it is,
   and the coordinates always have four elements. All of this is inlined, so for the
   usual sampler, a constant, little of it is left. */

#define RH_IMAGES(X) X(image1d_t) X(image1d_array_t) X(image1d_buffer_t) X(image2d_t) X(image2d_array_t) X(image2d_depth_t) X(image2d_array_depth_t) X(image3d_t)
#define X(name) typedef const global struct __rh_##name { ulong data, slice; uint w, h, d, n, row, order, type, size, count, pad; } *name;
RH_IMAGES(X)
#undef X
typedef const global struct __rh_img { ulong data, slice; uint w, h, d, n, row, order, type, size, count, pad; } *__rh_IMG; /* like rh_Image in rhcc.h */
typedef uint sampler_t;

/* the same numbers as in the table of builtin.c */
#define K1D 0
#define K1DA 1
#define K1DB 2
#define K2D 3
#define K2DA 4
#define K3D 7

#define SNORM8 0x10D0
#define SNORM16 0x10D1
#define UNORM8 0x10D2
#define UNORM16 0x10D3
#define UNORM565 0x10D4
#define UNORM555 0x10D5
#define UNORM101010 0x10D6
#define SIGNED8 0x10D7
#define SIGNED16 0x10D8
#define SIGNED32 0x10D9
#define UNSIGNED8 0x10DA
#define UNSIGNED16 0x10DB
#define UNSIGNED32 0x10DC
#define HALF_FLOAT 0x10DD
#define ORDER_R 0x10B0
#define ORDER_A 0x10B1
#define ORDER_RG 0x10B2
#define ORDER_RA 0x10B3
#define ORDER_RGB 0x10B4
#define ORDER_RGBA 0x10B5
#define ORDER_BGRA 0x10B6
#define ORDER_ARGB 0x10B7
#define ORDER_INTENSITY 0x10B8
#define ORDER_LUMINANCE 0x10B9
#define ORDER_RX 0x10BA
#define ORDER_RGX 0x10BB
#define ORDER_RGBX 0x10BC
#define ORDER_DEPTH 0x10BD
#define ORDER_SRGBA 0x10C1
#define ORDER_SBGRA 0x10C2
#define ORDER_ABGR 0x10C3

/* from what is in memory to red, green, blue and alpha */
#define SWIZZLE(T) \
    if (o == ORDER_RGBA || o == ORDER_SRGBA || o == ORDER_RG || o == ORDER_RGB) return v; /* what is not there is 0, 0, 1 already */ \
    if (o == ORDER_BGRA || o == ORDER_SBGRA) return v.zyxw; \
    if (o == ORDER_ARGB) return v.yzwx; \
    if (o == ORDER_ABGR) return v.wzyx; \
    if (o == ORDER_A) return (T)(0, 0, 0, v.x); \
    if (o == ORDER_RA) return (T)(v.x, 0, 0, v.y); \
    if (o == ORDER_INTENSITY) return v.xxxx; \
    if (o == ORDER_LUMINANCE) return v.xxxw; \
    return v;
float4 __rh_order_f(uint o, float4 v) { SWIZZLE(float4) }
uint4 __rh_order_u(uint o, uint4 v) { SWIZZLE(uint4) }
/* and back */
#define UNSWIZZLE(T) \
    if (o == ORDER_BGRA || o == ORDER_SBGRA) return v.zyxw; \
    if (o == ORDER_ARGB) return v.wxyz; \
    if (o == ORDER_ABGR) return v.wzyx; \
    if (o == ORDER_A) return v.wwww; \
    if (o == ORDER_RA) return v.xwww; \
    return v;
float4 __rh_back_f(uint o, float4 v) { UNSWIZZLE(float4) }
uint4 __rh_back_u(uint o, uint4 v) { UNSWIZZLE(uint4) }

ulong __rh_texel(__rh_IMG p, int4 c) { return p->data + (ulong)c.x * p->size + (ulong)c.y * p->row + (ulong)c.z * p->slice; }

float __rh_linear(float c) { return c <= 0.04045f ? c / 12.92f : powr((c + 0.055f) / 1.055f, 2.4f); } /* sRGB */

/* the 1, 2 or 4 elements of a pixel, as they are in memory */
uint4 __rh_get8(ulong a, uint n) { const global uchar *q = (const global uchar *)a; uint4 v = (uint4)(q[0], 0, 0, 0); if (n > 1) v.y = q[1]; if (n > 2) { v.z = q[2]; v.w = q[3]; } return v; }
uint4 __rh_get16(ulong a, uint n) { const global ushort *q = (const global ushort *)a; uint4 v = (uint4)(q[0], 0, 0, 0); if (n > 1) v.y = q[1]; if (n > 2) { v.z = q[2]; v.w = q[3]; } return v; }
uint4 __rh_get32(ulong a, uint n) { const global uint *q = (const global uint *)a; uint4 v = (uint4)(q[0], 0, 0, 0); if (n > 1) v.y = q[1]; if (n > 2) { v.z = q[2]; v.w = q[3]; } return v; }

float4 __rh_getf(__rh_IMG p, int4 c) {
    ulong a = __rh_texel(p, c);
    uint t = p->type, n = p->count, o = p->order;
    float4 v;
    if (t == UNORM8) {
        v = convert_float4(__rh_get8(a, n)) * (1 / 255.0f);
        if (o == ORDER_SRGBA || o == ORDER_SBGRA) v = (float4)(__rh_linear(v.x), __rh_linear(v.y), __rh_linear(v.z), v.w);
    } else if (t < UNSIGNED32 && t >= SIGNED8) v = 0; /* wrong for read_imagef */
    else if (t == UNORM16) v = convert_float4(__rh_get16(a, n)) * (1 / 65535.0f);
    else if (t == SNORM8) v = max(convert_float4(as_int4(__rh_get8(a, n) << 24) >> 24) * (1 / 127.0f), -1.0f);
    else if (t == SNORM16) v = max(convert_float4(as_int4(__rh_get16(a, n) << 16) >> 16) * (1 / 32767.0f), -1.0f);
    else if (t == HALF_FLOAT) { uint4 u = __rh_get16(a, n); v = (float4)(__rh_h2f_f32((ushort)u.x), __rh_h2f_f32((ushort)u.y), __rh_h2f_f32((ushort)u.z), __rh_h2f_f32((ushort)u.w)); }
    else if (t == UNORM565) { uint u = *(const global ushort *)a; v = (float4)((float)(u >> 11) / 31, (float)(u >> 5 & 63) / 63, (float)(u & 31) / 31, 1); }
    else if (t == UNORM555) { uint u = *(const global ushort *)a; v = (float4)((float)(u >> 10 & 31) / 31, (float)(u >> 5 & 31) / 31, (float)(u & 31) / 31, 1); }
    else if (t == UNORM101010) { uint u = *(const global uint *)a; v = (float4)((float)(u >> 20 & 1023) / 1023, (float)(u >> 10 & 1023) / 1023, (float)(u & 1023) / 1023, 1); }
    else v = as_float4(__rh_get32(a, n));
    if (n < 4 && o != ORDER_RGB && o != ORDER_RGBX) v.w = 1;
    return __rh_order_f(o, v);
}

uint4 __rh_getu(__rh_IMG p, int4 c) {
    ulong a = __rh_texel(p, c);
    uint t = p->type, n = p->count;
    uint4 v;
    if (t == UNSIGNED8) v = __rh_get8(a, n);
    else if (t == SIGNED8) v = as_uint4(as_int4(__rh_get8(a, n) << 24) >> 24);
    else if (t == UNSIGNED16) v = __rh_get16(a, n);
    else if (t == SIGNED16) v = as_uint4(as_int4(__rh_get16(a, n) << 16) >> 16);
    else v = __rh_get32(a, n);
    if (n < 4) v.w = 1;
    return __rh_order_u(p->order, v);
}

/* ---- where to read ---- */

/* Outside the image alpha is 0 for Rx, RGx and RGBx, though it is 1 inside: OpenCL C 3.0, 6.15.15.1.1. The Khronos tests expect 1 there. */
int __rh_has_alpha(uint o) { return !(o == ORDER_R || o == ORDER_RG || o == ORDER_RGB || o == ORDER_LUMINANCE || o == ORDER_DEPTH); }
int __rh_outside(__rh_IMG p, int4 c) { return (uint)c.x >= p->w || (uint)c.y >= p->h || (uint)c.z >= p->d; } /* h and d are 1 if the image has no such side */

#define MODE(s) ((s) & 14)
#define CLAMP_ 4
#define REPEAT_ 6
#define MIRROR_ 8

int __rh_fix(uint s, int i, uint n) { return MODE(s) == CLAMP_ ? clamp(i, -1, (int)n) : clamp(i, 0, (int)n - 1); }

int __rh_near(uint s, float c, uint n) {
    int i;
    if (MODE(s) == REPEAT_) { i = (int)floor((c - floor(c)) * n); return i > (int)n - 1 ? i - (int)n : i; }
    if (MODE(s) == MIRROR_) return min((int)floor(fabs(c - 2 * rint(0.5f * c)) * n), (int)n - 1);
    if (s & 1) c *= n;
    return __rh_fix(s, convert_int_sat(floor(c)), n);
}
float4 __rh_two(uint s, float c, uint n) { /* two neighbours, and how far it is from the first */
    float u;
    int i, j;
    if (MODE(s) == REPEAT_) {
        u = (c - floor(c)) * n - 0.5f;
        i = (int)floor(u); j = i + 1;
        if (i < 0) i += (int)n;
        if (j > (int)n - 1) j -= (int)n;
    } else if (MODE(s) == MIRROR_) {
        u = fabs(c - 2 * rint(0.5f * c)) * n - 0.5f;
        i = (int)floor(u); j = min(i + 1, (int)n - 1); i = max(i, 0);
    } else {
        if (s & 1) c *= n;
        u = c - 0.5f;
        i = convert_int_sat(floor(u));
        j = __rh_fix(s, add_sat(i, 1), n); i = __rh_fix(s, i, n);
    }
    return (float4)(as_float(i), as_float(j), u - floor(u), 0);
}
int __rh_layer(float c, uint n) { return clamp(convert_int_sat(rint(c)), 0, (int)n - 1); }

float4 __rh_pick_f(__rh_IMG p, uint s, int4 c) {
    if (MODE(s) == CLAMP_ && __rh_outside(p, c)) return (float4)(0, 0, 0, __rh_has_alpha(p->order) ? 0 : 1);
    return __rh_getf(p, c);
}
uint4 __rh_pick_u(__rh_IMG p, uint s, int4 c) {
    if (MODE(s) == CLAMP_ && __rh_outside(p, c)) return (uint4)(0, 0, 0, __rh_has_alpha(p->order) ? 0 : 1);
    return __rh_getu(p, c);
}

int4 __rh_nearest(__rh_IMG p, int kind, uint s, float4 c) {
    int4 i = (int4)(__rh_near(s, c.x, p->w), 0, 0, 0);
    if (kind == K1DA) i.y = __rh_layer(c.y, p->h);
    if (kind >= K2D) i.y = __rh_near(s, c.y, p->h);
    if (kind == K2DA) i.z = __rh_layer(c.z, p->d);
    if (kind == K3D) i.z = __rh_near(s, c.z, p->d);
    return i;
}
int4 __rh_exact(__rh_IMG p, int kind, uint s, int4 c) { /* coordinates that are integers */
    int4 i = (int4)(__rh_fix(s, c.x, p->w), 0, 0, 0);
    if (kind == K1DA) i.y = clamp(c.y, 0, (int)p->h - 1);
    if (kind >= K2D) i.y = __rh_fix(s, c.y, p->h);
    if (kind == K2DA) i.z = clamp(c.z, 0, (int)p->d - 1);
    if (kind == K3D) i.z = __rh_fix(s, c.z, p->d);
    return i;
}

/* ---- the functions ---- */

float4 __rh_read_imagef_f(__rh_IMG p, int kind, uint s, float4 c) {
    float4 x, y, z, r;
    int zz;
    if (!(s & 32)) return __rh_pick_f(p, s, __rh_nearest(p, kind, s, c));
    x = __rh_two(s, c.x, p->w);
    zz = kind == K2DA ? __rh_layer(c.z, p->d) : 0;
    if (kind < K2D) {
        int yy = kind == K1DA ? __rh_layer(c.y, p->h) : 0;
        return __rh_pick_f(p, s, (int4)(as_int(x.x), yy, 0, 0)) * (1 - x.z) + __rh_pick_f(p, s, (int4)(as_int(x.y), yy, 0, 0)) * x.z;
    }
    y = __rh_two(s, c.y, p->h);
    if (kind == K3D) { z = __rh_two(s, c.z, p->d); zz = as_int(z.x); }
    r = __rh_pick_f(p, s, (int4)(as_int(x.x), as_int(y.x), zz, 0)) * ((1 - x.z) * (1 - y.z)) + __rh_pick_f(p, s, (int4)(as_int(x.y), as_int(y.x), zz, 0)) * (x.z * (1 - y.z))
      + __rh_pick_f(p, s, (int4)(as_int(x.x), as_int(y.y), zz, 0)) * ((1 - x.z) * y.z) + __rh_pick_f(p, s, (int4)(as_int(x.y), as_int(y.y), zz, 0)) * (x.z * y.z);
    if (kind == K3D) {
        zz = as_int(z.y);
        r = r * (1 - z.z) + z.z * (__rh_pick_f(p, s, (int4)(as_int(x.x), as_int(y.x), zz, 0)) * ((1 - x.z) * (1 - y.z)) + __rh_pick_f(p, s, (int4)(as_int(x.y), as_int(y.x), zz, 0)) * (x.z * (1 - y.z))
          + __rh_pick_f(p, s, (int4)(as_int(x.x), as_int(y.y), zz, 0)) * ((1 - x.z) * y.z) + __rh_pick_f(p, s, (int4)(as_int(x.y), as_int(y.y), zz, 0)) * (x.z * y.z));
    }
    return r;
}
float4 __rh_read_imagef_i(__rh_IMG p, int kind, uint s, int4 c) { return __rh_pick_f(p, s, __rh_exact(p, kind, s, c)); }
uint4 __rh_read_imageui_f(__rh_IMG p, int kind, uint s, float4 c) { return __rh_pick_u(p, s, __rh_nearest(p, kind, s, c)); }
uint4 __rh_read_imageui_i(__rh_IMG p, int kind, uint s, int4 c) { return __rh_pick_u(p, s, __rh_exact(p, kind, s, c)); }

void __rh_put8(ulong a, uint n, uint4 v) { global uchar *q = (global uchar *)a; q[0] = (uchar)v.x; if (n > 1) q[1] = (uchar)v.y; if (n > 2) { q[2] = (uchar)v.z; q[3] = (uchar)v.w; } }
void __rh_put16(ulong a, uint n, uint4 v) { global ushort *q = (global ushort *)a; q[0] = (ushort)v.x; if (n > 1) q[1] = (ushort)v.y; if (n > 2) { q[2] = (ushort)v.z; q[3] = (ushort)v.w; } }
void __rh_put32(ulong a, uint n, uint4 v) { global uint *q = (global uint *)a; q[0] = v.x; if (n > 1) q[1] = v.y; if (n > 2) { q[2] = v.z; q[3] = v.w; } }

void __rh_write_imagef(__rh_IMG p, int kind, int4 c, float4 v) {
    uint t = p->type, n = p->count;
    ulong a;
    if (kind < K2D && kind != K1DA) c.y = 0;
    if (kind < K2DA) c.z = 0;
    if (__rh_outside(p, c)) return;
    a = __rh_texel(p, c);
    v = __rh_back_f(p->order, v);
    if (t == UNORM8) __rh_put8(a, n, convert_uint4_sat_rte(clamp(v, 0.0f, 1.0f) * 255.0f));
    else if (t == UNORM16) __rh_put16(a, n, convert_uint4_sat_rte(clamp(v, 0.0f, 1.0f) * 65535.0f));
    else if (t == SNORM8) __rh_put8(a, n, as_uint4(convert_int4_sat_rte(clamp(v, -1.0f, 1.0f) * 127.0f)));
    else if (t == SNORM16) __rh_put16(a, n, as_uint4(convert_int4_sat_rte(clamp(v, -1.0f, 1.0f) * 32767.0f)));
    else if (t == HALF_FLOAT) __rh_put16(a, n, (uint4)(__rh_f2h_f32(v.x, 1), __rh_f2h_f32(v.y, 1), __rh_f2h_f32(v.z, 1), __rh_f2h_f32(v.w, 1)));
    else if (t == UNORM565) { uint4 u = convert_uint4_sat_rte(clamp(v, 0.0f, 1.0f) * (float4)(31, 63, 31, 0)); *(global ushort *)a = (ushort)(u.x << 11 | u.y << 5 | u.z); }
    else if (t == UNORM555) { uint4 u = convert_uint4_sat_rte(clamp(v, 0.0f, 1.0f) * 31.0f); *(global ushort *)a = (ushort)(u.x << 10 | u.y << 5 | u.z); }
    else if (t == UNORM101010) { uint4 u = convert_uint4_sat_rte(clamp(v, 0.0f, 1.0f) * 1023.0f); *(global uint *)a = u.x << 20 | u.y << 10 | u.z; }
    else __rh_put32(a, n, as_uint4(v));
}
void __rh_write_imageui(__rh_IMG p, int kind, int4 c, uint4 v) { /* whether the numbers have a sign is up to the image: SPIR-V does not say it */
    uint t = p->type, n = p->count;
    ulong a;
    if (kind < K2D && kind != K1DA) c.y = 0;
    if (kind < K2DA) c.z = 0;
    if (__rh_outside(p, c)) return;
    a = __rh_texel(p, c);
    if (t == SIGNED8) v = as_uint4(clamp(as_int4(v), -128, 127));
    else if (t == SIGNED16) v = as_uint4(clamp(as_int4(v), -32768, 32767));
    else if (t == UNSIGNED8) v = min(v, 255u);
    else if (t == UNSIGNED16) v = min(v, 65535u);
    v = __rh_back_u(p->order, v);
    if (t == SIGNED8 || t == UNSIGNED8) __rh_put8(a, n, v);
    else if (t == SIGNED16 || t == UNSIGNED16) __rh_put16(a, n, v);
    else __rh_put32(a, n, v);
}
void __rh_write_imagei(__rh_IMG p, int kind, int4 c, int4 v) { __rh_write_imageui(p, kind, c, as_uint4(v)); }

int __rh_get_image_width(__rh_IMG p) { return (int)p->w; }
int __rh_get_image_height(__rh_IMG p) { return (int)p->h; }
int __rh_get_image_depth(__rh_IMG p) { return (int)p->d; }
size_t __rh_get_image_array_size(__rh_IMG p) { return p->n; }
int __rh_get_image_channel_data_type(__rh_IMG p) { return (int)p->type; }
int __rh_get_image_channel_order(__rh_IMG p) { return (int)p->order; }
int4 __rh_get_image_dim(__rh_IMG p) { return (int4)((int)p->w, (int)p->h, (int)p->d, 0); }
