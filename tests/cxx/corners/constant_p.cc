extern "C" int printf(const char *, ...);
constexpr int f(int p) { return __builtin_constant_p(p); }
constexpr int g(int p) { return __builtin_constant_p(p) ? 1 : 2; }
constexpr int h(int p) { if (__builtin_constant_p(p)) return 5; return 6; }
int main() { constexpr int a = f(3), b = g(3), c = h(3); printf("%d %d %d\n", a, b, c); }
