/* The linker of the rhea command: x86-64 Linux, programs and shared libraries. */
#ifndef RHEA_LINK_H
#define RHEA_LINK_H
#include <stddef.h>
typedef struct Link Link;
typedef struct {
    int shared, exportall, symbolic, nodefs; /* nodefs: a shared library may have undefined symbols */
    const char *soname, *interp, *script, *entry;
    const char *const *rpath; int nrpath;
    const char *const *dirs; int ndirs;      /* where libraries are */
} LinkOptions;
Link *link_new(const LinkOptions *o);
void link_bytes(Link *L, const char *name, char *p, size_t n);  /* an object file in memory, which is taken over */
void link_file(Link *L, const char *path, int asneeded);        /* an object file, archive, shared library or linker script */
int link_library(Link *L, const char *name, int asneeded);      /* -lname; 0 if there is none */
int link_write(Link *L, const char *out);                       /* 0 if it went well */
char *file_read(const char *path, size_t *n);                   /* malloced, with a 0 after it; NULL if it cannot be read */
#endif
