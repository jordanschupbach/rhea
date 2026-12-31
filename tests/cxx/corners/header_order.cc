#include <array>
#include <string_view>
#include <future>
#include <vector>
struct Q { static bool f(std::true_type) { return true; } };
int main() { std::vector<int> v(3); return Q::f({}) && v.size() == 3 ? 0 : 1; }
