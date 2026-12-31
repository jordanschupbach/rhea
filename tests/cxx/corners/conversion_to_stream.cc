#include <iostream>
#include <cstddef>
class I { bool b; public: auto isB() const -> bool { return b; } virtual void put(std::ostream &os) const = 0; I(bool x) : b(x) {} virtual ~I(); };
I::~I() = default;
inline std::ostream &operator<<(std::ostream &os, I const &e) { e.put(os); return os; }
class Lz { friend class AH; friend struct AS; I const *m = nullptr; bool neg; public: Lz(bool n) : neg(n) {} explicit operator bool() const; friend auto operator<<(std::ostream &os, Lz const &l) -> std::ostream &; void set(I const *i) { m = i; } };
Lz::operator bool() const { return m != nullptr; }
auto operator<<(std::ostream &os, Lz const &l) -> std::ostream & { if (l.neg) os << "!"; if (l) { if (l.neg && l.m->isB()) os << "(" << *l.m << ")"; else os << *l.m; } else { os << "{** error - unchecked empty expression requested **}"; } return os; }
struct K : I { K() : I(true) {} void put(std::ostream &os) const override { os << "K"; } };
int main() { K k; Lz l(true); std::cout << l << "\n"; l.set(&k); std::cout << l << "\n"; }
