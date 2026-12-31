#include <cmath>
#include <cstdio>
#include <iterator>
#include <sstream>
#include <string>
struct T { unsigned a, b; }; enum Fl { f1 = 1 }; struct V { template <class X> X as() const = delete; int k = 3; }; template <> inline int V::as<int>() const { return k; } template <> inline const char *V::as<const char *>() const { return "cs"; }
T mk(int n) { constexpr int c = 5; return {c, f1}; }
int main() { std::istringstream in("hello world"); std::string s(std::istreambuf_iterator<char>(in), {}); std::string s2{std::istreambuf_iterator<char>(in), {}}; T t = {1, sizeof(int) == 4 ? 2 : 3}; V v;
  printf("%s %zu %u %u %d %s\n", s.c_str(), s2.size(), t.b, mk(1).a, v.as<int>(), v.as<const char *>());
  double z = 0; printf("%d %d %d %d %d\n", std::fpclassify(1.0) == FP_NORMAL, std::fpclassify(z) == FP_ZERO, std::fpclassify(1e-310) == FP_SUBNORMAL, std::fpclassify(1 / z) == FP_INFINITE, std::fpclassify(z / z) == FP_NAN); }
