int other_twice(int x);
extern long other_long;
extern const char other_text[];
extern int other_counter;
int other_count(int n);
int other_hidden(int x);
int (*other_address(void))(int);
/* in a shared library */
extern int library_number;
int library_back(int x);
int library_call(int (*f)(int), int x);
int library_get(void);
const char *library_error(int e);
