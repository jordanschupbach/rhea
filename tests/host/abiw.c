/* Calls with long double, __int128, _Complex and vectors, between two compilers.
   Built twice, with -DPART=1 and -DPART=2; each half calls the other. */
#include <stdarg.h>
#include <stdio.h>
#define CHECK(e) ((e) ? (void)0 : (void)(printf("part %d, line %d: %s\n", PART, __LINE__, #e), bad++))
#define JOIN_(a, b) a##b
#define JOIN(a, b) JOIN_(a, b)
#if PART == 1
#define ME(n) one_##n
#define YOU(n) two_##n
#else
#define ME(n) two_##n
#define YOU(n) one_##n
#endif
typedef long double L;
typedef long double _Complex LC;
typedef __int128 Q;
typedef float V4 __attribute__((vector_size(16)));
typedef struct { L v; } SL;
typedef struct { L v; int k; } SLI;
typedef struct { Q v; } SQ;
typedef struct { float _Complex c; } SC;
typedef struct { V4 v; } SV;
typedef struct { _Alignas(16) long a, b; } S16;
#define DECL(P) \
    L P(ld)(int k, L a, double d, L b); Q P(i128)(int a, Q b, Q c, long d, Q e); float _Complex P(cf)(float _Complex a, int k); double _Complex P(cd)(double _Complex a, double x, double _Complex b); \
    LC P(cl)(LC a, L b); V4 P(v4)(V4 a, V4 b, int k); SL P(sl)(SL a); SLI P(sli)(SLI a, L b); SQ P(sq)(long k, SQ a); SC P(sc)(SC a); SV P(sv)(SV a, float k); S16 P(s16)(int k, S16 a); \
    double P(va)(int n, ...); long P(many)(long a, long b, long c, long d, long e, Q f, long g, S16 h, L i, int j); int _Complex P(ci)(int _Complex a); char _Complex P(cc)(char _Complex a);
DECL(ME)
DECL(YOU)
L ME(ld)(int k, L a, double d, L b) { return a * k + d / b; }
Q ME(i128)(int a, Q b, Q c, long d, Q e) { return b * a - c + d + e; }
float _Complex ME(cf)(float _Complex a, int k) { return a * a + k; }
double _Complex ME(cd)(double _Complex a, double x, double _Complex b) { return a * x - b; }
LC ME(cl)(LC a, L b) { return a * b; }
V4 ME(v4)(V4 a, V4 b, int k) { return a + b * (float)k; }
SL ME(sl)(SL a) { a.v = -a.v; return a; }
SLI ME(sli)(SLI a, L b) { a.v += b; a.k++; return a; }
SQ ME(sq)(long k, SQ a) { a.v *= k; return a; }
SC ME(sc)(SC a) { a.c = -a.c; return a; }
SV ME(sv)(SV a, float k) { a.v *= k; return a; }
S16 ME(s16)(int k, S16 a) { a.a += k; a.b -= k; return a; }
int _Complex ME(ci)(int _Complex a) { return a + 5; }
char _Complex ME(cc)(char _Complex a) { return ~a; }
double ME(va)(int n, ...) {
    va_list ap;
    double s = 0;
    va_start(ap, n);
    while (n--) {
        double _Complex c;
        SLI x;
        V4 v;
        s += va_arg(ap, int); s += (double)va_arg(ap, L); s += (double)va_arg(ap, Q);
        c = va_arg(ap, double _Complex); s += __real__ c * 2 + __imag__ c;
        v = va_arg(ap, V4); s += v[2]; x = va_arg(ap, SLI); s += (double)x.v * x.k; s += (double)va_arg(ap, SQ).v; s += (double)va_arg(ap, S16).b;
    }
    va_end(ap);
    return s;
}
long ME(many)(long a, long b, long c, long d, long e, Q f, long g, S16 h, L i, int j) { return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * (long)f + 7 * g + 8 * h.b + 9 * (long)i + 10 * j; }
int JOIN(check, PART)(void) {
    int bad = 0;
    Q big = (Q)5 << 90;
    V4 v = {1, 2, 3, 4}, w = {10, 20, 30, 40};
    SL sl = {1.25L}; SLI sli = {2.5L, 7}; SQ sq = {big}; SC sc = {1 + 2.0if}; SV sv = {{1, 2, 3, 4}}; S16 s16 = {100, 200};
    double _Complex cd;
    LC cl;
    float _Complex cf;
    CHECK(YOU(ld)(3, 0.1L, 1.0, 4.0L) == 0.1L * 3 + 0.25L);
    CHECK(YOU(i128)(3, big, 1, 2, -big) == big * 2 + 1);
    cf = YOU(cf)(1 + 2.0if, 4); CHECK(__real__ cf == 1 && __imag__ cf == 4);
    cd = YOU(cd)(1 + 2.0i, 3, 5 + 1.0i); CHECK(__real__ cd == -2 && __imag__ cd == 5);
    cl = YOU(cl)(1 + 2.0il, 0.5L); CHECK(__real__ cl == 0.5L && __imag__ cl == 1);
    v = YOU(v4)(v, w, 2); CHECK(v[0] == 21 && v[3] == 84);
    sl = YOU(sl)(sl); CHECK(sl.v == -1.25L);
    sli = YOU(sli)(sli, 1); CHECK(sli.v == 3.5L && sli.k == 8);
    sq = YOU(sq)(-3, sq); CHECK(sq.v == big * -3);
    sc = YOU(sc)(sc); CHECK(__real__ sc.c == -1 && __imag__ sc.c == -2);
    sv = YOU(sv)(sv, 3); CHECK(sv.v[0] == 3 && sv.v[3] == 12);
    s16 = YOU(s16)(5, s16); CHECK(s16.a == 105 && s16.b == 195);
    { int _Complex c = YOU(ci)(1 + 2i); char _Complex d = YOU(cc)(3 + 4i); CHECK(__real__ c == 6 && __imag__ c == 2 && __real__ d == 3 && __imag__ d == -4); }
    { double a = YOU(va)(3, 1, 2.0L, (Q)3, 1 + 1.0i, w, sli, (SQ){4}, s16, 1, 2.0L, (Q)3, 1 + 1.0i, w, sli, (SQ){4}, s16, 1, 2.0L, (Q)3, 1 + 1.0i, w, sli, (SQ){4}, s16); CHECK(a == 3 * (1 + 2 + 3 + 3 + 30 + 28 + 4 + 195)); }
    CHECK(YOU(many)(1, 2, 3, 4, 5, 6, 7, s16, 9, 10) == 1 + 4 + 9 + 16 + 25 + 36 + 49 + 8 * 195 + 81 + 100);
    return bad;
}
#if PART == 1
int check2(void);
int main(void) { return check1() + check2() != 0; }
#endif
