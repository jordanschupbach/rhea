// The C++ library of the system: containers, algorithms, streams, function objects, smart pointers.
#include <algorithm>
#include <array>
#include <functional>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

struct Node { int v; std::shared_ptr<Node> next; std::weak_ptr<Node> prev; ~Node() { std::cout << "~" << v << ' '; } };
struct Visit { std::string operator()(int i) const { return "int " + std::to_string(i); } std::string operator()(const std::string &s) const { return "string " + s; } };

int main() {
    std::istringstream in("the quick brown fox jumps over the lazy dog the end");
    std::map<std::string, int> words;
    for (std::string w; in >> w;) ++words[w];
    std::vector<std::pair<std::string, int>> v(words.begin(), words.end());
    std::stable_sort(v.begin(), v.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
    for (const auto &[w, n] : v) std::cout << w << '=' << n << ' ';
    std::cout << '\n';
    std::vector<int> a(10);
    std::iota(a.begin(), a.end(), 1);
    std::cout << std::accumulate(a.begin(), a.end(), 0) << ' ' << std::inner_product(a.begin(), a.end(), a.rbegin(), 0) << ' ';
    a.erase(std::remove_if(a.begin(), a.end(), [](int x) { return x % 3 == 0; }), a.end());
    std::copy(a.begin(), a.end(), std::ostream_iterator<int>(std::cout, ","));
    std::cout << '\n' << std::setw(8) << std::setfill('*') << 42 << std::hex << ' ' << 255 << std::dec << ' ' << std::fixed << std::setprecision(3) << 3.14159 << ' ' << std::boolalpha << true << '\n';
    std::function<int(int)> fact = [&](int n) { return n < 2 ? 1 : n * fact(n - 1); };
    std::cout << fact(10) << ' ' << std::bind(std::minus<int>(), std::placeholders::_2, 3)(1, 10) << ' ' << std::mem_fn(&std::string::size)(std::string("seven!!")) << '\n';
    {
        auto one = std::make_shared<Node>(); one->v = 1;
        one->next = std::make_shared<Node>(); one->next->v = 2; one->next->prev = one;
        std::cout << one.use_count() << ' ' << one->next->prev.lock()->v << ' ';
    }
    auto own = std::make_unique<int[]>(3); own[2] = 5;
    std::cout << own[0] + own[2] << '\n';
    std::set<int, std::greater<int>> s{3, 1, 4, 1, 5};
    std::unordered_map<std::string, std::list<int>> um; um["a"].push_back(1); um["a"].push_front(2);
    std::array<int, 3> ar{{7, 8, 9}};
    std::cout << *s.begin() << ' ' << s.size() << ' ' << um["a"].front() << ' ' << ar.at(1) << '\n';
    std::optional<int> o; std::cout << o.value_or(6) << ' '; o = 3; std::cout << *o << '\n';
    std::variant<int, std::string> va = 5; std::cout << std::visit(Visit(), va) << ", "; va = "x"; std::cout << std::visit(Visit(), va) << '\n';
    std::string_view sv = "hello, world"; std::cout << sv.substr(7) << ' ' << sv.find(',') << '\n';
    std::string text = "2024-05-17 and 1999-12-31"; std::regex re("(\\d+)-(\\d+)-(\\d+)");
    for (std::sregex_iterator i(text.begin(), text.end(), re), e; i != e; ++i) std::cout << (*i)[3] << '.' << (*i)[2] << '.' << (*i)[1] << ' ';
    std::cout << std::regex_replace(text, re, "$2/$3") << '\n';
}
