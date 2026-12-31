#include <cstdint>
#include <cstdio>
#include <type_traits>
enum E { e0 = 1 };
struct I0 { I0() = default; I0(const I0 &) = default; I0 &operator=(const I0 &) = default; void f(int); int a; };
struct I1 { I1() = default; int a; union { uint32_t b; struct { uint8_t lo, hi; uint16_t k; }; E e; }; };
class I2 { public: I2() = default; private: unsigned a; union { unsigned b; int c; }; friend class Q; };
struct I3 { union { int a; struct { char x; }; }; }; struct I4 { struct { char x; int y; }; };
struct H { enum { N = 4 }; static const double t[N]; static int g(int (&)[N]); }; const double H::t[N] = {1, 2, 3, 4}; int H::g(int (&a)[N]) { return a[N - 1]; }
template <class T> struct Ht { enum { N = 2 }; static const T t[N]; }; template <class T> const T Ht<T>::t[N] = {5, 6};
#define P(T) printf(#T " %d%d%d%d%d\n", std::is_trivial<T>::value, std::is_trivially_copyable<T>::value, std::is_trivially_default_constructible<T>::value, std::is_standard_layout<T>::value, std::is_trivially_copy_constructible<T>::value)
int main() { P(I0); P(I1); P(I2); P(I3); P(I4); int z[4] = {1, 2, 3, 9}; printf("%g %d %d\n", H::t[3], H::g(z), Ht<int>::t[1]); }
struct J0 { J0() = default; J0(int q) : a(q) {} int a, b; }; struct J1 { J1(const J1 &) = delete; int a; }; struct J2 { J2() = default; int a; char c; }; struct J3 : J2 { char d; }; struct J4 { J4() {} int a; char c; }; struct J5 : J4 { char d; }; struct J6 { J6() = default; int a; int b = 4; }; struct J7 { J7(); int a; }; J7::J7() = default;
struct J { J() { J0 a{}, *b = new J0(); J0 *c = new J0[2](); J2 e{5, 'x'}; J6 f{7}; P(J0); P(J1); P(J2); P(J6); P(J7); printf("%d %d %d %d %zu %zu %d\n", a.a + a.b, b->a + b->b, c[1].b, e.a + f.a + f.b, sizeof(J3), sizeof(J5), J0().b + std::is_aggregate<J2>::value * 10 + std::is_aggregate<J0>::value); } } jj;
struct K0 { K0 &operator=(const K0 &) { return *this; } int a; }; struct K1 { const int a; }; struct K2 { K2(K2 &&) = delete; int x; }; struct K3 { ~K3() = default; int a; char c; }; struct K4 : K3 { char d; }; struct K5 { K5 &operator=(const K5 &) = default; int a; char c; }; struct K6 : K5 { char d; }; struct K7 { int a[2]; K1 k; int &r; };
struct K { K() { P(K0); P(K1); P(K2); P(K3); P(K7); printf("%zu %zu\n", sizeof(K4), sizeof(K6)); } } kk;
