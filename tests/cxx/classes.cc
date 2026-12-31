// Constructors, virtual functions, several and virtual bases, casts, member pointers, conversions.
#include <cstdio>
#include <typeinfo>

struct Shape {
    static int alive;
    const char *name;
    explicit Shape(const char *n) : name(n) { ++alive; }
    Shape(const Shape &o) : name(o.name) { ++alive; }
    virtual ~Shape() { --alive; }
    virtual double area() const = 0;
    virtual void print() const { std::printf("%s %g\n", name, area()); }
};
int Shape::alive;
struct Square : Shape {
    double a;
    Square(double a) : Shape("square"), a(a) {}
    double area() const override { return a * a; }
};
struct Named { virtual ~Named() {} virtual const char *title() const { return "untitled"; } int id = 7; };
struct Circle final : Shape, Named {
    double r;
    Circle(double r) : Shape("circle"), r(r) {}
    double area() const override { return 3 * r * r; }
    const char *title() const override { return "round"; }
};

struct Top { int t; Top(int t) : t(t) { std::printf("Top%d ", t); } virtual ~Top() { std::printf("~Top "); } virtual int who() { return 0; } };
struct Left : virtual Top { int l = 1; Left() : Top(1) { std::printf("Left "); } ~Left() { std::printf("~Left "); } int who() override { return 1 + t; } };
struct Right : virtual Top { int r = 2; Right() : Top(2) { std::printf("Right "); } ~Right() { std::printf("~Right "); } };
struct Bottom : Left, Right { Bottom() : Top(3) { std::printf("Bottom\n"); } ~Bottom() { std::printf("~Bottom "); } };

class Money {
    long cents;
public:
    constexpr Money(long c = 0) : cents(c) {}
    friend Money operator+(Money a, Money b) { return a.cents + b.cents; }
    Money &operator+=(Money o) { cents += o.cents; return *this; }
    Money &operator++() { ++cents; return *this; }
    Money operator++(int) { Money m = *this; ++cents; return m; }
    bool operator<(Money o) const { return cents < o.cents; }
    explicit operator bool() const { return cents != 0; }
    explicit operator double() const { return cents / 100.0; }
    long operator()(int k) const { return cents * k; }
    long operator[](int k) const { return cents / k; }
};
struct Trace {
    int k;
    Trace(int k) : k(k) { std::printf("+%d ", k); }
    Trace(const Trace &o) : k(o.k * 10) { std::printf("copy%d ", k); }
    Trace(Trace &&o) : k(o.k) { o.k = 0; std::printf("move%d ", k); }
    Trace &operator=(const Trace &o) { k = o.k; std::printf("=%d ", k); return *this; }
    ~Trace() { std::printf("-%d ", k); }
};
struct Bits { unsigned a : 3, b : 5; signed c : 4; bool d : 1; };
struct Calc { int v; int add(int x) const { return v + x; } int mul(int x) const { return v * x; } };
static Trace pick(bool b) { Trace x(1), y(2); if (b) return x; return y; }

int main() {
    {
        Square s(3);
        Circle c(2);
        Shape *all[] = {&s, &c};
        for (Shape *p : all) {
            p->print();
            Named *n = dynamic_cast<Named *>(p);
            std::printf("%s %d %d\n", n ? n->title() : "none", n ? n->id : -1, typeid(*p) == typeid(Circle));
        }
        Named &n = c;
        std::printf("%s %d\n", dynamic_cast<Shape &>(n).name, static_cast<Circle &>(n).id);
        try { dynamic_cast<Circle &>(*all[0]); } catch (const std::bad_cast &) { std::printf("bad cast\n"); }
        std::printf("%d alive\n", Shape::alive);
    }
    std::printf("%d alive\n", Shape::alive);
    {
        Bottom b;
        Top *t = &b;
        std::printf("%d %d %d %d\n", t->who(), b.l, b.r, dynamic_cast<Right *>(t)->r);
    }
    std::printf("\n");
    Money m(150), k = m + 25;
    m += k++;
    std::printf("%g %g %d %ld %ld %d\n", double(m), double(++k), m < k, m(2), m[5], m ? 1 : 0);
    { Trace a = pick(true), b = pick(false), c = a; c = b; Trace d = static_cast<Trace &&>(c); }
    std::printf("\n");
    Bits b = {9, 33, -3, true};
    b.a += 7;
    std::printf("%d %d %d %d\n", b.a, b.b, b.c, b.d);
    int (Calc::*f[])(int) const = {&Calc::add, &Calc::mul};
    int Calc::*v = &Calc::v;
    Calc c{6};
    c.*v += 1;
    std::printf("%d %d\n", (c.*f[0])(3), ((&c)->*f[1])(3));
    int (Shape::*none)() = nullptr;
    std::printf("%d\n", none == nullptr);
    Trace *many = new Trace[2]{4, 5};
    delete[] many;
    std::printf("\n");
}
