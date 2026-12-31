#include "statics.h"
#include <iostream>
const int A::z = 6;
int early = A::y + A::k;
const int A::y;
const int &rr = B<int>::r;
Key::~Key() = default;
int Key::g() const { return k; }
Outside::Outside() = default;
Outside::Outside(const Outside &) = default;
Outside::~Outside() = default;
int main() {
    int o = other(), s = ++B<int>::s, w = ++A::w, n = next();
    std::printf("%d %d %d %d %d %d %d %d\n", early, *address(), o, A::k + A::m + B<int>::q, rr, s, w, n);
    Outside x, y(x);
    Key *k = &y;
    std::printf("%d %d %d\n", k->f(), k->g(), dynamic_cast<Outside *>(k) == &y);
    std::cout.setf(std::ios_base::hex, std::ios_base::basefield);
    std::cout << 255 << (std::cout.rdstate() == std::ios_base::goodbit) << "\n";
    try { throw y; } catch (const Key &e) { std::cout << e.f() << "\n"; }
}
