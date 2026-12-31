#include <cstdio>
#include <string>
#include <tuple>
#include <utility>
struct L { int n; L(int n) : n(n) {} L(const L &o) : n(o.n + 100) {} ~L() { std::printf("~%d ", n); } };
struct A { int x; const int &r; }; struct Two { const int &a; const L &b; };
static void f(int q) {
    const int &x = q ? L(1).n : L(2).n; std::puts("one");
    const int &y = q == 1 ? L(3).n : q == 2 ? L(4).n : L(5).n; std::puts("three");
    A a = {1, q ? L(6).n : L(7).n}; std::puts("member");
    static int keep = 9; const int &z = q ? L(8).n : keep; std::puts("half");
    const L &w = q ? L(10) : L(11); std::puts("whole");
    Two t{q ? L(12).n : L(13).n, L(14)}; std::puts("two");
    for (int i = 0; i < 2; i++) { const int &k = i ? L(20 + i).n : x; if (q == 3) break; std::printf("(%d) ", k); }
    const std::string &s = q ? std::string("a long string that is on the heap") : std::string("another long string on the heap"); std::printf("%s\n", s.c_str());
    if (q == 2) return;
    std::printf("%d %d %d %d %d %d %d\n", x, y, a.r, z, w.n, t.a, t.b.n);
}
struct Expl { int n; Expl() : n(1) {} explicit Expl(const Expl &x) : n(x.n + 10) {} template <class T> Expl(const T &x) : n(x.n + 100) {} }; struct Has { Expl e[2], f; };
int main() { for (int q = 0; q < 4; q++) { f(q); std::puts("|"); } Expl xs[2]; auto [a, b] = xs; auto [c, d](xs); auto [e, g]{xs}; std::printf("%d %d %d\n", a.n, c.n, g.n); Has h, i(h); std::printf("%d %d\n", i.e[1].n, i.f.n); auto l = [xs] { return xs[1].n; }; std::printf("%d\n", l()); }
