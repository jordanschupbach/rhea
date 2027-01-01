/* Links ELF object files for x86-64 Linux. Everything is position independent and
   bound at the start; offsets in the file are equal to addresses. Debug information
   comes last, and has no addresses. .eh_frame, which exceptions need, gets an index (.eh_frame_hdr). */
#include "../cc/elf.h"
#include "link.h"
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { S_INTERP, S_HASH, S_DYNSYM, S_DYNSTR, S_VERSYM, S_VERDEF, S_VERNEED, S_RELA, S_RODATA, S_EHFRAME, S_EHHDR, S_INIT, S_PLT, S_TEXT, S_FINI,
       S_TDATA, S_TBSS, S_PREINIT, S_INITARR, S_FINIARR, S_RELRO, S_DYNAMIC, S_GOT, S_DATA, S_BSS, S_SYMTAB, S_STRTAB, S_SHSTR, S_DEBUG, S_COUNT = S_DEBUG + 13 };
static const struct { const char *name; int type, flags, entsize; } desc[S_COUNT] = {
    {".interp", SHT_PROGBITS_, SHF_A, 0}, {".hash", SHT_HASH_, SHF_A, 4}, {".dynsym", SHT_DYNSYM_, SHF_A, 24}, {".dynstr", SHT_STRTAB_, SHF_A, 0}, {".gnu.version", SHT_VERSYM_, SHF_A, 2}, {".gnu.version_d", SHT_VERDEF_, SHF_A, 0}, {".gnu.version_r", SHT_VERNEED_, SHF_A, 0},
    {".rela.dyn", SHT_RELA_, SHF_A, 24}, {".rodata", SHT_PROGBITS_, SHF_A, 0}, {".eh_frame", SHT_PROGBITS_, SHF_A, 0}, {".eh_frame_hdr", SHT_PROGBITS_, SHF_A, 0}, {".init", SHT_PROGBITS_, SHF_A | SHF_X, 0}, {".plt", SHT_PROGBITS_, SHF_A | SHF_X, 0}, {".text", SHT_PROGBITS_, SHF_A | SHF_X, 0}, {".fini", SHT_PROGBITS_, SHF_A | SHF_X, 0},
    {".tdata", SHT_PROGBITS_, SHF_A | SHF_W | SHF_TLS_, 0}, {".tbss", SHT_NOBITS_, SHF_A | SHF_W | SHF_TLS_, 0}, {".preinit_array", 16, SHF_A | SHF_W, 8}, {".init_array", SHT_INIT_ARRAY_, SHF_A | SHF_W, 8}, {".fini_array", SHT_FINI_ARRAY_, SHF_A | SHF_W, 8}, {".data.rel.ro", SHT_PROGBITS_, SHF_A | SHF_W, 0},
    {".dynamic", SHT_DYNAMIC_, SHF_A | SHF_W, 16}, {".got", SHT_PROGBITS_, SHF_A | SHF_W, 8}, {".data", SHT_PROGBITS_, SHF_A | SHF_W, 0}, {".bss", SHT_NOBITS_, SHF_A | SHF_W, 0}, {".symtab", SHT_SYMTAB_, 0, 24}, {".strtab", SHT_STRTAB_, 0, 0}, {".shstrtab", SHT_STRTAB_, 0, 0},
    {".debug_info", SHT_PROGBITS_, 0, 0}, {".debug_abbrev", SHT_PROGBITS_, 0, 0}, {".debug_line", SHT_PROGBITS_, 0, 0}, {".debug_str", SHT_PROGBITS_, 0, 0}, {".debug_line_str", SHT_PROGBITS_, 0, 0},
    {".debug_aranges", SHT_PROGBITS_, 0, 0}, {".debug_ranges", SHT_PROGBITS_, 0, 0}, {".debug_rnglists", SHT_PROGBITS_, 0, 0}, {".debug_loc", SHT_PROGBITS_, 0, 0}, {".debug_loclists", SHT_PROGBITS_, 0, 0},
    {".debug_addr", SHT_PROGBITS_, 0, 0}, {".debug_str_offsets", SHT_PROGBITS_, 0, 0}, {".debug_types", SHT_PROGBITS_, 0, 0}};

typedef struct { char *p; size_t n, cap; } Buf;
typedef struct Obj { struct Obj *next; const char *name; char *p; size_t n; EHdr *h; EShdr *sh; ESym *sym; const char *str; int nsym, first, *map; int *out; uint64_t *at; } Obj;
typedef struct Lib { struct Lib *next; const char *path, *soname; char *p; ESym *sym; const char *str; int nsym; uint16_t *ver; const char **vername; int nver, *verout, asneeded, used; } Lib;
typedef struct Arc { struct Arc *next; const char *name; char *p; size_t n; char *taken; } Arc;
enum { U_NONE, U_OBJ, U_COMMON, U_LIB, U_LINKER }; /* where a symbol is defined */
typedef struct {
    const char *name; int next;            /* in its hash chain, + 1 */
    int def, weak, hidden, type, shndx;
    uint64_t value, size;
    Obj *obj; Lib *lib; int libver;
    int ref, strong;                       /* used by an object file; not only weakly */
    int got, gottp, gd, plt;               /* offset + 1 */
    int dyn, ver;                          /* index in .dynsym; version, | 0x8000 if it is hidden */
    int forced;                            /* the version script makes it local */
    int copied;                            /* a variable of a library that lives in the program: 1, or 2 for its other names */
} LSym;
typedef struct { uint64_t off; int kind, sym; uint64_t add; } GotRel; /* what .got needs: kind of relocation */
typedef struct Ver { struct Ver *next; const char *name, *after; char **global, **local; int nglobal, nlocal, idx; } Ver;

struct Link {
    LinkOptions o;
    Obj *objs, **oend; Lib *libs, **lend; Arc *arcs, **aend;
    LSym *sym; int nsym, csym, *hash;
    Buf s[S_COUNT]; uint64_t size[S_COUNT], addr[S_COUNT]; int align[S_COUNT];
    uint64_t *gotat;
    int statictls, gotld, nrela, undefined, nfde;
    Ver *vers;
    uint64_t tls, tlssize; int tlsalign;
};
#define HASHES 65536

static _Noreturn void fail(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("rhea: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputs("\n", stderr);
    va_end(ap);
    exit(1);
}
static void *room(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) fail("out of memory"); return p; }
static char *copy(const char *s, size_t n) { char *p = room(n + 1); memcpy(p, s, n); return p; }
static void put(Buf *b, const void *p, size_t n) {
    if (!n) return;
    if (b->n + n > b->cap && !(b->p = realloc(b->p, b->cap = (b->n + n) * 2 + 64))) fail("out of memory");
    if (p) memcpy(b->p + b->n, p, n); else memset(b->p + b->n, 0, n);
    b->n += n;
}
static int put_str(Buf *b, const char *s) { int at = (int)b->n; put(b, s, strlen(s) + 1); return at; }

char *file_read(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    size_t cap = 65536, k;
    char *p;
    struct stat st;
    if (!f) return NULL;
    if (fstat(fileno(f), &st) || S_ISDIR(st.st_mode)) { fclose(f); return NULL; }
    if (st.st_size > 0) cap = (size_t)st.st_size + 2;
    if (!(p = malloc(cap))) fail("out of memory");
    for (*n = 0; (k = fread(p + *n, 1, cap - *n - 1, f)) > 0;) if ((*n += k) == cap - 1 && !(p = realloc(p, cap *= 2))) fail("out of memory");
    p[*n] = 0;
    fclose(f);
    return p;
}

static uint64_t up(uint64_t a, uint64_t b) { return (a + b - 1) / b * b; }

/* ---- symbols ---- */

static unsigned sym_hash(const char *s) { unsigned h = 5381; while (*s) h = h * 33 ^ (unsigned char)*s++; return h & (HASHES - 1); }
static int sym_find(Link *L, const char *s) { int i; for (i = L->hash[sym_hash(s)]; i; i = L->sym[i - 1].next) if (!strcmp(L->sym[i - 1].name, s)) return i - 1; return -1; }
static int sym_get(Link *L, const char *s) {
    int i = sym_find(L, s);
    unsigned h;
    if (i >= 0) return i;
    if (L->nsym == L->csym && !(L->sym = realloc(L->sym, (size_t)(L->csym = L->csym * 2 + 1024) * sizeof *L->sym))) fail("out of memory");
    memset(&L->sym[L->nsym], 0, sizeof *L->sym);
    h = sym_hash(s);
    L->sym[L->nsym].name = s;
    L->sym[L->nsym].next = L->hash[h];
    L->hash[h] = ++L->nsym;
    return L->nsym - 1;
}

/* ---- input ---- */

static const char *part(const char *s) { const char *e = strrchr(s, '/'); return e ? e + 1 : s; }

static int section(Obj *o, EShdr *h) { /* the section of the output it goes to, or -1 */
    const char *n = o->p + o->sh[o->h->shstrndx].offset + h->name;
    int i;
    if (!strncmp(n, ".debug_", 7) && !(h->flags & (SHF_A | 0x800))) for (i = S_DEBUG; i < S_COUNT; i++) if (!strcmp(n, desc[i].name)) return i; /* 0x800: compressed */
    if (!(h->flags & SHF_A) || h->type == SHT_NOTE_ || !strncmp(n, ".note", 5)) return -1;
    if (!strcmp(n, ".eh_frame")) return S_EHFRAME;
    if (h->flags & SHF_TLS_) return h->type == SHT_NOBITS_ ? S_TBSS : S_TDATA;
    if (h->flags & SHF_X) return !strcmp(n, ".init") ? S_INIT : !strcmp(n, ".fini") ? S_FINI : S_TEXT;
    if (!(h->flags & SHF_W)) return S_RODATA;
    if (h->type == SHT_INIT_ARRAY_ || !strncmp(n, ".ctors", 6)) return S_INITARR;
    if (h->type == SHT_FINI_ARRAY_ || !strncmp(n, ".dtors", 6)) return S_FINIARR;
    if (h->type == 16) return S_PREINIT;
    if (h->type == SHT_NOBITS_) return S_BSS;
    return !strncmp(n, ".data.rel.ro", 12) ? S_RELRO : S_DATA;
}

static uint64_t eh_size(Link *L, const char *name, const char *p, uint64_t n) { /* the records of .eh_frame without the end mark; counts the functions */
    uint64_t at = 0;
    uint32_t w[2];
    while (at + 4 <= n) {
        memcpy(w, p + at, 4);
        if (!w[0]) break;
        if (w[0] == 0xffffffff || w[0] < 4 || w[0] % 4 || at + 4 + w[0] > n) fail("%s: .eh_frame is damaged", name);
        memcpy(w + 1, p + at + 4, 4);
        L->nfde += w[1] != 0;
        at += 4 + w[0];
    }
    return at;
}

void link_bytes(Link *L, const char *name, char *p, size_t n) {
    Obj *o = room(sizeof *o);
    int i;
    o->name = name; o->p = p; o->n = n; o->h = (EHdr *)p;
    if (n < sizeof(EHdr) || memcmp(p, "\177ELF\2\1", 6) || o->h->type != E_REL || o->h->machine != E_X64) fail("%s: not an object file for x86-64", name);
    if (o->h->shoff + (uint64_t)o->h->shnum * sizeof(EShdr) > n) fail("%s: the file is damaged", name);
    o->sh = (EShdr *)(p + o->h->shoff);
    o->out = room(o->h->shnum * sizeof *o->out);
    o->at = room(o->h->shnum * sizeof *o->at);
    for (i = 0; i < o->h->shnum; i++) {
        EShdr *h = &o->sh[i];
        int k = i ? section(o, h) : -1;
        o->out[i] = -1;
        if (h->type != SHT_NOBITS_ && h->offset + h->size > n) fail("%s: the file is damaged", name);
        if (h->type == SHT_SYMTAB_) { o->sym = (ESym *)(p + h->offset); o->nsym = (int)(h->size / sizeof(ESym)); o->first = (int)h->info; o->str = p + o->sh[h->link].offset; }
        if (k < 0) continue;
        if ((int)h->align > L->align[k]) L->align[k] = (int)h->align;
        o->out[i] = k;
        if (k == S_EHFRAME) { uint64_t z = eh_size(L, name, p + h->offset, h->size); o->at[i] = L->size[k]; put(&L->s[k], p + h->offset, z); L->size[k] += z; continue; } /* one after the other: zeros would end it */
        if (k == S_INIT || k == S_FINI) { /* pieces of one function: nothing may come between them */ }
        else if (h->align > 1) { uint64_t to = (L->size[k] + h->align - 1) / h->align * h->align; if (k != S_BSS && k != S_TBSS) { if (k == S_TEXT) while (L->s[k].n < to) put(&L->s[k], "\xcc", 1); else put(&L->s[k], NULL, to - L->size[k]); } L->size[k] = to; }
        o->at[i] = L->size[k];
        if (h->type != SHT_NOBITS_) put(&L->s[k], p + h->offset, h->size);
        else if (k != S_BSS && k != S_TBSS) put(&L->s[k], NULL, h->size);
        L->size[k] += h->size;
    }
    o->map = room((size_t)(o->nsym + 1) * sizeof *o->map);
    for (i = o->first ? o->first : 1; i < o->nsym; i++) {
        ESym *y = &o->sym[i];
        LSym *s;
        int weak = y->info >> 4 == STB_WEAK_, k = o->map[i] = sym_get(L, o->str + y->name);
        s = &L->sym[k];
        s->ref = 1;
        if (y->other & 3) s->hidden = 1;
        if (!y->shndx) { if (!weak) s->strong = 1; if (!s->type) s->type = y->info & 15; continue; }
        if (y->shndx == SHN_COMMON_) {
            if (s->def == U_OBJ) continue;
            if (s->def != U_COMMON || y->size > s->size) s->size = y->size;
            if (s->def != U_COMMON || y->value > s->value) s->value = y->value; /* the alignment */
            s->def = U_COMMON; s->type = STT_OBJECT_;
            continue;
        }
        if (y->shndx != SHN_ABS_ && o->out[y->shndx] < 0) continue;
        if (s->def == U_OBJ) { if (weak) continue; if (!s->weak) fail("'%s' is defined twice: in %s and in %s", s->name, s->obj->name, name); }
        s->def = U_OBJ; s->weak = weak; s->type = y->info & 15; s->obj = o; s->shndx = y->shndx; s->value = y->value; s->size = y->size;
    }
    *L->oend = o;
    L->oend = &o->next;
}

static void add_shared(Link *L, const char *path, char *p, size_t n, int asneeded) {
    Lib *l = room(sizeof *l), *q;
    EHdr *h = (EHdr *)p;
    EShdr *sh = (EShdr *)(p + h->shoff);
    int i, j;
    if (h->machine != E_X64 || h->shoff + (uint64_t)h->shnum * sizeof *sh > n) fail("%s: not a shared library for x86-64", path);
    l->path = path; l->p = p; l->asneeded = asneeded; l->soname = part(path);
    for (i = 0; i < h->shnum; i++) {
        if (sh[i].type == SHT_DYNSYM_) { l->sym = (ESym *)(p + sh[i].offset); l->nsym = (int)(sh[i].size / sizeof(ESym)); l->str = p + sh[sh[i].link].offset; }
        if (sh[i].type == SHT_VERSYM_) l->ver = (uint16_t *)(p + sh[i].offset);
        if (sh[i].type == SHT_DYNAMIC_) { EDyn *d = (EDyn *)(p + sh[i].offset); for (; d->tag; d++) if (d->tag == 14) l->soname = p + sh[sh[i].link].offset + d->val; }
        if (sh[i].type == SHT_VERDEF_) {
            char *v = p + sh[i].offset;
            l->nver = (int)sh[i].info + 2;
            l->vername = room((size_t)l->nver * sizeof *l->vername);
            for (j = 0; j < (int)sh[i].info; j++) { /* version, flags, index, count, hash, aux, next */
                uint16_t *a = (uint16_t *)v;
                uint32_t *b = (uint32_t *)v;
                if (a[2] >= l->nver) { int to = a[2] + 1; const char **w = room((size_t)to * sizeof *w); memcpy(w, l->vername, (size_t)l->nver * sizeof *w); l->vername = w; l->nver = to; }
                l->vername[a[2]] = p + sh[sh[i].link].offset + *(uint32_t *)(v + b[3]);
                v += b[4];
            }
        }
    }
    l->verout = room((size_t)(l->nver + 1) * sizeof *l->verout);
    for (q = L->libs; q; q = q->next) if (!strcmp(q->soname, l->soname)) { if (!asneeded) q->asneeded = 0; return; }
    *L->lend = l;
    L->lend = &l->next;
}

static void add_script(Link *L, const char *path, char *p) { /* GROUP ( ... AS_NEEDED ( ... ) ) */
    int depth = 0, need = 0, take = 0;
    while (*p) {
        size_t n;
        if (strchr(" \t\r\n,;", *p)) { p++; continue; }
        if (p[0] == '/' && p[1] == '*') { p = strstr(p + 2, "*/"); if (!p) break; p += 2; continue; }
        if (*p == '(') { depth++; p++; continue; }
        if (*p == ')') { depth--; if (depth < need) need = 0; if (!depth) take = 0; p++; continue; }
        n = strcspn(p, " \t\r\n,;()");
        if (!depth) take = (n == 5 && !strncmp(p, "GROUP", 5)) || (n == 5 && !strncmp(p, "INPUT", 5));
        else if (n == 9 && !strncmp(p, "AS_NEEDED", 9)) need = depth + 1;
        else if (take) {
            char *s = copy(p, n);
            if (s[0] == '-' && s[1] == 'l') { if (!link_library(L, s + 2, need != 0)) fail("%s: there is no library '%s'", path, s + 2); }
            else if (s[0] == '/') link_file(L, s, need != 0);
            else { char *t = room(strlen(path) + n + 2); const char *e = part(path); sprintf(t, "%.*s%s", (int)(e - path), path, s); link_file(L, t, need != 0); }
        }
        p += n;
    }
}

void link_file(Link *L, const char *path, int asneeded) {
    size_t n;
    char *p = file_read(path, &n);
    if (!p) fail("cannot read '%s'", path);
    if (n > sizeof(EHdr) && !memcmp(p, "\177ELF", 4)) { if (((EHdr *)p)->type == E_DYN) add_shared(L, path, p, n, asneeded); else link_bytes(L, path, p, n); return; }
    if (n >= 8 && !memcmp(p, "!<arch>\n", 8)) {
        Arc *a = room(sizeof *a);
        a->name = path; a->p = p; a->n = n; a->taken = room(n / 60 + 1);
        *L->aend = a;
        L->aend = &a->next;
        return;
    }
    add_script(L, path, p);
}

int link_library(Link *L, const char *name, int asneeded) {
    char path[4096];
    int i, k;
    for (i = 0; i < L->o.ndirs; i++) for (k = 0; k < 2; k++) {
        if (name[0] == ':') { snprintf(path, sizeof path, "%s/%s", L->o.dirs[i], name + 1); k = 1; }
        else snprintf(path, sizeof path, "%s/lib%s.%s", L->o.dirs[i], name, k ? "a" : "so");
        if (!access(path, R_OK)) { link_file(L, copy(path, strlen(path)), asneeded); return 1; }
    }
    return 0;
}

static int arc_wanted(Link *L, char *p, size_t n) { /* does the member define something that is missing? */
    EHdr *h = (EHdr *)p;
    EShdr *sh;
    size_t j, k;
    if (n < sizeof *h || memcmp(p, "\177ELF", 4)) return 0;
    sh = (EShdr *)(p + h->shoff);
    for (k = 0; k < h->shnum; k++) if (sh[k].type == SHT_SYMTAB_) for (j = sh[k].info; j < sh[k].size / sizeof(ESym); j++) {
        ESym *y = (ESym *)(p + sh[k].offset) + j;
        int s;
        if (!y->shndx || (s = sym_find(L, p + sh[sh[k].link].offset + y->name)) < 0) continue;
        if (!L->sym[s].def && L->sym[s].strong) return 1;
    }
    return 0;
}

static void resolve(Link *L) {
    Arc *a;
    Lib *l;
    int again, i, j;
    for (l = L->libs; l; l = l->next) for (i = 1; i < l->nsym; i++) { /* what the libraries have */
        ESym *y = &l->sym[i];
        int s;
        if (!y->shndx || y->info >> 4 == STB_LOCAL_ || (l->ver && (l->ver[i] & 0x8000 || !l->ver[i])) || (s = sym_find(L, l->str + y->name)) < 0 || L->sym[s].def || !L->sym[s].ref) continue;
        L->sym[s].def = U_LIB; L->sym[s].lib = l; L->sym[s].libver = l->ver && l->ver[i] < l->nver ? l->ver[i] : 0; L->sym[s].type = y->info & 15; L->sym[s].size = y->size;
    }
    do for (again = 0, a = L->arcs; a; a = a->next) { /* members of archives, until nothing changes */
        size_t at = 8;
        for (j = 0; at + 60 <= a->n; j++) {
            size_t n = (size_t)strtoull(a->p + at + 48, NULL, 10);
            if (!a->taken[j] && a->p[at] != '/' && at + 60 + n <= a->n) {
                char *m = copy(a->p + at + 60, n); /* aligned, which archives are not */
                if (arc_wanted(L, m, n)) { a->taken[j] = 1; link_bytes(L, a->name, m, n); again = 1; }
                else free(m);
            }
            at += 60 + n + (n & 1);
        }
    } while (again);
    if (L->arcs) for (l = L->libs; l; l = l->next) for (i = 1; i < l->nsym; i++) { /* what those members want */
        ESym *y = &l->sym[i];
        int s;
        if (!y->shndx || y->info >> 4 == STB_LOCAL_ || (l->ver && (l->ver[i] & 0x8000 || !l->ver[i])) || (s = sym_find(L, l->str + y->name)) < 0 || L->sym[s].def || !L->sym[s].ref) continue;
        L->sym[s].def = U_LIB; L->sym[s].lib = l; L->sym[s].libver = l->ver && l->ver[i] < l->nver ? l->ver[i] : 0; L->sym[s].type = y->info & 15; L->sym[s].size = y->size;
    }
}

/* ---- the version script ---- */

static char *word(char **pp) {
    char *p = *pp, *s;
    size_t n;
    for (;;) {
        while (*p && strchr(" \t\r\n", *p)) p++;
        if (*p == '#') { while (*p && *p != '\n') p++; continue; }
        if (p[0] == '/' && p[1] == '*') { char *e = strstr(p, "*/"); if (!e) fail("a comment without end in the version script"); p = e + 2; continue; }
        break;
    }
    n = strchr("{};:", *p) ? *p != 0 : strcspn(p, " \t\r\n{};:");
    s = copy(p, n);
    *pp = p + n;
    return s;
}
static void read_script(Link *L) {
    size_t n;
    char *p, *w;
    Ver **end = &L->vers;
    int idx = 2;
    if (!L->o.script) return;
    if (!(p = file_read(L->o.script, &n))) fail("cannot read '%s'", L->o.script);
    while (*(w = word(&p))) {
        Ver *v = room(sizeof *v);
        char ***list = &v->global;
        int *count = &v->nglobal;
        if (*w != '{') { v->name = w; v->idx = idx++; w = word(&p); } else v->idx = 1;
        if (*w != '{') fail("%s: expected '{'", L->o.script);
        while (*(w = word(&p)) != '}') {
            if (!*w) fail("%s: '{' without '}'", L->o.script);
            if (*w == ';') continue;
            if (!strcmp(w, "global") || !strcmp(w, "local")) { list = *w == 'g' ? &v->global : &v->local; count = *w == 'g' ? &v->nglobal : &v->nlocal; if (*(w = word(&p)) != ':') fail("%s: expected ':'", L->o.script); continue; }
            *list = realloc(*list, (size_t)(*count + 1) * sizeof **list);
            (*list)[(*count)++] = w;
        }
        w = word(&p);
        if (*w && *w != ';') { v->after = w; word(&p); }
        *end = v;
        end = &v->next;
    }
}
static int match(const char *pat, const char *s) {
    for (; *pat; pat++, s++) {
        if (*pat == '*') { for (;; s++) { if (match(pat + 1, s)) return 1; if (!*s) return 0; } }
        if (!*s || (*pat != '?' && *pat != *s)) return 0;
    }
    return !*s;
}
static void versions(Link *L) { /* exact names count before patterns */
    int i, j, pass;
    Ver *v;
    for (i = 0; i < L->nsym; i++) {
        LSym *s = &L->sym[i];
        s->ver = 1;
        if ((s->def != U_OBJ && s->def != U_COMMON) || !L->vers) continue;
        for (pass = 0; pass < 2; pass++) for (v = L->vers; v; v = v->next) {
            for (j = 0; j < v->nglobal; j++) if (pass == (strpbrk(v->global[j], "*?") != NULL) && match(v->global[j], s->name)) { s->ver = v->idx; goto next; }
            for (j = 0; j < v->nlocal; j++) if (pass == (strpbrk(v->local[j], "*?") != NULL) && match(v->local[j], s->name)) { s->forced = 1; goto next; }
        }
next:;
    }
}

/* ---- the plan ---- */

static int own(LSym *s) { return s->def == U_OBJ || s->def == U_COMMON || s->def == U_LINKER; }
static int outside(Link *L, LSym *s) { /* does the dynamic linker decide what it is? */
    if (s->def == U_LIB) return 1;
    if (!s->def) return L->o.shared && !s->hidden;
    return L->o.shared && !L->o.symbolic && !s->hidden && !s->forced && s->def != U_LINKER;
}
static int got(Link *L, int n) { int at = (int)L->size[S_GOT] + 1; L->size[S_GOT] += (uint64_t)n * 8; return at; }

typedef struct { Obj *o; int sec; ERela *r; size_t n; } Rels;
static int next_rels(Link *L, Rels *x) { /* the relocations of every section that is kept */
    if (!x->o) { x->o = L->objs; x->sec = 0; }
    for (; x->o; x->o = x->o->next, x->sec = 0) for (; x->sec < x->o->h->shnum; x->sec++) {
        EShdr *h = &x->o->sh[x->sec];
        if (h->type != SHT_RELA_ || h->info >= x->o->h->shnum || x->o->out[h->info] < 0) continue;
        x->r = (ERela *)(x->o->p + h->offset);
        x->n = h->size / sizeof *x->r;
        x->sec++;
        return 1;
    }
    return 0;
}

static const char *const linkersyms[] = {"__dso_handle", "_GLOBAL_OFFSET_TABLE_", "_DYNAMIC", "__init_array_start", "__init_array_end", "__fini_array_start", "__fini_array_end", "__preinit_array_start", "__preinit_array_end",
    "__bss_start", "_edata", "_end", "end", "edata", "__ehdr_start", "__executable_start", "_etext", "etext"};
static uint64_t linkersym(Link *L, const char *n) {
    int i;
    const uint64_t *a = L->addr, *s = L->size;
    for (i = 0; strcmp(linkersyms[i], n); i++) {}
    switch (i) {
    case 0: return a[S_DYNAMIC];
    case 1: return a[S_GOT];
    case 2: return a[S_DYNAMIC];
    case 3: return a[S_INITARR];
    case 4: return a[S_INITARR] + s[S_INITARR];
    case 5: return a[S_FINIARR];
    case 6: return a[S_FINIARR] + s[S_FINIARR];
    case 7: return a[S_PREINIT];
    case 8: return a[S_PREINIT] + s[S_PREINIT];
    case 9: return a[S_BSS];
    case 10: case 13: return a[S_DATA] + s[S_DATA];
    case 11: case 12: return a[S_BSS] + s[S_BSS];
    case 14: case 15: return 0;
    }
    return a[S_FINI] + s[S_FINI];
}

static uint64_t value(Link *L, LSym *s) { /* the address; for thread-local variables, the place in their block */
    if (s->def == U_LINKER) return linkersym(L, s->name);
    if (s->def == U_COMMON) return L->addr[S_BSS] + s->value;
    if (s->def != U_OBJ) return 0;
    if (s->shndx == SHN_ABS_) return s->value;
    return L->addr[s->obj->out[s->shndx]] + s->obj->at[s->shndx] + s->value - (s->type == STT_TLS_ ? L->tls : 0);
}

typedef struct { LSym *s; int local, tls; ESym *y; } Target;
static Target target(Link *L, Obj *o, uint64_t info) {
    Target t;
    int i = (int)(info >> 32);
    t.y = &o->sym[i];
    t.local = i < o->first;
    t.s = t.local ? NULL : &L->sym[o->map[i]];
    t.tls = ((t.s && t.s->def ? t.s->type : t.y->info & 15) == STT_TLS_);
    return t;
}
static uint64_t t_value(Link *L, Obj *o, Target *t) {
    if (t->s) return value(L, t->s);
    if (t->y->shndx == SHN_ABS_) return t->y->value;
    if (o->out[t->y->shndx] < 0) return 0;
    { int k = o->out[t->y->shndx]; return L->addr[k] + o->at[t->y->shndx] + t->y->value - (k == S_TDATA || k == S_TBSS ? L->tls : 0); }
}

/* Thread-local variables that only one file sees have their slots of .got here. */
typedef struct { Obj *o; int sym, kind, at; } TSlot;
static TSlot *tslots; static int ntslots;
static int tslot(Link *L, Obj *o, int sym, int kind, int make) {
    int i;
    for (i = 0; i < ntslots; i++) if (tslots[i].o == o && tslots[i].sym == sym && tslots[i].kind == kind) return tslots[i].at;
    if (!make) return 0;
    if (!(tslots = realloc(tslots, (size_t)(ntslots + 1) * sizeof *tslots))) fail("out of memory");
    tslots[ntslots].o = o; tslots[ntslots].sym = sym; tslots[ntslots].kind = kind;
    return tslots[ntslots++].at = got(L, kind == RTLSGD ? 2 : 1);
}

/* Code that was not made for libraries uses variables of a library directly. The program
   gets a place for such a variable; the dynamic linker copies its value there and
   the library uses that place too, under each name that it has. */
static void copied(Link *L, int k) {
    Lib *l = L->sym[k].lib;
    ESym *y = NULL;
    uint64_t al = 64, at, n;
    int i;
    for (i = 1; i < l->nsym; i++) if (l->sym[i].shndx && !strcmp(l->str + l->sym[i].name, L->sym[k].name) && !(l->ver && l->ver[i] & 0x8000)) { y = &l->sym[i]; break; }
    if (!y || !y->size) fail("'%s' in %s has no size", L->sym[k].name, l->path);
    while (y->value & (al - 1)) al /= 2;
    n = y->size;
    if ((int)al > L->align[S_BSS]) L->align[S_BSS] = (int)al;
    at = up(L->size[S_BSS], al);
    L->size[S_BSS] = at + n;
    for (i = 1; i < l->nsym; i++) {
        ESym *z = &l->sym[i];
        LSym *s;
        int q;
        if (z->shndx != y->shndx || z->value != y->value || z->info >> 4 == STB_LOCAL_ || (l->ver && (l->ver[i] & 0x8000 || !l->ver[i]))) continue;
        q = sym_get(L, l->str + z->name);
        s = &L->sym[q];
        if (s->def && s->def != U_LIB) continue;
        s->def = U_COMMON; s->value = at; s->size = n; s->type = z->info & 15; s->weak = z->info >> 4 == STB_WEAK_;
        s->lib = l; s->libver = l->ver && l->ver[i] < l->nver ? l->ver[i] : 0;
        s->copied = q == k ? 1 : 2;
        s->dyn = -1;
    }
    L->nrela++;
}

static void scan(Link *L) { /* what the relocations need */
    Rels x = {0};
    size_t i;
    while (next_rels(L, &x)) for (i = 0; i < x.n; i++) {
        ERela *r = &x.r[i];
        Target t = target(L, x.o, r->info);
        int type = (int)(uint32_t)r->info, sec = x.o->out[x.o->sh[x.sec - 1].info];
        const char *name = t.s ? t.s->name : "a local symbol";
        if (sec >= S_DEBUG) break;
        switch (type) {
        case 0: break;
        case R64:
            if (t.s && !t.s->def && !outside(L, t.s)) break;
            if (!t.s && t.y->shndx == SHN_ABS_) break;
            if (!(desc[sec].flags & SHF_W)) fail("%s: '%s' is used by its address in a section that cannot be written; compile it with -fPIC", x.o->name, name);
            L->nrela++;
            break;
        case RPC32: case RPLT32:
            if (!t.s || !outside(L, t.s)) { if (t.s && !t.s->def && !t.s->plt && type == RPLT32) { t.s->plt = (int)L->size[S_PLT] + 1; L->size[S_PLT] += 8; if (!t.s->got) t.s->got = got(L, 1); } break; }
            if (type == RPC32 && !L->o.shared && t.s->def == U_LIB && t.s->type == 1) { copied(L, (int)(t.s - L->sym)); break; }
            if (type == RPC32 && t.s->type != STT_FUNC_ && t.s->type != STT_IFUNC_ && !(t.s->def == U_LIB && !t.s->type)) fail("%s: '%s' is in a shared library; compile the file with -fPIC", x.o->name, name);
            if (!t.s->plt) { t.s->plt = (int)L->size[S_PLT] + 1; L->size[S_PLT] += 8; }
            if (!t.s->got) t.s->got = got(L, 1);
            break;
        case RGOTPCREL: case RGOTPCRELX: case RREX_GOTPCRELX:
            if (!t.s) { if (!tslot(L, x.o, (int)(r->info >> 32), RGOTPCREL, 0)) { tslot(L, x.o, (int)(r->info >> 32), RGOTPCREL, 1); L->nrela++; } }
            else if (!t.s->got) t.s->got = got(L, 1);
            break;
        case RGOTTPOFF:
            if (L->o.shared) L->statictls = 1;
            if (!t.s) tslot(L, x.o, (int)(r->info >> 32), RGOTTPOFF, 1); else if (!t.s->gottp) t.s->gottp = got(L, 1);
            break;
        case RTLSGD: if (!t.s) tslot(L, x.o, (int)(r->info >> 32), RTLSGD, 1); else if (!t.s->gd) t.s->gd = got(L, 2); break;
        case RTLSLD: if (!L->gotld) L->gotld = got(L, 2); break;
        case RTPOFF32: if (L->o.shared) fail("%s: compile it with -fPIC for a shared library", x.o->name); break;
        case R32: case R32S: fail("%s: the address of '%s' has 32 bits; compile it with -fPIC", x.o->name, name);
        case RDTPOFF32: case RDTPOFF64: case RPC64: break;
        default: fail("%s: relocation %d is not supported", x.o->name, type);
        }
    }
}

static unsigned elf_hash(const char *s) { unsigned h = 0, g; for (; *s; s++) { h = (h << 4) + (unsigned char)*s; if ((g = h & 0xf0000000) != 0) h ^= g >> 24; h &= ~g; } return h; }
static void rela(Link *L, uint64_t off, uint64_t sym, int type, uint64_t add) { ERela r; r.offset = off; r.info = sym << 32 | (uint32_t)type; r.add = (int64_t)add; put(&L->s[S_RELA], &r, sizeof r); }
static void got_put(Link *L, uint64_t at, uint64_t v) { memcpy(L->s[S_GOT].p + at, &v, 8); }

/* ---- where exceptions find the functions ---- */

static uint64_t leb(const unsigned char **p) { uint64_t v = 0; int s = 0; do v |= (uint64_t)(**p & 127) << s, s += 7; while (*(*p)++ & 128); return v; }

typedef struct { int32_t pc, fde; } EhEntry;
static int by_pc(const void *a, const void *b) { int32_t x = ((const EhEntry *)a)->pc, y = ((const EhEntry *)b)->pc; return x < y ? -1 : x > y; }

static int cie_encoding(const unsigned char *p) { /* how the records of a CIE (at its version) write addresses */
    const char *aug = (const char *)p + 1;
    int version = *p, enc = 0;
    p += 2 + strlen(aug);
    leb(&p); leb(&p);
    if (version == 1) p++; else leb(&p);
    if (*aug++ != 'z') return 0;
    leb(&p);
    for (; *aug; aug++) {
        if (*aug == 'R') enc = *p++;
        else if (*aug == 'L') p++;
        else if (*aug == 'P') { int e = *p++ & 15; p += e == 0 || e == 4 || e == 12 ? 8 : e == 2 || e == 10 ? 2 : 4; }
        else if (*aug != 'S' && *aug != 'B') return -1;
    }
    return enc;
}

static void eh_index(Link *L) { /* .eh_frame_hdr: the functions by address */
    char *p = L->s[S_EHFRAME].p;
    uint64_t at = 0, base = L->addr[S_EHFRAME], hdr = L->addr[S_EHHDR];
    EhEntry *e = room((size_t)L->nfde * sizeof *e);
    int n = 0;
    uint32_t len, id;
    int32_t w;
    for (;; at += 4 + len) {
        int enc;
        uint64_t pc;
        memcpy(&len, p + at, 4);
        if (!len) break;
        memcpy(&id, p + at + 4, 4);
        if (!id) continue;
        enc = cie_encoding((unsigned char *)p + at + 4 - id + 8);
        if (enc == 0x1b) { memcpy(&w, p + at + 8, 4); pc = base + at + 8 + (uint64_t)(int64_t)w; }
        else if (enc == 0x1c) { memcpy(&pc, p + at + 8, 8); pc += base + at + 8; }
        else fail(".eh_frame has addresses of an unknown kind (%d)", enc);
        e[n].pc = (int32_t)(pc - hdr); e[n++].fde = (int32_t)(base + at - hdr);
    }
    qsort(e, (size_t)n, sizeof *e, by_pc);
    put(&L->s[S_EHHDR], "\1\x1b\3\x3b", 4);
    w = (int32_t)(base - (hdr + 4)); put(&L->s[S_EHHDR], &w, 4);
    put(&L->s[S_EHHDR], &n, 4);
    put(&L->s[S_EHHDR], e, (size_t)n * sizeof *e);
    free(e);
}

int link_write(Link *L, const char *out) {
    Obj *o;
    Lib *l;
    Ver *v;
    int i, k, ndyn = 0, nneed = 0, nvers = 0, verno, missing = 0;
    uint64_t at, tpoff, relro_end, filesz;
    int *dyn;
    Rels x = {0};
    size_t j;
    Buf dynamic = {0}, file = {0};
    FILE *f;
    resolve(L);
    for (i = 0; i < (int)(sizeof linkersyms / sizeof *linkersyms); i++) if ((k = sym_find(L, linkersyms[i])) >= 0 && !L->sym[k].def) { L->sym[k].def = U_LINKER; L->sym[k].hidden = 1; }
    if (!L->o.shared && L->objs) for (i = 0; i < L->nsym; i++) if (!L->sym[i].def && L->sym[i].strong) { fprintf(stderr, "rhea: '%s' is not defined\n", L->sym[i].name); missing++; }
    if (L->o.shared) for (i = 0; i < L->nsym; i++) if (!L->sym[i].def && L->sym[i].strong && (L->sym[i].hidden || !L->o.nodefs)) { fprintf(stderr, "rhea: '%s' is not defined\n", L->sym[i].name); missing++; }
    if (missing) return 1;
    for (i = 0; i < L->nsym; i++) if (L->sym[i].def == U_COMMON) { LSym *s = &L->sym[i]; uint64_t al = s->value ? s->value : 1; if ((int)al > L->align[S_BSS]) L->align[S_BSS] = (int)al; s->value = up(L->size[S_BSS], al); L->size[S_BSS] = s->value + s->size; }
    read_script(L);
    versions(L);
    scan(L);
    /* a program exports what a library refers to, or has too */
    if (!L->o.shared) for (l = L->libs; l; l = l->next) for (i = 1; i < l->nsym; i++) if ((k = sym_find(L, l->str + l->sym[i].name)) >= 0 && own(&L->sym[k]) && !L->sym[k].hidden) L->sym[k].dyn = -1;
    dyn = room((size_t)(L->nsym + 1) * sizeof *dyn);
    ndyn = 1;
    for (i = 0; i < L->nsym; i++) {
        LSym *s = &L->sym[i];
        if (s->def == U_LIB || s->copied) s->lib->used = 1;
        if (own(s) ? !s->hidden && !s->forced && s->def != U_LINKER && (L->o.shared || L->o.exportall || s->dyn) : s->def == U_LIB || (L->o.shared && !s->hidden && s->ref)) { s->dyn = ndyn; dyn[ndyn++] = i; }
        else s->dyn = 0;
    }
    /* the relocations of .got */
    for (i = 0; i < L->nsym; i++) { LSym *s = &L->sym[i]; int d = outside(L, s) && s->dyn; if (s->got && (d || own(s))) L->nrela++; if (s->gottp && (d || L->o.shared)) L->nrela++; if (s->gd) L->nrela += d ? 2 : 1; }
    for (i = 0; i < ntslots; i++) L->nrela += tslots[i].kind == RTLSGD || (tslots[i].kind == RGOTTPOFF && L->o.shared);
    if (L->gotld) L->nrela++;
    /* strings, versions and the hash table */
    put(&L->s[S_DYNSTR], "", 1);
    put(&L->s[S_DYNSYM], NULL, sizeof(ESym));
    for (l = L->libs; l; l = l->next) if (l->used || !l->asneeded) { EDyn d; d.tag = 1; d.val = (uint64_t)put_str(&L->s[S_DYNSTR], l->soname); put(&dynamic, &d, sizeof d); }
#define DYN(t, w) do { EDyn d_; d_.tag = (t); d_.val = (uint64_t)(w); put(&dynamic, &d_, sizeof d_); } while (0)
    if (L->o.soname) DYN(14, put_str(&L->s[S_DYNSTR], L->o.soname));
    if (L->o.nrpath) {
        Buf b = {0};
        for (i = 0; i < L->o.nrpath; i++) { if (i) put(&b, ":", 1); put(&b, L->o.rpath[i], strlen(L->o.rpath[i])); }
        put(&b, "", 1);
        DYN(29, put_str(&L->s[S_DYNSTR], b.p));
        free(b.p);
    }
    verno = 2;
    for (v = L->vers; v; v = v->next) if (v->name) { nvers++; if (v->idx >= verno) verno = v->idx + 1; }
    {
        Buf *vs = &L->s[S_VERSYM];
        put(vs, NULL, 2);
        for (i = 1; i < ndyn; i++) {
            LSym *s = &L->sym[dyn[i]];
            ESym y;
            uint16_t w = 1;
            memset(&y, 0, sizeof y);
            y.name = (uint32_t)put_str(&L->s[S_DYNSTR], s->name);
            y.info = (uint8_t)((s->weak || (!s->def && !s->strong) ? STB_WEAK_ : STB_GLOBAL_) << 4 | s->type);
            y.size = own(s) ? s->size : 0;
            put(&L->s[S_DYNSYM], &y, sizeof y);
            if (own(s) && !s->copied) w = (uint16_t)s->ver;
            else if ((s->def == U_LIB || s->copied) && s->libver > 1 && s->lib->vername && s->lib->vername[s->libver]) { int *q = &s->lib->verout[s->libver]; if (!*q) *q = verno++; w = (uint16_t)*q; }
            put(vs, &w, 2);
        }
    }
    if (nvers) { /* the versions this library defines; the first entry is the library itself */
        Buf *b = &L->s[S_VERDEF];
        const char *self = L->o.soname ? L->o.soname : part(out);
        for (i = 0, v = NULL; i <= nvers; i++) {
            const char *n;
            uint16_t a[4];
            uint32_t c[3], d[2];
            if (!i) n = self; else { v = v ? v->next : L->vers; while (!v->name) v = v->next; n = v->name; }
            a[0] = 1; a[1] = i ? 0 : 1; a[2] = (uint16_t)(i ? v->idx : 1); a[3] = (uint16_t)(i && v->after ? 2 : 1);
            c[0] = elf_hash(n); c[1] = 20; c[2] = i == nvers ? 0 : 20 + 8u * a[3];
            put(b, a, 8); put(b, c, 12);
            d[0] = (uint32_t)put_str(&L->s[S_DYNSTR], n); d[1] = a[3] == 2 ? 8 : 0;
            put(b, d, 8);
            if (a[3] == 2) { d[0] = (uint32_t)put_str(&L->s[S_DYNSTR], v->after); d[1] = 0; put(b, d, 8); }
        }
    }
    { /* and those it needs */
        Buf *b = &L->s[S_VERNEED];
        size_t last = 0;
        for (l = L->libs; l; l = l->next) {
            uint16_t a[2];
            uint32_t c[3];
            int n = 0, m = 0;
            for (i = 0; i < l->nver; i++) n += l->verout[i] != 0;
            if (!n) continue;
            if (nneed++) *(uint32_t *)(b->p + last + 12) = (uint32_t)(b->n - last);
            last = b->n;
            a[0] = 1; a[1] = (uint16_t)n;
            c[0] = (uint32_t)put_str(&L->s[S_DYNSTR], l->soname); c[1] = 16; c[2] = 0;
            put(b, a, 4); put(b, c, 12);
            for (i = 0; i < l->nver; i++) if (l->verout[i]) {
                uint32_t h = elf_hash(l->vername[i]), e[2];
                uint16_t g[2];
                g[0] = 0; g[1] = (uint16_t)l->verout[i];
                e[0] = (uint32_t)put_str(&L->s[S_DYNSTR], l->vername[i]); e[1] = ++m == n ? 0 : 16;
                put(b, &h, 4); put(b, g, 4); put(b, e, 8);
            }
        }
    }
    if (!nvers && !nneed) L->s[S_VERSYM].n = 0;
    {
        uint32_t nb = (uint32_t)ndyn / 2 + 1, *h = room((size_t)(2 + nb + (uint32_t)ndyn) * 4);
        h[0] = nb; h[1] = (uint32_t)ndyn;
        for (i = 1; i < ndyn; i++) { uint32_t b = elf_hash(L->sym[dyn[i]].name) % nb; h[2 + nb + (uint32_t)i] = h[2 + b]; h[2 + b] = (uint32_t)i; }
        put(&L->s[S_HASH], h, (size_t)(2 + nb + (uint32_t)ndyn) * 4);
        free(h);
    }
    if (!L->o.shared) put_str(&L->s[S_INTERP], L->o.interp);
    for (i = 0; i < S_COUNT; i++) if (i <= S_VERNEED) L->size[i] = L->s[i].n;
    L->size[S_RELA] = (uint64_t)L->nrela * sizeof(ERela);
    L->size[S_DYNAMIC] = dynamic.n + 28 * sizeof(EDyn);
    put(&L->s[S_GOT], NULL, L->size[S_GOT]);
    L->align[S_DYNSYM] = L->align[S_RELA] = L->align[S_DYNAMIC] = L->align[S_GOT] = L->align[S_HASH] = L->align[S_VERDEF] = L->align[S_VERNEED] = L->align[S_VERSYM] = 8;
    if (L->align[S_PLT] < 16) L->align[S_PLT] = 16;
    if (L->nfde) { put(&L->s[S_EHFRAME], NULL, 4); L->size[S_EHFRAME] += 4; L->size[S_EHHDR] = 12 + 8 * (uint64_t)L->nfde; L->align[S_EHHDR] = 4; }
    else L->size[S_EHFRAME] = L->s[S_EHFRAME].n = 0;
    /* addresses */
    at = sizeof(EHdr) + 10 * sizeof(EPhdr);
    for (i = 0; i <= S_BSS; i++) {
        if (i == S_INIT || i == S_TDATA) at = up(at, 4096);
        if (i == S_DATA) { at = up(at, 4096); }
        if (i == S_TDATA && L->align[S_TBSS] > L->align[S_TDATA]) L->align[S_TDATA] = L->align[S_TBSS];
        at = up(at, (uint64_t)(L->align[i] ? L->align[i] : 1));
        L->addr[i] = at;
        if (i == S_TBSS) { at = L->addr[S_TDATA] + L->size[S_TDATA]; continue; } /* takes no addresses */
        at += L->size[i];
    }
    relro_end = L->addr[S_GOT] + L->size[S_GOT];
    L->tls = L->addr[S_TDATA];
    L->tlsalign = L->align[S_TDATA] ? L->align[S_TDATA] : 1;
    L->tlssize = L->size[S_TBSS] ? L->addr[S_TBSS] + L->size[S_TBSS] - L->tls : L->size[S_TDATA];
    tpoff = up(L->tlssize, (uint64_t)L->tlsalign); /* a variable is at the thread pointer - tpoff + its place */
    for (i = 1; i < ndyn; i++) {
        LSym *s = &L->sym[dyn[i]];
        ESym *y = (ESym *)L->s[S_DYNSYM].p + i;
        if (!own(s)) continue;
        y->value = value(L, s);
        y->shndx = (uint16_t)(s->def == U_COMMON ? S_BSS + 1 : s->shndx == SHN_ABS_ ? SHN_ABS_ : s->obj->out[s->shndx] + 1);
    }
    /* .got and .plt */
    put(&L->s[S_PLT], NULL, L->size[S_PLT]);
    for (i = 0; i < L->nsym; i++) {
        LSym *s = &L->sym[i];
        int d = outside(L, s) && s->dyn;
        uint64_t g = L->addr[S_GOT];
        if (s->got) {
            if (d) rela(L, g + (uint64_t)s->got - 1, (uint64_t)s->dyn, RGLOB_DAT, 0);
            else if (own(s)) { got_put(L, (uint64_t)s->got - 1, value(L, s)); rela(L, g + (uint64_t)s->got - 1, 0, RRELATIVE, value(L, s)); }
        }
        if (s->gottp) {
            if (d) rela(L, g + (uint64_t)s->gottp - 1, (uint64_t)s->dyn, RTPOFF64, 0);
            else if (L->o.shared) rela(L, g + (uint64_t)s->gottp - 1, 0, RTPOFF64, value(L, s));
            else got_put(L, (uint64_t)s->gottp - 1, value(L, s) - tpoff);
        }
        if (s->gd) {
            rela(L, g + (uint64_t)s->gd - 1, d ? (uint64_t)s->dyn : 0, RDTPMOD64, 0);
            if (d) rela(L, g + (uint64_t)s->gd + 7, (uint64_t)s->dyn, RDTPOFF64, 0); else got_put(L, (uint64_t)s->gd + 7, value(L, s));
        }
        if (s->plt) {
            char *p = L->s[S_PLT].p + s->plt - 1;
            int32_t w = (int32_t)(g + (uint64_t)s->got - 1 - (L->addr[S_PLT] + (uint64_t)s->plt - 1 + 6));
            p[0] = (char)0xff; p[1] = 0x25; memcpy(p + 2, &w, 4); p[6] = 0x66; p[7] = (char)0x90;
        }
    }
    for (i = 0; i < ntslots; i++) {
        Target t = target(L, tslots[i].o, (uint64_t)tslots[i].sym << 32);
        uint64_t w = t_value(L, tslots[i].o, &t), a = (uint64_t)tslots[i].at - 1;
        if (tslots[i].kind == RGOTPCREL) { got_put(L, a, w); rela(L, L->addr[S_GOT] + a, 0, RRELATIVE, w); }
        else if (tslots[i].kind == RTLSGD) { rela(L, L->addr[S_GOT] + a, 0, RDTPMOD64, 0); got_put(L, a + 8, w); }
        else if (L->o.shared) rela(L, L->addr[S_GOT] + a, 0, RTPOFF64, w);
        else got_put(L, a, w - tpoff);
    }
    for (i = 0; i < L->nsym; i++) if (L->sym[i].copied == 1) rela(L, value(L, &L->sym[i]), (uint64_t)L->sym[i].dyn, RCOPY, 0);
    if (L->gotld) rela(L, L->addr[S_GOT] + (uint64_t)L->gotld - 1, 0, RDTPMOD64, 0);
    /* the relocations of the files */
    while (next_rels(L, &x)) for (j = 0; j < x.n; j++) {
        ERela *r = &x.r[j];
        Target t = target(L, x.o, r->info);
        int type = (int)(uint32_t)r->info, si = (int)x.o->sh[x.sec - 1].info, sec = x.o->out[si], wide = 0;
        uint64_t off = x.o->at[si] + r->offset, P = L->addr[sec] + off, S = t_value(L, x.o, &t), A = (uint64_t)r->add, G = L->addr[S_GOT], w = 0;
        char *p = L->s[sec].p + off;
        int32_t n;
        if (sec >= S_DEBUG) { /* what is not in the file is 0 */
            w = (t.s ? !own(t.s) : t.y->shndx != SHN_ABS_ && x.o->out[t.y->shndx] < 0) ? 0 : S + A;
            if (type) memcpy(p, &w, type == R64 || type == RDTPOFF64 ? 8 : 4);
            continue;
        }
        switch (type) {
        case 0: continue;
        case R64:
            wide = 1;
            if (t.s && !t.s->def && !outside(L, t.s)) { w = A; break; }
            if (!t.s && t.y->shndx == SHN_ABS_) { w = S + A; break; }
            if (t.s && outside(L, t.s) && t.s->dyn) { rela(L, P, (uint64_t)t.s->dyn, R64, A); w = 0; }
            else { w = S + A; rela(L, P, 0, RRELATIVE, w); }
            break;
        case RPC64: wide = 1; w = S + A - P; break;
        case RDTPOFF64: wide = 1; w = S + A; break;
        case RPC32: case RPLT32: if (t.s && t.s->plt && (outside(L, t.s) || !t.s->def)) S = L->addr[S_PLT] + (uint64_t)t.s->plt - 1; w = S + A - P; break;
        case RGOTPCREL: case RGOTPCRELX: case RREX_GOTPCRELX:
            if (type != RGOTPCREL && (!t.s || (own(t.s) && !outside(L, t.s) && t.s->shndx != SHN_ABS_)) && (unsigned char)p[-2] == 0x8b) { p[-2] = (char)0x8d; w = S + A - P; break; } /* mov from .got: lea */
            w = G + (uint64_t)(t.s ? t.s->got : tslot(L, x.o, (int)(r->info >> 32), RGOTPCREL, 0)) - 1 + A - P;
            break;
        case RGOTTPOFF: w = G + (uint64_t)(t.s ? t.s->gottp : tslot(L, x.o, (int)(r->info >> 32), RGOTTPOFF, 0)) - 1 + A - P; break;
        case RTLSGD: w = G + (uint64_t)(t.s ? t.s->gd : tslot(L, x.o, (int)(r->info >> 32), RTLSGD, 0)) - 1 + A - P; break;
        case RTLSLD: w = G + (uint64_t)L->gotld - 1 + A - P; break;
        case RDTPOFF32: w = S + A; break;
        case RTPOFF32: w = S + A - tpoff; break;
        }
        if (wide) { memcpy(p, &w, 8); continue; }
        n = (int32_t)w;
        if ((int64_t)w != n) fail("%s: '%s' is too far away", x.o->name, t.s ? t.s->name : "a local symbol");
        memcpy(p, &n, 4);
    }
    if (L->nfde) eh_index(L);
    if (L->s[S_RELA].n > L->size[S_RELA]) fail("internal error: %d relocations for %d", (int)(L->s[S_RELA].n / sizeof(ERela)), L->nrela);
    { /* those to the file itself come first; the rest of the room stays empty */
        size_t n = L->s[S_RELA].n / sizeof(ERela), c = 0;
        ERela *a = (ERela *)L->s[S_RELA].p, *b = room((n + 1) * sizeof *b);
        for (k = 0; k < 2; k++) for (j = 0; j < n; j++) if (((uint32_t)a[j].info == RRELATIVE) != k) b[c++] = a[j];
        if (n) memcpy(a, b, n * sizeof *a);
        free(b);
        for (c = 0; c < n && (uint32_t)a[c].info == RRELATIVE; c++) {}
        L->size[S_RELA] = n * sizeof(ERela);
        if (n) { DYN(7, L->addr[S_RELA]); DYN(8, L->size[S_RELA]); DYN(9, 24); if (c) DYN(0x6ffffff9, c); }
    }
    if (L->size[S_INIT]) DYN(12, L->addr[S_INIT]);
    if (L->size[S_FINI]) DYN(13, L->addr[S_FINI]);
    if (L->size[S_PREINIT]) { DYN(32, L->addr[S_PREINIT]); DYN(33, L->size[S_PREINIT]); }
    if (L->size[S_INITARR]) { DYN(25, L->addr[S_INITARR]); DYN(27, L->size[S_INITARR]); }
    if (L->size[S_FINIARR]) { DYN(26, L->addr[S_FINIARR]); DYN(28, L->size[S_FINIARR]); }
    DYN(4, L->addr[S_HASH]); DYN(5, L->addr[S_DYNSTR]); DYN(6, L->addr[S_DYNSYM]); DYN(10, L->size[S_DYNSTR]); DYN(11, 24);
    if (L->size[S_VERSYM]) DYN(0x6ffffff0, L->addr[S_VERSYM]);
    if (nvers) { DYN(0x6ffffffc, L->addr[S_VERDEF]); DYN(0x6ffffffd, nvers + 1); }
    if (nneed) { DYN(0x6ffffffe, L->addr[S_VERNEED]); DYN(0x6fffffff, nneed); }
    if (!L->o.shared) DYN(21, 0);
    DYN(30, 8 | (L->statictls ? 16 : 0));
    DYN(0x6ffffffb, 1 | (L->o.shared ? 0 : 0x08000000));
    if (dynamic.n + 16 > L->size[S_DYNAMIC]) fail("internal error: the dynamic section is too small");
    L->s[S_DYNAMIC] = dynamic;
    /* the names, for debuggers */
    put(&L->s[S_STRTAB], "", 1);
    put(&L->s[S_SYMTAB], NULL, sizeof(ESym));
    for (k = 0; k < 2; k++) {
        if (k) L->align[S_SYMTAB] = (int)(L->s[S_SYMTAB].n / sizeof(ESym)); /* the first that is not local */
        for (o = k ? NULL : L->objs; o; o = o->next) for (i = 1; i < o->first; i++) {
            ESym y = o->sym[i];
            if ((y.info & 15) == STT_SECTION_ || (y.info & 15) == STT_FILE_ || y.shndx >= o->h->shnum || !y.shndx || o->out[y.shndx] < 0 || !o->str[y.name] || o->str[y.name] == '.') continue;
            y.value += L->addr[o->out[y.shndx]] + o->at[y.shndx] - ((y.info & 15) == STT_TLS_ ? L->tls : 0);
            y.name = (uint32_t)put_str(&L->s[S_STRTAB], o->str + y.name);
            y.shndx = (uint16_t)(o->out[y.shndx] + 1);
            put(&L->s[S_SYMTAB], &y, sizeof y);
        }
        for (i = 0; i < L->nsym; i++) {
            LSym *s = &L->sym[i];
            ESym y;
            if (!s->ref || (s->hidden || s->forced) == k || s->def == U_LINKER) continue;
            memset(&y, 0, sizeof y);
            y.name = (uint32_t)put_str(&L->s[S_STRTAB], s->name);
            y.info = (uint8_t)((!k ? STB_LOCAL_ : s->weak || (!s->def && !s->strong) ? STB_WEAK_ : STB_GLOBAL_) << 4 | (s->type == STT_IFUNC_ ? STT_FUNC_ : s->type));
            if (own(s)) { y.value = value(L, s); y.size = s->size; y.shndx = (uint16_t)(s->def == U_COMMON ? S_BSS + 1 : s->shndx == SHN_ABS_ ? SHN_ABS_ : s->obj->out[s->shndx] + 1); }
            put(&L->s[S_SYMTAB], &y, sizeof y);
        }
    }
    /* the file */
    filesz = L->addr[S_DATA] + L->size[S_DATA];
    put(&file, NULL, filesz);
    for (i = 0; i <= S_DATA; i++) if (desc[i].type != SHT_NOBITS_ && L->s[i].n) memcpy(file.p + L->addr[i], L->s[i].p, L->s[i].n < L->size[i] ? L->s[i].n : L->size[i]);
    {
        EPhdr ph[10];
        EHdr h;
        EShdr sh[S_COUNT + 1];
        int n = 0, first = L->align[S_SYMTAB], nsec = (L->s[S_DEBUG].n ? S_COUNT : S_DEBUG) + 1;
        memset(ph, 0, sizeof ph);
        memset(&h, 0, sizeof h);
        memset(sh, 0, sizeof sh);
#define PH(t, fl, from, fs, ms, al) do { ph[n].type = (uint32_t)(t); ph[n].flags = (uint32_t)(fl); ph[n].offset = ph[n].vaddr = ph[n].paddr = (from); ph[n].filesz = (fs); ph[n].memsz = (ms); ph[n].align = (uint64_t)(al); n++; } while (0)
        if (!L->o.shared) PH(6, 4, sizeof h, sizeof ph, sizeof ph, 8); /* tells the dynamic linker where the program is */
        if (!L->o.shared) PH(3, 4, L->addr[S_INTERP], L->size[S_INTERP], L->size[S_INTERP], 1);
        PH(1, 4, 0, L->addr[S_EHHDR] + L->size[S_EHHDR], L->addr[S_EHHDR] + L->size[S_EHHDR], 4096);
        if (L->addr[S_FINI] + L->size[S_FINI] > L->addr[S_INIT]) PH(1, 5, L->addr[S_INIT], L->addr[S_FINI] + L->size[S_FINI] - L->addr[S_INIT], L->addr[S_FINI] + L->size[S_FINI] - L->addr[S_INIT], 4096);
        PH(1, 6, L->addr[S_TDATA], filesz - L->addr[S_TDATA], L->addr[S_BSS] + L->size[S_BSS] - L->addr[S_TDATA], 4096);
        PH(2, 6, L->addr[S_DYNAMIC], L->size[S_DYNAMIC], L->size[S_DYNAMIC], 8);
        if (L->tlssize) PH(7, 4, L->tls, L->size[S_TDATA], L->tlssize, L->tlsalign);
        PH(0x6474e551, 6, 0, 0, 0, 16);
        if (L->nfde) PH(0x6474e550, 4, L->addr[S_EHHDR], L->size[S_EHHDR], L->size[S_EHHDR], 4);
        PH(0x6474e552, 4, L->addr[S_TDATA], relro_end - L->addr[S_TDATA], up(relro_end, 4096) - L->addr[S_TDATA], 1);
        for (i = 0; i < nsec - 1; i++) {
            EShdr *s = &sh[i + 1];
            s->name = (uint32_t)(L->s[S_SHSTR].n + (i == 0));
            if (!i) put(&L->s[S_SHSTR], "", 1);
            put_str(&L->s[S_SHSTR], desc[i].name);
            if (i <= S_BSS) { s->addr = s->offset = L->addr[i]; s->size = L->size[i]; s->align = (uint64_t)(L->align[i] ? L->align[i] : 1); }
            s->type = (uint32_t)desc[i].type; s->flags = (uint64_t)desc[i].flags; s->entsize = (uint64_t)desc[i].entsize;
            if (i == S_HASH || i == S_VERSYM || i == S_RELA) s->link = S_DYNSYM + 1;
            if (i == S_DYNSYM || i == S_VERDEF || i == S_VERNEED || i == S_DYNAMIC) s->link = S_DYNSTR + 1;
            if (i == S_DYNSYM) s->info = 1;
            if (i == S_VERDEF) s->info = (uint32_t)(nvers ? nvers + 1 : 0);
            if (i == S_VERNEED) s->info = (uint32_t)nneed;
            if (i == S_SYMTAB) { s->link = S_STRTAB + 1; s->info = (uint32_t)first; }
            if (!s->size && i <= S_BSS) s->type = desc[i].type == SHT_NOBITS_ ? SHT_NOBITS_ : SHT_PROGBITS_; /* tools expect more of the others */
        }
        for (i = S_SYMTAB; i <= S_SHSTR; i++) { put(&file, NULL, up(file.n, 8) - file.n); sh[i + 1].offset = file.n; sh[i + 1].size = L->s[i].n; sh[i + 1].align = i == S_SYMTAB ? 8 : 1; put(&file, L->s[i].p, L->s[i].n); }
        for (i = S_DEBUG; i < S_COUNT; i++) { sh[i + 1].offset = file.n; sh[i + 1].size = L->s[i].n; sh[i + 1].align = 1; put(&file, L->s[i].p, L->s[i].n); }
        put(&file, NULL, up(file.n, 8) - file.n);
        memcpy(h.ident, "\177ELF\2\1\1", 7);
        h.type = E_DYN; h.machine = E_X64; h.version = 1; h.phoff = sizeof h; h.shoff = file.n; h.ehsize = sizeof h; h.phentsize = sizeof *ph; h.phnum = (uint16_t)n; h.shentsize = sizeof *sh; h.shnum = (uint16_t)nsec; h.shstrndx = S_SHSTR + 1;
        if (!L->o.shared) { k = sym_find(L, L->o.entry ? L->o.entry : "_start"); if (k < 0 || !own(&L->sym[k])) fail("there is no '%s' to begin with", L->o.entry ? L->o.entry : "_start"); h.entry = value(L, &L->sym[k]); }
        put(&file, sh, (size_t)nsec * sizeof *sh);
        memcpy(file.p, &h, sizeof h);
        memcpy(file.p + sizeof h, ph, sizeof ph);
    }
    unlink(out); /* a program that runs keeps its file */
    if (!(f = fopen(out, "wb")) || fwrite(file.p, 1, file.n, f) != file.n || fclose(f)) fail("cannot write '%s': %s", out, strerror(errno));
    { struct stat st; if (!stat(out, &st) && S_ISREG(st.st_mode)) chmod(out, st.st_mode | ((st.st_mode & 0444) >> 2)); }
    return 0;
}

Link *link_new(const LinkOptions *o) {
    Link *L = room(sizeof *L);
    L->o = *o;
    L->oend = &L->objs; L->lend = &L->libs; L->aend = &L->arcs;
    L->hash = room(HASHES * sizeof *L->hash);
    return L;
}
