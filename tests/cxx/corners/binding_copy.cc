#include <string>
#include <utility>
#include <cstdio>
int main() { std::pair<int, std::string> p{1, "one"}; auto &[n, s] = p; auto c = [=] { return s + "x"; }; n = 2; s = "two"; std::printf("%s %s\n", c().c_str(), s.c_str()); }
