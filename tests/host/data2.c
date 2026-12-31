#include "data.h"
long other_long = 1234567890123;
const char other_text[] = "other";
int other_counter;
__attribute__((visibility("hidden"))) int secret(int x);
static int unused(void) { return other_counter; }
int other_twice(int x) { return x * 2; }
int other_count(int n) { return other_counter += n; }
int other_hidden(int x) { return secret(x) + 1; }
int secret(int x) { return x + 99; }
int (*other_address(void))(int) { return other_twice; }
int library_back(int x) { return x * x; }
