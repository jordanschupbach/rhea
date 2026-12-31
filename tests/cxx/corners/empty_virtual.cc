#include <cstdio>
struct E {}; struct E2 {}; struct F : E {}; struct P { virtual ~P() {} }; struct PE : E { virtual ~PE() {} };
struct S0 : virtual E2, virtual PE, virtual E { char m0_0;  };
struct S3 : S0, virtual P { E2 m3_0; short m3_1; S3() {} };
struct S4 : S0, virtual S3 { S0 m4_0; E2 m4_1; S0 m4_2; S4() {} };
struct S5 : virtual E, virtual S4, S0 { S0 m5_0; S5() {} };
struct S5b : virtual E, virtual S4, S0 { S5b() {} };
struct S5c : virtual S4, S0 { S0 m; S5c() {} };
#define O(T, B) printf(" " #B "@%d", (int)((char *)static_cast<B *>(&o) - (char *)&o))
template <class T> void f() { static T o; printf("%d:", (int)sizeof o); O(T, S4); O(T, S3); O(T, E2); O(T, P); O(T, PE); puts(""); }
int main() { f<S5>(); f<S5b>(); f<S5c>(); { static S0 o; printf("%d", (int)sizeof o); O(S0, E2); O(S0, PE); puts(""); } }
