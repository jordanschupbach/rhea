#include <cstdio>
#include <string>
#include <vector>
struct W { virtual ~W() = default; virtual int w() = 0; };
class Sw : public W { public: Sw(); ~Sw() override = default; int w() override { return (int)(rm + is); } private: std::vector<std::string> cv; std::string d; unsigned int rm{74}; unsigned int is{3}; bool a{false}; };
Sw::Sw() = default;
struct P { unsigned id{0}; unsigned short s{7}; P() = default; };
int main() { Sw s; P p; printf("%d %u\n", s.w(), p.id + p.s); }
