#include "statics.h"
#include <ios>
Key::Key() = default;
int Outside::f() const { return 20 + (int)s.size(); }
int other() {
    const int &r = A::m;
    Outside o;
    int s = ++B<int>::s, w = ++A::w;
    return *address() * 100 + r + A::k + A::z + B<int>::r + s + w + next() + o.f() + (std::ios_base::out == std::ios_base::in);
}
