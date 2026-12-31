#define ME(x) one_##x
#define YOU(x) two_##x
#include "abi.inc"
int two_check(void);
int main(void) { return one_check() + two_check() != 0; }
