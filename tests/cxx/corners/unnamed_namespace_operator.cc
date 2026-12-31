#include <iostream>
namespace C { struct D; std::ostream &operator<<(std::ostream &, D); struct I { int k; }; struct L { I i; };
 namespace { auto operator<<(std::ostream &os, I const &e) -> std::ostream & { return os << e.k; } }
 std::ostream &operator<<(std::ostream &os, L const &l) { return os << l.i; } }
template <class D> struct Ba { template <bool C> inline typename std::conditional<C, const D, const D &>::type cif() const { return static_cast<const D &>(*this); } };
struct E : Ba<E> { int q = 4; };
template <class T, bool B> int use(const T &t) { return t.template cif<B>().q + t.template cif<!B>().q; }
int main() { std::cout << C::L{{5}} << " " << use<E, true>(E()) << "\n"; }
