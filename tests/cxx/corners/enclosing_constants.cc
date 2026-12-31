#include <cstdio>
struct A { const char *s; int n; };
int main() { constexpr unsigned long n = 3; const int k = 2; constexpr const char *w = "words"; constexpr double d = 1.5; const char *s = "abcdef"; int v[9] = {1, 2, 3, 4, 5}; enum E { q = 4 }; const E e = q;
  auto f = [=] { return s + n; }; auto g = [&] { return v[k] + v[n] + *(v + k) + (n ? 1 : 0) + (k == 2) + -k + (int)n; }; auto h = [] { return n + k; }; auto i = [] { return w[k]; }; auto j = [&] { v[k] += k; v[0] <<= n; return v[k] * n + v[0]; };
  auto l = [&] { A a = {s + n, k}; return a.n + a.s[k]; }; auto m = [] { switch (2) { case k: return d * k; } return d; }; auto o = [=] { int z[n] = {k, k}; return z[1] + (int)sizeof z + (true ? k : 9) + (n, k); }; auto p = [=] { return [=] { return s[n] + s[k] + e; }(); }; auto r = [=] { const int &y = k; const unsigned long *u = &n; return y + *u; };
  auto t = [=](auto x) { return s + n + x; }; int g1 = g(); printf("%s %d %lu %c %lu %d %g %d %d %lu %s\n", f(), g1, h(), i(), j(), l(), m(), o(), p(), r(), t(1)); }
