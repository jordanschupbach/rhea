#include <iostream>
#include <string>
namespace Ca { class SR { const char *p; public: SR(const char *s) : p(s) {} friend std::ostream &operator<<(std::ostream &os, SR const &s) { return os << s.p; } };
struct Dec; 
struct I { bool b; virtual void put(std::ostream &os) const = 0; virtual ~I() {} };
class Lz { I const *m; public: Lz(I const *i) : m(i) {} explicit operator bool() const { return m; } friend auto operator << (std::ostream &os, Lz const &l) -> std::ostream &; };
struct Col { bool m; friend std::ostream &operator<<(std::ostream &os, Col const &) { return os; } };
inline auto operator << (std::ostream &os, I const &e) -> std::ostream & { e.put(os); return os; }
template <class T> struct BE : I { T l; const char *op; BE(T a, const char *o) : l(a), op(o) {} void put(std::ostream &os) const override { os << l << " " << SR(op) << " x"; } };
}
namespace Ca { auto operator << (std::ostream &os, Lz const &l) -> std::ostream & { if (l) { os << "(" << *l.m << ")"; os << *l.m; } return os; } }
int main() { Ca::BE<int> b(3, "=="); Ca::Lz l(&b); std::cout << l << "\n"; }
