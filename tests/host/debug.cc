#include <stdexcept>
#include <vector>
class Shape {
public:
    virtual ~Shape() {}
    virtual double area() const = 0;
};
class Square : public Shape {
    double side;
public:
    explicit Square(double s) : side(s) {}
    double area() const override {
        double a = side * side;
        return a; // STOP
    }
};
static double total(const std::vector<Shape *> &all) {
    double sum = 0;
    for (const Shape *s : all) {
        const Shape &ref = *s;
        sum += ref.area();
    }
    if (sum > 10) throw std::runtime_error("large");
    return sum;
}
int main() {
    Square a(2), b(3);
    std::vector<Shape *> v;
    v.push_back(&a);
    v.push_back(&b);
    try { total(v); } catch (const std::exception &e) { return e.what()[0] == 'l' ? 0 : 1; }
    return 2;
}
