#include <cstdio>
template <class T> int k(const T &) { return sizeof(T); } template <class To, class F> int m(const F &) { return sizeof(F); } struct S {}; void fn(int, double, S) {} template <class T> void tf(T) {}
int main() { printf("%d %d %d\n", k(&fn), m<int>(&fn), m<int>(&tf<int>)); }
