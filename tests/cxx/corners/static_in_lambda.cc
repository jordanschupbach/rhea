#include <cstdio>
template <class T> struct jp { template <class B> static int ai(int k) { return k + (int)sizeof(B); } static int p(int k) { return k; } int q(int k) { return k; }
  int go() { const auto f = [](int x) { return jp::template ai<T>(x) + jp::p(x) + p(1); }; auto g = [this](int x) { return q(x); }; return f(3) + g(2); } };
struct bj { using P = jp<int>; int h() { const auto f = [](int x) { const auto i = P::template ai<bj>(x); return i; }; return f(2); } };
int main() { jp<int> j; printf("%d %d\n", j.go(), bj().h()); }
