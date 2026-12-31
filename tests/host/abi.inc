#include "abi.h"
#include <stdio.h>
#define CHECK(e) ((e) ? (void)0 : (void)(printf("%s:%d: %s\n", __FILE__, __LINE__, #e), bad++))
V2 ME(v2)(V2 a, float k) { a.x *= k; a.y += k; return a; }
V3 ME(v3)(int n, V3 a, V3 b) { a.x += b.z * (float)n; a.y += b.y; a.z += b.x; return a; }
Ifd ME(ifd)(Ifd a, Ifd b, Ifd c, Ifd d, Ifd e) { a.i += b.i * c.i; a.f += d.f * e.f; a.d += c.d - e.d; return a; }
Dl ME(dl)(Dl a) { a.d = -a.d; a.l = -a.l; return a; }
C5 ME(c5)(C5 a, char k) { int i; for (i = 0; i < 5; i++) a.c[i] = (char)(a.c[i] + k * i); return a; }
L3 ME(l3)(L3 a, int k, L3 b) { a.a[k] = b.a[2 - k]; return a; }
Bits ME(bits)(Bits a) { a.a++; a.b = -a.b; a.c ^= 1; return a; }
U ME(u)(U a, double d) { a.d += d; return a; }
signed char ME(small)(signed char a, unsigned char b, short c, _Bool d) { return (signed char)(a + b + c + d); }
double ME(va)(int n, ...) {
    va_list ap;
    double s = 0;
    va_start(ap, n);
    while (n--) { Ifd i = va_arg(ap, Ifd); L3 l; s += i.i + i.f + i.d; l = va_arg(ap, L3); s += (double)l.a[1]; s += va_arg(ap, int) + va_arg(ap, double); }
    va_end(ap);
    return s;
}
int ME(check)(void) {
    int bad = 0;
    V2 v = {2, 3}; V3 w = {1, 2, 3}; Ifd i = {1, 2.5f, 3.5}; Dl d = {1.25, 77}; C5 c = {{1, 2, 3, 4, 5}}; L3 l = {{10, 20, 30}}; Bits b = {9, -300, 0x123456789}; U u; signed char (*f)(signed char, unsigned char, short, _Bool) = YOU(small);
    u.d = 1;
    v = YOU(v2)(v, 4); CHECK(v.x == 8 && v.y == 7);
    w = YOU(v3)(2, w, w); CHECK(w.x == 7 && w.y == 4 && w.z == 4);
    i = YOU(ifd)(i, i, i, i, i); CHECK(i.i == 2 && i.f == 8.75f && i.d == 3.5);
    d = YOU(dl)(d); CHECK(d.d == -1.25 && d.l == -77);
    c = YOU(c5)(c, 3); CHECK(c.c[0] == 1 && c.c[4] == 17);
    l = YOU(l3)(l, 1, l); CHECK(l.a[1] == 20); l = YOU(l3)(l, 0, l); CHECK(l.a[0] == 30 && l.a[2] == 30);
    b = YOU(bits)(b); CHECK(b.a == 10 && b.b == 300 && b.c == 0x123456788);
    u = YOU(u)(u, 2.5); CHECK(u.d == 3.5);
    CHECK(f(-100, 250, -300, 5) == (signed char)(-100 + 250 - 300 + 1));
    CHECK(YOU(va)(3, i, l, 1, 2.0, i, l, 3, 4.0, i, l, 5, 6.0) == 3 * (2 + 8.75 + 3.5) + 60 + 21);
    return bad;
}
