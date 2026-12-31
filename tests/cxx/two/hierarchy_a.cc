// Random classes with virtual bases: sizes, offsets and virtual calls. The other file has the same classes.
extern "C" int printf(const char *, ...);
struct C0 { virtual long f2(int); C0(); };
struct C1 : virtual C0 { virtual long f0(int);virtual ~C1(); double m1_0 = 10; short m1_1 = 11; C1(); };
struct C2 : C1 { virtual long f2(int);virtual ~C2(); short m2_0 = 20; char m2_1 = 21; C2(); };
struct C3 : virtual C2 { virtual long f0(int); virtual long f2(int);virtual ~C3(); long m3_0 = 30; C3(); };
struct C4 : virtual C2 { virtual long f2(int); int m4_0 = 40; C4(); };
struct C5 : virtual C4 { virtual long f2(int); long m5_0 = 50; C5(); };
struct C6 : C5 { virtual long f1(int); virtual long f2(int); int m6_0 = 60; int m6_1 = 61; C6(); };
struct C7 : C5 { virtual long f1(int); virtual long f2(int);virtual ~C7(); C7(); };
C0::C0() { long t = 0; t = t * 3 + this->f2(1); printf("C0 %ld ", t); }
long C0::f2(int x) { return x * 1 + sizeof(*this); }
C1::C1() { long t = 0; t = t * 3 + this->f0(1); printf("C1 %ld ", t); }
C1::~C1() { long t = 0; t = t * 3 + this->f0(1); printf("~C1 %ld ", t); }
long C1::f0(int x) { return x * 8 + sizeof(*this) + m1_0; }
C2::C2() { long t = 0; t = t * 3 + this->f2(1); printf("C2 %ld ", t); }
C2::~C2() { long t = 0; t = t * 3 + this->f2(1); printf("~C2 %ld ", t); }
long C2::f2(int x) { return x * 15 + sizeof(*this) + m2_0; }
C3::C3() { long t = 0; t = t * 3 + this->f0(1);t = t * 3 + this->f2(1); printf("C3 %ld ", t); }
C3::~C3() { long t = 0; t = t * 3 + this->f0(1);t = t * 3 + this->f2(1); printf("~C3 %ld ", t); }
long C3::f0(int x) { return x * 22 + sizeof(*this) + m3_0; }
long C3::f2(int x) { return x * 22 + sizeof(*this) + m3_0; }
C4::C4() { long t = 0; t = t * 3 + this->f2(1); printf("C4 %ld ", t); }
long C4::f2(int x) { return x * 29 + sizeof(*this) + m4_0; }
C5::C5() { long t = 0; t = t * 3 + this->f2(1); printf("C5 %ld ", t); }
long C5::f2(int x) { return x * 36 + sizeof(*this) + m5_0; }
C6::C6() { long t = 0; t = t * 3 + this->f1(1); printf("C6 %ld ", t); }
long C6::f1(int x) { return x * 43 + sizeof(*this) + m6_0; }
long C6::f2(int x) { return x * 43 + sizeof(*this) + m6_0; }
C7::C7() { long t = 0; t = t * 3 + this->f1(1); printf("C7 %ld ", t); }
C7::~C7() { long t = 0; t = t * 3 + this->f1(1); printf("~C7 %ld ", t); }
long C7::f1(int x) { return x * 50 + sizeof(*this); }
long C7::f2(int x) { return x * 50 + sizeof(*this); }
