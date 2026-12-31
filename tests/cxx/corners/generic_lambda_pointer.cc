#include <cstdio>
int v = 1;
int main() { int (*pf)(int, int) = [](auto a, auto b) { return a * b; }; printf("%d\n", pf(6, 7)); int (*pg)(int) = [](auto a) { return a + v; }; printf("%d\n", pg(6)); auto *ph = +[](int a) { return a; }; printf("%d\n", ph(3)); }
