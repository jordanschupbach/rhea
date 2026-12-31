#include <iostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>
namespace D { template <class T> std::string raw(T const &) { return "?"; }
template <typename T> class IsS { template <typename Stream, typename U> static auto test(int) -> decltype(std::declval<Stream &>() << std::declval<U>(), std::true_type()); template <typename, typename> static auto test(...) -> std::false_type; public: static const bool value = decltype(test<std::ostream, const T &>(0))::value; };
template <typename E> std::string cu(E const &) { return "unp"; }
struct SI { int l; }; std::ostream &operator<<(std::ostream &os, SI const &s) { return os << "SI" << s.l; } }
template <typename T, typename = void> struct SM {
  template <typename F = T> static typename std::enable_if<D::IsS<F>::value, std::string>::type convert(const F &v) { std::ostringstream r; r.operator<<(1); r << v; return r.str(); }
  template <typename F = T> static typename std::enable_if<!D::IsS<F>::value, std::string>::type convert(const F &v) { return D::cu(v); } };
struct N {};
template <class T> std::string st(const T &t) { return SM<typename std::remove_cv<typename std::remove_reference<T>::type>::type>::convert(t); }
int main() { std::cout << st(3) << st(D::SI{4}) << st(N()) << "\n"; }
