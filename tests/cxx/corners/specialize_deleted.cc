#include <cstdio>
#include <utility>
struct Cx { template <class T> struct ft; }; template <class T> struct Cx::ft { ft() = delete; int format(const T &, Cx &); }; template <> struct Cx::ft<int> { int format(const int &, Cx &) const { return 0; } };
template <typename C, typename T> constexpr auto im(T *) -> decltype(typename C::template ft<T>().format(std::declval<const T &>(), std::declval<C &>()), true) { return true; }
template <typename C> constexpr auto im(...) -> bool { return false; }
template <typename T, typename C> constexpr auto has() -> bool { return im<C>(static_cast<T *>(nullptr)); }
template <class T> struct fo : std::integral_constant<bool, has<T, Cx>() || (sizeof(T) == 8 && !std::is_const<T>::value)> {};
int main() { printf("%d %d %d\n", fo<int>::value, fo<char>::value, fo<double>::value); }
