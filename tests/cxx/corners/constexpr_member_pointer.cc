#include <cstdio>
template <class... A> struct ck { const char *f; int n = 0; constexpr explicit ck(const char *q) : f(q) {} constexpr void on(int) { n++; } constexpr const char *next(const char *p) { return p + 1; } };
template <bool B, class H> constexpr void pfs(const char *s, H &&h) { for (; *s; s++) if (*s == '{') h.on(1); }
struct S1 { constexpr operator const char *() const { return "a{}b"; } };
template <class... A, class S> int go(S fs) { constexpr auto s = (const char *)(fs); using C = ck<A...>; constexpr bool error = (pfs<true>(s, C(s)), true); (void)error; return error; }
int main() { printf("%d\n", go<int>(S1())); }
