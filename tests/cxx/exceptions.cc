// What is destroyed on the way out, which handler is chosen, and what may be thrown while objects are made.
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

struct T {
    int k;
    T(int k) : k(k) { if (k == 13) throw std::runtime_error("thirteen"); std::printf("+%d ", k); }
    T(const T &o) : k(o.k) { std::printf("c%d ", k); }
    ~T() { std::printf("-%d ", k); }
};
struct Base { virtual ~Base() {} virtual int code() const { return 1; } };
struct Derived : Base { int code() const override { return 2; } };
struct Two { T a, b; Two(int x, int y) : a(x), b(y) {} };
struct Guarded { T a; int n; Guarded(int k) try : a(k), n(k) { } catch (const std::exception &e) { std::printf("[%s] ", e.what()); } };

static void deep(int n) { T t(n); if (!n) throw Derived(); deep(n - 1); }
static int choose(int k) {
    try {
        T t(k);
        switch (k) {
        case 0: throw 5;
        case 1: throw 2.5;
        case 2: throw "words";
        case 3: throw std::out_of_range("range");
        case 4: throw Derived();
        case 5: throw nullptr;
        case 6: return k * 100;
        }
        throw T(77);
    } catch (int i) { return i;
    } catch (double d) { return int(d * 10);
    } catch (const char *s) { return s ? s[0] : -5;
    } catch (const std::logic_error &e) { std::printf("%s ", e.what()); return -1;
    } catch (Base &b) { return b.code();
    } catch (void *p) { return p == nullptr;
    } catch (...) { return -2; }
}
static int again() {
    try { try { throw std::string("inner"); } catch (std::string &s) { s += " changed"; throw; } }
    catch (const std::string &s) { std::printf("%s\n", s.c_str()); return (int)s.size(); }
}
static int leave() { for (int i = 0; ; i++) { T t(i); try { if (i == 1) continue; if (i == 3) break; if (i == 4) return 4; } catch (...) { } } return 3; }
static int must() noexcept { try { throw 1; } catch (int i) { return i + 1; } }
struct Late { ~Late() { std::printf("uncaught %d ", std::uncaught_exceptions()); try { throw 9; } catch (int) { std::printf("inside "); } } };

int main() {
    try { deep(3); } catch (const Base &b) { std::printf("| %d\n", b.code()); }
    for (int i = 0; i < 8; i++) std::printf("%d\n", choose(i));
    try { Two t(1, 13); } catch (const std::exception &e) { std::printf("%s\n", e.what()); }
    try { Guarded g(13); } catch (const std::exception &e) { std::printf("%s\n", e.what()); }
    try { T *p = new T[3]{1, 2, 13}; delete[] p; } catch (const std::exception &e) { std::printf("%s\n", e.what()); }
    try { std::vector<T> v; v.reserve(4); v.emplace_back(1); v.emplace_back(13); } catch (const std::exception &e) { std::printf("%s\n", e.what()); }
    int k = again();
    std::printf("%d %d\n", k, must());
    k = leave();
    std::printf("%d\n", k);
    try { Late l; throw 1; } catch (int) { std::printf("done\n"); }
    std::exception_ptr p;
    try { throw std::runtime_error("kept"); } catch (...) { p = std::current_exception(); }
    try { std::rethrow_exception(p); } catch (const std::exception &e) { std::printf("%s\n", e.what()); }
    try { std::vector<int>().at(3); } catch (const std::out_of_range &) { std::printf("at\n"); }
    try { std::unique_ptr<T> q(new T(8)); std::stoi("x"); } catch (const std::invalid_argument &) { std::printf("stoi\n"); }
}
