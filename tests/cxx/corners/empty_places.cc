#include <cstdio>
struct E {}; struct F : E {}; struct A : E { E e[2]; int x; }; struct B : F { E e; }; struct V { virtual ~V() {} }; struct VE : E, V {}; struct W : virtual E { char c; }; struct M : E { W w; }; struct N : E { VE v[3]; char c; };
struct NearE : E { virtual ~NearE() {} }; struct Mid : virtual NearE {}; struct Q : F, virtual Mid { virtual void f() {} int q; }; struct Two : F, Mid { E last; }; struct Un { union { E a; int b; }; E c; }; struct Z : E { struct In : E { int i; } in; E t[3]; };
#define AT(b, p) (int)((char *)static_cast<b *>(p) - (char *)(p))
int main() {
    A a; B b; M m; N n; Q q; Two t; Z z; Un u;
    printf("%d %d %d\n", (int)sizeof a, (int)((char *)a.e - (char *)&a), (int)((char *)&a.x - (char *)&a)); printf("%d %d\n", (int)sizeof b, (int)((char *)&b.e - (char *)&b));
    printf("%d %d\n", (int)sizeof m, (int)((char *)&m.w - (char *)&m)); printf("%d %d %d\n", (int)sizeof n, (int)((char *)n.v - (char *)&n), (int)((char *)&n.c - (char *)&n));
    printf("%d %d %d %d\n", (int)sizeof q, AT(F, &q), AT(NearE, &q), (int)((char *)&q.q - (char *)&q)); printf("%d %d %d %d\n", (int)sizeof t, AT(F, &t), AT(Mid, &t), (int)((char *)&t.last - (char *)&t));
    printf("%d %d %d %d\n", (int)sizeof z, (int)((char *)&z.in - (char *)&z), (int)((char *)z.t - (char *)&z), (int)((char *)&u.c - (char *)&u));
}
struct Np { double d; [[no_unique_address]] F e; short s; }; struct Np2 : Np, E { short t; }; struct F2 : F, E { F2() {} };  struct F3 : F2 { F3() {} }; struct Dd { [[no_unique_address]] F2 a; [[no_unique_address]] F2 b; char c; };
static int more = (printf("%d %d %d %d\n", (int)sizeof(Np), (int)sizeof(Np2), (int)sizeof(F3), (int)sizeof(Dd)), 0);
