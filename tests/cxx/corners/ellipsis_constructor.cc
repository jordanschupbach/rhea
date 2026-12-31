#include <cstdio>
#include <vector>
struct ign { template <class... T> constexpr ign(const T &...) {} };
struct vw {}; struct nv : vw {};
template <class T> struct F { template <class U> static auto t(U *u) -> decltype(u->x, char()); static int t(...); };
constexpr int ct(const void *) { return 1; } template <class... A> constexpr int al(...) { return 2; }
template <class T> auto h(T &&) -> char; auto h(...) -> int;
std::vector<int> mk();
int main() { printf("%zu %zu %d\n", sizeof(h(mk())), sizeof(F<int>::t((nv *)0)), al<int>(1)); printf("%zu\n", sizeof(F<int>::t(mk()))); }
