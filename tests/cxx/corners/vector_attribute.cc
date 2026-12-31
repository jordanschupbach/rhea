#include <type_traits>
#include <cstdio>
typedef int V4 __attribute__((vector_size(16)));
template <class T, int N> using Vec [[gnu::vector_size(N * sizeof(T))]] = T;
using F4 [[gnu::vector_size(16)]] = float;
int main() { std::printf("%d %d %d %d\n", std::is_same_v<V4, Vec<int, 4>>, !std::is_same_v<V4, Vec<unsigned, 4>>, (int)sizeof(V4), (int)alignof(V4)); Vec<int, 4> a = {1, 2}, b{3, 4, 5, 6}; a += b; std::printf("%d %d %d %d\n", a[0], a[3], !std::is_class_v<V4>, (int)sizeof(F4)); }
