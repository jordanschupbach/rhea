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
void t0() { C0 *p = new C0; printf("\nsize %d\n", (int)sizeof(C0));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 p->C0::~C0(); ::operator delete(p); }
void t1() { C1 *p = new C1; printf("\nsize %d\n", (int)sizeof(C1));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C1 *q = p; printf("C1 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 delete p; }
void t2() { C2 *p = new C2; printf("\nsize %d\n", (int)sizeof(C2));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C1 *q = p; printf("C1 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C2 *q = p; printf("C2 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 delete p; }
void t3() { C3 *p = new C3; printf("\nsize %d\n", (int)sizeof(C3));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C1 *q = p; printf("C1 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C2 *q = p; printf("C2 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C3 *q = p; printf("C3 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 delete p; }
void t4() { C4 *p = new C4; printf("\nsize %d\n", (int)sizeof(C4));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C1 *q = p; printf("C1 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C2 *q = p; printf("C2 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C4 *q = p; printf("C4 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 p->C4::~C4(); ::operator delete(p); }
void t5() { C5 *p = new C5; printf("\nsize %d\n", (int)sizeof(C5));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C1 *q = p; printf("C1 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C2 *q = p; printf("C2 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C4 *q = p; printf("C4 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C5 *q = p; printf("C5 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 p->C5::~C5(); ::operator delete(p); }
void t6() { C6 *p = new C6; printf("\nsize %d\n", (int)sizeof(C6));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C1 *q = p; printf("C1 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C2 *q = p; printf("C2 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C4 *q = p; printf("C4 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C5 *q = p; printf("C5 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C6 *q = p; printf("C6 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f1(2));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 p->C6::~C6(); ::operator delete(p); }
void t7() { C7 *p = new C7; printf("\nsize %d\n", (int)sizeof(C7));
 { C0 *q = p; printf("C0 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C1 *q = p; printf("C1 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f0(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C2 *q = p; printf("C2 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C4 *q = p; printf("C4 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C5 *q = p; printf("C5 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 { C7 *q = p; printf("C7 at %d:", (int)((char *)q - (char *)p));
 printf(" %ld", q->f1(2));
 printf(" %ld", q->f2(2));
 printf(" %d", dynamic_cast<void *>(q) == (void *)p);
 printf("\n"); }
 delete p; }
int main() { t0(); t1(); t2(); t3(); t4(); t5(); t6(); t7(); printf("\n"); return 0; }
