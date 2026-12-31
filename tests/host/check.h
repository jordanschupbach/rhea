/* For the programs that `rhea` compiles as host C. Each checks itself; CMake also
   builds them with the compiler of the build, which shows that the checks are right. */
#include <stdio.h>
#include <string.h>
extern int failures;
#define CHECK(e) ((e) ? (void)0 : (void)(printf("%s:%d: %s\n", __FILE__, __LINE__, #e), failures++))
#define SAME(a, b) (strcmp((a), (b)) ? (void)(printf("%s:%d: '%s' is not '%s'\n", __FILE__, __LINE__, (a), (b)), failures++) : (void)0)
