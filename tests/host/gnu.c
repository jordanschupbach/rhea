/* What programs expect of GCC and Clang: attributes, vectors, initializers, built-in functions. */
#include "check.h"
#include <stddef.h>
#include <stdint.h>
#include <wchar.h>
#include <uchar.h>
int failures;

static int started;
__attribute__((constructor)) static void first(void) { started = 5; }
__attribute__((noinline, unused)) static int real_name(int a) { return a + 1; }
/* a definition for inlining only, as in gmp.h: it must not appear in the object, where it would refer to what is not there */
int not_there(int a);
int inline_only(int a);
extern __inline__ __attribute__((__gnu_inline__)) int inline_only(int a) { return not_there(a) + 1; }
int inline_only(int a);
extern int other_name(int) __attribute__((alias("real_name")));
extern int missing(void) __attribute__((weak));
int soft(void); __attribute__((weak)) int soft(void) { return 3; }
extern size_t length(const char *) __asm__("strlen");

typedef int V4 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));
typedef unsigned char B32 __attribute__((vector_size(32)));
struct __attribute__((packed)) Tight { unsigned a : 3; uint64_t b : 60; unsigned c : 9; };
struct Named { int x; struct { int y, z; } in; const char *s; int tail[]; };
static struct Named named = {.s = "s", .in.z = 3, .x = 1, .tail = {1, 2, 3}};
static int ranges[20] = {[2 ... 5] = 7, [10] = 1, 2, [15 ... 16] = 3};
static struct { int k; int *p; } points = {sizeof(int), (int[]){4, 5, 6}};
static struct Tight tight = {5, 0x123456789abcdef, 300};
static V4 global = {1, 2, 3, 4};
static int aligned __attribute__((aligned(128)));
static __thread int local = 9;
#pragma pack(push, 1)
struct Pack1 { char a; long b; int c : 20, d : 20; };
#pragma pack(4)
struct Pack4 { char a; long b; };
#pragma pack(pop)
_Pragma("pack(2)") struct Pack2 { char a; int b; }; _Pragma("pack()")
struct Loose { char a; long b; };
enum Small { ONE = 1, TWO } __attribute__((unused));

static V4 twice(V4 a) { return a + a; }
static int unlikely(int a) { if (__builtin_expect(a < 0, 0)) __builtin_unreachable(); return a; }

static int absent_ref(void) __attribute__((weakref("there_is_no_such_function")));
#define NO_WARNING(w) _Pragma(#w)
NO_WARNING(GCC diagnostic ignored "-Wunused")
static int class_of(double x) { return __builtin_fpclassify(1, 2, 3, 4, 5, x); } /* nan, infinite, normal, subnormal, zero */

int main(void) {
    int i, r, s = 0;
    unsigned u;
    long l;
    V4 v = twice(global), w;
    F4 f = {1.5f, -2, 3, 0};
    B32 b;
    CHECK(started == 5 && other_name(4) == 5 && !missing && soft() == 3 && length("four") == 4);
    for (i = 0; i < 20; i++) s += ranges[i]; CHECK(s == 37 && ranges[11] == 2);
    CHECK(named.in.z == 3 && named.in.y == 0 && named.tail[2] == 3 && points.p[1] == 5 && ((uintptr_t)&aligned & 127) == 0 && local == 9);
    CHECK(sizeof tight == 9 && tight.a == 5 && tight.b == 0x123456789abcdef && tight.c == 300);
    tight.b++; tight.c = 511; CHECK(tight.b == 0x123456789abcdf0 && tight.a == 5 && tight.c == 511);
    /* vectors */
    CHECK(v[0] == 2 && v[3] == 8); v[1] = 10; v *= 3; CHECK(v[1] == 30 && v[2] == 18);
    w = v > 20; CHECK(w[0] == 0 && w[1] == -1 && w[3] == -1);
    w = (v & 0xf) << 1 | 1; CHECK(w[0] == 13 && w[2] == 5 && (w = -w)[0] == -13);
    f = f * 2 + 1; CHECK(f[0] == 4 && f[1] == -3 && ((V4)f)[3] == 0x3f800000);
    w = __builtin_shuffle(v, (V4){3, 2, 1, 0}); CHECK(w[0] == v[3] && w[3] == v[0]);
    memset(&b, 3, sizeof b); b += b; CHECK(b[31] == 6 && sizeof b == 32);
    /* built-in functions */
    CHECK(__builtin_clz(1) == 31 && __builtin_ctzll(8) == 3 && __builtin_popcountl(255) == 8 && __builtin_ffs(0) == 0 && __builtin_bswap32(0x01020304) == 0x04030201 && __builtin_parity(7) == 1);
    CHECK(__builtin_add_overflow(2147483647, 1, &r) && r == -2147483647 - 1 && !__builtin_mul_overflow(5, 6, &u) && u == 30 && __builtin_sub_overflow(1u, 2u, &u) && __builtin_mul_overflow(1l << 62, 2, &l));
    CHECK(__builtin_constant_p(3) && !__builtin_constant_p(s) && __builtin_types_compatible_p(int, typeof(s)) && __builtin_choose_expr(1, 5, "x") == 5 && unlikely(4) == 4);
    CHECK(__builtin_offsetof(struct Named, in.z) == 8 && __builtin_isnan(__builtin_nan("")) && __builtin_isinf_sign(-__builtin_inf()) == -1 && __builtin_huge_val() > 1e308);
    { char d[8]; __builtin_memcpy(d, "abc", 4); CHECK(__builtin_strcmp(d, "abc") == 0 && __builtin_strlen(d) == 3); }
    { struct Pack1 p = {1, 1l << 40, -5, 77}; CHECK(sizeof p == 14 && sizeof(struct Pack4) == 12 && sizeof(struct Pack2) == 6 && sizeof(struct Loose) == 16 && p.b == 1l << 40 && p.c == -5 && p.d == 77); }
    /* characters */
    CHECK(L'\u00e9' == 0xe9 && sizeof L"ab" == 12 && u"\U0001F600"[0] == 0xd83d && sizeof u8"\u00e9" == 3 && U"\U0001F600"[0] == 0x1f600 && wcslen(L"a" "bc") == 3);
    { char vis[] = "a\x41" "1" "\e[" "\101"; CHECK(vis[1] == 'A' && vis[3] == 27 && vis[5] == 'A'); }
#pragma push_macro("CHECK")
#undef CHECK
#pragma pop_macro("CHECK")
#if !__has_include(<stdio.h>) || __has_include("nowhere.h") || !defined(__GNUC__)
    CHECK(!"__has_include");
#endif
    CHECK(__COUNTER__ + 1 == __COUNTER__);
    CHECK(!absent_ref);
    CHECK(class_of(__builtin_nan("")) == 1 && class_of(-__builtin_inf()) == 2 && class_of(1.5) == 3 && class_of(1e-310) == 4 && class_of(-0.0) == 5);
    return failures != 0;
}
