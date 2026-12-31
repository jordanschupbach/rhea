#include <cstdio>
int cnt;
struct S { int id; S() : id(++cnt) {} S(const S &) : id(++cnt) {} S(S &&o) noexcept : id(o.id) { o.id = -1; } S &operator=(const S &o) { id = o.id; return *this; } ~S() { printf("~S%d ", id); } };
S pass(S s) { return s; }
int main() { { S s1; S s2 = pass(s1); printf("a "); S s3 = static_cast<S &&>(s2); printf("b "); s3 = s1; printf("[%d %d %d]\n", s1.id, s2.id, s3.id); } printf("\n"); S q(pass(S())); printf("c "); S r{pass(q)}; printf("d "); auto z = pass(pass(r)); printf("e\n"); }
