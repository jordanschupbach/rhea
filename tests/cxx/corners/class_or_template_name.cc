#include <cstdio>
struct Cl { int x; }; template <class> struct Tm { int y; }; template <bool B> struct W { static int v() { return B; } }; template <class T> struct Wt { static int v() { return 10 + sizeof(T); } }; template <template <class> class T> struct Wm { static int v() { return 20 + sizeof(T<int>); } };
template <bool Cl, bool Tm> int f() { return W<Cl>::v() * 2 + W<Tm>::v(); }
template <class Cl, template <class> class Tm> int g() { return Wt<Cl>::v() + Wm<Tm>::v(); }
template <class> struct Big { char c[32]; };
int main() { printf("%d %d %d %d\n", f<true, false>(), f<false, true>(), g<char, Big>(), Wt<Cl>::v() + Wm<Tm>::v()); }
