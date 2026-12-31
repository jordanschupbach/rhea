#include <cstdio>
#include <memory>
struct R { int k = 4; }; struct F0 { virtual ~F0() {} }; struct Fx : F0 { std::unique_ptr<R> r{new R()}; std::unique_ptr<R> q = std::unique_ptr<R>(new R); std::string *s{nullptr}; }; typedef std::unique_ptr<R> P;
int main() { Fx f; P p{new R}; P z{}; const P w(P(new R())); printf("%d %d %d\n", f.r->k + f.q->k, p->k, !z); }
#include <cstdarg>
#include <cstring>
static int pf(char *b, const char *f, ...) { va_list a, c; va_start(a, f); va_copy(c, a); int n = vsnprintf(b, 40, f, a); va_end(a); va_end(c); return n; } struct Hv { va_list q; int k; };
struct Z { Z() { char b[40]; int n = pf(b, "%d-%s", 5, "x"); printf("%d %s %zu\n", n, b, sizeof(Hv)); } } zz;
