/* Memory, text and messages. */

static void *cc_xalloc(void *p, size_t n) {
    p = realloc(p, n);
    if (!p) { fputs("rhea: out of memory\n", stderr); abort(); }
    return p;
}

static void *cc_grow(void *p, int *cap, size_t elem) {
    *cap = *cap ? *cap * 2 : 16;
    return cc_xalloc(p, (size_t)*cap * elem);
}

/* zeroed memory that lives as long as the compiler */
static void *cc_alloc(CC *C, size_t n) {
    char *p;
    n = (n + 15) & ~(size_t)15;
    if ((size_t)(C->aend - C->ap) < n) {
        size_t cap = n > 65536 ? n : 65536;
        Chunk *c = cc_xalloc(NULL, cap + 16);
        c->next = C->chunks;
        C->chunks = c;
        C->ap = (char *)c + 16;
        C->aend = C->ap + cap;
    }
    p = C->ap;
    C->ap += n;
    memset(p, 0, n);
    return p;
}

static char *cc_strn(CC *C, const char *s, size_t n) {
    char *p = cc_alloc(C, n + 1);
    memcpy(p, s, n);
    return p;
}

static void buf_put(Buf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2;
        b->p = cc_xalloc(b->p, b->cap);
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

static void buf_vf(Buf *b, const char *fmt, va_list ap) {
    char tmp[512];
    va_list ap2;
    int n;
    va_copy(ap2, ap);
    n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    if (n < (int)sizeof tmp) buf_put(b, tmp, (size_t)n);
    else {
        char *p = cc_xalloc(NULL, (size_t)n + 1);
        vsnprintf(p, (size_t)n + 1, fmt, ap2);
        buf_put(b, p, (size_t)n);
        free(p);
    }
    va_end(ap2);
}

static void buf_f(Buf *b, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    buf_vf(b, fmt, ap);
    va_end(ap);
}

static void cc_message(CC *C, Tok *t, const char *kind, const char *fmt, va_list ap) {
    if (t && t->file) {
        const char *s = t->at, *e = t->at, *p;
        while (s > t->file->buf && s[-1] != '\n') s--;
        while (*e && *e != '\n') e++;
        buf_f(&C->log, "%s:%d:%d: %s: ", t->file->name, t->line, (int)(t->at - s) + 1, kind);
        buf_vf(&C->log, fmt, ap);
        buf_f(&C->log, "\n%.*s\n", (int)(e - s), s);
        for (p = s; p < t->at; p++) buf_put(&C->log, *p == '\t' ? "\t" : " ", 1);
        buf_f(&C->log, "^\n");
    } else {
        buf_f(&C->log, "%s: ", kind);
        buf_vf(&C->log, fmt, ap);
        buf_f(&C->log, "\n");
    }
}

static _Noreturn void cc_error(CC *C, Tok *t, const char *fmt, ...) {
    va_list ap;
    if (C->soft) longjmp(*C->soft, 1);
    va_start(ap, fmt);
    cc_message(C, t, "error", fmt, ap);
    va_end(ap);
    longjmp(C->err, 1);
}

static void cc_warn(CC *C, Tok *t, const char *fmt, ...) {
    va_list ap;
    if (C->nowarn || C->inprelude || C->soft) return;
    va_start(ap, fmt);
    cc_message(C, t, C->werror ? "error" : "warning", fmt, ap);
    va_end(ap);
    if (C->werror) longjmp(C->err, 1);
}

static Ident *cc_ident(CC *C, const char *s, int n) {
    unsigned h = 5381;
    Ident *id;
    int i;
    for (i = 0; i < n; i++) h = h * 33 ^ (unsigned char)s[i];
    for (id = C->tab[h & 1023]; id; id = id->next) if (id->hash == h && id->len == n && !memcmp(id->s, s, (size_t)n)) return id;
    id = cc_alloc(C, sizeof *id + (size_t)n);
    id->hash = h;
    id->len = n;
    memcpy(id->s, s, (size_t)n);
    id->next = C->tab[h & 1023];
    return C->tab[h & 1023] = id;
}

static Ident *cc_id(CC *C, const char *s) { return cc_ident(C, s, (int)strlen(s)); }
