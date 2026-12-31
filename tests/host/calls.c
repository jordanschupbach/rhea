/* Calls: recursion, pointers to functions, many arguments, structures by value, "...". */
#include "check.h"
#include <stdarg.h>
#include <stdlib.h>
int failures;

typedef struct { float x, y; } V2;
typedef struct { double r, i; } Z;
typedef struct { long a; double b; } Mixed;
typedef struct { double b; int a; } Mixed2;
typedef struct { char c[3]; } Three;
typedef struct { void *p; size_t off, ld; int m, n; } Big;
typedef struct { float x, y, z; } V3;
typedef int (*Op)(int, int);
typedef struct { const char *name; Op f; } Entry;

static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static int even(unsigned n);
static int odd(unsigned n) { return n ? even(n - 1) : 0; }
static int even(unsigned n) { return n ? odd(n - 1) : 1; }
static int add(int a, int b) { return a + b; }
static int sub(int a, int b) { return a - b; }
static const Entry ops[] = {{"add", add}, {"sub", &sub}};
static Op pick(const char *s) { size_t i; for (i = 0; i < sizeof ops / sizeof *ops; i++) if (!strcmp(ops[i].name, s)) return ops[i].f; return NULL; }
static int (*choose(int k))(int, int) { return k ? add : *sub; }

static long many(int a, long b, short c, char d, unsigned e, long f, int g, long h, unsigned char i) { return a + b * 2 + c * 3 + d * 4 + e * 5L + f * 6 + g * 7L + h * 8 + i * 9; }
static double floats(double a, float b, double c, float d, double e, float f, double g, float h, double i, float j, int k) { return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + k; }

static V2 v2(float x, float y) { V2 v = {x, y}; return v; }
static Z zmul(Z a, Z b) { Z c; c.r = a.r * b.r - a.i * b.i; c.i = a.r * b.i + a.i * b.r; return c; }
static Mixed mixed(Mixed m, int k) { m.a += k; m.b *= k; return m; }
static Mixed2 mixed2(Mixed2 m) { m.a = -m.a; m.b = -m.b; return m; }
static Three three(Three t) { char c = t.c[0]; t.c[0] = t.c[2]; t.c[2] = c; return t; }
static V3 v3(V3 v) { v.x += 1; v.y += 2; v.z += 3; return v; }
static Big big(int before, Big b, int after) { b.off += (size_t)before; b.n = after; return b; }
static size_t lots(Big a, Big b, Z z, int k) { return a.off + b.off * 10 + (size_t)z.r * 100 + (size_t)k * 1000; }

static double sum(const char *what, ...) {
    va_list ap, two;
    double s = 0;
    int pass;
    va_start(ap, what);
    va_copy(two, ap);
    for (pass = 0; pass < 2; pass++) {
        const char *p;
        for (p = what; *p; p++) switch (*p) {
            case 'i': s += pass ? va_arg(two, int) : va_arg(ap, int); break;
            case 'l': s += (double)(pass ? va_arg(two, long) : va_arg(ap, long)); break;
            case 'd': s += pass ? va_arg(two, double) : va_arg(ap, double); break;
            case 's': s += (double)strlen(pass ? va_arg(two, char *) : va_arg(ap, char *)); break;
            case 'z': { Z z = pass ? va_arg(two, Z) : va_arg(ap, Z); s += z.r * z.i; break; }
            case 'm': { Mixed m = pass ? va_arg(two, Mixed) : va_arg(ap, Mixed); s += (double)m.a * m.b; break; }
            case 'b': { Big b = pass ? va_arg(two, Big) : va_arg(ap, Big); s += (double)b.off + b.n; break; }
        }
    }
    va_end(two);
    va_end(ap);
    return s / 2;
}
static char *text(char *out, const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsprintf(out, fmt, ap); va_end(ap); return out; }

static int calls;
static int compare(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; calls++; return (x > y) - (x < y); }
static void each(int n, void (*f)(int, void *), void *p) { while (n--) f(n, p); }
static void into(int i, void *p) { *(long *)p += i; }
static inline int twice(int x) { if (x < 0) return -1; return x * 2; }
static inline V2 flip(V2 a) { return v2(a.y, a.x); }
int main(int argc, char **argv) {
    char s[200];
    double d[100];
    long total = 0;
    int i;
    Op table[2][2] = {{add, sub}, {sub, add}}, *row = table[1];
    CHECK(argc == 1 && argv[0] && !argv[1]);
    CHECK(fib(20) == 6765 && even(10) && !even(7));
    CHECK(pick("add")(2, 3) == 5 && (*pick("sub"))(2, 3) == -1 && !pick("mul"));
    CHECK(choose(1)(4, 5) == 9 && (**choose(0))(4, 5) == -1 && row[0](1, 2) == -1 && table[1][1](1, 2) == 3);
    CHECK(many(1, 2, 3, 4, 5, 6, 7, 8, 9) == 285 && many(-1, -2, -3, -4, 5, -6, -7, -8, 200) == -1 - 4 - 9 - 16 + 25 - 36 - 49 - 64 + 1800);
    CHECK(floats(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11) == 396);
    { V2 a = flip(v2(1, 2)); CHECK(a.x == 2 && a.y == 1 && v2(3, 4).y == 4); }
    { Z a = {1, 2}, b = {3, 4}, c = zmul(a, zmul(a, b)); CHECK(c.r == -25 && c.i == 0); }
    { Mixed m = {5, 1.5}; m = mixed(m, 3); CHECK(m.a == 8 && m.b == 4.5); }
    { Mixed2 m = {1.5, 5}; m = mixed2(m); CHECK(m.a == -5 && m.b == -1.5); }
    { Three t = {{1, 2, 3}}; t = three(t); CHECK(t.c[0] == 3 && t.c[1] == 2 && t.c[2] == 1); }
    { V3 v = {1, 2, 3}; v = v3(v); CHECK(v.x == 2 && v.y == 4 && v.z == 6); }
    { Big b = {s, 10, 20, 30, 40}, c = big(5, b, 7); Z z = {3, 0}; CHECK(c.p == s && c.off == 15 && c.ld == 20 && c.m == 30 && c.n == 7 && b.off == 10); CHECK(lots(b, c, z, 4) == 10 + 150 + 300 + 4000); }
    {
        Z z = {2, 3}; Mixed m = {4, 0.5}; Big b = {0, 7, 0, 0, 1};
        CHECK(sum("iilld", 1, 2, 3L, 4L, 5.5) == 15.5);
        CHECK(sum("iiiiiiiiddddddddddsz", 1, 2, 3, 4, 5, 6, 7, 8, 1., 2., 3., 4., 5., 6., 7., 8., 9., 10., "abc", z) == 36 + 55 + 3 + 6);
        CHECK(sum("zmbimmmmzzzz", z, m, b, 9, m, m, m, m, z, z, z, z) == 6 + 2 + 8 + 9 + 8 + 24);
        CHECK(sum("fd", 1.0) == 1.0);
    }
    SAME(text(s, "%d %s %.3f %c %lu %5.2e|%-4d|%04x", -5, "abc", 3.14159, 'x', 1234567890123UL, 12345.678, 42, 255), "-5 abc 3.142 x 1234567890123 1.23e+04|42  |00ff");
    { float f = 1.5f; short h = -7; unsigned char c = 200; SAME(text(s, "%g %d %d", f, h, c), "1.5 -7 200"); }
    for (i = 0; i < 100; i++) d[i] = (i * 37) % 101;
    qsort(d, 100, sizeof *d, compare);
    for (i = 1; i < 100; i++) if (d[i - 1] > d[i]) break;
    CHECK(i == 100 && calls > 99);
    each(100, into, &total);
    CHECK(total == 4950 && twice(4) == 8 && twice(-4) == -1);
    { int (*p)(const char *, ...) = printf; CHECK(p != NULL && p("%s", "") == 0); }
    if (failures) return 1;
    exit(0);
}
