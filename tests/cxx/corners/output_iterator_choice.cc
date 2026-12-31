#include <cstdio>
#include <iterator>
#include <type_traits>
template <class T> struct bf { using value_type = T; }; struct ap {}; template <class T> using ba = std::conditional_t<std::is_same<T, char>::value, ap, std::back_insert_iterator<bf<T>>>;
template <typename T, typename O> constexpr auto tp(O, size_t) -> T * { puts("any"); return nullptr; }
template <typename T> auto tp(ba<T> it, size_t n) -> T * { puts("app"); return nullptr; }
template <class T> int f(T, typename std::enable_if<sizeof(T) == 4>::type * = 0) { return 1; } template <class T> int f(T *, typename std::enable_if<sizeof(T) == 1>::type * = 0) { return 2; }
template <template <class, class = void> class O> struct K { O<int> a; }; template <class> struct Q { enum { v = 0 }; }; template <template <class, class = void> class O> struct Q<K<O>> { enum { v = 1 }; }; template <class, class> struct sr {};
int main() { tp<char>(ap(), 3); tp<char>(3, 3); tp<int>(4, 2); printf("%d %d %d\n", f(3), f("x"), Q<K<sr>>::v); }
