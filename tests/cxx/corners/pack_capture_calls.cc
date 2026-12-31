#include <cstdio>
template <class T> T &&fw(T &t) { return (T &&)t; }
template <class F, class... A> void ap(F &&f, A &&...a) { auto g = [&] { fw<F>(f)(fw<A>(a)...); }; printf("%zu ", sizeof g); g(); }
template <class F, class... A> void aq(F &&f, A &&...a) { auto g = [&] { f(fw<A>(a)...); }; printf("%zu ", sizeof g); g(); }
template <class F, class... A> void ar(F &&f, A &&...a) { auto g = [&] { fw<F>(f)(a...); }; printf("%zu ", sizeof g); g(); }
template <class... A> void as(A &&...a) { auto g = [&] { int *x[] = {fw<A>(a)...}; printf("%d ", *x[0]); }; printf("%zu ", sizeof g); g(); }
template <class C> void run(C &c) { static C *tp; tp = &c; auto h = [] { (*static_cast<C *>(tp))(); }; h(); }
template <class C> void run2(C &c) { static C *tp; tp = &c; auto h = [] { (*tp)(); }; h(); }
template <class C> void run3(C &c) { auto h = [&] { c(); }; h(); }
template <class F, class... A> void at(F &&f, A &&...a) { auto g = [&] { f(fw<A>(a)...); }; run(g); }
template <class F, class... A> void au(F &&f, A &&...a) { auto g = [&] { f(fw<A>(a)...); }; run2(g); }
template <class F, class... A> void av(F &&f, A &&...a) { auto g = [&] { f(fw<A>(a)...); }; run3(g); }
template <class F, class... A> void aw(F &&f, A &&...a) { auto g = [&] { f(a...); }; run3(g); }
int main() { int n = 2; auto l = [](int *p) { printf("%d\n", *p); }; ap(l, &n); aq(l, &n); ar(l, &n); as(&n); puts(""); at(l, &n); au(l, &n); av(l, &n); aw(l, &n); }
