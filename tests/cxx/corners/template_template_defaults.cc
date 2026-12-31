#include <cstdio>
#include <map>
#include <vector>
#include <string>
#include <type_traits>
#define PAR template <template <typename U, typename V, typename... Args> class ObjectType, template <typename U, typename... Args> class ArrayType, class StringType, class IntType, template <typename U> class Alloc, template <typename T, typename SFINAE> class Ser, class Bin, class Base>
#define TPL bj<ObjectType, ArrayType, StringType, IntType, Alloc, Ser, Bin, Base>
template <typename T = void, typename SFINAE = void> struct ser;
template <template <typename U, typename V, typename... Args> class ObjectType = std::map, template <typename U, typename... Args> class ArrayType = std::vector, class StringType = std::string, class IntType = long, template <typename U> class Alloc = std::allocator, template <typename T, typename SFINAE = void> class Ser = ser, class Bin = std::vector<unsigned char>, class Base = void> class bj;
template <typename> struct isbj : std::false_type {};
PAR struct isbj<TPL> : std::true_type {};
template <class I> struct proxy { I i; };
template <class B> class it { using other = it<typename std::conditional<std::is_const<B>::value, typename std::remove_const<B>::type, const B>::type>; friend other; friend B; friend proxy<it>; using obj = typename B::obj; static_assert(isbj<typename std::remove_const<B>::type>::value, "only"); static_assert(std::is_base_of<std::bidirectional_iterator_tag, std::bidirectional_iterator_tag>::value, "x"); public: B *b; it(B *q) : b(q) {} int g() { return b->k; } };
PAR class bj { template <class> friend class it; public: using obj = ObjectType<StringType, bj, std::less<StringType>, Alloc<std::pair<const StringType, bj>>>; using iterator = it<bj>; using ci = it<const bj>; iterator begin() { return iterator(this); } ci begin() const { return ci(this); } int k = 4; };
template <class K, class T, class I, class A> struct om; int main() { typedef bj<om> ob; printf("%d\n", isbj<ob>::value); printf("%d %d\n", isbj<bj<>>::value, isbj<bj<std::map,std::vector,std::string,int>>::value); }
