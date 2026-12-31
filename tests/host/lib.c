/* A shared library: its data is reached from outside, and it calls back. */
#include "data.h"
#include <stdio.h>
#include <stdlib.h>
int library_number = 1;
static int started;
static int *where = &library_number;
static void stop(void) { started--; }
int library_call(int (*f)(int), int x) { if (!started++) atexit(stop); *where = f(x); return library_number + 1; }
int library_get(void) { return library_number; }
const char *library_error(int e) { static _Thread_local char s[32]; snprintf(s, sizeof s, "error %d", e); return s; }
