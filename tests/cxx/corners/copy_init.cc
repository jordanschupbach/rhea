#include <cstdio>
#include <cstdlib>
struct L { L *next; int v; }; L c{nullptr, 3}, b{&c, 2}, a{&b, 1};
template <class T> struct S { T c; S(T x) : c(x) {} S(const S &o) : c(o.c + 1) {} S(const S &o, int k) : c(o.c + k) {} ~S() {} int g() { return c; } static int s; };
template <class T> int S<T>::s = 7; template <class T> T vt = T(3); template <class T> T id(T x) { return x; }
extern template S<int>::S(S<int> const &); template S<int>::S(S<int> const &); template S<int>::S(S<int> const &, int); template S<int>::~S(); template int S<int>::g(); template int S<int>::s; template int vt<int>; template int id(int);
int main() {
    int n = 0; L *l = &a;
    for (; L *p = l; l = l->next) { if (p->v == 2) continue; n += p->v; printf("%d ", p->v); }
    for (int i = 5; int k = i - 1; i--) { if (k == 2) break; printf("[%d]", k); }
    S<int> x(1), y(x); printf("%d %d %d %d\n", n, y.g(), vt<int>, id(4));
}
