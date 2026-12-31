#include <cstdio>
template <class D> struct EB { const D &derived() const { return *static_cast<const D *>(this); } long rows() const { puts("eb"); return derived().rows(); } };
template <class D> struct DB : EB<D> { using EB<D>::derived; long sz() const { return this->rows() * 2 + derived().rows(); } };
template <class D> struct xb { typedef DB<D> type; };
template <class D, int L> class MB; 
template <class D> class MB<D, 0> : public xb<D>::type { public: typedef typename xb<D>::type Base; using Base::derived; using Base::rows; inline long rows() const noexcept { return r; } long r = 5; };
template <class D> class MB<D, 1> : public MB<D, 0> { typedef MB<D, 0> RB; public: typedef MB<D, 0> Base; using Base::derived; using Base::rows; using Base::sz; };
template <class T> class Mp : public MB<Mp<T>, 1> { public: typedef MB<Mp, 1> Base; typedef Base B2; };
template <class T> long f(const EB<T> &e) { return e.rows() + e.derived().rows(); }
int main() { Mp<int> m; printf("%ld %ld %ld\n", m.rows(), f(m), m.sz()); }
