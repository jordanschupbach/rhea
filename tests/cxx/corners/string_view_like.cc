#include <cstdio>
#include <string>
#include <vector>
#include <type_traits>
#include <string_view>
template <class C> struct bsv { const C *p; size_t n; constexpr bsv(const C *s) : p(s), n(std::char_traits<C>::length(s)) {} constexpr bsv(const C *s, size_t k) : p(s), n(k) {} };
template <bool B, class T = void> using en = typename std::enable_if<B, T>::type;
template <class T> struct tid { using type = T; }; template <class T> using tidt = typename tid<T>::type;
template <class... A> struct cnt {}; template <class C, class... A> class bfs { bsv<C> s; public: template <class S, en<(std::is_convertible<const S &, bsv<C>>::value), int> = 0> constexpr inline bfs(const S &x) : s(x) {} constexpr operator bsv<C>() const { return s; } constexpr auto get() const -> bsv<C> { return s; } };
template <class... A> using fs = bfs<char, tidt<A>...>;
template <class... T> __attribute__((always_inline)) inline void print(fs<T...> f, T &&...a) { auto s = f.get(); printf("%.*s %zu\n", (int)s.n, s.p, sizeof...(a)); }
int main() { print("a {}", 1, "x", 2.5, 'c'); int k; print("b", k); }
