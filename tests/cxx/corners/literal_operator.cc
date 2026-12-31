#include <cstdio>
#include <cstddef>
#include <cstring>
struct SR { const char *s; size_t n; };
constexpr SR operator "" _sr(const char *s, size_t n) { return {s, n}; }
#define X(a) #a##_sr
#define Y(a) a##_sr
namespace I { template <class T> bool imp(const T &x) { return x != x; } }
namespace N { template <class T> bool (nn)(const T &x) { return I::imp(x); } }
class O { class : public SR { public: int f() { return 5; } } b; public: O() { b.s = "q"; } int g() { return b.f() + (int)strlen(b.s); } };
static class E : public O { private: class : public SR { private: int k; public: int f() { return k = 7; } } c; public: int h() { return c.f(); } } e;
int main() { SR a = X(abc), b = Y("de"); printf("%s %zu %s %zu %d %d %d\n", a.s, a.n, b.s, b.n, (N::nn)(1.0), O().g(), e.h()); }
