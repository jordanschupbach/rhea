template <unsigned long N> struct IC { constexpr operator unsigned long() const noexcept { return N; } };
template <int N> int get(int x) { return N * x; }
template <class I> int pk(I i, int x) { return get<i + 1>(x); }
int main() { return pk(IC<2>(), 5) - 15; }
