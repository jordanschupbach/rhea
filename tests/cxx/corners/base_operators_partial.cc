#include <cstdio>
struct Dn {}; template <class D> struct MB { D &d() { return *(D *)this; } const D &d() const { return *(const D *)this; } }; template <class D> struct TB { const D &d() const { return *(const D *)this; } };
template <class M, unsigned Mo, class K> class TI; template <class M, unsigned Mo> struct TV : TI<M, Mo, Dn> { M &m; int k; TV(M &x) : m(x), k(3) {} using TI<M, Mo, Dn>::operator=; };
template <class _M, unsigned _Mo> class TI<_M, _Mo, Dn> : public TB<TV<_M, _Mo>> { public: typedef TV<_M, _Mo> TT; enum { Mode = _Mo };
 template <class O> TT &operator=(const TB<O> &o); template <class O> TT &operator=(const MB<O> &o);
 TT &operator=(const TI &o) { puts("same"); return *(TT *)this; } template <class O> void lz(const TB<O> &o); template <class O> void lz(const MB<O> &o); };
template <class M, unsigned Mode> template <class OD> inline TV<M, Mode> &TI<M, Mode, Dn>::operator=(const MB<OD> &o) { puts("mb"); lz(o.d()); return *(TT *)this; }
template <class M, unsigned Mode> template <class OD> void TI<M, Mode, Dn>::lz(const MB<OD> &o) { puts("lz mb"); }
template <class M, unsigned Mode> template <class OD> inline TV<M, Mode> &TI<M, Mode, Dn>::operator=(const TB<OD> &o) { puts("tb"); return *(TT *)this; }
template <class M, unsigned Mode> template <class OD> void TI<M, Mode, Dn>::lz(const TB<OD> &o) { puts("lz tb"); }
struct Mx : MB<Mx> { int q; }; struct Tb2 : TB<Tb2> {};
int main() { Mx m, n; TV<Mx, 1> t(m); Tb2 b; t.lz(b); t.lz(n); t.TI<Mx,1,Dn>::operator=(b); t.TI<Mx,1,Dn>::operator=(n); }
