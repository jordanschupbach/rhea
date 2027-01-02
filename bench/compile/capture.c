/* Loaded in front of a program with LD_PRELOAD: writes each OpenCL source that it builds to $CAPTURE_DIR, as NAME-NUMBER.cl with its options in
   NAME-NUMBER.opt. So run.c can compile what real programs compile. */
#define _GNU_SOURCE
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void keep(const char *path, const char *text) { FILE *f = fopen(path, "w"); if (f) { fputs(text, f); fclose(f); } }

cl_int clBuildProgram(cl_program p, cl_uint n, const cl_device_id *d, const char *options, void (CL_CALLBACK *fn)(cl_program, void *), void *user) {
    static __typeof__(&clBuildProgram) real;
    static int id;
    const char *dir = getenv("CAPTURE_DIR");
    size_t size = 0;
    char *s;
    if (!real) real = (__typeof__(&clBuildProgram))dlsym(RTLD_NEXT, "clBuildProgram");
    if (dir && !clGetProgramInfo(p, CL_PROGRAM_SOURCE, 0, NULL, &size) && size > 1 && (s = calloc(1, size + 1)) != NULL) {
        char path[1000];
        int i = __atomic_fetch_add(&id, 1, __ATOMIC_RELAXED);
        clGetProgramInfo(p, CL_PROGRAM_SOURCE, size, s, NULL);
        snprintf(path, sizeof path, "%s/%s-%04d.cl", dir, program_invocation_short_name, i); keep(path, s);
        snprintf(path, sizeof path, "%s/%s-%04d.opt", dir, program_invocation_short_name, i); keep(path, options ? options : "");
        free(s);
    }
    return real(p, n, d, options, fn, user);
}
