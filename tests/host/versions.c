#define _GNU_SOURCE
#include "check.h"
#include <dlfcn.h>
int failures;
int first(void), second(void);
extern int api_third;
int main(void) {
    void *l = dlopen("libversions.so", RTLD_NOW);
    CHECK(first() == 8 && second() == 9 && api_third == 3 && l);
    if (!l) return 1;
    CHECK(dlvsym(l, "first", "OLD_1.0") && !dlvsym(l, "first", "NEW_2.0") && dlvsym(l, "second", "NEW_2.0") && dlvsym(l, "api_third", "OLD_1.0"));
    CHECK(!dlsym(l, "inner"));
    return failures != 0;
}
