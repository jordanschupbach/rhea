#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <tuple>
template <class... A> auto keep(A... a) { return [=] { return (0 + ... + a); }; }
template <class... A> auto keepm(A... a) { return [a...]() mutable { ((a += 1), ...); return (0 + ... + a); }; }
template <class... A> std::string cat(const A &...a) { std::string s; auto put = [&](auto &&...x) { ((s += x, s += '-'), ...); s += std::to_string(sizeof...(a)); (void)std::initializer_list<int>{(s += a, 0)...}; }; put(a..., a...); return s; }
template <class F, class... A> std::function<void()> later(F f, A... a) { return [f, a...] { f(a...); }; }
template <class... A> int nest(A &...a) { auto o = [&] { auto i = [&] { ((a *= 2), ...); return (a + ...); }; return i() + i(); }; return o(); }
template <class F, class... A> auto cur(F f, A... a) { return [=](auto... b) { return f(a..., b...); }; }
int main() { printf("%d\n", keep(1, 2, 3)()); auto k = keepm(1, 2, 3); k(); printf("%d\n", k()); puts(cat(std::string("a"), "bc").c_str()); later([](int a, const char *b, double c) { printf("%d %s %g\n", a, b, c); }, 4, "five", 6.5)(); int x = 1, y = 2, z = 3; printf("%d ", nest(x, y, z)); printf("%d %d %d\n", x, y, z); printf("%d\n", cur([](int a, int b, int c) { return a * 100 + b * 10 + c; }, 1, 2)(3)); int n = 0; std::thread t([](int *p, int q, std::string s) { *p = q + (int)s.size(); }, &n, 5, std::string("abc")); t.join(); printf("%d\n", n); }
