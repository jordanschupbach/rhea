#include <cstdio>
#include <memory>
#include <string>
struct V { virtual ~V() = default; virtual std::shared_ptr<V> clone() const = 0; virtual int is() const = 0; };
template <class T> class A : public V { using Self = A<T>; public: A() : p(new T()) {} explicit A(T *q) : p(q) {} ~A() override = default; A &operator=(const A &) = default; A(const A &) = default; int is() const override { return 1; } std::shared_ptr<T> p; };
template <class T> class B : public A<T> { public: using A<T>::A; std::shared_ptr<V> clone() const override { return std::make_shared<B<T>>(*this); } };
template <> class B<bool> : public A<bool> { public: ~B() override = default; B() { } explicit B(bool *b) : A(b) {} std::shared_ptr<V> clone() const override { return std::make_shared<B<bool>>(*this); } };
template <class T> std::shared_ptr<V> value() { return std::make_shared<B<T>>(); }
template <class T> std::shared_ptr<V> value(T &t) { return std::make_shared<B<T>>(&t); }
int main() { auto a = value<std::string>(); auto b = value<bool>(); printf("%d %d %d\n", a->clone()->is(), b->clone()->is(), value(*new int(3))->is()); }
