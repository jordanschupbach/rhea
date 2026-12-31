#include <cstdio>
struct S { int k; S(int x) : k(x) { printf("+%d ", k); } S(const S &o) : k(o.k + 100) { printf("c%d ", k); } ~S() { printf("-%d ", k); } };
S g(5); const S &gr() { return g; }
void f(const S &s) { printf("f%d ", s.k); }
int main() { for (int p = 0; p < 2; p++) { f(p ? S(1) : S(2)); f(p ? S(3) : gr()); f(p ? 7 : gr()); S s = p ? S(8) : S(9); S t = p ? gr() : S(10); S *q = new S(p ? S(11) : S(12)); f(p ? (p ? S(13) : S(14)) : S(15)); delete q; puts(""); } }
