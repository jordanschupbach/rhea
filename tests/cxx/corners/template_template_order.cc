#include <cstdio>
#include <type_traits>
template <template <class U, class V, class... A> class O, class S, class B> class bj;
template <class, class...> struct mp {}; template <class> struct al {};
template <class T> struct isb : std::false_type {};
template <template <class U, class V, class... A> class O, class S, class B> struct isb<bj<O, S, B>> : std::true_type {};
template <class J> class it { friend J; friend it<typename std::conditional<std::is_const<J>::value, typename std::remove_const<J>::type, const J>::type>; static_assert(isb<typename std::remove_const<J>::type>::value, "x"); public: int k = 1; };
template <template <class U, class V, class... A> class O = mp, class S = int, class B = bool> class bj { private: template <class> friend class it; public: using t = it<bj>; using ct = it<const bj>; t b() { return t(); } ct c() const { return ct(); } };
int main() { bj<> x; printf("%d %d\n", x.b().k, x.c().k); }
