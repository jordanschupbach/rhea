#include <utility>
#include <cstdio>
template <class T, std::size_t... D> struct MA { T x; };
template <std::size_t N, class... T> struct Nth; template <class A, class... T> struct Nth<0, A, T...> { using type = A; }; template <std::size_t N, class A, class... T> struct Nth<N, A, T...> : Nth<N - 1, T...> {};
template <class A, class I> struct G; 
template <class R, class V, std::size_t... D, class... Vs, std::size_t... I> struct G<MA<R (*)(V, Vs...), D...>, std::index_sequence<I...>> { using Next = std::remove_reference_t<typename Nth<sizeof...(I), Vs...>::type>; using AT = MA<R (*)(V, Vs...), D...>; static constexpr int n = sizeof(Next) * 100 + sizeof...(D) * 10 + sizeof...(I); };
template <class R, class V, class... Vs, std::size_t... I> struct G<MA<R (*)(V, Vs...)>, std::index_sequence<I...>> { static constexpr int n = 1000 + sizeof...(I); };
int main() { std::printf("%d %d\n", G<MA<int (*)(char, short &, long &), 2, 3>, std::index_sequence<1>>::n, G<MA<int (*)(char, short &)>, std::index_sequence<1>>::n); }
