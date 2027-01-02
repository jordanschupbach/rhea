/* Finished kernels on the disk: each program that was built for a device is a file with the description of its
   kernels and their code, so that the next run does not have to compile it again. The name of the file comes from
   all that has an influence on the code: the source, the options, the device, its driver, and this library itself.
   Files that are damaged are built again. */
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <sys/stat.h>

/* ---- writing and reading ---- */

static void put(Text *t, const void *p, size_t n) {
    if (t->n + n > t->cap) {
        size_t cap = (t->n + n) * 2 + 1000;
        char *q = realloc(t->p, cap);
        if (!q) { t->bad = 1; return; }
        t->p = q;
        t->cap = cap;
    }
    if (n) memcpy(t->p + t->n, p, n);
    t->n += n;
}
static void put_n(Text *t, int64_t v) { put(t, &v, 8); }
static void put_s(Text *t, const char *s) { size_t n = s ? strlen(s) + 1 : 0; put_n(t, (int64_t)n); put(t, s, n); }
static void put_b(Text *t, const void *p, size_t n) { put_n(t, (int64_t)n); put(t, p, n); }

typedef struct In { const char *p; size_t n; int bad; } In;
static const char *get(In *in, size_t n) { /* not aligned; NULL if there is less */
    const char *p = in->p;
    if (in->bad || n > in->n) { in->bad = 1; return NULL; }
    in->p += n;
    in->n -= n;
    return p;
}
static int64_t get_n(In *in) { int64_t v = 0; const char *p = get(in, 8); if (p) memcpy(&v, p, 8); return v; }
static int get_i(In *in, int most) { int64_t v = get_n(in); if (v < 0 || v > most) { in->bad = 1; return 0; } return (int)v; } /* a count */
static const char *get_s(In *in) { /* stays within the file */
    size_t n = (size_t)get_n(in);
    const char *p = n ? get(in, n) : NULL;
    if (p && p[n - 1]) { in->bad = 1; return NULL; }
    return p;
}
static void *get_b(In *in, size_t *n) { /* malloced, with a zero at the end */
    size_t m = (size_t)get_n(in);
    const char *p = get(in, m);
    char *q = p ? malloc(m + 1) : NULL;
    *n = 0;
    if (!q) { in->bad = 1; return NULL; }
    memcpy(q, p, m);
    q[m] = 0;
    *n = m;
    return q;
}
static void *get_all(In *in, size_t want) { size_t n; void *p = get_b(in, &n); if (p && n != want) { free(p); in->bad = 1; return NULL; } return p; }

/* Two independent sums of 64 bits. */
static void digest(const void *data, size_t n, uint64_t out[2]) {
    const unsigned char *p = data;
    uint64_t a = 0x9e3779b97f4a7c15u ^ n, b = 0xc2b2ae3d27d4eb4fu + n, w;
    while (n) {
        size_t k = n < 8 ? n : 8;
        w = 0;
        memcpy(&w, p, k);
        p += k; n -= k;
        a = (a ^ w) * 0xff51afd7ed558ccdu; a ^= a >> 32;
        b = (b + w) * 0xc4ceb9fe1a85ec53u; b = (b << 29 | b >> 35) ^ b >> 7;
    }
    a ^= b >> 31; a *= 0xff51afd7ed558ccdu; a ^= a >> 33;
    b ^= a >> 29; b *= 0xc4ceb9fe1a85ec53u; b ^= b >> 33;
    out[0] = a; out[1] = b;
}

/* ---- the description of the kernels ---- */

typedef struct { rh_Module m; char *file; const Build *b; cl_device_id dev; } Kept; /* a module from a file, to which its names point; b: to compile the rest of it */

static void mod_put(const rh_Module *m, Text *t) { /* the same library reads it, so that structures can stay as they are */
    int i, j;
    put_n(t, m->nkernel); put_n(t, m->nstr);
    for (i = 0; i < m->nkernel; i++) {
        const rh_Kernel *k = &m->kernel[i];
        put(t, k, sizeof *k);
        put_s(t, k->name); put_s(t, k->attrs);
        for (j = 0; j < k->nparam; j++) { put(t, &k->param[j], sizeof *k->param); put_s(t, k->param[j].name); put_s(t, k->param[j].type); }
    }
    for (i = 0; i < m->nstr; i++) { put_n(t, m->str[i].len); put(t, m->str[i].s, (size_t)m->str[i].len); put(t, "", 1); }
    put_b(t, m->vars, m->nvars);
    put_b(t, m->fix, (size_t)m->nfix * sizeof *m->fix);
}

static void mod_free(rh_Module *m) {
    Kept *k = (Kept *)m;
    int i;
    if (!m || m->priv) { rh_free(m); return; }
    for (i = 0; i < m->nkernel; i++) free(m->kernel[i].param);
    free(m->kernel); free(m->str); free(m->vars); free(m->fix); free(k->file); free(k);
}

static rh_Module *mod_get(In *in) { /* points into the file, which is to be its member then */
    Kept *K = calloc(1, sizeof *K);
    rh_Module *m = &K->m;
    size_t n;
    int i, j, nk = get_i(in, 1 << 20), ns = get_i(in, 1 << 24);
    if (!K) return NULL;
    m->kernel = calloc((size_t)nk + 1, sizeof *m->kernel);
    m->str = calloc((size_t)ns + 1, sizeof *m->str);
    if (!m->kernel || !m->str) in->bad = 1;
    for (i = 0; i < nk && !in->bad; i++) {
        rh_Kernel *k = &m->kernel[i];
        const char *p = get(in, sizeof *k);
        if (!p) break;
        memcpy(k, p, sizeof *k);
        k->param = NULL;
        m->nkernel = i + 1;
        k->name = get_s(in); k->attrs = get_s(in);
        if (k->nparam < 0 || (size_t)k->nparam > in->n / sizeof *k->param || !(k->param = calloc((size_t)k->nparam + 1, sizeof *k->param))) { in->bad = 1; break; }
        for (j = 0; j < k->nparam && !in->bad; j++) {
            if (!(p = get(in, sizeof *k->param))) break;
            memcpy(&k->param[j], p, sizeof *k->param);
            k->param[j].name = get_s(in); k->param[j].type = get_s(in);
        }
    }
    for (i = 0; i < ns && !in->bad; i++) { m->str[i].len = get_i(in, INT32_MAX - 1); m->str[i].s = get(in, (size_t)m->str[i].len + 1); m->nstr = i + 1; }
    m->vars = get_b(in, &m->nvars);
    m->fix = get_b(in, &n);
    m->nfix = (int)(n / sizeof *m->fix);
    if (in->bad) { mod_free(m); return NULL; }
    return m;
}

/* ---- program-scope constants, which contain addresses of each other ---- */

static void consts_free(Consts *c) { free(c->data); free(c->at); memset(c, 0, sizeof *c); }
static int consts_make(Consts *c, rh_Module *m) {
    c->n = rh_globals(m, NULL, 0);
    c->nat = (size_t)rh_globals_at(m, NULL);
    c->data = calloc(1, c->n + 1);
    c->at = calloc(c->nat + 1, sizeof *c->at);
    if (!c->data || !c->at) { consts_free(c); return -1; }
    rh_globals(m, c->data, 0);
    rh_globals_at(m, c->at);
    return 0;
}
static void move_by(char *p, size_t at, uint64_t by) { uint64_t v; memcpy(&v, p + at, 8); v += by; memcpy(p + at, &v, 8); }
static void consts_write(const Consts *c, char *out, uint64_t base) { size_t i; if (c->n) memcpy(out, c->data, c->n); for (i = 0; i < c->nat; i++) move_by(out, c->at[i], base); }
static void consts_put(const Consts *c, Text *t) { put_b(t, c->data, c->n); put_b(t, c->at, c->nat * sizeof *c->at); }
static int consts_get(Consts *c, In *in) {
    size_t n, i;
    c->data = get_b(in, &c->n);
    c->at = get_b(in, &n);
    c->nat = n / sizeof *c->at;
    for (i = 0; i < c->nat && !in->bad; i++) if (c->n < 8 || c->at[i] > c->n - 8) in->bad = 1;
    return in->bad ? -1 : 0;
}

/* ---- files ---- */

static const char store_magic[8] = {'R', 'H', 'E', 'A', 'K', 'E', 'P', '1'};

static int store_dir(char *out, size_t n) { /* 0 if there is one */
    const char *on = getenv("RHEA_CACHE"), *dir = getenv("RHEA_CACHE_DIR"), *home;
    if ((on && *on == '0') || getenv("RHEA_DUMP")) return -1;
    if (dir && *dir) return (size_t)snprintf(out, n, "%s", dir) < n ? 0 : -1;
    if ((dir = getenv("XDG_CACHE_HOME")) != NULL && *dir == '/') return (size_t)snprintf(out, n, "%s/rhea", dir) < n ? 0 : -1;
    if (!(home = getenv("HOME")) || *home != '/') return -1;
    return (size_t)snprintf(out, n, "%s/.cache/rhea", home) < n ? 0 : -1;
}

static int store_self(Text *t) { /* this library: code of another version is not for us */
    union { int (*fn)(Text *); const void *p; } u;
    Dl_info i;
    struct stat st;
    u.fn = store_self;
    if (!dladdr(u.p, &i) || !i.dli_fname || stat(i.dli_fname, &st)) return -1;
    put_s(t, i.dli_fname); put_n(t, st.st_size); put_n(t, st.st_mtim.tv_sec); put_n(t, st.st_mtim.tv_nsec);
    return 0;
}

static int store_name(cl_device_id d, const rh_Options *o, const char *const *src, int nsrc, char *name) { /* 32 digits; 0 if this can be kept */
    char dir[1000];
    Text t = {0};
    uint64_t h[2];
    int i, e = store_dir(dir, sizeof dir);
    if (e || o->check_only || o->nheaders || store_self(&t)) { free(t.p); return -1; }
    put(&t, o, offsetof(rh_Options, options));
    put_s(&t, o->options); put_s(&t, getenv("RHEA_DUAL"));
    put_s(&t, d->name); put_s(&t, d->driver); put(&t, d->build, sizeof d->build);
    put_n(&t, d->type); put_n(&t, d->sm); put_n(&t, d->simd); put_n(&t, d->single); put_n(&t, d->wave); put_n(&t, d->weak);
    for (i = 0; i < nsrc; i++) put_s(&t, src[i]);
    digest(t.p, t.n, h);
    if (!t.bad) snprintf(name, 33, "%016llx%016llx", (unsigned long long)h[0], (unsigned long long)h[1]);
    e = t.bad;
    free(t.p);
    return e;
}

static char *store_read(const char *name, size_t *n) { /* what was kept under a name, malloced, or NULL */
    char path[1100];
    struct stat st;
    uint64_t h[2];
    char *p = NULL;
    size_t at = 0;
    ssize_t k = 0;
    int f, l;
    if (store_dir(path, 1000)) return NULL;
    l = (int)strlen(path);
    snprintf(path + l, sizeof path - (size_t)l, "/%s", name);
    if ((f = open(path, O_RDONLY | O_CLOEXEC)) < 0) return NULL;
    if (!fstat(f, &st) && st.st_size >= 24 && (p = malloc((size_t)st.st_size)) != NULL) {
        while (at < (size_t)st.st_size && (k = read(f, p + at, (size_t)st.st_size - at)) > 0) at += (size_t)k;
        if (at == (size_t)st.st_size) digest(p + 24, at - 24, h);
        if (at != (size_t)st.st_size || memcmp(p, store_magic, 8) || memcmp(p + 8, h, 16)) { free(p); p = NULL; }
        else if (time(NULL) - st.st_mtim.tv_sec > 24 * 3600) futimens(f, NULL); /* still in use */
    }
    close(f);
    *n = at;
    return p;
}

typedef struct { char name[33]; time_t when; off_t size; } Entry;
static int entry_order(const void *a, const void *b) { const Entry *x = a, *y = b; return (x->when > y->when) - (x->when < y->when); }
static void store_clean(const char *dir) { /* removes what was not used for the longest time, if there is too much */
    static atomic_int count;
    const char *most = getenv("RHEA_CACHE_MB");
    double limit = (most ? atof(most) : 512) * 1e6, all = 0;
    char path[1100];
    struct stat st;
    struct dirent *e;
    Entry *v = NULL;
    size_t n = 0, cap = 0, i;
    DIR *d;
    int f;
    snprintf(path, sizeof path, "%s/cleaned", dir);
    if (atomic_fetch_add(&count, 1) % 64 != 63 && !stat(path, &st) && time(NULL) - st.st_mtim.tv_sec < 3600) return; /* once an hour, or after much was written */
    if ((f = open(path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600)) >= 0) { futimens(f, NULL); close(f); }
    if (!(d = opendir(dir))) return;
    while ((e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        if (e->d_name[0] == '.' || (l != 32 && !strstr(e->d_name, ".new"))) continue;
        snprintf(path, sizeof path, "%s/%.80s", dir, e->d_name);
        if (stat(path, &st)) continue;
        if (l != 32) { if (time(NULL) - st.st_mtim.tv_sec > 3600) unlink(path); continue; } /* somebody stopped while writing */
        if (n == cap) { Entry *q = realloc(v, (cap = cap * 2 + 256) * sizeof *v); if (!q) break; v = q; }
        memcpy(v[n].name, e->d_name, 33);
        v[n].when = st.st_mtim.tv_sec;
        v[n++].size = st.st_size;
        all += (double)st.st_size;
    }
    closedir(d);
    if (all > limit) {
        qsort(v, n, sizeof *v, entry_order);
        for (i = 0; i < n && all > limit * 0.75; i++) { snprintf(path, sizeof path, "%s/%s", dir, v[i].name); if (!unlink(path)) all -= (double)v[i].size; }
    }
    free(v);
}

static void store_write(const char *name, Text *t) { /* t: with room for the head at its beginning. Other programs see all of it or nothing */
    static atomic_int count;
    char dir[1000], path[1100], to[1100], *s;
    uint64_t h[2];
    size_t at = 0;
    ssize_t k = 0;
    int f;
    if (t->bad || store_dir(dir, sizeof dir)) return;
    digest(t->p + 24, t->n - 24, h);
    memcpy(t->p, store_magic, 8);
    memcpy(t->p + 8, h, 16);
    if (mkdir(dir, 0700) && errno == ENOENT && (s = strrchr(dir, '/')) != NULL && s != dir) { *s = 0; mkdir(dir, 0700); *s = '/'; mkdir(dir, 0700); }
    snprintf(path, sizeof path, "%s/%s.new%d-%d", dir, name, (int)getpid(), atomic_fetch_add(&count, 1));
    snprintf(to, sizeof to, "%s/%s", dir, name);
    if ((f = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)) < 0) return;
    while (at < t->n && (k = write(f, t->p + at, t->n - at)) > 0) at += (size_t)k;
    if (close(f) || at < t->n || rename(path, to)) { unlink(path); return; }
    store_clean(dir);
}
