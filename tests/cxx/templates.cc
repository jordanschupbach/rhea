// Deduction, specialization, packs, SFINAE, two-phase lookup, deduction guides, if constexpr.
#include <cstdio>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

template <class T, int N = 4> struct Ring {
    T v[N]{};
    int at = 0;
    void put(T x) { v[at++ % N] = x; }
    T sum() const { T s{}; for (const T &x : v) s += x; return s; }
    template <class U> Ring<U, N> as() const { Ring<U, N> r; for (int i = 0; i < N; i++) r.v[i] = U(v[i]); return r; }
};
template <class T> struct Kind { static const char *name() { return "other"; } };
template <> struct Kind<int> { static const char *name() { return "int"; } };
template <class T> struct Kind<T *> { static const char *name() { static std::string s = std::string("pointer to ") + Kind<T>::name(); return s.c_str(); } };
template <class T, int N> struct Kind<T[N]> { static const char *name() { return N > 3 ? "long array" : "array"; } };
template <class R, class... A> struct Kind<R(A...)> { static const char *name() { return sizeof...(A) == 2 ? "function of two" : "function"; } };

template <class T, class = void> struct HasSize : std::false_type {};
template <class T> struct HasSize<T, std::void_t<decltype(std::declval<T>().size())>> : std::true_type {};
template <class T> std::enable_if_t<std::is_integral<T>::value, int> which(T) { return 1; }
template <class T> std::enable_if_t<!std::is_integral<T>::value, int> which(T) { return 2; }
template <class T> auto size_or(const T &t, int) -> decltype(int(t.size())) { return int(t.size()); }
template <class T> int size_or(const T &, long) { return -1; }

template <class... A> int total(A... a) { return (0 + ... + int(a)); }
template <class F, class... A> void each(F f, A &&...a) { (f(std::forward<A>(a)), ...); }
template <unsigned... I> int weigh(const int *v, std::integer_sequence<unsigned, I...>) { return ((v[I] * int(I + 1)) + ...); }
template <class T> struct Holder { T value; Holder(T v) : value(v) {} };
Holder(const char *) -> Holder<std::string>;
template <class T> std::string describe(const T &t) {
    if constexpr (std::is_arithmetic_v<T>) return "number " + std::to_string(int(t));
    else if constexpr (HasSize<T>::value) return "sized " + std::to_string(t.size());
    else return "thing";
}
template <class T> T later(T t) { return twice(t); }
namespace lib { struct N { int k; }; N twice(N n) { return {n.k * 2}; } }
template <class D> struct Crtp { int run() { return static_cast<D *>(this)->step() * 2; } };
struct Impl : Crtp<Impl> { int step() { return 21; } };
template <template <class...> class C, class T> C<T> wrap(T t) { C<T> c; c.push_back(t); c.push_back(t); return c; }
template <int N> constexpr int fib = fib<N - 1> + fib<N - 2>;
template <> constexpr int fib<0> = 0;
template <> constexpr int fib<1> = 1;
template <class T> using Pair = std::pair<T, T>;
template <auto V> struct Const { static constexpr auto value = V; };
template <class T> int count() { static int n; return ++n; }
void ref(int &) { std::printf("lvalue "); } void ref(int &&) { std::printf("rvalue "); } void ref(const int &) { std::printf("const "); }

int main() {
    Ring<int> r; for (int i = 0; i < 6; i++) r.put(i);
    Ring<double, 2> d; d.put(.5); d.put(1.25);
    std::printf("%d %g %g\n", r.sum(), d.sum(), r.as<double>().sum());
    std::printf("%s, %s, %s, %s, %s, %s\n", Kind<char>::name(), Kind<int **>::name(), Kind<int[2]>::name(), Kind<int[9]>::name(), Kind<int(int, char)>::name(), Kind<void()>::name());
    std::printf("%d %d %d %d\n", which(3), which(3.0), size_or(std::string("four"), 0), size_or(5, 0));
    std::printf("%d %d\n", total(1, 2.9, 'a'), total());
    int n = 1; const int c = 2;
    each([](auto &&x) { ref(std::forward<decltype(x)>(x)); }, n, 3, c);
    int v[] = {1, 10, 100};
    std::printf("\n%d\n", weigh(v, std::make_integer_sequence<unsigned, 3>()));
    Holder h("text");
    Holder k(4.5);
    std::printf("%zu %g\n", h.value.size(), k.value);
    std::printf("%s, %s, %s\n", describe(7).c_str(), describe(std::vector<int>(3)).c_str(), describe(Impl()).c_str());
    std::printf("%d %d %zu %d\n", later(lib::N{4}).k, Impl().run(), wrap<std::vector>(5).size(), fib<20>);
    Pair<int> p{3, 4}; auto [a, b] = p;
    std::printf("%d %c %d\n", a * b, Const<'x'>::value, count<int>() + count<int>() + count<char>());
    auto t = std::make_tuple(1, std::string("two"), 3.0);
    std::apply([](auto &...x) { std::printf("%zu:", sizeof...(x)); ((std::printf(" %s", describe(x).c_str())), ...); }, t);
    std::printf("\n");
}
