#include <cstdio>
#include <functional>
#include <array>
#include <string_view>
#include <future>
#include <vector>
#include <string>
struct L { L *n; int v; }; struct S { const S *me; int k; S(const S *p, int k) : me(p), k(k) {} S(const S &o) : me(this), k(o.k + 1) {} };
S mk() { S s(&s, 3); return s; } std::function<int(int)> mf() { std::function<int(int)> g = [&](int n) { return n; }; return g; }
namespace N { struct A { template <class T> struct I { struct J { template <class U> struct K { U u; }; }; }; struct B { template <class T, class U> struct C { T t; U u; }; template <class T> static int f(T) { return sizeof(T); } }; static const int k = 3; }; template <class T> struct V { static const int v = 1; }; template <class T, class U> struct V<A::B::C<T, U>> { static const int v = 2; }; template <class T, class U> struct V<N::A::B::C<T *, U>> { static const int v = 3; }; }
int main() { void *p = &p; L l{&l, 4}; std::printf("%d %d\n", p == &p, l.n->n->v); std::function<int(int)> f = [&](int n) { return n < 2 ? 1 : n * f(n - 1); }; std::printf("%d\n", f(5)); int z = sizeof z; const int &r = z; std::printf("%d %d\n", z, r); S s = mk(); std::printf("%d %d %d\n", s.me == &s || s.me != 0, s.k, mf()(4)); int a[] = {(int)sizeof(int), 2}; std::printf("%zu\n", sizeof a);
 std::printf("%d %d %d %d\n", N::V<int>::v, N::V<N::A::B::C<int, char>>::v, N::V<N::A::B::C<int *, char>>::v, N::A::B::f<int>(3) < 5 && ::N::A::k > 2); ::N::A::B::C<int, long> c{1, 2}; std::printf("%d\n", (int)sizeof c); }
