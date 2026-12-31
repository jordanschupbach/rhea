#include <cstdio>
struct State { int a, b; template <auto M> int value(int x) noexcept { return this->*M + x; } };
struct S2 { int a, b; }; struct T2 { S2 s; int c; };
template <class I> int pick(I i, int x) { return i + x; } template <int N> int get(int x) { return N * x; }
template <unsigned long N> struct IC { constexpr operator unsigned long() const noexcept { return N; } };
template <class I> int pk(I i, int x) { return get<i>(x) * 10 + get<i + 1>(x); }
template <int (T2::*P)> int f(T2 &t) { return t.*P; }
template <int (*F)(int)> int ap(int x) { return F(x); } int dbl(int x) { return 2 * x; }
struct Q { int k; int g() { return k; } virtual int v() { return k + 1; } }; template <int (Q::*P)()> int cm(Q &q) { return (q.*P)(); }
template <int (Q::*P)()> struct Tag { static int id; }; template <int (Q::*P)()> int Tag<P>::id = 0;
int main() { State s{1, 2}; T2 t{{3, 4}, 5}; Q q{}; q.k = 7; Tag<&Q::g>::id = 1; Tag<nullptr>::id = 3; std::printf("%d %d %d %d %d %d %d %d %d %d\n", s.value<&State::b>(3), pk(IC<2>(), 5), f<&T2::c>(t), ap<dbl>(4), ap<&dbl>(5), cm<&Q::g>(q), cm<&Q::v>(q), Tag<&Q::g>::id, Tag<&Q::v>::id, Tag<nullptr>::id); }
