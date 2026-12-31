#include <cstdio>
template <class M> struct V { int m; int t() { return 1; } int t() const { return 2; } template <bool B> int c() { return 10 + B; } template <bool B> int c() const { return 20 + B; } };
template <class M, int U> struct Tr; template <class M> struct Tr<M, 1> { typedef const V<const M> ML; static inline ML get(const M &) { return ML(); } };
template <class M, int U> struct L { typedef Tr<M, U> Ts; M m; inline typename Ts::ML ml() const { return Ts::get(m); } const V<M> k() const { return V<M>(); } int g() const { return ml().t() + ml().template c<true>() + k().t(); } };
const V<int> free1() { return V<int>(); } typedef const V<int> CV;
int main() { L<int, 1> l; printf("%d %d %d %d %d %d\n", l.ml().t(), l.g(), free1().t(), CV().t(), static_cast<const V<int>>(V<int>()).t(), ((const V<int>)V<int>()).c<false>()); }
