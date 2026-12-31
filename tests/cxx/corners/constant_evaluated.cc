#include <cstdio>
#include <string_view>
constexpr int f() { return __builtin_is_constant_evaluated() ? 1 : 2; }
constexpr int g(int k) { if (__builtin_is_constant_evaluated()) return k; return -k; }
static_assert(f() == 1 && g(3) == 3);
static_assert(std::string_view("compile time").substr(8) == "time" && std::string_view("abc").find('c') == 2 && std::string_view("ab") < "b");
int global = f();
template <int N> int arg() { return N; }
int main(int argc, char **) {
    const int a = f();
    constexpr int b = g(4);
    int c = f(), d[f()] = {g(5)};
    static int e = f();
    std::printf("%d %d %d %d %zu %d %d %d\n", global, a, b, c, sizeof d / sizeof *d, e, arg<f()>(), f() + argc);
}
