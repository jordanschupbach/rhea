/* The functions that all work-items of a work-group call together. Each one leaves its
   value in local memory, one of them does the work, and all wait before and after; the
   last barrier lets the next call use the same memory (see g_var). On the CPU a
   sub-group is the whole work-group, which the specification allows. Where the device has
   sub-groups (WAVES), these do most of a sum.
   RH_GROUP: the largest work-group of the device, from cc.c. */

#define LAST() barrier(1) /* CLK_LOCAL_MEM_FENCE */
#define ALL_ITEMS() (int)(get_local_size(0) * get_local_size(1) * get_local_size(2))

#define X(T, S) \
T __rh_wg_broadcast_##S(T x, ulong a, ulong b, ulong c) { local T t[1]; T r; if (get_local_id(0) == a && get_local_id(1) == b && get_local_id(2) == c) t[0] = x; LAST(); r = t[0]; LAST(); return r; } \
T __rh_wg_subbroadcast_##S(T x, uint a) { local T t[1]; T r; if (get_local_linear_id() == a) t[0] = x; LAST(); r = t[0]; LAST(); return r; }
X(int, i32) X(uint, u32) X(long, i64) X(ulong, u64) X(float, f32) X(double, f64)
#undef X

#ifdef WAVES
#define X(T, S, OP, DO) \
T __rh_wg_reduce_##OP##_##S(T x) { \
    local T t[RH_GROUP]; T r = sub_group_reduce_##OP(x), a, b; uint i, n = __rh_wave_count(), one; \
    if (n > 1) { \
        one = __rh_wave_elect(); \
        if (one) t[__rh_wave_id()] = r; \
        LAST(); \
        if (one && __rh_wave_id() == 0) { a = r; for (i = 1; i < n; i++) { b = t[i]; a = DO; } t[0] = a; } \
        LAST(); r = t[0]; LAST(); \
    } \
    return r; }
#else
#define X(T, S, OP, DO) \
T __rh_wg_reduce_##OP##_##S(T x) { \
    local T t[RH_GROUP]; T r, a, b; int i, n = ALL_ITEMS(); \
    t[get_local_linear_id()] = x; LAST(); \
    if (get_local_linear_id() == 0) { a = t[0]; for (i = 1; i < n; i++) { b = t[i]; a = DO; } t[0] = a; } \
    LAST(); r = t[0]; LAST(); return r; }
#endif
#define Y(T, S) X(T, S, add, a + b) X(T, S, min, b < a ? b : a) X(T, S, max, b > a ? b : a)
Y(int, i32) Y(uint, u32) Y(long, i64) Y(ulong, u64) Y(float, f32) Y(double, f64)
#undef X
#undef Y

#define X(T, S, OP, NONE, DO) \
T __rh_wg_scan_inclusive_##OP##_##S(T x) { \
    local T t[RH_GROUP]; T r, a, b; int i, n = ALL_ITEMS(); \
    t[get_local_linear_id()] = x; LAST(); \
    if (get_local_linear_id() == 0) { a = t[0]; for (i = 1; i < n; i++) { b = t[i]; a = DO; t[i] = a; } } \
    LAST(); r = t[get_local_linear_id()]; LAST(); return r; } \
T __rh_wg_scan_exclusive_##OP##_##S(T x) { \
    local T t[RH_GROUP]; T r, a, b, c; int i, n = ALL_ITEMS(); \
    t[get_local_linear_id()] = x; LAST(); \
    if (get_local_linear_id() == 0) { a = NONE; for (i = 0; i < n; i++) { b = t[i]; c = DO; t[i] = a; a = c; } } \
    LAST(); r = t[get_local_linear_id()]; LAST(); return r; }
#define Y(T, S, LOW, HIGH) X(T, S, add, 0, a + b) X(T, S, min, HIGH, b < a ? b : a) X(T, S, max, LOW, b > a ? b : a)
Y(int, i32, (-0x7fffffff - 1), 0x7fffffff)
Y(uint, u32, 0u, 0xffffffffu)
Y(long, i64, (-0x7fffffffffffffffL - 1), 0x7fffffffffffffffL)
Y(ulong, u64, 0ul, 0xfffffffffffffffful)
Y(float, f32, as_float(0xff800000u), as_float(0x7f800000u))
Y(double, f64, as_double(0xfff0000000000000ul), as_double(0x7ff0000000000000ul))
#undef X
#undef Y

int __rh_wg_all_i32(int x) { local int t[1]; int r; if (get_local_linear_id() == 0) t[0] = 1; LAST(); if (!x) t[0] = 0; LAST(); r = t[0]; LAST(); return r; }
int __rh_wg_any_i32(int x) { local int t[1]; int r; if (get_local_linear_id() == 0) t[0] = 0; LAST(); if (x) t[0] = 1; LAST(); r = t[0]; LAST(); return r; }
