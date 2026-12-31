#include <cstdio>
#include <mutex>
struct D { int k; D(int a, int b) : k(a + b) {} };
struct Pr { std::once_flag f, g; D *d = nullptr, *e = nullptr; int m = 5;
  D *get(int i) { if (i == 1) { std::call_once(f, [](Pr *p) { p->d = new D(p->m, 1); }, this); return d; } else { std::call_once(g, [](Pr *p, int q) { p->e = new D(p->m, q); }, this, i); return e; } } };
int main() { Pr p; printf("%d\n", p.get(1)->k); printf("%d\n", p.get(7)->k); printf("%d\n", p.get(9)->k); int n = 0; std::once_flag h; for (int i = 0; i < 3; i++) std::call_once(h, [&] { n++; }); try { std::once_flag j; std::call_once(j, [] { throw 3; }); } catch (int x) { n += x * 10; } printf("%d\n", n); }
