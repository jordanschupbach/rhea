/* Declarations, statements and expressions. */

static Node *px_assign(CC *C);
static Node *px_cxassign(CC *C);   /* the same in C++, see cxx/misc.c */
static Type *pd_cxtypename(CC *C);
static Node *px_expr(CC *C);
static Node *px_unary(CC *C);
static Type *pd_specs(CC *C, int *storage, int *flags);
static Type *pd_typename(CC *C);
static Type *pd_declarator(CC *C, Type *ty, Tok **name, Sym **params);
static Node *bi_call(CC *C, Tok *t, Node *args, int nargs);
static int bi_find(CC *C, Ident *id);
static Sym *bi_lazy(CC *C, Ident *id);
static Node *ps_block(CC *C);
static Node *ph_call(CC *C, Tok *t, Node *fn);
static Node *ph_generic(CC *C);
static Node *ph_name(CC *C, Tok *t, Sym *s);
static Node *ph_block(CC *C);
static Node *ph_declare(CC *C, int local);
struct Attr;
static Type *pd_applied(CC *C, Tok *t, Type *ty, struct Attr *a);
static int at_scalar(CC *C, Type *ty);
static Node *ph_elvis(CC *C, Tok *t, Node *a);
static Node *ph_hidden(CC *C, Node *n);
static Node *ph_unary(CC *C, Tok *t);
static Node *ph_asm(CC *C);
static void ph_assert(CC *C);
static void ph_define(CC *C, Sym *s);
static int ph_global(CC *C, Sym *s);

/* ---- tokens ---- */

static Tok *peek(CC *C) { if (C->cx) return C->t + 1; if (!C->t->next || C->t->hide != (Hide *)C) { Tok *t = pp_copy(C, C->t); t->next = pp_copy(C, pp_next(C)); t->next->next = NULL; t->next->hide = NULL; t->hide = (Hide *)C; C->t = t; } return C->t->next; }
static void next(CC *C) {
    if (C->cx) { if (C->t->k != T_EOF) C->t++; return; } /* all tokens are in one array */
    if (C->t && C->t->hide == (Hide *)C) C->t = C->t->next; /* it was peeked at */
    else { C->t = pp_copy(C, pp_next(C)); C->t->hide = NULL; }
}
static int kw(const Tok *t) { return t->k == T_ID ? t->id->kw : 0; }
static int accept(CC *C, int k) { if (C->t->k != k) return 0; next(C); return 1; }
static void expect(CC *C, int k) {
    if (C->t->k != k) cc_error(C, C->t, "expected '%c' before '%.*s'", k, C->t->k == T_EOF ? 3 : C->t->len, C->t->k == T_EOF ? "end" : C->t->s);
    next(C);
}

static Node *num_parse(CC *C, Tok *t) {
    char s[128], *e;
    int hex, u = 0, l = 0, n = t->len;
    uint64_t v = 0;
    if (n > 120) cc_error(C, t, "this number is too long");
    memcpy(s, t->s, (size_t)n);
    s[n] = 0;
    if (C->host && n > 1 && s[0] != '0' && (strchr("ijIJ", s[n - 1]) || (strchr("ijIJ", s[n - 2]) && strchr("fFlL", s[n - 1])))) { /* the imaginary part of a complex number */
        Tok *k = pp_copy(C, t);
        Node *v;
        char *p = cc_strn(C, s, (size_t)n);
        if (strchr("ijIJ", p[n - 1])) p[n - 1] = 0; else { p[n - 2] = p[n - 1]; p[n - 1] = 0; }
        k->s = p; k->len = n - 1;
        v = num_parse(C, k);
        if (v->op == N_ICONST) v = nd_cast(C, t, v, C->base[DOUBLE]);
        return nd_cplx(C, t, v->ty, nd_flo(C, t, v->ty, 0), v);
    }
    hex = s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
    if (strpbrk(s, ".") || (hex ? strpbrk(s, "pP") : strpbrk(s, "eE"))) {
        long double d = strtod(s, &e);
        int k = !C->inprelude && (C->fp32const || (!C->host && C->o->no_double)) ? FLOAT : DOUBLE;
        if (*e == 'f' || *e == 'F') { k = FLOAT; d = strtof(s, &e); e++; }
        else if (!C->host && (*e == 'h' || *e == 'H')) { k = HALF; e++; }
        else if (k == FLOAT) d = strtof(s, &e);
        else if (C->host && (*e == 'l' || *e == 'L')) { k = LDBL; d = strtold(s, &e); e++; }
        if (*e) cc_error(C, t, "'%s' is not a number", s);
        return nd_flo(C, t, C->base[k], d);
    }
    if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) for (e = s + 2; *e == '0' || *e == '1'; e++) v = v * 2 + (uint64_t)(*e - '0');
    else v = strtoull(s, &e, 0);
    for (; *e; e++) {
        if (*e == 'u' || *e == 'U') u = 1;
        else if (*e == 'l' || *e == 'L') l = 1;
        else cc_error(C, t, "'%s' is not a number", s);
    }
    hex = s[0] == '0';
    if (!l && v <= 0x7fffffff && !u) return nd_int(C, t, C->base[INT], (int64_t)v);
    if (!l && v <= 0xffffffff && (u || hex)) return nd_int(C, t, C->base[UINT], (int64_t)v);
    return nd_int(C, t, C->base[u || v >> 63 ? ULONG : LONG], (int64_t)v);
}

static void utf8_put(Buf *b, unsigned c) {
    char s[4];
    int n = c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4, i;
    if (n == 1) s[0] = (char)c;
    else { for (i = n - 1; i; i--, c >>= 6) s[i] = (char)(0x80 | (c & 63)); s[0] = (char)((0xf00 >> n) | c); }
    buf_put(b, s, (size_t)n);
}
static unsigned utf8_get(const char **ps, const char *e) {
    const char *s = *ps;
    unsigned c = (unsigned char)*s++;
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (n) c &= 0x3fu >> n;
    while (n-- && s < e) c = c << 6 | (*s++ & 63);
    *ps = s;
    return c;
}
static int chr_ucn(const char **ps, const char *e, unsigned *c) { /* \\u1234 or \\U12345678 */
    const char *s = *ps;
    int n;
    if (e - s < 6 || *s != '\\' || (s[1] != 'u' && s[1] != 'U')) return 0;
    n = s[1] == 'u' ? 4 : 8;
    for (*c = 0, s += 2; n-- && s < e; s++) *c = *c * 16 + (unsigned)(*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10);
    *ps = s;
    return 1;
}
static int chr_width(const Tok *t) { return t->s[0] == 'L' ? INT : t->s[0] == 'U' ? UINT : t->s[0] == 'u' && t->s[1] != '8' ? USHORT : CHAR; } /* from the prefix of a string */
static const char *chr_begin(const Tok *t) { const char *s = t->s; while (*s != '"' && *s != '\'') s++; return s + 1; }

static int chr_escape(const char **ps, const char *e) {
    const char *s = *ps;
    int c = (unsigned char)*s++, n;
    if (c == '\\' && s < e) {
        c = (unsigned char)*s++;
        if (c >= '0' && c <= '7') { for (c -= '0', n = 1; n < 3 && s < e && *s >= '0' && *s <= '7'; n++) c = c * 8 + *s++ - '0'; }
        else if (c == 'x') { for (c = 0; s < e && ((*s >= '0' && *s <= '9') || ((*s | 32) >= 'a' && (*s | 32) <= 'f')); s++) c = (int)((unsigned)c * 16) + (*s <= '9' ? *s - '0' : (*s | 32) - 'a' + 10); }
        else { const char *from = "abfnrtve", *to = "\a\b\f\n\r\t\v\033", *p = strchr(from, c); if (c && p) c = to[p - from]; }
    }
    *ps = s;
    return c;
}

static int chr_parse(CC *C, Tok *t) {
    const char *s = chr_begin(t), *e = t->s + t->len - 1;
    int v = 0, n = 0;
    if (chr_width(t) != CHAR && s < e) { unsigned c; if (chr_ucn(&s, e, &c)) return (int)c; return *s == '\\' ? chr_escape(&s, e) : (int)utf8_get(&s, e); }
    if (s == e) cc_error(C, t, "empty character constant");
    while (s < e) { int c = chr_escape(&s, e); v = n++ ? v << 8 | (c & 255) : (int8_t)c; }
    return v;
}

static int glob_new(CC *C, int64_t size, int align) { /* index + 1 */
    Global *g;
    if (!C->host && (size > (int64_t)1 << 28 || (C->ndata += size) > (int64_t)1 << 28)) cc_error(C, C->t, "more than 256 MB of constants");
    GROW(C->glob, C->nglob, C->cglob);
    g = &C->glob[C->nglob++];
    memset(g, 0, sizeof *g);
    g->size = size;
    g->align = align;
    g->data = cc_alloc(C, (size_t)size + 1);
    return C->nglob;
}

static Node *px_string(CC *C) { /* joins neighbours */
    Tok *t = C->t;
    Buf b = {0};
    Node *n;
    Type *ty;
    int w = CHAR;
    unsigned u;
    buf_put(&b, "", 0);
    for (; C->t->k == T_STR; next(C)) {
        const char *s = chr_begin(C->t), *e = C->t->s + C->t->len - 1;
        if (w == CHAR && chr_width(C->t) != CHAR) { /* those before it become wide too */
            const char *p = b.p, *end = b.p + b.n;
            Buf wide = {0};
            w = chr_width(C->t);
            buf_put(&wide, "", 0);
            while (p < end) { u = utf8_get(&p, end); buf_put(&wide, (const char *)&u, w == USHORT ? 2 : 4); }
            free(b.p);
            b = wide;
        }
        while (s < e) {
            if (w != CHAR) {
                if (!chr_ucn(&s, e, &u)) u = *s == '\\' ? (unsigned)chr_escape(&s, e) : utf8_get(&s, e);
                if (w == USHORT && u > 0xffff) { u -= 0x10000; u = 0xd800 | u >> 10 | (0xdc00 | (u & 0x3ff)) << 16; buf_put(&b, (const char *)&u, 4); }
                else buf_put(&b, (const char *)&u, w == USHORT ? 2 : 4);
            } else if (C->host && chr_ucn(&s, e, &u)) utf8_put(&b, u);
            else { char c = (char)chr_escape(&s, e); buf_put(&b, &c, 1); }
        }
    }
    if (w != CHAR) {
        int sz = w == USHORT ? 2 : 4;
        ty = ty_new(C, ARRAY, C->base[w]);
        ty->len = (int64_t)b.n / sz + 1;
        n = nd_new(C, N_STR, t, ty, NULL, NULL);
        n->i = glob_new(C, ty->len * sz, sz) - 1;
        C->glob[n->i].isstr = C->glob[n->i].def = C->glob[n->i].isstatic = 1;
        memcpy(C->glob[n->i].data, b.p, b.n);
        free(b.p);
        return n;
    }
    ty = ty_new(C, ARRAY, C->host ? C->base[CHAR] : ty_qual(C, C->base[CHAR], Q_CONST, RH_CONSTANT));
    if (!C->host) ty->as = RH_CONSTANT;
    ty->len = (int64_t)b.n + 1;
    n = nd_new(C, N_STR, t, ty, NULL, NULL);
    n->i = glob_new(C, ty->len, 1) - 1;
    C->glob[n->i].isstr = C->glob[n->i].def = C->glob[n->i].isstatic = 1;
    memcpy(C->glob[n->i].data, b.p, b.n);
    free(b.p);
    return n;
}

/* ---- scopes ---- */

static void sc_bind(CC *C, int kind, Ident *id, void *v) {
    Bind *b;
    GROW(C->bind, C->nbind, C->cbind);
    b = &C->bind[C->nbind++];
    b->kind = kind;
    b->id = id;
    b->old = kind == 2 ? (void *)id->label : kind ? (void *)id->tag : (void *)id->sym;
    b->oldat = id->at[kind]; id->at[kind] = C->nbind;
    if (kind == 2) id->label = v; else if (kind) id->tag = v; else id->sym = v;
}

static void sc_leave(CC *C, int mark) {
    while (C->nbind > mark) {
        Bind *b = &C->bind[--C->nbind];
        if (b->kind == 2) b->id->label = b->old; else if (b->kind) b->id->tag = b->old; else b->id->sym = b->old;
        b->id->at[b->kind] = b->oldat;
    }
}

static void sc_global(CC *C, Ident *id, Sym *s) { if (C->plain) id->sym = s; else sc_bind(C, 0, id, s); } /* our own functions stay known after the block that needed them first */

static int sc_here(CC *C, int kind, Ident *id, int mark) { (void)C; return id->at[kind] > mark; } /* bound since mark? */

static Sym *sym_new(CC *C, int kind, Tok *t, Type *ty) {
    Sym *s = NEW(C, Sym);
    s->kind = (uint8_t)kind;
    s->name = t ? t->id : cc_id(C, "");
    s->tok = t;
    s->ty = ty;
    s->prelude = (uint8_t)C->inprelude;
    return s;
}

/* ---- types ---- */

enum { ST_TYPEDEF = 1, ST_EXTERN = 2, ST_STATIC = 4, ST_KERNEL = 8, ST_INLINE = 16, ST_TLS = 32 };

typedef struct Attr { int packed, noinline, align; int reqd[3], hint[3]; Buf text; int hidden, weak, gnuinline, start, end, vecsize /* -1: depends on parameters */, nua /* no_unique_address */; Tok *cleanup; int weakref; const char *asmname, *section, *alias; Type *mode; } Attr;

static int64_t px_const(CC *C) { /* a constant integer expression */
    Tok *t = C->t;
    Node *n = nd_rval(C, px_assign(C));
    if (n->op != N_ICONST) cc_error(C, t, "expected a constant integer");
    return n->i;
}

static int px_cxdep(CC *C); /* C++: is the argument at C->t known only when a template is used? Then it is skipped */
static void pd_attr1(CC *C, Attr *a) { /* one attribute and its arguments */
    Tok *t = C->t;
    char n[64] = "";
    int64_t v[3] = {0, 0, 0};
    int i = 0, depth;
    if (t->k != T_ID) cc_error(C, t, "expected an attribute");
    { const char *s = t->id->s; int l = t->id->len; if (l > 4 && !strncmp(s, "__", 2) && !strcmp(s + l - 2, "__")) { s += 2; l -= 4; } if (l < 63) { memcpy(n, s, (size_t)l); n[l] = 0; } }
    next(C);
    if (!strcmp(n, "packed")) a->packed = 1;
    else if (!strcmp(n, "aligned") || !strcmp(n, "reqd_work_group_size") || !strcmp(n, "work_group_size_hint")) {
        if (C->cx && n[0] == 'a' && C->t->k == '(' && px_cxdep(C)) return;
        if (accept(C, '(')) { do if (i < 3) v[i++] = px_const(C); while (accept(C, ',')); expect(C, ')'); }
        if (n[0] == 'a') { if (i && (v[0] < 1 || v[0] & (v[0] - 1))) cc_error(C, t, "an alignment is a power of 2"); a->align = i ? (int)v[0] : 16; }
        else {
            if (i != 3 || v[0] < 1 || v[1] < 1 || v[2] < 1) cc_error(C, t, "'%s' takes three positive numbers", n);
            for (i = 0; i < 3; i++) (n[0] == 'r' ? a->reqd : a->hint)[i] = (int)v[i];
            buf_f(&a->text, "%s%s(%d,%d,%d)", a->text.n ? " " : "", n, (int)v[0], (int)v[1], (int)v[2]);
        }
    } else if (C->host && !strcmp(n, "visibility")) {
        expect(C, '(');
        a->hidden = pp_is(C->t, "\"hidden\"") || pp_is(C->t, "\"internal\"");
        next(C);
        expect(C, ')');
    } else if (C->host && !strcmp(n, "weakref") && C->t->k == '(') { /* another name of something that may be missing */
        Node *s;
        next(C);
        s = px_string(C);
        a->asmname = C->glob[s->i].data; a->weak = a->weakref = 1;
        expect(C, ')');
    } else if (C->host && (!strcmp(n, "alias") || !strcmp(n, "section"))) {
        Node *s;
        expect(C, '(');
        s = px_string(C);
        *(n[0] == 'a' ? &a->alias : &a->section) = C->glob[s->i].data;
        expect(C, ')');
    } else if (C->host && (!strcmp(n, "constructor") || !strcmp(n, "destructor"))) {
        if (accept(C, '(')) { px_const(C); expect(C, ')'); }
        if (n[0] == 'c') a->start = 1; else a->end = 1;
    } else if (C->host && !strcmp(n, "vector_size")) { if (C->cx && px_cxdep(C)) { a->vecsize = -1; return; } expect(C, '('); a->vecsize = (int)px_const(C); expect(C, ')'); }
    else if (C->host && !strcmp(n, "mode")) {
        static const struct { const char *s; int k; } m[] = {{"QI", UCHAR}, {"byte", UCHAR}, {"HI", USHORT}, {"SI", UINT}, {"DI", ULONG}, {"word", ULONG}, {"pointer", ULONG}, {"TI", UINT128}, {"SF", FLOAT}, {"DF", DOUBLE}, {"XF", LDBL}};
        char w[32];
        size_t j;
        expect(C, '(');
        snprintf(w, sizeof w, "%.*s", C->t->len, C->t->s);
        if (!strncmp(w, "__", 2) && strlen(w) > 4) { w[strlen(w) - 2] = 0; memmove(w, w + 2, strlen(w) - 1); }
        for (j = 0; j < sizeof m / sizeof *m; j++) if (!strcmp(w, m[j].s)) a->mode = C->base[m[j].k];
        if (!a->mode) cc_error(C, C->t, "the mode '%s' is not supported", w);
        next(C);
        expect(C, ')');
    } else if (C->host && !strcmp(n, "weak")) a->weak = 1;
    else if (C->host && !strcmp(n, "gnu_inline")) a->gnuinline = 1;
    else if (C->host && (!strcmp(n, "noinline") || !strcmp(n, "noipa") || !strcmp(n, "noclone"))) a->noinline = 1;
    else if (C->cx && !strcmp(n, "cleanup")) { expect(C, '('); a->cleanup = C->t; next(C); expect(C, ')'); }
    else if (C->host && (!strcmp(n, "cleanup") || !strcmp(n, "ifunc") || !strcmp(n, "ms_abi") || !strcmp(n, "scalar_storage_order")))
        cc_error(C, t, "the attribute '%s' is not supported", n);
    else if (C->t->k == '(') {
        Buf b = {0};
        for (depth = 0;; next(C)) {
            if (C->t->k == T_EOF) cc_error(C, t, "attribute without end");
            if (C->t->k == '(') depth++;
            if (C->t->k == ')') depth--;
            buf_put(&b, C->t->s, (size_t)C->t->len);
            if (!depth) break;
        }
        next(C);
        if (!strcmp(n, "vec_type_hint")) buf_f(&a->text, "%s%s%s", a->text.n ? " " : "", n, b.p);
        free(b.p);
    }
}
static void pd_attr(CC *C, Attr *a) { /* any number of __attribute__((..)) */
    while (kw(C->t) == K_attribute) {
        next(C);
        expect(C, '(');
        expect(C, '(');
        while (C->t->k != ')') if (!accept(C, ',')) pd_attr1(C, a);
        expect(C, ')');
        expect(C, ')');
    }
}

static int pd_qual(CC *C, int *q, int *as) { /* one qualifier */
    int k = kw(C->t), s = -1;
    switch (k) {
    case K_const: *q |= Q_CONST; break;
    case K_volatile: *q |= Q_VOLATILE; break;
    case K_restrict: *q |= Q_RESTRICT; break;
    case K_atomic: if (peek(C)->k == '(') return 0; *q |= Q_ATOMIC; break;
    case K_global: s = RH_GLOBAL; break;
    case K_local: s = RH_LOCAL; break;
    case K_constant: s = RH_CONSTANT; break;
    case K_private: s = RH_PRIVATE; break;
    case K_read_only: case K_write_only: case K_read_write: C->access = kw(C->t); break;
    default: return 0;
    }
    if (s >= 0) {
        if (*as >= 0 && *as != s) cc_error(C, C->t, "two different address spaces");
        *as = s;
    }
    next(C);
    return 1;
}

static int isspec(CC *C, Tok *t) { /* does a declaration or type name begin here? */
    int k = kw(t);
    (void)C;
    if (k) return (k >= K_void && k <= K_attribute) || k == K_vector;
    return t->k == T_ID && t->id->sym && t->id->sym->kind == SY_TYPEDEF;
}

static Type *pd_struct(CC *C, int isunion) {
    Tok *at = C->t;
    Attr a = {0};
    Ident *tag = NULL;
    Type *ty = NULL;
    Rec *r;
    pd_attr(C, &a);
    if (C->t->k == T_ID && !kw(C->t)) { tag = C->t->id; ty = tag->tag; next(C); }
    if (ty && ty->kind != STRUCT) cc_error(C, at, "'%s' is an enumeration", tag->s);
    if (C->t->k == '{' && (!ty || ty->rec->complete)) ty = NULL;
    if (!ty) {
        if (!tag && C->t->k != '{') cc_error(C, C->t, "expected a name or '{'");
        ty = ty_new(C, STRUCT, NULL);
        ty->rec = NEW(C, Rec);
        ty->rec->tag = tag;
        ty->rec->align = 1;
        ty->rec->isunion = isunion;
        if (tag) sc_bind(C, 1, tag, ty);
    }
    r = ty->rec;
    if (accept(C, '{')) {
        Field **end = &r->fields, *f;
        int64_t off = 0, used = 0;
        int pack = C->pack;
        while (C->t->k != '}') {
            int st = 0, fl = 0;
            Type *base;
            if (kw(C->t) == K_static_assert) { ph_assert(C); continue; }
            if (C->host && accept(C, ';')) continue;
            base = pd_specs(C, &st, &fl);
            if (C->host && C->t->k == ';' && !(base->kind == STRUCT && (!base->rec->tag || base->rec->complete))) { next(C); continue; } /* only declares a type */
            if (C->t->k == ';' && base->kind == STRUCT) { /* unnamed member */
                f = NEW(C, Field);
                f->ty = base;
                f->tok = C->t;
                *end = f; end = &f->next;
            }
            while (C->t->k != ';') {
                Tok *name = NULL;
                Attr fa = {0};
                Type *t = pd_declarator(C, base, &name, NULL);
                Tok *here = name ? name : C->t;
                int bits = 0, isbit = 0;
                if (C->host && accept(C, ':')) {
                    int64_t w = px_const(C);
                    if (!ty_isint(t) || w < 0 || w > (t->kind == BOOL ? 1 : ty_bits(t)) || (!w && name)) cc_error(C, here, "invalid bit-field");
                    isbit = 1; bits = (int)w;
                }
                if (!name && !isbit) cc_error(C, C->t, "expected a member name");
                if (C->t->k == ':') cc_error(C, C->t, "bit-fields are not supported");
                if (t->kind == FUNC) cc_error(C, here, "a member cannot be a function");
                if (t->kind == ARRAY && t->vsize) cc_error(C, here, "a member of a structure cannot have a variable size");
                pd_attr(C, &fa);
                t = pd_applied(C, here, t, &fa);
                if (t->as) cc_error(C, name, "a member cannot have an address space");
                f = NEW(C, Field);
                f->packed = fa.packed;
                f->name = name ? name->id : NULL;
                f->ty = t;
                f->tok = here;
                f->bits = bits;
                f->isbit = isbit;
                *end = f; end = &f->next;
                if (!accept(C, ',')) break;
            }
            expect(C, ';');
        }
        next(C);
        pd_attr(C, &a);
        r->packed = a.packed;
        for (f = r->fields; f; f = f->next) {
            int al = (a.packed || f->packed) && !f->ty->align ? 1 : ty_align(C, f->tok, f->ty);
            int64_t sz;
            if (pack && al > pack) { al = pack; r->packed = 1; }
            if (f->ty->kind == ARRAY && f->ty->len < 0 && C->host && (!f->next || isunion)) { f->off = isunion ? 0 : ALIGN(off, al); if (al > r->align) r->align = al; if (f->off > r->size) r->size = f->off; continue; } /* int a[]; at the end */
            sz = ty_size(C, f->tok, f->ty);
            if (f->isbit) { /* in the unit of its type at whose bits it fits */
                int64_t bit = isunion ? 0 : used, w = sz * 8;
                if (!f->bits || (!a.packed && !f->packed && !pack && bit % w + f->bits > w)) bit = ALIGN(bit, w);
                if (f->ty->align) bit = ALIGN(bit, f->ty->align * 8);
                f->off = bit / w * sz;
                f->pos = (int)(bit % w);
                if (f->pos + f->bits > w) { f->off = bit / 8; f->pos = (int)(bit % 8); f->isbit = 2; } /* read and written byte by byte */
                bit += f->bits;
                if (f->name && al > r->align) r->align = al;
                if (!isunion) { used = bit; off = (bit + 7) / 8; if (off > r->size) r->size = off; }
                else if ((bit + 7) / 8 > r->size) r->size = (bit + 7) / 8;
                continue;
            }
            f->off = isunion ? 0 : ALIGN(off, al);
            if (al > r->align) r->align = al;
            if (isunion) { if (sz > r->size) r->size = sz; }
            else { off = r->size = f->off + sz; used = off * 8; }
        }
        for (end = &r->fields; (f = *end) != NULL;) if (f->isbit && !f->name) *end = f->next; else end = &f->next; /* only room */
        if (a.align > r->align) r->align = a.align;
        r->size = ALIGN(r->size, r->align);
        r->complete = 1;
    }
    return ty;
}

static Type *pd_enum(CC *C) {
    Tok *at = C->t;
    Ident *tag = NULL;
    Attr a = {0};
    pd_attr(C, &a);
    if (C->t->k == T_ID) { tag = C->t->id; next(C); }
    if (accept(C, '{')) {
        int64_t v = 0, lo = 0, hi = 0;
        while (C->t->k != '}') {
            Sym *s;
            if (C->t->k != T_ID) cc_error(C, C->t, "expected a name");
            s = sym_new(C, SY_ENUM, C->t, C->base[INT]);
            next(C);
            if (accept(C, '=')) v = px_const(C);
            if (v < lo) lo = v;
            if (v > hi) hi = v;
            if (C->host && v != (int32_t)v) s->ty = C->base[v == (uint32_t)v ? UINT : LONG];
            s->val = v++;
            sc_bind(C, 0, s->name, s);
            if (!accept(C, ',')) break;
        }
        expect(C, '}');
        pd_attr(C, &a);
        if (C->host) { /* unsigned if no value is negative */
            int k = lo < 0 ? lo < INT32_MIN || hi > INT32_MAX ? LONG : INT : hi > UINT32_MAX ? ULONG : UINT;
            if (a.packed) k = lo < 0 ? lo >= -128 && hi < 128 ? CHAR : lo >= -32768 && hi < 32768 ? SHORT : k : hi < 256 ? UCHAR : hi < 65536 ? USHORT : k;
            if (tag) sc_bind(C, 1, tag, C->base[k]);
            return C->base[k];
        }
        if (tag) sc_bind(C, 1, tag, C->base[INT]);
    } else if (C->host && tag && !tag->tag) { sc_bind(C, 1, tag, C->base[UINT]); return C->base[UINT]; } /* defined later */
    else if (!tag || !tag->tag) cc_error(C, at, "unknown enumeration");
    else return tag->tag;
    return C->base[INT];
}

static Type *pd_applied(CC *C, Tok *t, Type *ty, Attr *a) { /* with what the attributes say about it */
    if (a->mode) { ty = C->base[ty_isint(a->mode) && !ty_isuns(ty->kind) ? a->mode->kind - 1 : a->mode->kind]; a->mode = NULL; }
    if (a->vecsize) {
        Type *e = ty, *v;
        while (e->kind == PTR || e->kind == ARRAY || e->kind == FUNC) e = e->base; /* it is about the elements */
        if (!ty_isarith(e) || e->kind >= LDBL || a->vecsize % ty_size(C, t, e) || a->vecsize > 64) cc_error(C, t, "'%s' cannot be the element of such a vector", ty_str(C, e));
        v = ty_qual(C, ty_vec(C, e->kind, a->vecsize / (int)ty_size(C, t, e)), e->q, e->as);
        a->vecsize = 0;
        if (e == ty) ty = v; else { Type *n = NEW(C, Type), *p = n; *n = *ty; while (p->base != e) { Type *b = NEW(C, Type); *b = *p->base; p->base = b; p = b; } p->base = v; ty = n; }
    }
    if (a->align) { Type *n = NEW(C, Type); *n = *ty; n->align = a->align; ty = n; }
    return ty;
}

static Type *pd_specs(CC *C, int *storage, int *flags) {
    int q = 0, as = -1, sign = 0, k, base = 0, nlong = 0, any = 0, cplx = 0;
    Type *ty = NULL;
    Tok *at = C->t;
    Attr a = {0}, *attr = C->sattr ? C->sattr : &a;
    C->sattr = NULL;
    (void)flags;
    for (;;) {
        Tok *t = C->t;
        k = kw(t);
        if (pd_qual(C, &q, &as)) { any = 1; continue; }
        if (k == K_attribute) { pd_attr(C, attr); continue; }
        if (k == K_thread_local) { *storage |= ST_TLS; next(C); continue; }
        if (k == K_alignas) {
            int64_t al;
            next(C);
            expect(C, '(');
            if (isspec(C, C->t)) { Type *of = pd_typename(C); al = ty_align(C, t, of); } else al = px_const(C);
            expect(C, ')');
            if (al < 0 || al & (al - 1)) cc_error(C, t, "an alignment is a power of 2");
            if (al > attr->align) attr->align = (int)al;
            continue;
        }
        if (k == K_typedef || k == K_extern || k == K_static || k == K_kernel || k == K_inline || k == K_auto || k == K_register) {
            *storage |= k == K_typedef ? ST_TYPEDEF : k == K_extern ? ST_EXTERN : k == K_static ? ST_STATIC : k == K_kernel ? ST_KERNEL : k == K_inline ? ST_INLINE : 0;
            next(C);
            any = 1;
            continue;
        }
        if (k == K_int128 || k == K_auto_type || k == K_atomic) {
            if (ty || base || (sign && k != K_int128) || nlong) cc_error(C, t, "invalid type");
            next(C);
            if (k == K_atomic) { expect(C, '('); ty = pd_typename(C); expect(C, ')'); q |= Q_ATOMIC; } else base = k;
            continue;
        }
        if (k == K_complex) { cplx = 1; next(C); continue; }
        if (k == K_signed || k == K_unsigned) { if (ty || sign) cc_error(C, t, "invalid type"); sign = k; next(C); continue; }
        if (k == K_long) { if (ty || (base && base != K_int && !(base == K_double && C->host)) || ++nlong > 2) cc_error(C, t, "invalid type"); next(C); continue; }
        if (k == K_short || k == K_int || k == K_char || k == K_void || k == K_bool || k == K_float || k == K_double || k == K_half) {
            if (ty || (base && !((base == K_int && k == K_short) || (base == K_short && k == K_int)))) cc_error(C, t, "invalid type");
            if (!(base == K_short && k == K_int)) base = k;
            next(C);
            continue;
        }
        if (ty || sign || base || nlong) break;
        if (k == K_typeof) {
            next(C);
            expect(C, '(');
            if (isspec(C, C->t)) ty = pd_typename(C); else ty = px_expr(C)->ty;
            expect(C, ')');
            continue;
        }
        if (k == K_vector) { ty = ty_vec(C, t->id->vkind, t->id->vlen); next(C); continue; }
        if (k == K_struct || k == K_union) { next(C); ty = pd_struct(C, k == K_union); continue; }
        if (k == K_enum) { next(C); ty = pd_enum(C); continue; }
        if (t->k == T_ID && !k && t->id->sym && t->id->sym->kind == SY_TYPEDEF) { ty = t->id->sym->ty; next(C); continue; }
        break;
    }
    if (ty && cplx) cc_error(C, at, "invalid type");
    if (!ty) {
        if (!sign && !base && !nlong && C->host && !cplx && ((C->t->k == T_ID && !kw(C->t) && (any || !C->fn) && strchr("(,;=[)", peek(C)->k)) || (any && C->t->k == '*'))) {
            cc_warn(C, C->t, "the type is missing; it is taken to be 'int'");
            base = K_int;
        }
        if (!sign && !base && !nlong && !cplx) {
            if (C->t->k == T_ID && !kw(C->t) && !C->t->id->sym) {
                const char *s = C->t->id->s;
                cc_error(C, C->t, "unknown type '%s'", s);
            }
            cc_error(C, any ? C->t : at, "expected a type");
        }
        k = base == K_char ? CHAR : base == K_short ? SHORT : nlong ? LONG : INT;
        if (base == K_void) k = VOID;
        else if (base == K_bool) k = BOOL;
        else if (base == K_float) k = FLOAT;
        else if (base == K_double) k = nlong ? LDBL : DOUBLE;
        else if (base == K_half) k = HALF;
        else if (base == K_int128) k = sign == K_unsigned ? UINT128 : INT128;
        else if (base == K_auto_type) k = VOID; /* see ph_declare */
        else if (sign == K_unsigned) k++;
        if (cplx && !base && !nlong && !sign) k = DOUBLE;
        if ((sign && (k == VOID || k == BOOL || (k >= HALF && base != K_int128))) || (nlong > 1 && k == LDBL) || (nlong && k == FLOAT)) cc_error(C, at, "invalid type");
        ty = C->base[k];
        if (cplx) ty = ty_new(C, CPLX, ty);
        if (base == K_auto_type) *flags |= 1;
    }
    if (attr->mode) { k = attr->mode->kind; if (ty_isint(attr->mode) && !ty_isuns(ty->kind)) k -= 1; ty = ty->kind == CPLX ? ty_new(C, CPLX, C->base[k]) : C->base[k]; attr->mode = NULL; }
    if (!C->host && C->o->no_double && !C->inprelude && ty_elem(ty)->kind == DOUBLE) cc_error(C, at, "this device has no double");
    if (as >= 0 && ty->as && ty->as != as) cc_error(C, at, "two different address spaces");
    ty = ty_qual(C, ty, q, as >= 0 ? as : ty->as);
    if (as == RH_PRIVATE && *storage == 0) *storage = 0;
    if (attr->vecsize) { ty = pd_applied(C, at, ty, attr); attr->vecsize = 0; }
    if (a.align) { Type *n = NEW(C, Type); *n = *ty; n->align = a.align; ty = n; }
    free(a.text.p);
    return ty;
}

static Type *pd_typename(CC *C) {
    int st = 0, fl = 0;
    Tok *name = NULL, *at = C->t;
    Type *t;
    if (C->cx) return pd_cxtypename(C);
    t = pd_declarator(C, pd_specs(C, &st, &fl), &name, NULL);
    if (name || st) cc_error(C, at, "expected a type");
    return t;
}

static Type *pd_suffix(CC *C, Type *ty, Sym **params) {
    if (accept(C, '[')) {
        int64_t n = -1;
        Tok *at = C->t;
        Type *a;
        Node *var = NULL;
        while (kw(C->t) == K_static || kw(C->t) == K_const || kw(C->t) == K_restrict || kw(C->t) == K_volatile) next(C);
        if (C->host && C->t->k == '*' && peek(C)->k == ']') next(C);
        if (C->t->k != ']') {
            Node *e = nd_rval(C, px_assign(C));
            if (e->op != N_ICONST && C->host && (C->fn || C->inproto) && ty_isint(e->ty)) { var = nd_cast(C, at, e, C->t_size); if (C->vlapre) var = ph_hidden(C, var); }
            else if (e->op != N_ICONST) cc_error(C, at, "the size of an array must be constant");
            n = e->i;
            if (n < 0) cc_error(C, at, "the size of this array is negative");
        }
        expect(C, ']');
        ty = pd_suffix(C, ty, NULL);
        if (ty->kind == FUNC || (ty->kind == VOID && ty->len != -7)) cc_error(C, at, "invalid array");
        a = ty_new(C, ARRAY, ty);
        a->len = n;
        if (var || (n >= 0 && ty->kind == ARRAY && ty->vsize)) {
            a->vsize = nd_bin(C, at, O_MUL, var ? var : nd_int(C, at, C->t_size, n), nd_sizeof(C, at, ty));
            if (C->vlapre && a->vsize->op != N_ICONST) a->vsize = ph_hidden(C, a->vsize);
            a->len = -1;
        }
        a->q = ty->q;
        a->as = ty->as;
        return a;
    }
    if (accept(C, '(')) {
        Type *f = ty_new(C, FUNC, ty);
        Field **end = &f->params;
        Sym **send = params;
        Node **pre = C->vlapre;
        int mark = C->nbind, scope = C->scope;
        if (params) *params = NULL;
        C->vlapre = NULL;
        C->inproto++;
        if (C->host) C->scope = mark;
        if (C->host && C->t->k == T_ID && !kw(C->t) && !(C->t->id->sym && C->t->id->sym->kind == SY_TYPEDEF) && (peek(C)->k == ',' || peek(C)->k == ')')) { /* f(a, b) int a, b; {..} */
            f->variadic = 2;
            for (;;) {
                Sym *s;
                if (C->t->k != T_ID) cc_error(C, C->t, "expected a parameter name");
                s = sym_new(C, SY_VAR, C->t, C->base[INT]);
                s->isparam = s->knr = 1;
                if (send) { *send = s; send = &s->next; }
                next(C);
                if (!accept(C, ',')) break;
            }
        }
        if (C->host && C->t->k == ')') f->variadic = 2;
        if (kw(C->t) == K_void && peek(C)->k == ')') next(C);
        while (C->t->k != ')') {
            int st = 0, fl = 0;
            Tok *name = NULL, *at = C->t;
            Field *p;
            Type *t;
            Node *size;
            Attr a = {0};
            if (accept(C, T_ELLIPSIS)) { f->variadic = 1; break; }
            C->access = 0;
            t = pd_declarator(C, pd_specs(C, &st, &fl), &name, NULL);
            pd_attr(C, &a);
            free(a.text.p);
            if (C->host) t = pd_applied(C, at, t, &a);
            size = t->kind == ARRAY && t->vsize && t->vsize->op != N_ICONST ? t->vsize : NULL;
            if (t->kind == ARRAY) t = ty_ptr(C, t->base);
            if (t->kind == FUNC) { if (!C->host) cc_error(C, at, "function pointers are not allowed"); t = ty_ptr(C, t); }
            if (t->kind == VOID) cc_error(C, at, "a parameter cannot be void");
            p = NEW(C, Field);
            p->ty = t;
            *end = p; end = &p->next;
            if (send || C->host) {
                Sym *s = sym_new(C, SY_VAR, name, t);
                s->isparam = 1;
                s->access = C->access;
                if (send) { *send = s; send = &s->next; s->body = size; }
                if (C->host && name) sc_bind(C, 0, name->id, s); /* int a[n] may follow int n */
            }
            if (!accept(C, ',')) break;
        }
        expect(C, ')');
        if (C->host) sc_leave(C, mark);
        C->scope = scope;
        C->inproto--;
        C->vlapre = pre;
        return f;
    }
    return ty;
}

static Type *pd_declarator(CC *C, Type *ty, Tok **name, Sym **params) {
    while (C->t->k == '*') {
        int q = 0, as = -1;
        next(C);
        ty = ty_ptr(C, ty);
        while (pd_qual(C, &q, &as) || (C->host && kw(C->t) == K_attribute)) if (kw(C->t) == K_attribute) { Attr a = {0}; pd_attr(C, &a); free(a.text.p); }
        ty = ty_qual(C, ty, q, as > 0 ? as : 0);
    }
    if (C->t->k == '(' && (!isspec(C, peek(C)) || kw(peek(C)) == K_attribute) && peek(C)->k != ')') {
        Type *hole = NEW(C, Type), *t;
        hole->len = -7;
        next(C);
        if (C->host && kw(C->t) == K_attribute) { Attr a = {0}; pd_attr(C, &a); free(a.text.p); }
        t = pd_declarator(C, hole, name, params);
        expect(C, ')');
        ty = pd_suffix(C, ty, t == hole ? params : NULL);
        *hole = *ty;
        return t == hole ? ty : t;
    }
    if (C->t->k == T_ID && !kw(C->t)) { *name = C->t; next(C); }
    return pd_suffix(C, ty, params);
}

/* ---- initializers ---- */

typedef struct { Init *head, **end; Node *pend; int64_t max; Field *bit; } InitList; /* bit: the next value is for this bit-field */

static void in_add(CC *C, InitList *l, int64_t off, Type *ty, Node *n) {
    Init *i = NEW(C, Init);
    i->off = off;
    if (l->bit) { i->bits = l->bit->bits; i->pos = l->bit->pos; i->split = l->bit->isbit == 2; l->bit = NULL; }
    i->ty = ty_plain(C, ty);
    i->n = nd_conv(C, n->tok, n, ty, "initializer");
    *l->end = i;
    l->end = &i->next;
}

static int in_string(CC *C, InitList *l, Type *ty, int64_t off) { /* a string for a char array */
    Node *s;
    int64_t i, n;
    int w = 0;
    if (ty->kind != ARRAY || ty->base->kind > UINT) return 0;
    if (C->host && C->t->k == '(') { /* ("text") */
        Tok *t = peek(C);
        if (t->k != T_STR) return 0;
        next(C);
        if (!in_string(C, l, ty, off)) cc_error(C, C->t, "invalid initial value");
        expect(C, ')');
        return 1;
    }
    if (C->t->k != T_STR || (chr_width(C->t) == CHAR ? ty->base->kind != CHAR && ty->base->kind != UCHAR : (w = ty_bits(ty->base) / 8) != ty_bits(C->base[chr_width(C->t)]) / 8)) return 0;
    s = px_string(C);
    n = s->ty->len;
    if (ty->len >= 0 && n > ty->len) n = ty->len;
    for (i = 0; i < n; i++) {
        int32_t v = C->glob[s->i].data[i];
        if (w) { v = 0; memcpy(&v, C->glob[s->i].data + i * w, (size_t)w); }
        in_add(C, l, off + i * (w ? w : 1), ty->base, nd_int(C, s->tok, C->base[INT], v));
    }
    l->max = n;
    return 1;
}

static void in_item(CC *C, InitList *l, Type *ty, int64_t off);
static Field *fld_find(Rec *r, Ident *id, int64_t *off);

static void in_designated(CC *C, InitList *l, Type *ty, int64_t off, int64_t *idx, Field **fld) {
    int first = 1;
    int64_t more = 0, step = 0, j;
    Init *from;
    if (C->t->k == T_ID) { Tok *t = NEW(C, Tok); peek(C); *t = *C->t; t->k = '.'; t->next = C->t; C->t->next->k = '='; C->t = t; C->t->hide = (Hide *)C; C->t->next->hide = (Hide *)C; } /* name: value */
    while (C->t->k == '.' || C->t->k == '[') {
        Tok *t = C->t;
        next(C);
        if (t->k == '[') {
            int64_t i = px_const(C), lo = i;
            if (C->host && accept(C, T_ELLIPSIS)) { more = px_const(C) - lo; if (more < 0) cc_error(C, t, "invalid range"); if (first) lo += more; }
            expect(C, ']');
            if (ty->kind != ARRAY || i < 0 || (ty->len >= 0 && i + more >= ty->len)) cc_error(C, t, "invalid index");
            if (first) *idx = lo;
            ty = ty->base;
            off += i * ty_size(C, t, ty);
            if (more && !step) step = ty_size(C, t, ty);
        } else {
            Field *f;
            do { /* perhaps in an unnamed member */
                int64_t o = 0;
                f = ty->kind == STRUCT ? ty->rec->fields : NULL;
                while (f && f->name != C->t->id && (f->name || !fld_find(f->ty->rec, C->t->id, &o))) f = f->next;
                if (!f) cc_error(C, C->t, "no such member");
                if (first) *fld = f;
                first = 0;
                ty = f->ty;
                off += f->off;
            } while (!f->name);
            next(C);
            l->bit = f->isbit ? f : NULL;
        }
        first = 0;
    }
    accept(C, '=');
    { Init **at = l->end; in_item(C, l, ty, off); from = *at; }
    for (j = 1; j <= more; j++) { /* the same for the others of the range */
        Init *i = from, **stop = l->end;
        for (; i; i = i->next) { Init *k = NEW(C, Init); *k = *i; k->off += step; k->next = NULL; *l->end = k; l->end = &k->next; if (&i->next == stop) { from = *stop; break; } }
    }
}

static void in_braces(CC *C, InitList *l, Type *ty, int64_t off) {
    Tok *at = C->t;
    int64_t i = 0, max = 0;
    Field *f;
    next(C);
    if (ty->kind == ARRAY && C->t->k == T_STR && in_string(C, l, ty, off)) { accept(C, ','); expect(C, '}'); return; }
    if (ty->kind == ARRAY) {
        int64_t sz = ty_size(C, at, ty->base);
        for (; C->t->k != '}'; i++) {
            if (C->t->k == '[') in_designated(C, l, ty, off, &i, &f);
            else {
                if (ty->len >= 0 && i >= ty->len) cc_error(C, C->t, "too many initial values");
                in_item(C, l, ty->base, off + i * sz);
            }
            if (i + 1 > max) max = i + 1;
            if (!accept(C, ',')) break;
        }
        l->max = max;
    } else if (ty->kind == STRUCT) {
        ty_size(C, at, ty);
        for (f = ty->rec->fields; C->t->k != '}'; f = f ? f->next : NULL) {
            if (C->t->k == '.' || (C->host && C->t->k == T_ID && peek(C)->k == ':')) in_designated(C, l, ty, off, &i, &f);
            else {
                if (!f && C->host) { InitList none; memset(&none, 0, sizeof none); none.end = &none.head; cc_warn(C, C->t, "too many initial values"); in_item(C, &none, C->base[INT], 0); if (!accept(C, ',')) break; continue; }
                if (!f) cc_error(C, C->t, "too many initial values");
                l->bit = f->isbit ? f : NULL;
                in_item(C, l, f->ty, off + f->off);
            }
            if (!accept(C, ',')) break;
            if (ty->rec->isunion && C->t->k != '.' && C->t->k != '}' && !(C->host && C->t->k == T_ID)) cc_error(C, C->t, "too many initial values");
            if (ty->rec->isunion) f = NULL;
        }
    } else if (ty->kind == VEC) {
        Node *v = nd_new(C, N_VECLIT, at, ty_plain(C, ty), NULL, NULL), **end = &v->a;
        for (; C->t->k != '}'; i++) {
            if (i >= ty->len) cc_error(C, C->t, "too many initial values");
            *end = nd_conv(C, C->t, px_assign(C), ty->base, "initializer");
            end = &(*end)->next;
            if (!accept(C, ',')) break;
        }
        for (; i < ty->len; i++) { *end = nd_cast(C, at, nd_int(C, at, C->base[INT], 0), ty->base); end = &(*end)->next; }
        in_add(C, l, off, ty, v);
    } else {
        if (C->t->k == '}') in_add(C, l, off, ty, nd_int(C, at, C->base[INT], 0));
        else in_item(C, l, ty, off);
        accept(C, ',');
    }
    expect(C, '}');
}

/* One initializer. l->pend is an expression that was read already, when braces
   were left out and the first member takes it. */
static void in_item(CC *C, InitList *l, Type *ty, int64_t off) {
    Node *n;
    if (!l->pend) {
        if (C->t->k == '{') { if (l->bit && ty->kind != STRUCT && ty->kind != ARRAY) { Field *b = l->bit; next(C); in_item(C, l, ty, off); (void)b; accept(C, ','); expect(C, '}'); return; } l->bit = NULL; in_braces(C, l, ty, off); return; }
        if (in_string(C, l, ty, off)) return;
        if (!(C->host && C->t->k == T_STR && (ty->kind == ARRAY || ty->kind == STRUCT))) l->pend = px_assign(C);
    }
    if (ty->kind == ARRAY || (ty->kind == STRUCT && !(l->pend && l->pend->ty->kind == STRUCT && l->pend->ty->rec == ty->rec))) {
        int64_t i = 0, sz = ty->kind == ARRAY ? ty_size(C, C->t, ty->base) : 0;
        Field *f = ty->kind == STRUCT ? ty->rec->fields : NULL;
        for (; ty->kind == ARRAY ? ty->len < 0 || i < ty->len : f != NULL; i++) {
            if (i) {
                int k;
                if (C->t->k != ',') break;
                k = peek(C)->k;
                if (k == '}' || k == '.' || k == '[') break;
                next(C);
            }
            if (f) { l->bit = f->isbit ? f : NULL; in_item(C, l, f->ty, off + f->off); f = ty->rec->isunion ? NULL : f->next; }
            else in_item(C, l, ty->base, off + i * sz);
        }
        return;
    }
    n = l->pend;
    l->pend = NULL;
    in_add(C, l, off, ty, n);
}

static Init *in_parse(CC *C, Type **pty) { /* completes arrays of unknown size */
    InitList l;
    Type *ty = *pty;
    Tok *at = C->t;
    memset(&l, 0, sizeof l);
    l.end = &l.head;
    if (ty->kind == ARRAY && C->host && C->t->k == '(') { /* int a[] = (int[]){1, 2}; */
        Node *n;
        if (in_string(C, &l, ty, 0)) goto sized;
        n = px_assign(C);
        if (n->ty->kind != ARRAY || !n->sym || !n->sym->init) cc_error(C, at, "an array is initialized with '{'");
        l.head = n->sym->init;
        l.max = n->ty->len;
        goto sized;
    }
    if (ty->kind == ARRAY && C->t->k != '{' && C->t->k != T_STR) cc_error(C, at, "an array is initialized with '{'");
    in_item(C, &l, ty, 0);
sized:
    if (ty->kind == ARRAY && ty->len < 0) {
        Type *n = NEW(C, Type);
        *n = *ty;
        n->len = l.max;
        *pty = n;
    }
    return l.head;
}

/* ---- values known to the compiler, for global data ---- */

typedef struct { int kind, global, minus; int64_t i, hi; long double f; } Val; /* kind of type; global: index + 1 of what i is relative to */

static int ev_lanes(CC *C, Node *n, Val *v);
static void gl_init(CC *C, Sym *s);
static int ph_label(CC *C, Node *n);
static int ev_addr(CC *C, Node *n, Val *v) { /* the address of an lvalue */
    switch (n->op) {
    case N_STR: v->global = (int)n->i + 1; v->i = 0; return 1;
    case N_FUNC: v->global = ph_global(C, n->sym); v->i = 0; return 1;
    case N_LABADDR: v->global = ph_label(C, n); v->i = 0; return 1;
    case N_COMPLIT: /* in a function, for a static variable */
        if (!n->sym->global) { int fn = n->sym->isstatic; n->sym->isstatic = n->sym->isglobal = 1; (void)fn; gl_init(C, n->sym); }
        v->global = n->sym->global; v->i = 0; return 1;
    case N_SWZ: if (n->a->ty->kind != CPLX || !ev_addr(C, n->a, v)) return 0; v->i += n->swz[0] * ty_size(C, n->tok, n->ty); return 1;
    case N_VAR: if (C->host && n->sym->isglobal && !n->sym->istls) ph_global(C, n->sym);
        if (!n->sym->global) return 0;
        v->global = n->sym->global; v->i = 0; return 1;
    case N_MEMBER: if (!ev_addr(C, n->a, v)) return 0; v->i += n->i; return 1;
    case N_DEREF: {
        if (C->host) { Val p; p.global = 0; if (!ev_lanes(C, n->a, &p)) return 0; v->global = p.global; /* 0: an offset from a null pointer */ v->i = p.i; return 1; }
        if (n->a->op == N_PADD || n->a->op == N_DECAY || n->a->op == N_ADDR || n->a->op == N_CAST) {
            Node *p = n->a;
            int64_t add = 0;
            while (p->op == N_PADD || p->op == N_CAST) {
                if (p->op == N_PADD) { if (p->b->op != N_ICONST) return 0; add += p->b->i * p->i; }
                p = p->a;
            }
            if ((p->op != N_DECAY && p->op != N_ADDR) || !ev_addr(C, p->a, v)) return 0;
            v->i += add;
            return 1;
        }
    }
    }
    return 0;
}

static int ev_lanes(CC *C, Node *n, Val *v) { /* one value for each lane */
    int i, lanes = ty_lanes(n->ty), k = ty_elem(n->ty)->kind;
    Node *p;
    memset(v, 0, sizeof *v);
    v->kind = k;
    switch (n->op) {
    case N_ICONST: v->i = n->i; v->hi = n->hi; return 1;
    case N_FCONST: v->f = n->f; return 1;
    case N_CPLX: if (!ev_lanes(C, n->a, v) || !ev_lanes(C, n->b, v + 1)) return 0; return 1;
    case N_BIN: { /* (long)&x + 8 */
        Val b;
        if (n->ty->kind == VEC || (n->sub != O_ADD && n->sub != O_SUB) || !ev_lanes(C, n->a, v) || !ev_lanes(C, n->b, &b) || (b.global && (v->global || n->sub == O_SUB)) || (!b.global && !v->global)) return 0;
        if (b.global) v->global = b.global;
        v->i = n->sub == O_ADD ? v->i + b.i : v->i - b.i;
        v->kind = k;
        return 1;
    }
    case N_LABADDR: return ev_addr(C, n, v);
    case N_PDIFF: { /* the distance of two labels, or inside of one variable */
        Val b;
        if (!ev_lanes(C, n->a, v) || !ev_lanes(C, n->b, &b) || !v->global || !b.global) return 0;
        if (v->global == b.global) v->global = 0;
        else if (C->glob[v->global - 1].label && C->glob[b.global - 1].label) v->minus = b.global;
        else return 0;
        v->i -= b.i;
        if (n->i > 1 && !v->minus) v->i /= n->i;
        v->kind = k;
        return 1;
    }
    case N_SPLAT: if (!ev_lanes(C, n->a, v)) return 0; for (i = 1; i < lanes; i++) v[i] = v[0]; return 1;
    case N_VECLIT: for (i = 0, p = n->a; p; p = p->next) { if (!ev_lanes(C, p, v + i)) return 0; i += ty_lanes(p->ty); } return 1;
    case N_UN:
        if (!ev_lanes(C, n->a, v)) return 0;
        for (i = 0; i < lanes; i++) { v[i].f = -v[i].f; v[i].i = wrap(k, n->sub == O_NEG ? -v[i].i : ~v[i].i); }
        return 1;
    case N_FUNC: return ev_addr(C, n, v);
    case N_DECAY: case N_ADDR: return ev_addr(C, n->a, v);
    case N_PADD: if (n->b->op != N_ICONST || !ev_lanes(C, n->a, v)) return 0; v->i += n->b->i * n->i; v->kind = k; return 1;
    case N_CAST: if (n->ty->kind != PTR && n->a->ty->kind != PTR && !(ty_isint(n->ty) && ty_isint(n->a->ty) && ty_bits(n->a->ty) == 64)) return 0; if (!ev_lanes(C, n->a, v) || (v->global && !v->minus && ty_bits(n->ty) < 64)) return 0; if (!v->global && ty_isint(n->ty)) v->i = wrap(k, v->i); v->kind = k; return 1;
    case N_VAR: if (!C->host || n->sym->name->len) return 0; /* or (type){..}, outside of functions */ /* fall through */
    case N_COMPLIT: if (C->host && n->ty->kind != STRUCT && n->ty->kind != ARRAY && n->sym->init && !n->sym->init->next && !n->sym->init->off) return ev_lanes(C, n->sym->init->n, v); return 0;
    case N_BITS: { /* the same bytes as another type */
        Val w[64];
        char s[512];
        int size = ty_bits(ty_elem(n->a->ty)) / 8, to = ty_bits(ty_elem(n->ty)) / 8;
        if (!C->host || n->ty->kind >= LDBL || n->a->ty->kind >= LDBL || !ev_lanes(C, n->a, w)) return 0;
        for (i = 0; i < ty_lanes(n->a->ty); i++) {
            float f = (float)w[i].f;
            double d = (double)w[i].f;
            if (w[i].global) return 0;
            memcpy(s + i * size, w[i].kind == FLOAT ? (void *)&f : w[i].kind == DOUBLE ? (void *)&d : (void *)&w[i].i, (size_t)size);
        }
        for (i = 0; i < lanes; i++) {
            float f = 0;
            double d = 0;
            memset(v + i, 0, sizeof *v);
            v[i].kind = k;
            if (k == FLOAT) { memcpy(&f, s + i * to, 4); v[i].f = f; } else if (k == DOUBLE) { memcpy(&d, s + i * to, 8); v[i].f = d; }
            else { memcpy(&v[i].i, s + i * to, (size_t)to); v[i].i = wrap(k, v[i].i); }
        }
        return 1;
    }
 }
    return 0;
}

static void gl_store(CC *C, int g, int64_t off, Val *v) {
    char *p = C->glob[g - 1].data + off;
    if (v->global) {
        Global *G = &C->glob[g - 1];
        int j;
        for (j = 0; j < G->nrel; j++) if (G->rel[j].off == off) G->rel[j] = G->rel[--G->nrel]; /* given twice: the last one counts */
        GROW(G->rel, G->nrel, G->crel);
        memset(&G->rel[G->nrel], 0, sizeof *G->rel);
        G->rel[G->nrel].minus = v->minus; G->rel[G->nrel].size = ty_bits(C->base[v->kind == PTR ? ULONG : v->kind]) / 8;
        G->rel[G->nrel].off = off;
        G->rel[G->nrel].global = v->global - 1;
        G->rel[G->nrel++].add = v->i;
    } else if (v->kind == HALF) { uint16_t h = (uint16_t)half_bits((double)v->f); memcpy(p, &h, 2); }
    else if (v->kind == FLOAT) { float f = (float)v->f; memcpy(p, &f, 4); }
    else if (v->kind == DOUBLE) { double d = (double)v->f; memcpy(p, &d, 8); }
    else if (v->kind == LDBL) memcpy(p, &v->f, 10);
    else if (v->kind == INT128 || v->kind == UINT128) { memcpy(p, &v->i, 8); memcpy(p + 8, &v->hi, 8); }
    else memcpy(p, &v->i, (size_t)(v->kind == PTR ? 8 : ty_bits(C->base[v->kind]) / 8));
}

static void gl_put(CC *C, int g, int64_t at, Init *i) { /* initial values, for data that begins at at */
    Val v[64];
    int j;
    for (; i; i = i->next) {
        if (i->ty->kind == STRUCT && (i->n->op == N_COMPLIT || (i->n->op == N_VAR && (i->n->sym->isglobal || i->n->sym->global) && i->n->sym->hasinit))) { gl_put(C, g, at + i->off, i->n->sym->init); continue; }
        if (i->ty->kind == STRUCT) cc_error(C, i->n->tok, "the initial value is not constant");
        if (!ev_lanes(C, i->n, v)) cc_error(C, i->n->tok, "the initial value is not constant");
        if (i->bits) {
            char *p = C->glob[g - 1].data + at + i->off;
            uint64_t u = 0, m = ~(uint64_t)0 >> (64 - i->bits);
            size_t sz = i->split ? (size_t)(i->pos + i->bits + 7) / 8 : (size_t)ty_bits(i->ty) / 8;
            if (sz > 8) { p[8] = (char)((p[8] & ~((1 << (i->pos + i->bits - 64)) - 1)) | (int)(((uint64_t)v[0].i & m) >> (64 - i->pos))); sz = 8; }
            memcpy(&u, p, sz);
            u = (u & ~(m << i->pos)) | ((uint64_t)v[0].i & m) << i->pos;
            memcpy(p, &u, sz);
            continue;
        }
        if (i->ty->kind == CPLX) { gl_store(C, g, at + i->off, v); gl_store(C, g, at + i->off + ty_size(C, i->n->tok, i->ty->base), v + 1); continue; }
        for (j = 0; j < ty_lanes(i->ty); j++) gl_store(C, g, at + i->off + j * (ty_bits(ty_elem(i->ty)) / 8), &v[j]);
    }
}
static void gl_init(CC *C, Sym *s) { /* creates the data of a constant variable */
    if (C->host) {
        Init *i;
        ph_define(C, s);
        if (s->ty->kind == STRUCT) for (i = s->init; i; i = i->next) { /* values of an array of unknown size at the end */
            int64_t end = i->off + (i->ty->kind == STRUCT || i->ty->kind == CPLX ? ty_size(C, s->tok, i->ty) : ty_lanes(i->ty) * (ty_bits(ty_elem(i->ty)) / 8));
            Global *g = &C->glob[s->global - 1];
            if (end > g->size) { char *p = cc_alloc(C, (size_t)end + 1); memcpy(p, g->data, (size_t)g->size); g->data = p; g->size = end; }
        }
    } else {
        s->global = glob_new(C, ty_size(C, s->tok, s->ty), ty_align(C, s->tok, s->ty));
        if (s->ty->as == RH_GLOBAL) {
            Global *g = &C->glob[s->global - 1];
            g->isvar = 1;
            g->at = ALIGN(C->varsize, g->align > 16 ? g->align : 16);
            C->varsize = g->at + g->size;
        }
    }
    gl_put(C, s->global, 0, s->init);
}

/* ---- expressions ---- */

static Node *px_swizzle(CC *C, Node *a, Tok *t) {
    const char *s = t->id->s;
    int n = 0, i, len = ty_lanes(a->ty), l = t->id->len, half = len == 3 ? 2 : len / 2;
    uint8_t c[16];
    Node *r;
    if (!strcmp(s, "lo")) for (; n < half; n++) c[n] = (uint8_t)n;
    else if (!strcmp(s, "hi")) for (; n < half; n++) c[n] = (uint8_t)(n + half);
    else if (!strcmp(s, "even")) for (; n < half; n++) c[n] = (uint8_t)(n * 2);
    else if (!strcmp(s, "odd")) for (; n < half; n++) c[n] = (uint8_t)(n * 2 + 1);
    else if ((s[0] == 's' || s[0] == 'S') && l > 1 && l <= 17) {
        for (i = 1; i < l; i++) {
            int d = s[i] | 32;
            if (d >= '0' && d <= '9') d -= '0'; else if (d >= 'a' && d <= 'f') d -= 'a' - 10; else goto bad;
            c[n++] = (uint8_t)d;
        }
    } else {
        if (l > 16) goto bad;
        for (i = 0; i < l; i++) {
            static const char xyzw[] = "xyzw", rgba[] = "rgba";
            const char *p = strchr(xyzw, s[i]), *q = strchr(rgba, s[i]);
            if (!p && !q) goto bad;
            c[n++] = (uint8_t)(p ? p - xyzw : q - rgba);
        }
    }
    if (n != 1 && n != 2 && n != 3 && n != 4 && n != 8 && n != 16) goto bad;
    for (i = 0; i < n; i++) if (c[i] >= (len == 3 && (!strcmp(s, "hi") || !strcmp(s, "odd")) ? 4 : len)) goto bad;
    r = nd_new(C, N_SWZ, t, ty_qual(C, n == 1 ? a->ty->base : ty_vec(C, a->ty->base->kind, n), a->ty->q, a->ty->as), a, NULL);
    memcpy(r->swz, c, sizeof c);
    return r;
bad:
    cc_error(C, t, "'%s' has no component '%s'", ty_str(C, a->ty), s);
    return a;
}

static Field *fld_find(Rec *r, Ident *id, int64_t *off) { /* also in unnamed members */
    Field *f, *g;
    for (f = r->fields; f; f = f->next) {
        if (f->name == id) { *off += f->off; return f; }
        if (!f->name && f->ty->kind == STRUCT) { int64_t o = *off + f->off; if ((g = fld_find(f->ty->rec, id, &o)) != NULL) { *off = o; return g; } }
    }
    return NULL;
}

static Node *px_member(CC *C, Node *a, Tok *t) {
    Field *f;
    Node *n;
    int64_t off = 0;
    if (t->k != T_ID) cc_error(C, t, "expected a member name");
    if (a->ty->kind == VEC) return px_swizzle(C, a, t);
    if (a->ty->kind != STRUCT) cc_error(C, t, "'%s' has no members", ty_str(C, a->ty));
    ty_size(C, t, a->ty);
    if (!(f = fld_find(a->ty->rec, t->id, &off))) cc_error(C, t, "'%s' has no member '%s'", ty_str(C, a->ty), t->id->s);
    n = nd_new(C, N_MEMBER, t, ty_qual(C, f->ty, a->ty->q, a->ty->as), a, NULL);
    n->i = off;
    if (f->isbit) { n->bits = f->bits; n->pos = f->pos; n->post = f->isbit == 2; }
    return n;
}

static Node *px_veclit(CC *C, Tok *t, Type *ty) { /* after "(type)(": the values of a vector */
    Node *v = nd_new(C, N_VECLIT, t, ty_plain(C, ty), NULL, NULL), **end = &v->a, *n, *first = NULL;
    int lanes = 0, count = 0;
    do {
        n = nd_rval(C, px_assign(C));
        if (n->ty->kind == VEC) {
            if (n->ty->base->kind != ty->base->kind) cc_error(C, n->tok, "a '%s' does not belong in a '%s'", ty_str(C, n->ty), ty_str(C, ty));
        } else n = nd_conv(C, n->tok, n, ty->base, "vector element");
        if (n->next) { Node *k = NEW(C, Node); *k = *n; k->next = NULL; n = k; }
        if (!count++) first = n;
        lanes += ty_lanes(n->ty);
        *end = n;
        end = &n->next;
    } while (accept(C, ','));
    expect(C, ')');
    if (count == 1 && first->ty->kind != VEC) return nd_new(C, N_SPLAT, t, v->ty, first, NULL);
    if (count == 1 && ty_same(first->ty, ty, 0)) return first;
    if (lanes != ty->len) cc_error(C, t, "%d values for '%s'", lanes, ty_str(C, ty));
    return v;
}

static Node *px_call(CC *C, Tok *t, Sym *fn, Node *args, int nargs) {
    Node *n = nd_new(C, N_CALL, t, ty_plain(C, fn->ty->base), NULL, NULL), **p = &args, *a;
    Field *f = fn->ty->params;
    (void)nargs;
    n->sym = fn;
    for (; f && *p; f = f->next) {
        a = nd_conv(C, (*p)->tok, *p, f->ty, "argument");
        if (a == *p || a->next) { Node *k = NEW(C, Node); *k = *a; a = k; }
        a->next = (*p)->next;
        *p = a;
        p = &a->next;
    }
    if (f || *p) cc_error(C, t, "'%s' is called with too %s arguments", fn->name->s, f ? "few" : "many");
    n->a = args;
    return n;
}

static Node *px_primary(CC *C) {
    Tok *t = C->t;
    Node *n;
    switch (t->k) {
    case T_NUM: next(C); return num_parse(C, t);
    case T_CHR: next(C); return nd_int(C, t, C->base[INT], chr_parse(C, t));
    case T_STR: return px_string(C);
    case '(':
        next(C);
        if (C->host && C->t->k == '{') return ph_block(C);
        n = px_expr(C);
        expect(C, ')');
        return n;
    case T_ID: {
        Sym *s = t->id->sym ? t->id->sym : bi_lazy(C, t->id);
        if (t->id->kw == K_generic) return ph_generic(C);
        if (t->id->kw) break;
        next(C);
        if (s && s->kind == SY_ENUM) return nd_int(C, t, s->ty, s->val);
        if (s && s->kind == SY_VAR) { n = nd_new(C, N_VAR, t, s->ty, NULL, NULL); n->sym = s; return n; }
        if (C->host) return ph_name(C, t, s);
        if (C->t->k == '(' && (!s || s->kind == SY_FUNC)) {
            Node *args = NULL, **end = &args;
            int nargs = 0;
            if (!s && !bi_find(C, t->id)) cc_error(C, t, "'%s' is not declared", t->id->s);
            next(C);
            while (C->t->k != ')') {
                Node *a = px_assign(C), *k;
                k = NEW(C, Node); /* a copy, since it may be in another list */
                *k = *a;
                k->next = NULL;
                *end = k; end = &k->next;
                nargs++;
                if (!accept(C, ',')) break;
            }
            expect(C, ')');
            return s ? px_call(C, t, s, args, nargs) : bi_call(C, t, args, nargs);
        }
        if (!s) cc_error(C, t, "'%s' is not declared", t->id->s);
        cc_error(C, t, "'%s' cannot be used here", t->id->s);
    }
    }
    cc_error(C, t, "expected an expression before '%.*s'", t->k == T_EOF ? 3 : t->len, t->k == T_EOF ? "end" : t->s);
    return NULL;
}

static Node *px_postfix(CC *C, Node *n) {
    for (;;) {
        Tok *t = C->t;
        switch (t->k) {
        case '[': {
            Node *i;
            next(C);
            i = px_expr(C);
            expect(C, ']');
            if (n->ty->kind == VEC && C->host) { /* one of its lanes, in memory */
                Type *e = ty_qual(C, n->ty->base, n->ty->q, 0);
                Sym *s;
                if (!nd_islval(n)) { s = sym_new(C, SY_VAR, NULL, ty_plain(C, n->ty)); s->init = NEW(C, Init); s->init->ty = s->ty; s->init->n = nd_rval(C, n); s->hasinit = 1; n = nd_new(C, N_COMPLIT, t, s->ty, NULL, NULL); n->sym = s; }
                n = nd_deref(C, t, nd_padd(C, t, nd_cast(C, t, nd_addr(C, t, n), ty_ptr(C, e)), nd_rval(C, i), 0));
                break;
            }
            if (n->ty->kind == VEC) {
                i = nd_rval(C, i);
                if (i->op != N_ICONST || i->i < 0 || i->i >= n->ty->len) cc_error(C, t, "the index of a vector component must be a constant inside it");
                n = nd_new(C, N_SWZ, t, ty_qual(C, n->ty->base, n->ty->q, n->ty->as), n, NULL);
                n->swz[0] = (uint8_t)i->i;
                break;
            }
            n = nd_deref(C, t, nd_bin(C, t, O_ADD, n, i));
            break;
        }
        case '(': if (!C->host) return n; next(C); n = ph_call(C, t, n); break;
        case '.': next(C); n = px_member(C, n, C->t); next(C); break;
        case T_ARROW: next(C); n = px_member(C, nd_deref(C, t, n), C->t); next(C); break;
        case T_INC: case T_DEC: {
            Node *r;
            next(C);
            nd_wantlval(C, t, n);
            if (!ty_isscalar(n->ty) && n->ty->kind != VEC) cc_error(C, t, "invalid operand");
            r = nd_new(C, N_INCDEC, t, ty_plain(C, n->ty), n, NULL);
            r->sub = t->k == T_INC ? O_ADD : O_SUB;
            r->post = 1;
            if (n->ty->q & Q_ATOMIC && at_scalar(C, n->ty)) { n = ph_atomicop(C, t, r->sub, n, nd_int(C, t, C->base[INT], 1), 0); break; }
            if (n->ty->kind == PTR && n->ty->base->kind == ARRAY && n->ty->base->vsize) { n = nd_padd(C, t, nd_asgop(C, t, r->sub, n, nd_int(C, t, C->base[INT], 1)), nd_int(C, t, C->base[INT], 1), r->sub == O_ADD); break; }
            r->i = n->ty->kind == PTR ? ty_size(C, t, n->ty->base) : 1;
            n = r;
            break;
        }
        default: return n;
        }
    }
}

static Node *px_typed(CC *C, Tok *t, Type *ty);
static Node *px_paren(CC *C) { /* "(type)": a cast, vector or compound literal */
    Tok *t = C->t;
    Type *ty;
    next(C);
    ty = pd_typename(C);
    expect(C, ')');
    return px_typed(C, t, ty);
}

static Node *px_typed(CC *C, Tok *t, Type *ty) { /* what follows "(type)" */
    if (C->t->k == '{') {
        Sym *s = sym_new(C, SY_VAR, NULL, ty);
        Node *n;
        s->init = in_parse(C, &s->ty);
        s->hasinit = 1;
        if (!C->fn) { if (C->host) s->isstatic = 1; else s->ty = ty_qual(C, s->ty, 0, RH_CONSTANT); gl_init(C, s); }
        n = nd_new(C, C->fn ? N_COMPLIT : N_VAR, t, s->ty, NULL, NULL);
        n->sym = s;
        return px_postfix(C, n);
    }
    if (ty->kind == VEC && C->t->k == '(' && !C->host && !isspec(C, peek(C))) { next(C); return px_postfix(C, px_veclit(C, t, ty)); }
    return nd_ccast(C, t, ty, px_unary(C));
}

static Node *px_unary(CC *C) {
    Tok *t = C->t;
    Node *n;
    Type *ty;
    switch (t->k) {
    case '+': next(C); n = nd_rval(C, px_unary(C)); if (n->ty->kind != VEC && !ty_isarith(n->ty)) cc_error(C, t, "invalid operand"); return n->ty->kind == VEC ? n : nd_promote(C, n);
    case '-': next(C); return nd_un(C, t, O_NEG, px_unary(C));
    case '~': next(C); return nd_un(C, t, O_NOT, px_unary(C));
    case '!': next(C); return nd_lnot(C, t, px_unary(C));
    case '*': next(C); return nd_deref(C, t, px_unary(C));
    case '&': next(C); return nd_addr(C, t, px_unary(C));
    case T_INC: case T_DEC:
        next(C);
        n = px_unary(C);
        return nd_asgop(C, t, t->k == T_INC ? O_ADD : O_SUB, n, nd_int(C, t, C->base[INT], 1));
    case '(': if (isspec(C, peek(C))) return px_paren(C); break;
    case T_LAND: if (C->host) return ph_unary(C, t); break;
    }
    switch (kw(t)) {
    case K_sizeof: case K_alignof: case K_vec_step:
        next(C);
        if (C->t->k == '(' && isspec(C, peek(C))) {
            Tok *p = C->t;
            next(C); ty = pd_typename(C); expect(C, ')');
            if (C->host && C->t->k == '{') ty = px_typed(C, p, ty)->ty;
        } else {
            n = px_unary(C);
            ty = n->ty;
            if (n->op == N_MEMBER && n->bits) cc_error(C, t, "a bit-field has no size");
            if (n->op == N_VAR && kw(t) == K_alignof && ty->kind == FUNC) return nd_int(C, t, C->t_size, 1);
        }
        if (kw(t) == K_alignof) return nd_int(C, t, C->t_size, ty_align(C, t, ty));
        if (kw(t) == K_vec_step) return nd_int(C, t, C->base[INT], ty_lanes(ty) == 3 ? 4 : ty_lanes(ty));
        return nd_sizeof(C, t, ty);
    case K_real: case K_imag: return ph_unary(C, t);
    }
    return px_postfix(C, px_primary(C));
}

static Node *px_binary(CC *C, int prec) {
    static const struct { uint8_t k, p, op; } ops[] = {{T_LOR, 1, N_LOR}, {T_LAND, 2, N_LAND}, {'|', 3, O_OR}, {'^', 4, O_XOR}, {'&', 5, O_AND},
        {T_EQ, 6, O_EQ}, {T_NE, 6, O_NE}, {'<', 7, O_LT}, {'>', 7, O_GT}, {T_LE, 7, O_LE}, {T_GE, 7, O_GE}, {T_SHL, 8, O_SHL}, {T_SHR, 8, O_SHR},
        {'+', 9, O_ADD}, {'-', 9, O_SUB}, {'*', 10, O_MUL}, {'/', 10, O_DIV}, {'%', 10, O_REM}};
    Node *a = px_unary(C), *b;
    for (;;) {
        Tok *t = C->t;
        size_t i, n = sizeof ops / sizeof *ops;
        for (i = 0; i < n && ops[i].k != t->k; i++) {}
        if (i == n || ops[i].p <= prec) return a;
        next(C);
        b = px_binary(C, ops[i].p);
        a = ops[i].op == N_LOR || ops[i].op == N_LAND ? nd_logic(C, t, ops[i].op, a, b) : nd_bin(C, t, ops[i].op, a, b);
    }
}

static Node *px_assign(CC *C) {
    Node *a, *b, *c;
    Tok *t;
    if (C->cx) return px_cxassign(C);
    a = px_binary(C, 0);
    t = C->t;
    if (t->k == '?') {
        next(C);
        if (C->host && C->t->k == ':') return ph_elvis(C, t, a);
        b = px_expr(C);
        expect(C, ':');
        c = px_assign(C);
        return nd_ternary(C, t, a, b, c);
    }
    if (t->k == '=') { next(C); return nd_assign(C, t, a, px_assign(C)); }
    if (t->k >= T_ADDA && t->k <= T_XORA) {
        static const uint8_t op[] = {O_ADD, O_SUB, O_MUL, O_DIV, O_REM, O_SHL, O_SHR, O_AND, O_OR, O_XOR};
        next(C);
        return nd_asgop(C, t, op[t->k - T_ADDA], a, px_assign(C));
    }
    return a;
}

static Node *px_expr(CC *C) {
    Node *a = px_assign(C);
    while (C->t->k == ',') {
        Tok *t = C->t;
        Node *b;
        next(C);
        b = nd_rval(C, px_assign(C));
        a = nd_new(C, N_COMMA, t, b->ty, a->ty->kind == ARRAY ? a : nd_rval(C, a), b);
    }
    return a;
}

/* ---- declarations and statements ---- */

static Node *ps_block(CC *C);

static Node *pd_local(CC *C) { /* a declaration inside a function; returns a list of S_DECL */
    if (C->host) return ph_declare(C, 1);
    {
    int st = 0, fl = 0;
    Type *base = pd_specs(C, &st, &fl);
    Node *head = NULL, **end = &head;
    if (accept(C, ';')) return NULL;
    do {
        Tok *name = NULL;
        Attr a = {0};
        Type *ty = pd_declarator(C, base, &name, NULL);
        Sym *s;
        if (!name) cc_error(C, C->t, "expected a name");
        pd_attr(C, &a);
        free(a.text.p);
        if (a.align) { Type *n = NEW(C, Type); *n = *ty; n->align = a.align; ty = n; }
        if (st & ST_TYPEDEF) { s = sym_new(C, SY_TYPEDEF, name, ty); sc_bind(C, 0, name->id, s); continue; }
        if (ty->kind == FUNC) { s = sym_new(C, SY_FUNC, name, ty); sc_bind(C, 0, name->id, s); continue; }
        if (ty->kind == VOID) cc_error(C, name, "a variable cannot be void");
        if (st & ST_STATIC && C->std >= 200 && (!ty->as || ty->as == RH_GLOBAL)) ty = ty_qual(C, ty, 0, RH_GLOBAL);
        else if (ty->as == RH_GLOBAL) cc_error(C, name, "a variable inside a function cannot be __global");
        s = sym_new(C, SY_VAR, name, ty);
        if (st & ST_STATIC && ty->as != RH_CONSTANT && ty->as != RH_GLOBAL) cc_error(C, name, "a variable inside a function cannot be static");
        if (ty->as == RH_LOCAL && !C->fn->iskernel && !C->inprelude) cc_error(C, name, "only a kernel can declare a __local variable");
        sc_bind(C, 0, name->id, s);
        if (accept(C, '=')) {
            if (ty->as == RH_LOCAL) cc_error(C, name, "a __local variable cannot be initialized");
            s->init = in_parse(C, &s->ty);
            s->hasinit = 1;
        } else if (ty->as == RH_CONSTANT) cc_error(C, name, "a __constant variable needs an initial value");
        ty_size(C, name, s->ty);
        if (ty->as == RH_CONSTANT || ty->as == RH_GLOBAL) { s->isglobal = 1; gl_init(C, s); continue; }
        *end = nd_new(C, S_DECL, name, s->ty, NULL, NULL);
        (*end)->sym = s;
        end = &(*end)->next;
    } while (accept(C, ','));
    expect(C, ';');
    return head;
    }
}

static Sym *ps_label(CC *C, Tok *t) {
    Sym *s;
    if (t->id->label) return t->id->label;
    if (t->id->ffn == C->fn && !C->cx) return t->id->flabel;
    for (s = C->fn->labels; s; s = s->next) if (s->name == t->id && !s->hidden) return s;
    s = sym_new(C, SY_LABEL, t, NULL);
    s->next = C->fn->labels;
    t->id->flabel = s; t->id->ffn = C->fn;
    return C->fn->labels = s;
}

static Node *ps_stmt(CC *C) {
    Tok *t = C->t;
    Node *n, *e;
    int mark, scope, k = kw(t), save, savesw;
    switch (t->k) {
    case '{': return ps_block(C);
    case ';': next(C); return NULL;
    }
    if (t->k == T_ID && !k && peek(C)->k == ':') {
        Attr a = {0};
        Sym *s = ps_label(C, t);
        if (s->val) cc_error(C, t, "label '%s' is there twice", t->id->s);
        s->val = 1;
        next(C);
        next(C);
        pd_attr(C, &a);
        n = nd_new(C, S_LABEL, t, NULL, NULL, NULL);
        n->sym = s;
        n->vla = C->vlasp;
        n->a = C->t->k == '}' ? NULL : ps_stmt(C);
        return n;
    }
    switch (k) {
    case K_attribute: if (C->host) { Attr a = {0}; pd_attr(C, &a); if (!isspec(C, C->t)) return ps_stmt(C); C->preattr = &a; return pd_local(C); }
    { Attr a = {0}; pd_attr(C, &a); free(a.text.p); return ps_stmt(C); } /* loop hints */
    case K_if:
        next(C);
        expect(C, '(');
        e = nd_cond(C, t, px_expr(C));
        expect(C, ')');
        n = nd_new(C, S_IF, t, NULL, e, ps_stmt(C));
        if (kw(C->t) == K_else) { next(C); n->c = ps_stmt(C); }
        return n;
    case K_while: case K_do: case K_for:
        next(C);
        n = nd_new(C, S_LOOP, t, NULL, NULL, NULL); /* a: condition, b: body, c: step, d: before; post: do */
        n->vla = C->vlasp;
        scope = C->scope; C->scope = C->nbind;
        mark = C->nbind;
        if (k == K_while) { expect(C, '('); n->a = nd_cond(C, t, px_expr(C)); expect(C, ')'); }
        if (k == K_for) {
            expect(C, '(');
            if (isspec(C, C->t)) n->d = pd_local(C);
            else { if (C->t->k != ';') { e = px_expr(C); n->d = nd_new(C, S_EXPR, e->tok, NULL, e, NULL); } expect(C, ';'); }
            if (C->t->k != ';') n->a = nd_cond(C, C->t, px_expr(C));
            expect(C, ';');
            if (C->t->k != ')') n->c = px_expr(C);
            expect(C, ')');
        }
        save = C->inloop; C->inloop = 1;
        n->b = ps_stmt(C);
        C->inloop = save;
        if (k == K_do) {
            n->post = 1;
            if (kw(C->t) != K_while) cc_error(C, C->t, "expected 'while'");
            next(C);
            expect(C, '(');
            n->a = nd_cond(C, t, px_expr(C));
            expect(C, ')');
            expect(C, ';');
        }
        sc_leave(C, mark);
        C->scope = scope;
        return n;
    case K_switch: {
        Node *old = C->sw;
        next(C);
        expect(C, '(');
        e = nd_promote(C, nd_rval(C, px_expr(C)));
        if (!ty_isint(e->ty)) cc_error(C, t, "'switch' needs an integer");
        expect(C, ')');
        n = nd_new(C, S_SWITCH, t, NULL, e, NULL); /* b: body, c: cases, linked through b; d: default */
        n->vla = C->vlasp;
        C->sw = n;
        savesw = C->inswitch; C->inswitch = 1;
        n->b = ps_stmt(C);
        C->inswitch = savesw;
        C->sw = old;
        return n;
    }
    case K_case: case K_default:
        next(C);
        if (!C->sw) cc_error(C, t, "'%s' outside of 'switch'", t->id->s);
        n = nd_new(C, S_CASE, t, NULL, NULL, NULL);
        if (k == K_case) {
            Node *p;
            n->i = n->hi = wrap(C->sw->a->ty->kind, px_const(C));
            if (C->host && accept(C, T_ELLIPSIS)) n->hi = wrap(C->sw->a->ty->kind, px_const(C));
            for (p = C->sw->c; p; p = p->b) if (p->i <= n->hi && n->i <= p->hi) cc_error(C, t, "this case is there twice");
            n->b = C->sw->c;
            C->sw->c = n;
        } else { if (C->sw->d) cc_error(C, t, "'default' is there twice"); C->sw->d = n; }
        expect(C, ':');
        n->a = C->t->k == '}' ? NULL : ps_stmt(C);
        return n;
    case K_static_assert: ph_assert(C); return NULL;
    case K_break: next(C); if (!C->inloop && !C->inswitch) cc_error(C, t, "'break' outside of a loop"); expect(C, ';'); return nd_new(C, S_BREAK, t, NULL, NULL, NULL);
    case K_continue: next(C); if (!C->inloop) cc_error(C, t, "'continue' outside of a loop"); expect(C, ';'); return nd_new(C, S_CONTINUE, t, NULL, NULL, NULL);
    case K_goto:
        next(C);
        if (C->host && accept(C, '*')) {
            n = nd_new(C, S_GOTO, t, NULL, nd_conv(C, t, px_expr(C), ty_ptr(C, C->base[VOID]), "goto"), NULL);
            expect(C, ';');
            return n;
        }
        if (C->t->k != T_ID) cc_error(C, C->t, "expected a label");
        n = nd_new(C, S_GOTO, t, NULL, NULL, NULL);
        n->sym = ps_label(C, C->t);
        next(C);
        expect(C, ';');
        return n;
    case K_return:
        next(C);
        n = nd_new(C, S_RETURN, t, NULL, NULL, NULL);
        if (C->t->k != ';') {
            e = px_expr(C);
            if (C->fn->ty->base->kind == VOID) { if (e->ty->kind != VOID && !C->host) cc_error(C, t, "'%s' returns nothing", C->fn->name->s); if (e->ty->kind != VOID) cc_warn(C, t, "'%s' returns nothing", C->fn->name->s); n->a = nd_rval(C, e); }
            else n->a = nd_conv(C, t, e, C->fn->ty->base, "return");
        } else if (C->fn->ty->base->kind != VOID && !C->host) cc_error(C, t, "'%s' returns a value", C->fn->name->s);
        expect(C, ';');
        return n;
    }
    if (k == K_asm) return ph_asm(C);
    if (k == K_label) { /* __label__ a, b; */
        do {
            Sym *s;
            next(C);
            if (C->t->k != T_ID) cc_error(C, C->t, "expected a label");
            s = sym_new(C, SY_LABEL, C->t, NULL);
            s->hidden = 1;
            s->next = C->fn->labels;
            C->fn->labels = s;
            sc_bind(C, 2, C->t->id, s);
            next(C);
        } while (C->t->k == ',');
        expect(C, ';');
        return NULL;
    }
    if (isspec(C, t)) {
        n = pd_local(C);
        return n ? nd_new(C, S_BLOCK, t, NULL, n, NULL) : NULL;
    }
    e = px_expr(C);
    expect(C, ';');
    return nd_new(C, S_EXPR, t, NULL, e->ty->kind == ARRAY ? e : nd_rval(C, e), NULL);
}

static Node *ps_block(CC *C) {
    Node *b = nd_new(C, S_BLOCK, C->t, NULL, NULL, NULL), **end = &b->a;
    int mark = C->nbind, scope = C->scope;
    Sym *vla = C->vlasp;
    C->scope = mark;
    b->vla = vla;
    b->sub = 1; /* a block of the source */
    expect(C, '{');
    while (C->t->k != '}') {
        if (C->t->k == T_EOF) cc_error(C, b->tok, "'{' without '}'");
        *end = ps_stmt(C);
        while (*end) end = &(*end)->next;
    }
    C->brace = C->t;
    next(C);
    sc_leave(C, mark);
    C->scope = scope;
    if (C->vlasp != vla) b->post = 1; /* has arrays of variable size, whose memory is given back at its end */
    C->vlasp = vla;
    return b;
}

static void pd_function(CC *C, Tok *name, Type *ty, Sym *params, int st, Attr *a) {
    Sym *s = name->id->sym, *p, *l;
    int mark, i;
    if (s && s->kind != SY_FUNC) cc_error(C, name, "'%s' is declared as something else", name->id->s);
    if (s && !ty_same(s->ty, ty, 0)) cc_error(C, name, "'%s' was declared with another type", name->id->s);
    if (!s) {
        s = sym_new(C, SY_FUNC, name, ty);
        sc_global(C, name->id, s);
        *C->funcend = s;
        C->funcend = &s->next;
    }
    if (ty->variadic) cc_error(C, name, "functions with '...' are not allowed");
    if (st & (ST_STATIC | ST_INLINE)) s->isstatic = 1;
    if (st & ST_KERNEL) s->iskernel = 1;
    for (i = 0; i < 3; i++) { if (a->reqd[i]) s->reqd[i] = a->reqd[i]; if (a->hint[i]) s->hint[i] = a->hint[i]; }
    if (a->text.n) s->attrs = cc_strn(C, a->text.p, a->text.n);
    if (s->iskernel) {
        if (ty->base->kind != VOID) cc_error(C, name, "a kernel must return void");
        for (p = params; p; p = p->next) {
            Type *t = p->ty;
            if (t->kind == PTR && (t->base->as == RH_PRIVATE || (t->base->kind == PTR && C->std < 200))) cc_error(C, p->tok ? p->tok : name, "a kernel cannot take '%s'", ty_str(C, t));
            if (t->kind == BOOL) cc_error(C, p->tok ? p->tok : name, "a kernel cannot take '%s'", ty_str(C, t));
        }
    }
    if (C->t->k != '{') return;
    if (s->body) cc_error(C, name, "'%s' is defined twice", name->id->s);
    s->ty = ty;
    s->params = params;
    s->tok = name;
    C->fn = s;
    C->inloop = C->inswitch = 0;
    C->sw = NULL;
    mark = C->nbind;
    for (p = params; p; p = p->next) {
        if (!p->name->len) continue;
        if (sc_here(C, 0, p->name, mark)) cc_error(C, p->tok, "two parameters are named '%s'", p->name->s);
        sc_bind(C, 0, p->name, p);
    }
    s->body = ps_block(C);
    s->brace = C->brace;
    sc_leave(C, mark);
    for (l = s->labels; l; l = l->next) if (!l->val) cc_error(C, l->tok, "there is no label '%s'", l->name->s);
    C->fn = NULL;
}

static void pd_toplevel(CC *C) {
    int st = 0, fl = 0;
    Attr a = {0};
    Type *base;
    if (accept(C, ';')) return;
    if (C->host) { ph_declare(C, 0); return; }
    pd_attr(C, &a);
    /* attributes of a kernel often follow __kernel */
    while (kw(C->t) == K_kernel || kw(C->t) == K_attribute) { if (kw(C->t) == K_kernel) { st |= ST_KERNEL; next(C); } pd_attr(C, &a); }
    C->sattr = &a;
    base = pd_specs(C, &st, &fl);
    if (accept(C, ';')) return;
    do {
        Tok *name = NULL;
        Sym *params = NULL, *s;
        Type *ty;
        pd_attr(C, &a);
        ty = pd_declarator(C, base, &name, &params);
        if (!name) cc_error(C, C->t, "expected a name");
        pd_attr(C, &a);
        if (a.align && ty->kind != FUNC) { Type *n = NEW(C, Type); *n = *ty; n->align = a.align; ty = n; }
        if (st & ST_TYPEDEF) {
            s = name->id->sym;
            if (s && s->kind == SY_TYPEDEF && ty_same(s->ty, ty, 1)) continue;
            if (s && !s->prelude) cc_error(C, name, "'%s' is declared twice", name->id->s);
            sc_bind(C, 0, name->id, sym_new(C, SY_TYPEDEF, name, ty));
            continue;
        }
        if (ty->kind == FUNC) {
            pd_function(C, name, ty, params, st, &a);
            if (C->t->k != ';' && C->t->k != ',') { free(a.text.p); return; }
            continue;
        }
        if (C->spirv && ty->as == RH_LOCAL) { s = sym_new(C, SY_VAR, name, ty); s->kern = -1; sc_bind(C, 0, name->id, s); continue; } /* every kernel has its own, see g_symlv */
        if (ty->as != RH_CONSTANT) {
            Type *e = ty;
            while (e->kind == ARRAY) e = e->base;
            if (C->std >= 200 && (ty->as == RH_GLOBAL || (!ty->as && !(e->q & Q_CONST)))) ty = ty_qual(C, ty, 0, RH_GLOBAL);
            else if (ty->as || !(e->q & Q_CONST)) cc_error(C, name, C->std >= 200 ? "a variable outside of functions must be __global or __constant" : "a variable outside of functions must be __constant");
        }
        if (ty->as != RH_GLOBAL) ty = ty_qual(C, ty, Q_CONST, RH_CONSTANT);
        s = name->id->sym;
        if (s && (s->kind != SY_VAR || s->hasinit) && !s->prelude) cc_error(C, name, "'%s' is declared twice", name->id->s);
        if (!s || s->prelude) { s = sym_new(C, SY_VAR, name, ty); sc_global(C, name->id, s); s->next = C->externs; C->externs = s; }
        s->isglobal = 1;
        if (st & ST_STATIC) s->isstatic = 1;
        if (accept(C, '=')) {
            s->ty = ty;
            s->init = in_parse(C, &s->ty);
            s->hasinit = 1;
            gl_init(C, s);
        } else if (ty->as == RH_GLOBAL && !(st & ST_EXTERN)) gl_init(C, s); /* zero */
        else if (!(st & ST_EXTERN)) cc_error(C, name, "a __constant variable needs an initial value");
    } while (accept(C, ','));
    expect(C, ';');
    free(a.text.p);
}
