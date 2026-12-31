#include <cstdio>
#include <cstddef>
template <class C, class F> C *wp(C *o, F &&f) { return f(o); }
template <class C, class I> C *cp(I a, I b, C *o) { while (a != b) *o++ = *a++; return o; }
template <class C> C *nf(C *o, bool inf, int sign) { auto str = inf ? "inf" : "nan"; constexpr size_t n = 3; auto size = n + (sign ? 1 : 0); (void)size;
  return wp(o, [=](C *it) { if (sign) *it++ = "+-"[sign]; return cp<C>(str, str + n, it); }); }
int main() { char b[9] = {}; nf(b, true, 1); puts(b); }
