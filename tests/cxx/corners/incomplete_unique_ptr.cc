#include <cstdio>
#include <memory>
struct IR; using P = std::unique_ptr<IR>; struct Ctx { P p; P mk(); Ctx(P &&q); ~Ctx(); };
struct IR { virtual ~IR(); int k = 3; }; IR::~IR() { puts("~IR"); }
P mk() { P r; if (r) return r; r = P(new IR); return r; }
Ctx::Ctx(P &&q) : p(std::move(q)) {} Ctx::~Ctx() = default;
int main() { Ctx c(mk()); printf("%d\n", c.p->k); P z; z.reset(new IR); }
