#include <cstdio>
struct S { int i; S(int k) : i(k) {} ~S() { printf("~%d ", i); } }; using SA = S[]; template <class T> using id = T;
int main() { printf("%d\n", SA{1, 2, 3}[2].i); puts("x"); S &&y = id<S[3]>{4, 5, 6}[1]; printf("%d\n", y.i); }
