#include <cstdio>
template <bool C, class A, class B> struct cond { typedef A type; }; template <class A, class B> struct cond<false, A, B> { typedef B type; };
template <class T> struct rem { typedef T type; }; template <class T> struct rem<const T> { typedef T type; };
template <class M, unsigned Mode> struct TV; 
template <class M, unsigned Mode> struct TB { };
template <class D> struct MB { typedef const D &CR; template <bool C> inline typename cond<C, CR, const D &>::type cIf() const { typedef typename cond<C, CR, const D &>::type R; return R(static_cast<const D &>(*this)); } };
struct Mx : MB<Mx> { int v; typedef const Mx &CR; typedef Mx N; };
template <class M> struct Tr : MB<Tr<M>> { typedef Tr<M> CR; const M &m; int v; Tr(const M &x) : m(x), v(x.v) {} };
template <class M, unsigned Mode> struct TV : TB<TV<M, Mode>, Mode> { typedef typename rem<typename M::CR>::type MC; typedef TV<const MC, Mode> ConR; typedef TV<typename cond<true, const M, M>::type, Mode> CT; const M &m; explicit TV(const M &x) : m(x) {}
 template <bool C> inline typename cond<C, ConR, CT>::type cIf() const { typedef typename cond<C, ConR, CT>::type R; return R(m.template cIf<C>()); }
 int get() const { return m.v + Mode; } };
template <bool Cj, class T> int solve(const T &t) { return t.template cIf<Cj>().get(); }
int main() { Mx m; m.v = 7; Tr<Mx> t(m); TV<Tr<Mx>, 6> v(t); printf("%d %d\n", solve<false>(v), v.get()); }
