/* Types and expressions: sizes, conversions, bit-fields, unions, enumerations, switch, goto. */
#include "check.h"
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
int failures;

typedef enum { RED, GREEN = 5, BLUE, LAST = BLUE + 10 } Colour;
enum { BIG = 0x7fffffff };
struct Bits { unsigned a : 3; int b : 5; unsigned c : 24, d : 1; unsigned long e : 40; bool f : 1; };
struct Pad { char a; double b; char c; short d; int e; };
struct __attribute__((packed)) Packed { char a; double b; short c; };
struct Outer { int k; union { struct { int x, y; }; long both; double d; }; struct Outer *next; };
typedef struct { _Alignas(16) char a; char b; } Aligned;
_Static_assert(sizeof(long) == 8 && sizeof(struct Pad) == 24, "the usual sizes");
_Static_assert(offsetof(struct Pad, e) == 20 && offsetof(struct Outer, y) == 12, "offsets");

static volatile int one = 1, zero;
static int classify(int c) {
    switch (c) {
    case -5: return 1;
    case 'a': case 'b': c = 2; break;
    case 1000000: { int k = 3; return k; }
    default: c = 9; break;
    case 7: c++; /* fall through */
    case 8: c *= 10;
    }
    return c;
}
static int gotos(int n) {
    int s = 0;
again:
    if (n <= 0) goto done;
    s += n--;
    if (n == 3) goto done;
    goto again;
done:
    return s;
}
#define KIND(x) _Generic((x), int: 1, long: 2, double: 3, float: 4, char *: 5, const char *: 6, default: 0)
#define SQUARE(x) ((x) * (x))
#define JOIN(a, b) a##b
#define VAR(...) sizeof((int[]){__VA_ARGS__}) / sizeof(int)

int main(void) {
    int i = 5, j, *p = &i, arr[2][3] = {{1, 2, 3}, {4}};
    unsigned u = 3000000000u;
    int64_t l = -5;
    uint64_t ul = 0xffffffffffffff00ull;
    unsigned char uc = 250;
    signed char sc = -3;
    short sh = -30000;
    float f = 0.1f;
    double d = 0.1;
    CHECK(sizeof(char) == 1 && sizeof(void *) == 8 && sizeof(size_t) == 8 && sizeof(long double) == 16 && sizeof arr == 24 && sizeof *arr == 12 && sizeof "abc" == 4 && sizeof(Colour) == 4);
    CHECK(sizeof(struct Packed) == 11 && sizeof(Aligned) == 32 - 0 * 1 - 16 + 0 && _Alignof(double) == 8 && _Alignof(Aligned) == 16);
    CHECK(BLUE == 6 && LAST == 16 && BIG == INT_MAX && (int)GREEN == 5);
    CHECK((unsigned char)(uc + 10) == 4 && uc + 10 == 260 && (signed char)200 == -56 && sc >> 1 == -2 && (unsigned)sc > 100u);
    CHECK(-1 > 0u && (long)-1 < 0u && l / 2 == -2 && l % 2 == -1 && l >> 1 == -3 && ul >> 60 == 15 && (int)ul == -256);
    CHECK(u / 7 == 428571428 && u % 7 == 4 && (int)u < 0 && (int64_t)u == 3000000000 && (int64_t)(int)u == -1294967296 && sh * sh == 900000000);
    CHECK(i / one == 5 && i * -one == -5 && (i + 6) / 4 == 2 && -(i + 6) / 4 == -2 && -(i + 6) % 4 == -3 && (unsigned)i / 4 == 1 && i / 3 == 1 && i % 3 == 2);
    CHECK((float)d == f && (double)f != d && (int)3.99 == 3 && (int)-3.99 == -3 && (unsigned)3e9 == 3000000000u && (double)ul == 18446744073709551360.0 && (uint64_t)(d * 1e20) == 10000000000000000000ull);
    d = 1e19; CHECK((uint64_t)d == 10000000000000000000ull && (double)(uint64_t)d == 1e19 && (float)ul == 18446744073709551616.0f);
    d = (double)l; CHECK(d == -5 && (float)u == 3e9f && (double)u == 3e9 && (int64_t)-2.5f == -2);
    CHECK(i++ + ++i == 12 && i == 7 && i-- == 7 && --i == 5 && (i += 3) == 8 && (i <<= 2) == 32 && (i ^= 5) == 37 && (i %= 10) == 7 && (i -= 2, i) == 5);
    uc += 10; CHECK(uc == 4); uc -= 5; CHECK(uc == 255); uc >>= 3; CHECK(uc == 31); sh -= 10000; CHECK(sh == 25536);
    f += 1; f *= 2; CHECK(f == 2.2f && (f > 2 ? 1 : 0) && !(f != f) && -f < 0);
    d = zero ? 1.0 : nan(""); CHECK(d != d && !(d < 1) && !(d > 1) && !(d == d) && !(d <= 1) && !(d >= 1) && isnan(d) && !isnan(1.0) && isinf(INFINITY) && signbit(-0.0) && isfinite(1.0f) && NAN != NAN);
    CHECK((d < 1 || d >= 1) == 0 && (!(d < 1) && one));
    CHECK(fabs(-2.5) == 2.5 && sqrt(16.0) == 4 && fabsf(-1.f) == 1 && sqrtf(9.f) == 3 && hypot(3, 4) == 5 && fabs(sin(1) - 0.8414709848078965) < 1e-15);
    CHECK(DBL_MAX > 1e308 && FLT_EPSILON == 1.1920928955078125e-7f && DBL_EPSILON == 2.220446049250313e-16 && HUGE_VAL > DBL_MAX && UINT64_MAX == ~0ull && INT64_MIN < 0 && LONG_MAX == INT64_MAX && UCHAR_MAX == 255 && CHAR_MIN == -128);
    CHECK(*p == 5 && p[0] == 5 && &p[3] - p == 3 && (p + 2 > p) && (char *)(p + 1) - (char *)p == 4 && arr[1][0] == 4 && arr[1][2] == 0 && *(*(arr + 1) - 1) == 3 && &arr[1] - arr == 1);
    { bool b = 256; CHECK(b == 1 && sizeof b == 1); b = 0.5; CHECK(b); b = !p; CHECK(!b); b = p; CHECK(b); }
    {
        struct Bits b = {5, -3, 0xabcdef, 1, 0x123456789aul, true};
        CHECK(sizeof b == 16 && b.a == 5 && b.b == -3 && b.c == 0xabcdef && b.d == 1 && b.e == 0x123456789aul && b.f);
        b.a = 9; b.b += 20; b.c++; b.e = ~0ul; b.f = 0;
        CHECK(b.a == 1 && b.b == -15 && b.c == 0xabcdf0 && b.d == 1 && b.e == 0xfffffffffful && !b.f && (b.a = 15) == 7 && b.a++ == 7 && b.a == 0 && b.b == -15);
    }
    { struct Outer o = {.k = 1, .y = 7, .next = &o}; CHECK(o.x == 0 && o.both == 7L << 32 && o.next->next->y == 7); o.d = 1; CHECK(o.both == 0x3ff0000000000000); }
    { struct Packed q = {1, 2.5, 3}, r = q; r.b *= 2; CHECK(q.b == 2.5 && r.b == 5 && r.c == 3 && offsetof(struct Packed, c) == 9); }
    CHECK(classify(-5) == 1 && classify('b') == 2 && classify(1000000) == 3 && classify(7) == 80 && classify(8) == 80 && classify(12) == 9 && gotos(10) == 49 && gotos(2) == 3);
    CHECK(KIND(1) == 1 && KIND(1L) == 2 && KIND(1.0) == 3 && KIND(1.f) == 4 && KIND("a") == 5 && KIND((const char *)0) == 6 && KIND(p) == 0 && KIND((char)1) == 0);
    CHECK(SQUARE(3 + 1) == 16 && JOIN(1, 2) == 12 && VAR(1, 2, 3) == 3 && __LINE__ > 80 && sizeof __func__ == 5);
    SAME(__func__, "main");
    SAME("a" "b\x41\102\n" "c", "abAB\nc");
    for (i = 0, j = 10; i < j; i++, j--) { if (i == 2) continue; if (i == 4) break; }
    CHECK(i == 4 && j == 6);
    do i--; while (i > 0);
    CHECK(i == 0);
    { int k = 0; for (int i = 0; i < 10; i++) { int k2 = i; { int i = 100; k += i * k2; } } CHECK(k == 4500 && i == 0); }
    { typeof(l) m = 3; __typeof__(int *) q = &j; CHECK(sizeof m == 8 && *q == 6); }
    { const char *names[] = {[2] = "two", [0] = "zero"}; CHECK(sizeof names == 24 && !names[1]); SAME(names[2], "two"); }
    { char buf[8] = "hi", exact[2] = "hi"; CHECK(buf[2] == 0 && buf[7] == 0 && exact[1] == 'i'); }
    { int v = ({ int a = 3; a * 2; }); CHECK(v == 6); }
    { struct Pad a = {'x', 1.5, 'y', 2, 3}, b, *q = &b; *q = a; b.e = 9; a = one ? b : a; CHECK(a.e == 9 && a.b == 1.5 && ((struct Pad){.d = 4}).d == 4); }
    { /* a copy that is large enough for a loop */
        static struct { double a[70]; char b[7]; } x, y, z;
        for (i = 0; i < 70; i++) x.a[i] = i;
        for (i = 0; i < 7; i++) x.b[i] = (char)(i + 1);
        z = y; y = x;
        for (i = j = 0; i < 70; i++) j += y.a[i] == i && z.a[i] == 0;
        for (i = 0; i < 7; i++) j += y.b[i] == i + 1 && z.b[i] == 0 && x.b[i] == i + 1;
        CHECK(j == 77);
    }
    return failures != 0;
}
