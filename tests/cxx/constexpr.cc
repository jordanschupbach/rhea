// What the compiler calculates itself.
#include <array>
#include <cstdio>
#include <string_view>

constexpr unsigned long gcd(unsigned long a, unsigned long b) { while (b) { auto t = a % b; a = b; b = t; } return a; }
constexpr auto squares = [] { std::array<int, 8> a{}; for (int i = 0; i < 8; i++) a[i] = i * i; return a; }();
struct Vec { double x, y; constexpr Vec operator+(Vec o) const { return {x + o.x, y + o.y}; } constexpr double dot(Vec o) const { return x * o.x + y * o.y; } };
constexpr unsigned hash(std::string_view s) { unsigned h = 2166136261u; for (char c : s) h = (h ^ (unsigned char)c) * 16777619u; return h; }
constexpr int sorted(int k) { int v[] = {5, 2, 9, 1, 7}; for (int i = 0; i < 5; i++) for (int j = i + 1; j < 5; j++) if (v[j] < v[i]) { int t = v[i]; v[i] = v[j]; v[j] = t; } return v[k]; }
struct List { int v; const List *next; constexpr int sum() const { return v + (next ? next->sum() : 0); } };
constexpr List l3{3, nullptr}, l2{20, &l3}, l1{100, &l2};
struct B { int k; constexpr B(int k) : k(k) {} constexpr int get() const { return k; } };
struct D : B { int m = 2; constexpr D(int k) : B(k + 1) { m *= k; } };
union U { int i; float f; constexpr U(int i) : i(i) {} };
enum class Colour : unsigned char { red = 1, green = red << 1, blue = green << 1 };

static_assert(gcd(84, 36) == 12);
static_assert(squares[7] == 49 && squares.size() == 8);
static_assert((Vec{1, 2} + Vec{3, 4}).dot({1, 1}) == 10);
static_assert(hash("abc") == 0x1a47e90bu);
static_assert(sorted(0) == 1 && sorted(4) == 9);
static_assert(l1.sum() == 123);
static_assert(D(5).get() + D(5).m == 16);
static_assert(U(4).i == 4 && int(Colour::blue) == 4);
static_assert(std::string_view("compile time").substr(8) == "time");
template <unsigned N> struct Sized { char c[N]; };
int table[gcd(100, 75)];

int main(int argc, char **) {
    switch (hash(argc ? "run" : "")) { case hash("walk"): puts("walk"); break; case hash("run"): puts("run"); break; }
    static constexpr int small[] = {1, 2, 3};
    printf("%zu %zu %d %d\n", sizeof(Sized<gcd(48, 64)>), sizeof table, sorted(argc + 1), small[argc]);
}
