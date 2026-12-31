#include <cstdio>
struct E { void operator()(int *p) const { printf("%d ", *p); } }; struct N { int k; void operator()(int *p) const { printf("%d ", *p); } };
template <class F, class... A> void a1(F &&f, A &&...a) { auto g = [&] { f(a...); }; g(); printf("a1 %zu\n", sizeof g); }
template <class F, class A> void a2(F &&f, A &&a) { auto g = [&] { f(a); }; g(); printf("a2 %zu\n", sizeof g); }
template <class F, class... A> void a3(F &&f, A &&...a) { auto g = [&] { f(a...); int z = 0; }; printf("a3 %zu\n", sizeof g); }
template <class F, class... A> void a4(F &&f, A &&...a) { auto g = [&] { (void)&f; (f)(a...); }; g(); printf("a4 %zu\n", sizeof g); }
template <class... A> void a5(A &&...a) { int u = 1, v = 2; auto g = [&] { printf("%d %d ", u + v, *a...); }; g(); printf("a5 %zu\n", sizeof g); }
template <class... A> void a6(A &&...a) { int u = 1, v = 2; auto g = [&] { printf("%d %d ", *a..., u + v); }; g(); printf("a6 %zu\n", sizeof g); }
int main() { int n = 7; auto l = [](int *p) { printf("%d ", *p); }; E e; N m; a1(l, &n); a1(e, &n); a1(m, &n); a2(l, &n); a2(e, &n); a3(l, &n); a3(m, &n); a4(l, &n); a4(m, &n); a5(&n); a6(&n); a1([](int *p) { printf("%d ", *p); }, &n); a2([](int *p) { printf("%d ", *p); }, &n); }
