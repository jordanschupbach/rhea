// Static members and inline functions that both files use: there must be one of each.
#include <cstdio>
#include <string>
struct A {
    static const int k = 4;
    static constexpr int m = 5;
    static const int z, y = 9;
    static inline int w = 8;
};
template <class T> struct B { static const int q = 7, r = 6; static int s; };
template <class T> const int B<T>::r;
template <class T> int B<T>::s = 3;
int other();
inline const int *address() { return &A::y; }
inline int next() { static int n = 10; return n++; }
struct Key { Key(); virtual ~Key(); virtual int f() const { return 1; } virtual int g() const; std::string s; int k = 3; }; // g is in the first file
struct Outside : Key { Outside(); Outside(const Outside &); ~Outside() override; int f() const override; };
