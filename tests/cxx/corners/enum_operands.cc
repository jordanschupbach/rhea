#include <cstdio>
#include <algorithm>
template <int N> struct T { enum { P = N, Q = -1, sz = sizeof(int) * N }; };
template <class A> struct G { typedef typename A::X X; enum { LP = A::LP }; static int f() { enum { K = 4 }; const int a = LP; int z = (std::max)(1, (int)LP); return z + a + std::max<int>(LP, K) + sizeof(X); } };
struct TR { typedef char X; enum { v = 1, LP = sizeof(double) / 2, RP = 1 }; }; template <class U> int w(U) { return sizeof(U) + (U(-1) < U(0)); }
int main() { printf("%d %d %d\n", w(+T<3>::P), w(+T<3>::sz), w(T<3>::P * 1)); printf("%d %d\n", G<TR>::f(), w(true ? T<2>::P : 3)); }
namespace n2 { template <class T> struct U { enum { size = sizeof(T), vec = true, al = 4 }; }; enum { DN = 16 };
template <class A> struct GT { enum { V = U<A>::vec, LPS = V ? U<A>::size : 1, RPS = V ? U<int>::size : 1, NR = DN, nr = 4, mr = (((int)16 < (int)NR ? (int)16 : (int)NR) / 2 / nr) * LPS, LP = LPS, RP = 1 }; };
template <class A> struct GX : GT<A> { enum { LP = 2 * GT<A>::LP, S = GT<A>::size_t_ ? 1 : 0 }; }; template <class A> struct GY { typedef GT<A> X; static int f() { return w(X::LP / 4) * 10 + w(+X::LP) + 100 * w(GT<A>::LPS * 1) + 1000 * w(X::mr - 1); } }; }
struct Un { Un() { printf("%d\n", n2::GY<double>::f()); } } un;
enum e1 { a1 = 1ull << 40 }; enum e2 { a2 = 3000000000u }; enum e3 { a3 = ~0ull }; enum e4 : unsigned { a4 }; enum e5 { a5 = 5u };
struct U5 { U5() { printf("%d %d %d %d %d %d %d\n", w(+a1), w(+a2), w(+a3), w(+a4), w(+a5), a5 - 6 < 0, (int)sizeof(a1)); } } u5;
