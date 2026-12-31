/* Puts an object file that rhea's own compiler made for this computer into memory,
   ready to run: the CPU device uses it for kernels that emit_x64.c cannot do. */
#include <dlfcn.h>
#include "elf.h"

typedef struct Loaded { char *mem, *stubs; size_t size; const ESym *sym; const char *str; int nsym; char *file; char **at; } Loaded;

static void unload(Loaded *l) {
    if (!l) return;
    if (l->mem) munmap(l->mem, l->size);
    free(l->file); free(l->at); free(l);
}

static void *loaded_symbol(const Loaded *l, const char *name) {
    int i;
    for (i = 1; i < l->nsym; i++) if (l->sym[i].shndx != 0 && l->sym[i].shndx < 0xff00 && !strcmp(l->str + l->sym[i].name, name)) return l->at[l->sym[i].shndx] + l->sym[i].value;
    return NULL;
}

/* file: malloced, belongs to the result afterwards. find: the address of a function outside. *what: what is missing if this returns NULL. */
static Loaded *load_object(char *file, void *(*find)(const char *), const char **what) {
    const EHdr *h = (const EHdr *)(void *)file;
    const EShdr *sh = (const EShdr *)(void *)(file + h->shoff);
    Loaded *l = calloc(1, sizeof *l);
    size_t end[2] = {0, 0}, page = 4096, k;
    int i, pass, w;
    *what = "memory";
    if (!l) { free(file); return NULL; }
    l->file = file;
    if (!(l->at = calloc(h->shnum, sizeof *l->at))) { unload(l); return NULL; }
    for (i = 1; i < h->shnum; i++) if (sh[i].type == SHT_SYMTAB_) { l->sym = (const ESym *)(void *)(file + sh[i].offset); l->nsym = (int)(sh[i].size / sizeof *l->sym); l->str = file + sh[sh[i].link].offset; }
    /* code and constants, with a jump and an address for each symbol; then what can be written */
    for (pass = 0; pass < 2; pass++) {
        if (pass) l->mem = mmap(NULL, l->size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (l->mem == MAP_FAILED) { l->mem = NULL; unload(l); return NULL; }
        for (w = 0; w < 2; w++) {
            size_t at = w ? end[0] : 0;
            for (i = 1; i < h->shnum; i++) {
                size_t al = sh[i].align ? sh[i].align : 1;
                if (!(sh[i].flags & SHF_A) || !sh[i].size || ((sh[i].flags & SHF_W) != 0) != w) continue;
                at = (at + al - 1) / al * al;
                if (pass) { l->at[i] = l->mem + at; if (sh[i].type != SHT_NOBITS_) memcpy(l->at[i], file + sh[i].offset, sh[i].size); }
                at += sh[i].size;
            }
            if (!w) { at = (at + 15) & ~(size_t)15; if (pass) l->stubs = l->mem + at; at += (size_t)l->nsym * 16; }
            end[w] = (at + page - 1) / page * page;
        }
        l->size = end[1] ? end[1] : page;
    }
    for (i = 1; i < h->shnum; i++) {
        const ERela *r = (const ERela *)(void *)(file + sh[i].offset);
        if (sh[i].type != SHT_RELA_ || !l->at[sh[i].info]) continue;
        for (k = 0; k < sh[i].size / sizeof *r; k++) {
            const ESym *s = &l->sym[(r[k].info >> 32)];
            char *p = l->at[sh[i].info] + r[k].offset, *to, *stub = l->stubs + (r[k].info >> 32) * 16;
            int type = (int)(uint32_t)r[k].info;
            int64_t v;
            if (s->shndx == 0) { *what = l->str + s->name; if (!(to = find(*what))) goto bad; } else to = l->at[s->shndx] + s->value;
            if (type == R64) { v = (int64_t)(uintptr_t)to + r[k].add; memcpy(p, &v, 8); continue; }
            /* jmp *2(%rip), two bytes of padding, the address */
            if (type == RGOTPCREL || type == RGOTPCRELX || type == RREX_GOTPCRELX || s->shndx == 0) { memcpy(stub, "\xff\x25\x02\0\0\0\x90\x90", 8); memcpy(stub + 8, &to, 8); }
            if (type == RGOTPCREL || type == RGOTPCRELX || type == RREX_GOTPCRELX) to = stub + 8;
            else if ((type == RPLT32 || type == RPC32)) { if (s->shndx == 0) to = stub; }
            else { *what = "a way to relocate"; goto bad; }
            v = (int64_t)(to - p) + r[k].add;
            { int32_t v4 = (int32_t)v; memcpy(p, &v4, 4); }
        }
    }
    if (mprotect(l->mem, end[0], PROT_READ | PROT_EXEC)) { *what = "memory that can be run"; goto bad; }
    return l;
bad:
    { static _Thread_local char name[100]; snprintf(name, sizeof name, "%s", *what); *what = name; }
    unload(l);
    return NULL;
}
