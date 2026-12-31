#include <variant>
#include <string>
#include <cstdio>
int main() { std::variant<int, std::string> v; v = "abc"; std::printf("%s %d\n", std::get<1>(v).c_str(), (int)v.index()); v = 3; std::printf("%d\n", std::get<int>(v)); std::visit([](auto &x) { std::printf("%d\n", (int)sizeof x); }, v); }
