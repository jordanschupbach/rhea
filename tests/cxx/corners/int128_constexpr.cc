#include <cstdio>
typedef unsigned __int128 U;
constexpr U fact(int n) { return n < 2 ? (U)1 : n * fact(n - 1); }
static_assert(fact(3) == 6, "0"); static_assert(fact(30) != 0, "1"); static_assert(fact(30) / fact(29) == 30, "a"); static_assert(fact(33) % 1000000007ull == fact(33) - fact(33) / 1000000007ull * 1000000007ull, "b");
int main() { std::printf("%d\n", (int)(fact(30) >> 90)); }
