#include <cstdio>
#include <type_traits>
namespace fd { template <class F> struct fp { F f; int e; constexpr fp(F a, int b) : f(a), e(b) {} };
template <int S = 0, class F> constexpr auto norm(fp<F> v) -> fp<F> { return v; }
template <class F> constexpr auto operator*(fp<F> x, fp<F> y) -> fp<F> { return {x.f * y.f, x.e + y.e}; }
enum class al { a, b }; enum class ty { none, i };
template <class I> constexpr auto operator+(I x, al y) -> int { return 5; }
constexpr int m(ty t, int k) { return (int)t * k; } }
using namespace fd;
template <bool C, class A, class B> struct Cd { typedef A type; }; template <class A, class B> struct Cd<false, A, B> { typedef B type; };
template <class T> struct RA { typedef typename std::remove_cv<typename std::remove_reference<T>::type>::type type; };
template <class T> struct Tt; template <class M> struct Tt<const M> : Tt<M> {}; template <class M> struct Tt<M &> : Tt<M> {};
struct B0 { int v; }; template <> struct Tt<B0> { enum { F = 3 }; typedef double S; };
template <class D> struct MB { typedef typename Tt<D>::S S; enum { IsC = std::is_same<S, float>::value }; typedef typename Cd<IsC, const D, const D &>::type CRT; const D &d() const { return *static_cast<const D *>(this); }
 CRT conj() const { return CRT(d()); }
 template <bool C> inline typename Cd<C, CRT, const D &>::type cIf() const { typedef typename Cd<C, CRT, const D &>::type R; return R(d()); } };
template <class X> struct Tr; template <class X> struct Tt<Tr<X>> : Tt<typename RA<X>::type> {};
template <class X> struct Tr : MB<Tr<X>> { const X &x; explicit Tr(const X &q) : x(q) {} int v() const { return x.v(); } };
struct M; template <> struct Tt<M> : Tt<B0> {}; struct M : MB<M> { int q = 9; int v() const { return q; } Tr<const M> tr() const { return Tr<const M>(*this); } };
template <class X, unsigned Mo> struct TV { typedef typename RA<typename X::CRT>::type MC; typedef TV<const MC, Mo> CRT; typedef TV<typename std::add_const<X>::type, Mo> CTV; const X &m; explicit TV(const X &a) : m(a) {}
 template <bool C> inline typename Cd<C, CRT, CTV>::type cIf() const { typedef typename Cd<C, CRT, CTV>::type R; return R(m.template cIf<C>()); } int v() const { return m.v(); } };
enum { Cj = 0 };
template <bool K> int go(const M &m) { Tr<const M> t = m.tr(); TV<Tr<const M>, 6> v(t); return v.template cIf<K>().v(); }
int main() { printf("%d %d\n", m(ty::i, 3), go<Cj>(M())); }
