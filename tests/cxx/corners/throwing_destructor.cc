#include <cstdio>
struct V { int n; V(int n) : n(n) { printf("V%d ", n); } ~V() noexcept(false) { printf("~V%d ", n); } };
struct T { int k; T(int k) : k(k) { if (k == 7) throw k; printf("T%d ", k); } ~T() noexcept(false) { printf("~T%d ", k); if (k == 3) throw k; } };
struct A : virtual V { T t; A(int k) : V(1), t(k) {} };
struct B : A, virtual V { T u; B(int a, int b) : V(2), A(a), u(b) {} ~B() noexcept(false) { printf("B "); } };
struct C : B { T w[2]; int f; C(int a, int b, int c, int f) : V(3), B(a, b), w{T(c), T(c + 1)}, f(f) { if (f == 1) throw 11; } ~C() noexcept(false) { if (f == 2) throw 22; } };
template <class F> void run(F f) { try { f(); } catch (int e) { printf("caught %d", e); } puts(""); }
int main() {
    run([] { B b(1, 2); }); run([] { B b(7, 2); }); run([] { B b(1, 7); }); run([] { B b(3, 1); }); run([] { B b(1, 3); });
    run([] { C c(1, 2, 7, 0); }); run([] { C c(1, 2, 6, 0); }); run([] { C c(1, 2, 4, 1); }); run([] { C c(1, 2, 4, 2); }); run([] { C c(1, 2, 2, 0); }); run([] { C c(1, 2, 3, 0); }); run([] { C c(1, 3, 4, 0); });
}
