#include <cstdio>
template <template <class...> class V, class T> int tt(V<T> *) { return sizeof(T); }
template <class...> struct P {};
int f(int k) {
    int r = 0;
    { struct L { int z() { static int n = 10; return n++; } }; r += L().z(); if (k) { enum E { a = 5 }; r += sizeof(E) + a; } }
    { struct L { int z() { static int n = 200; return n++; } struct M { int q() { return 3; } }; }; r += L().z() + L::M().q(); { struct L { int z() { return 1000; } }; r += L().z(); } }
    return r;
}
int main() { int a = f(0), b = f(1); printf("%d %d %d\n", a, b, tt((P<char> *)nullptr)); }
