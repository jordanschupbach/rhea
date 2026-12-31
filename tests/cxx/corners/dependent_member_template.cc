#include <cstdio>
template <class> struct Conj; template <class> struct Tc; struct Z { template <bool B> int a() const { return B ? 1 : 2; } template <class T> int b() const { return sizeof(T); } };
template <class X> struct L { template <bool Conj, class R, class D> void s(const R &r, D &d) const; template <class R, class D> void t(const R &r, D &d) const; Z z() const { return Z(); } };
template <class X> template <class R, class D> void L<X>::t(const R &r, D &d) const { s<true>(r, d); }
template <class X> template <bool Conj, class R, class D> void L<X>::s(const R &r, D &d) const { d += z().template a<Conj>(); d += z().template b<R>(); if (!Conj) d++; }
int main() { L<int> l; int d = 0; l.t('c', d); l.s<false>(1.0, d); printf("%d\n", d); }
