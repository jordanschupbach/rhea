#include <cstdio>
template <class T, class U> struct R { T a; U b; };
#define OP(N) template <class O> inline const R<const D, const O> (N)(const B<O> &o) const { return R<const D, const O>{static_cast<const D &>(*this), static_cast<const O &>(o)}; }
template <class D> struct B { OP(operator-) OP(operator+) OP(foo) };
struct K : B<K> { int v; }; struct L : B<L> { long w; };
int main() { K k; k.v = 5; L l; l.w = 6; printf("%d %ld %d\n", (k - l).a.v, (l + k).a.w, k.foo(k).b.v); }
