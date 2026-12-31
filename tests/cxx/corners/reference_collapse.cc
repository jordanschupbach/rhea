#include <utility>
#include <cstdio>
template <class T> struct Un1 { T t; constexpr T &g() & noexcept { return t; } constexpr T &&g() && noexcept { return std::move(t); } };
struct U2 { Un1<int> f; Un1<char> r; };
template <int N, class U> constexpr decltype(auto) gn(U &&u) noexcept { if constexpr (N == 0) return std::forward<U>(u).f.g(); else return std::forward<U>(u).r.g(); }
template <int N, class V> constexpr decltype(auto) get2(V &&v) noexcept { return ::gn<N>(std::forward<V>(v).u); }
struct V { U2 u; };
int &g(V &v) { return ::get2<0>(v); } char &h(V &v) { return get2<1>(v); }
int main() { V v{{{3}, {'x'}}}; g(v)++; std::printf("%d %c\n", g(v), h(v)); }
