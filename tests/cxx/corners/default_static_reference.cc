#include <cstdio>
#include <string>
#include <vector>
const std::string &foe(const std::vector<std::string> &l) { static const std::string e; return l.empty() ? e : l.front(); }
template <class E> void tom(const std::string &t) { printf("[%s]\n", t.c_str()); }
void w(const std::vector<std::string> *p) { tom<int>(p == nullptr ? "" : foe(*p)); std::string s = p ? foe(*p) : "none"; printf("%s\n", s.c_str()); }
int main() { std::vector<std::string> v{"q", "r"}; w(nullptr); w(&v); }
