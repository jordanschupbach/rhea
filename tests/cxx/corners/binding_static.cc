#include <tuple>
#include <cstdio>
#include <utility>
int f() { static auto [a, b] = std::pair{1, 2}; auto l = [=] { return a * 10; }; a++; return l() + a; }
struct P { int x, y; }; int g() { static auto [a, b] = P{1, 2}; auto l = [&] { return a * 10; }; a++; return l() + a; }
int h() { static int z[2] = {4, 5}; static auto &[a, b] = z; auto l = [=] { return a * 10; }; a++; return l() + a; }
P gp{7, 8}; auto [ga, gb] = gp; auto &[ra, rb] = gp; 
int main() { printf("%d %d\n", f(), 0); printf("%d\n", f()); printf("%d\n", g()); printf("%d\n", g()); printf("%d\n", h()); printf("%d\n", h()); ra = 9; printf("%d %d %d\n", ga + gb, gp.x, [] { return ra + ga; }()); }
std::tuple<int, char, std::pair<int, int>> mt() { return {1, 'c', {5, 6}}; } auto [t0, t1, t2] = mt(); static const auto [ca, cb] = P{3, 4}; int arr[3] = {1, 2, 3}; auto [a0, a1, a2] = arr; constexpr auto [ka, kb] = std::pair{6, 7}; static_assert(ka == 6);
struct D { int v; D(int v) : v(v) {} D(const D &o) : v(o.v) {} ~D() { printf("~%d ", v); } }; struct DD { D a, b; }; auto [da, db] = DD{1, 2}; namespace { auto &&[ha, hb] = P{11, 12}; } struct Bf { unsigned a : 3, b : 5; }; auto [ba, bb] = Bf{5, 6};
int tw() { static auto [x, y, z] = mt(); x += 3; z.first++; auto l = [=] { return x + z.first; }; return l(); } struct Pr { Pr() { arr[1] = 50; ta0(); } void ta0() { auto [p, q, r] = arr; printf("%d %d %d\n", a1, q, t0 + t2.second + t1 + ca + cb + kb); da.v = 8; decltype(t2) k = t2; decltype(ba) m = 9; printf("%d %d %d %u\n", k.first, ha + hb, tw() + tw(), ba + bb + m); ba = 1; printf("%d\n", (int)ba); } } pr;
