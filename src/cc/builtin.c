/* The built-in functions of OpenCL C: which there are, and what their
   arguments and results are. What they do is in prelude.cl or gen.c. */

enum { WI_DIM, WI_GID, WI_GSIZE, WI_LID, WI_LSIZE, WI_GROUP, WI_NGROUPS, WI_OFFSET, WI_GLIN, WI_LLIN };
enum { RND_NONE, RND_RTE, RND_RTZ, RND_RTP, RND_RTN };

/* The signature of B_ELEM: which types are allowed (f floating, i integer, n
   int or uint, g all), the result, and the parameters. T is the type that the
   arguments share, I an int for each lane, C an integer of the size of T, P a
   pointer to T, Q a pointer to I. As result also R: the truth, U: T but
   unsigned, W: twice as wide as T. */
static const struct { const char *name, *sig; int kind, i; } builtins[] = {
#define F1(n) {n, "fTT", B_ELEM, 0}
#define F2(n) {n, "fTTT", B_ELEM, 0}
    F1("acos"), F1("acosh"), F1("acospi"), F1("asin"), F1("asinh"), F1("asinpi"), F1("atan"), F1("atanh"), F1("atanpi"), F1("cbrt"),
    F1("ceil"), F1("cos"), F1("cosh"), F1("cospi"), F1("erf"), F1("erfc"), F1("exp"), F1("exp2"), F1("exp10"), F1("expm1"), F1("fabs"),
    F1("floor"), F1("lgamma"), F1("log"), F1("log2"), F1("log10"), F1("log1p"), F1("logb"), F1("rint"), F1("round"), F1("rsqrt"),
    F1("sin"), F1("sinh"), F1("sinpi"), F1("sqrt"), F1("tan"), F1("tanh"), F1("tanpi"), F1("tgamma"), F1("trunc"),
    F1("degrees"), F1("radians"), F1("sign"),
    F1("half_cos"), F1("half_exp"), F1("half_exp2"), F1("half_exp10"), F1("half_log"), F1("half_log2"), F1("half_log10"), F1("half_recip"),
    F1("half_rsqrt"), F1("half_sin"), F1("half_sqrt"), F1("half_tan"),
    F1("native_cos"), F1("native_exp"), F1("native_exp2"), F1("native_exp10"), F1("native_log"), F1("native_log2"), F1("native_log10"),
    F1("native_recip"), F1("native_rsqrt"), F1("native_sin"), F1("native_sqrt"), F1("native_tan"),
    F2("atan2"), F2("atan2pi"), F2("copysign"), F2("fdim"), F2("fmod"), F2("fmax"), F2("fmin"), F2("hypot"), F2("maxmag"), F2("minmag"),
    F2("nextafter"), F2("pow"), F2("powr"), F2("remainder"), F2("step"), F2("half_divide"), F2("half_powr"), F2("native_divide"), F2("native_powr"),
    {"fma", "fTTTT", B_ELEM, 0}, {"mad", "fTTTT", B_ELEM, 0}, {"mix", "fTTTT", B_ELEM, 0}, {"smoothstep", "fTTTT", B_ELEM, 0},
    {"ldexp", "fTTI", B_ELEM, 0}, {"pown", "fTTI", B_ELEM, 0}, {"rootn", "fTTI", B_ELEM, 0}, {"ilogb", "fIT", B_ELEM, 0},
    {"fract", "fTTP", B_ELEM, 0}, {"modf", "fTTP", B_ELEM, 0}, {"sincos", "fTTP", B_ELEM, 0},
    {"frexp", "fTTQ", B_ELEM, 0}, {"lgamma_r", "fTTQ", B_ELEM, 0}, {"remquo", "fTTTQ", B_ELEM, 0},
    {"min", "gTTT", B_ELEM, 0}, {"max", "gTTT", B_ELEM, 0}, {"clamp", "gTTTT", B_ELEM, 0},
    {"abs", "iUT", B_ELEM, 0}, {"abs_diff", "iUTT", B_ELEM, 0}, {"add_sat", "iTTT", B_ELEM, 0}, {"sub_sat", "iTTT", B_ELEM, 0},
    {"hadd", "iTTT", B_ELEM, 0}, {"rhadd", "iTTT", B_ELEM, 0}, {"clz", "iTT", B_ELEM, 0}, {"ctz", "iTT", B_ELEM, 0}, {"popcount", "iTT", B_ELEM, 0},
    {"mad_hi", "iTTTT", B_ELEM, 0}, {"mad_sat", "iTTTT", B_ELEM, 0}, {"mul_hi", "iTTT", B_ELEM, 0}, {"rotate", "iTTT", B_ELEM, 0},
    {"mad24", "nTTTT", B_ELEM, 0}, {"mul24", "nTTT", B_ELEM, 0}, {"upsample", "iWTV", B_ELEM, 0},
    {"isequal", "fRTT", B_ELEM, 0}, {"isnotequal", "fRTT", B_ELEM, 0}, {"isgreater", "fRTT", B_ELEM, 0}, {"isgreaterequal", "fRTT", B_ELEM, 0},
    {"isless", "fRTT", B_ELEM, 0}, {"islessequal", "fRTT", B_ELEM, 0}, {"islessgreater", "fRTT", B_ELEM, 0},
    {"isordered", "fRTT", B_ELEM, 0}, {"isunordered", "fRTT", B_ELEM, 0},
    {"isfinite", "fRT", B_ELEM, 0}, {"isinf", "fRT", B_ELEM, 0}, {"isnan", "fRT", B_ELEM, 0}, {"isnormal", "fRT", B_ELEM, 0}, {"signbit", "fRT", B_ELEM, 0},
    {"bitselect", "gTTTT", B_ELEM, 0}, {"select", "gTTTC", B_ELEM, 0},
    {"nan", "", B_NAN, 0}, {"any", "", B_ANY, 0}, {"all", "", B_ALL, 0},
    {"dot", "2", B_GEOM, 0}, {"cross", "2", B_GEOM, 0}, {"distance", "2", B_GEOM, 0}, {"length", "1", B_GEOM, 0}, {"normalize", "1", B_GEOM, 0},
    {"fast_distance", "2", B_GEOM, 0}, {"fast_length", "1", B_GEOM, 0}, {"fast_normalize", "1", B_GEOM, 0},
    {"get_work_dim", "0", B_WI, WI_DIM}, {"get_global_id", "1", B_WI, WI_GID}, {"get_global_size", "1", B_WI, WI_GSIZE}, {"get_local_id", "1", B_WI, WI_LID},
    {"get_local_size", "1", B_WI, WI_LSIZE}, {"get_enqueued_local_size", "1", B_WI, WI_LSIZE}, {"get_group_id", "1", B_WI, WI_GROUP}, {"get_num_groups", "1", B_WI, WI_NGROUPS},
    {"get_global_offset", "1", B_WI, WI_OFFSET}, {"get_global_linear_id", "0", B_WI, WI_GLIN}, {"get_local_linear_id", "0", B_WI, WI_LLIN},
    {"barrier", "", B_BARRIER, 0}, {"work_group_barrier", "", B_BARRIER, 0}, {"sub_group_barrier", "", B_BARRIER, 0},
    {"mem_fence", "", B_FENCE, 0}, {"read_mem_fence", "", B_FENCE, 0}, {"write_mem_fence", "", B_FENCE, 0},
    {"async_work_group_copy", "", B_COPY, 0}, {"async_work_group_strided_copy", "", B_SCOPY, 0}, {"wait_group_events", "", B_WAIT, 0}, {"prefetch", "", B_PREFETCH, 0},
    {"read_imagef", "", B_IMAGE, 0}, {"read_imagei", "", B_IMAGE, 1}, {"read_imageui", "", B_IMAGE, 2}, {"write_imagef", "", B_IMAGE, 3}, {"write_imagei", "", B_IMAGE, 4}, {"write_imageui", "", B_IMAGE, 5}, {"read_imageh", "", B_IMAGE, 8}, {"write_imageh", "", B_IMAGE, 9},
    {"get_image_width", "", B_IMAGE, 6}, {"get_image_height", "", B_IMAGE, 6}, {"get_image_depth", "", B_IMAGE, 6}, {"get_image_array_size", "", B_IMAGE, 6},
    {"get_image_channel_data_type", "", B_IMAGE, 6}, {"get_image_channel_order", "", B_IMAGE, 6}, {"get_image_dim", "", B_IMAGE, 7},
    {"work_group_reduce_add", "", B_GROUP, 1}, {"work_group_reduce_min", "", B_GROUP, 1}, {"work_group_reduce_max", "", B_GROUP, 1}, {"work_group_scan_inclusive_add", "", B_GROUP, 1},
    {"work_group_scan_inclusive_min", "", B_GROUP, 1}, {"work_group_scan_inclusive_max", "", B_GROUP, 1}, {"work_group_scan_exclusive_add", "", B_GROUP, 1}, {"work_group_scan_exclusive_min", "", B_GROUP, 1},
    {"work_group_scan_exclusive_max", "", B_GROUP, 1}, {"work_group_all", "", B_GROUP, 0}, {"work_group_any", "", B_GROUP, 0}, {"sub_group_reduce_add", "", B_GROUP, 1},
    {"sub_group_reduce_min", "", B_GROUP, 1}, {"sub_group_reduce_max", "", B_GROUP, 1}, {"sub_group_scan_inclusive_add", "", B_GROUP, 1}, {"sub_group_scan_inclusive_min", "", B_GROUP, 1},
    {"sub_group_scan_inclusive_max", "", B_GROUP, 1}, {"sub_group_scan_exclusive_add", "", B_GROUP, 1}, {"sub_group_scan_exclusive_min", "", B_GROUP, 1}, {"sub_group_scan_exclusive_max", "", B_GROUP, 1},
    {"sub_group_all", "", B_GROUP, 0}, {"sub_group_any", "", B_GROUP, 0}, {"work_group_broadcast", "", B_GROUP, 2}, {"sub_group_broadcast", "", B_GROUP, 3}, {"__rh_sub_groups", "", B_SUBGROUP, 0},
    {"__rh_wave_elect", "", B_WAVE, W_ELECT}, {"__rh_wave_size", "", B_WAVE, W_SIZE}, {"__rh_wave_most", "", B_WAVE, W_MOST}, {"__rh_wave_count", "", B_WAVE, W_COUNT}, {"__rh_wave_id", "", B_WAVE, W_ID}, {"__rh_wave_lid", "", B_WAVE, W_LID},
    {"printf", "", B_PRINTF, 0}, {"rhea_dual", "", B_DUAL, 0}, {"rhea_part", "", B_DUAL, 1}, {"shuffle", "", B_SHUFFLE, 0}, {"shuffle2", "", B_SHUFFLE2, 0},
#define A(n, op, args) {"atomic_" n, args, B_ATOMIC, op}, {"atom_" n, args, B_ATOMIC, op}
    A("add", AT_ADD, "1"), A("sub", AT_SUB, "1"), A("xchg", AT_XCHG, "1"), A("cmpxchg", AT_CAS, "2"), A("min", AT_MIN, "1"), A("max", AT_MAX, "1"),
    A("and", AT_AND, "1"), A("or", AT_OR, "1"), A("xor", AT_XOR, "1"), A("inc", AT_ADD, "0"), A("dec", AT_SUB, "0"),
#undef A
#define A(n, op, args) {"atomic_" n, args, B_ATOMIC2, op}, {"atomic_" n "_explicit", args "e", B_ATOMIC2, op}
    A("fetch_add", AT_ADD, "1"), A("fetch_sub", AT_SUB, "1"), A("fetch_min", AT_MIN, "1"), A("fetch_max", AT_MAX, "1"), A("fetch_and", AT_AND, "1"), A("fetch_or", AT_OR, "1"),
    A("fetch_xor", AT_XOR, "1"), A("exchange", AT_XCHG, "1"), A("load", AT_LOAD, "0"), A("store", AT_STORE, "1"), A("flag_test_and_set", AT_XCHG, "0"), A("flag_clear", AT_STORE, "0"),
    A("compare_exchange_strong", AT_CMPXCHG, "2"), A("compare_exchange_weak", AT_CMPXCHG, "2"),
    {"atomic_init", "1i", B_ATOMIC2, AT_STORE}, {"atomic_work_item_fence", "", B_ATOMIC2, AT_FENCE},
#undef A
#undef F1
#undef F2
};
#define NBUILTINS ((int)(sizeof builtins / sizeof *builtins))

static const struct { const char *name; uint8_t n, f, d; } mathfn[] = {
#define X(id, name, n, f, d) {#name, n, f, d},
    MATH(X)
#undef X
};

typedef struct { int kind, len, sat, rnd, aligned; } BName; /* the parts of a name like convert_int4_sat_rte */

static int bn_type(const char **ps, BName *b) { /* "int4" */
    static const struct { const char *s; int k; } t[] = {{"uchar", UCHAR}, {"char", CHAR}, {"ushort", USHORT}, {"short", SHORT}, {"uint", UINT}, {"int", INT},
        {"ulong", ULONG}, {"long", LONG}, {"half", HALF}, {"float", FLOAT}, {"double", DOUBLE}, {"size_t", ULONG}, {"ptrdiff_t", LONG}, {"uintptr_t", ULONG}, {"intptr_t", LONG}};
    size_t i, n;
    for (i = 0; i < sizeof t / sizeof *t; i++) if (!strncmp(*ps, t[i].s, n = strlen(t[i].s))) {
        b->kind = t[i].k;
        *ps += n;
        b->len = (int)strtol(*ps, (char **)ps, 10);
        if (!b->len) b->len = 1;
        return b->len == 1 || b->len == 2 || b->len == 3 || b->len == 4 || b->len == 8 || b->len == 16;
    }
    return 0;
}

static int bn_len(const char **ps, int one) {
    int n = (int)strtol(*ps, (char **)ps, 10);
    if (!n && one) return 1;
    return n == 2 || n == 3 || n == 4 || n == 8 || n == 16 ? n : 0;
}

static int bn_rnd(const char **ps) {
    static const char *const r[] = {"", "_rte", "_rtz", "_rtp", "_rtn"};
    int i;
    for (i = 1; i < 5; i++) if (!strncmp(*ps, r[i], 4)) { *ps += 4; return i; }
    return 0;
}

static int bn_parse(const char *s, BName *b) { /* names with a type in them; returns B_.. */
    memset(b, 0, sizeof *b);
    if (!strncmp(s, "as_", 3)) { s += 3; return bn_type(&s, b) && !*s ? B_AS : 0; }
    if (!strncmp(s, "convert_", 8)) {
        s += 8;
        if (!bn_type(&s, b)) return 0;
        if (!strncmp(s, "_sat", 4)) { b->sat = 1; s += 4; }
        b->rnd = bn_rnd(&s);
        return *s ? 0 : B_CONVERT;
    }
    if (!strncmp(s, "vload", 5) || !strncmp(s, "vstore", 6)) {
        int st = s[1] == 's';
        s += 5 + st;
        if (*s == 'a') { b->aligned = 1; s++; }
        if (!strncmp(s, "_half", 5)) {
            s += 5;
            b->len = bn_len(&s, 1);
            if (st) b->rnd = bn_rnd(&s);
            return b->len && !*s ? st ? B_VSTOREH : B_VLOADH : 0;
        }
        b->len = bn_len(&s, 0);
        return b->len && !*s && !b->aligned ? st ? B_VSTORE : B_VLOAD : 0;
    }
    return 0;
}

static int bi_find(CC *C, Ident *id) { /* index + 1, or minus B_.. for names with a type */
    int i;
    BName b;
    (void)C;
    if (id->builtin == 0) {
        id->builtin = -100;
        for (i = 0; i < NBUILTINS; i++) if (!strcmp(builtins[i].name, id->s)) { id->builtin = i + 1; break; }
        if (id->builtin == -100 && (i = bn_parse(id->s, &b)) != 0) id->builtin = -i;
    }
    return id->builtin == -100 ? 0 : id->builtin;
}

static const char *const kindname[] = {"", "i8", "i8", "u8", "i16", "u16", "i32", "u32", "i64", "u64", "f16", "f32", "f64"};

/* The functions of prelude.cl and its like are only parsed when a program uses them, which may be in the middle of
   a function of the program, or while code is generated. bi_table has their texts, see cmake/prelude.c. */
enum { BI_FLUSH32 = 1, BI_NODOUBLE = 2, BI_WEAKDIV = 4, BI_WAVES = 8, BI_CPU = 16, BI_SETS = 32 };
static void bi_load(CC *C, const char *text);
static const char *bi_source(CC *C, const char *name);

static void bi_flip(CC *C, int i) { /* exchanges what a name means with what it meant before it was bound */
    Bind *b = &C->bind[i];
    int at = b->id->at[b->kind];
    void *v;
    if (b->kind == 2) { v = b->id->label; b->id->label = b->old; } else if (b->kind) { v = b->id->tag; b->id->tag = b->old; } else { v = b->id->sym; b->id->sym = b->old; }
    b->old = v;
    b->id->at[b->kind] = b->oldat; b->oldat = at;
}

static Sym *bi_lazy(CC *C, Ident *id) { /* what a name that begins with __rh_ stands for, or NULL */
    const char *text;
    int i, n = C->nbind;
    CC was;
    if (id->sym || C->host || id->len < 6 || memcmp(id->s, "__rh_", 5) || !(text = bi_source(C, id->s))) return id->sym;
    was = *C;
    for (i = n - 1; i >= C->nbuiltin; i--) bi_flip(C, i); /* the names of the program mean nothing here */
    C->fn = NULL; C->sw = NULL; C->swty = NULL; C->vlapre = NULL; C->vlasp = NULL; C->preattr = NULL; C->sattr = NULL;
    C->inproto = C->ninc = C->access = C->spirv = C->fp32const = C->inloop = C->inswitch = 0;
    C->std = 120;
    C->scope = C->nbuiltin = n; /* one of our functions may need another: what is hidden now stays so */
    C->inprelude = C->plain = 1;
    bi_load(C, text);
    C->t = was.t; C->in = was.in; C->ninc = was.ninc; C->plain = was.plain; C->inprelude = was.inprelude; C->std = was.std; C->spirv = was.spirv; C->fp32const = was.fp32const;
    C->fn = was.fn; C->sw = was.sw; C->swty = was.swty; C->inloop = was.inloop; C->inswitch = was.inswitch; C->access = was.access; C->brace = was.brace;
    C->vlapre = was.vlapre; C->vlasp = was.vlasp; C->inproto = was.inproto; C->preattr = was.preattr; C->sattr = was.sattr; C->scope = was.scope; C->nbuiltin = was.nbuiltin;
    for (i = C->nbuiltin; i < n; i++) bi_flip(C, i);
    return id->sym;
}

static Sym *bi_prelude(CC *C, const char *name, int kind, int lanes) { /* its function in prelude.cl, or NULL */
    char s[96];
    Ident *id;
    if (lanes) sprintf(s, "__rh_%s_%s_%d", name, kindname[kind], lanes);
    else sprintf(s, "__rh_%s_%s", name, kindname[kind]);
    id = cc_id(C, s);
    return bi_lazy(C, id) && id->sym->kind == SY_FUNC ? id->sym : NULL;
}

static int bi_native(CC *C, int m, int kind) { /* does the target have this function? */
    if (C->o->target == RH_CPU && !C->o->soft_math) return m < M_NSIN && !(m == M_CBRT && kind == DOUBLE); /* that of glibc is not accurate enough */
    if (C->o->weak_div && m == M_SQRT && kind == DOUBLE) return 0;
    return (kind == FLOAT ? mathfn[m].f : mathfn[m].d) && (C->o->target == RH_GPU || m < M_NSIN);
}

/* Chooses the implementation of a math function for one lane. */
static void bi_impl(CC *C, Node *n, const char *name, int kind) {
    int m, pass;
    if ((C->o->target == RH_GPU || C->o->simd) && !strcmp(name, "mad") && kind >= FLOAT) name = "fma";
    if (C->o->target == RH_GPU) { /* faster forms that are accurate enough */
        if (!strcmp(name, "rsqrt") && kind == FLOAT && !C->inprelude) name = "native_rsqrt"; /* measured: 1.51 units in the last place at worst */
    }
    if (!strcmp(name, "popcount")) { n->i = -1; return; }
    if (!strcmp(name, "clz")) { n->i = -2; return; }
    if (!strcmp(name, "mul_hi")) { n->i = -3; return; }
    for (pass = 0; pass < 2; pass++) {
        if (kind == FLOAT || kind == DOUBLE)
            for (m = 0; m < M_END; m++) if (!strcmp(mathfn[m].name, name) && bi_native(C, m, kind)) { n->i = m; n->sym = NULL; return; }
        if ((n->sym = bi_prelude(C, name, kind, 0)) != NULL) return;
        if (!strncmp(name, "half_", 5)) name += 5;
        else if (!strncmp(name, "native_", 7)) name += 7;
        else break;
    }
    cc_error(C, n->tok, "'%s' does not exist for '%s'", n->tok->id->s, ty_str(C, C->base[kind]));
}

static Node *bi_node(CC *C, Tok *t, int kind, Type *ty, Node *args) {
    Node *n = nd_new(C, N_BUILTIN, t, ty, args, NULL);
    n->sub = (uint8_t)kind;
    return n;
}

static void bi_count(CC *C, Tok *t, int n, int want) { if (n != want) cc_error(C, t, "'%s' takes %d arguments, not %d", t->id->s, want, n); }

static Node *bi_list(CC *C, Node **v, int n) { /* makes a list of values */
    Node *head = NULL;
    while (n-- > 0) { Node *k = NEW(C, Node); *k = *v[n]; k->next = head; head = k; }
    return head;
}

/* a as a value of the elements kind, with as many lanes. Most functions of half are those of float,
   rounded: far more exact than they have to be. */
static Node *bi_as(CC *C, Tok *t, Node *a, int kind) { return ty_elem(a->ty)->kind == kind ? a : nd_new(C, N_CONVERT, t, ty_like(C, a->ty, kind), a, NULL); }

static Node *bi_elem(CC *C, Tok *t, const char *name, const char *sig, Node **v, int n) {
    int i, kind = 0, same = 1, vec = 0, lanes = 1;
    Type *T;
    Node *r;
    bi_count(C, t, n, (int)strlen(sig + 2));
    for (i = 0; i < n; i++) {
        int c = sig[i + 2];
        if (c != 'P' && c != 'Q') v[i] = nd_rval(C, v[i]);
        else { v[i] = nd_rval(C, v[i]); if (v[i]->ty->kind != PTR) cc_error(C, v[i]->tok, "'%s' needs a pointer here", name); continue; }
        if (v[i]->ty->kind != VEC && !ty_isarith(v[i]->ty)) cc_error(C, v[i]->tok, "'%s' cannot take '%s'", name, ty_str(C, v[i]->ty));
        if (v[i]->ty->kind == VEC) {
            if (vec && ty_lanes(v[i]->ty) != lanes) cc_error(C, t, "the arguments of '%s' have different sizes", name);
            lanes = ty_lanes(v[i]->ty);
            if (c == 'T' && !vec) kind = v[i]->ty->base->kind;
            if (c == 'T') vec = 1;
        } else if (c == 'T' && !vec) {
            if (kind && kind != v[i]->ty->kind) same = 0;
            if (v[i]->ty->kind > kind) kind = v[i]->ty->kind;
        }
    }
    if (!vec && !same && kind < INT) kind = INT;
    if (sig[0] == 'f' && !vec && kind < HALF) kind = FLOAT;
    if (sig[0] == 'n' && kind < INT && !vec) kind = INT;
    if (kind == BOOL) kind = INT;
    if ((sig[0] == 'f' && kind < HALF) || (sig[0] == 'i' && kind >= HALF) || (sig[0] == 'n' && kind != INT && kind != UINT)) cc_error(C, t, "'%s' cannot take '%s'", name, ty_str(C, C->base[kind]));
    if (kind == HALF && !bi_prelude(C, name, HALF, 0)) {
        for (i = 0; i < n; i++) if (sig[i + 2] == 'T') v[i] = bi_as(C, v[i]->tok, v[i], FLOAT);
        r = bi_elem(C, t, name, sig, v, n);
        return sig[1] == 'T' ? bi_as(C, t, r, HALF) : sig[1] == 'R' && lanes > 1 ? bi_as(C, t, r, SHORT) : r;
    }
    T = lanes > 1 ? ty_vec(C, kind, lanes) : C->base[kind];
    r = bi_node(C, t, B_ELEM, T, NULL);
    for (i = 0; i < n; i++) {
        Type *want = T;
        switch (sig[i + 2]) {
        case 'I': want = ty_like(C, T, INT); break;
        case 'V': want = ty_like(C, T, ty_intof(kind, 1)); break;
        case 'C': {
            int k = ty_elem(v[i]->ty)->kind;
            if (lanes == 1) { want = v[i]->ty; if (!ty_isint(want)) cc_error(C, v[i]->tok, "'select' needs an integer here"); v[i] = nd_cond(C, v[i]->tok, v[i]); want = v[i]->ty; break; }
            if (!ty_isint(C->base[k]) || ty_bits(C->base[k]) != ty_bits(C->base[kind]) || v[i]->ty->kind != VEC) cc_error(C, v[i]->tok, "'select' cannot take '%s' here", ty_str(C, v[i]->ty));
            want = ty_vec(C, ty_intof(kind, 0), lanes);
            v[i] = nd_new(C, N_BITS, v[i]->tok, want, v[i], NULL);
            break;
        }
        case 'P': case 'Q': {
            Type *p = sig[i + 2] == 'P' ? T : ty_like(C, T, INT);
            if (!ty_same(v[i]->ty->base, p, 0)) cc_error(C, v[i]->tok, "'%s' needs a pointer to '%s', not '%s'", name, ty_str(C, p), ty_str(C, v[i]->ty));
            if (v[i]->ty->base->as == RH_CONSTANT || v[i]->ty->base->q & Q_CONST) cc_error(C, v[i]->tok, "'%s' cannot write to constant memory", name);
            continue;
        }
        }
        v[i] = nd_conv(C, v[i]->tok, v[i], want, "argument");
    }
    r->a = bi_list(C, v, n);
    r->label = kind; /* that of T */
    switch (sig[1]) {
    case 'I': r->ty = ty_like(C, T, INT); break;
    case 'R': r->ty = lanes > 1 ? ty_vec(C, ty_intof(kind, 0), lanes) : C->base[INT]; r->post = lanes > 1; break;
    case 'U': r->ty = ty_like(C, T, ty_intof(kind, 1)); break;
    case 'W':
        if (kind >= LONG) cc_error(C, t, "'%s' cannot take '%s'", name, ty_str(C, T));
        r->ty = ty_like(C, T, kind + 2);
        break;
    }
    if (!strcmp(name, "select") && lanes == 1) { /* like ?:, where a vector would look at the sign */
        Node *q = nd_new(C, N_COND, t, T, v[1], v[0]);
        q->c = v[2];
        return q;
    }
    bi_impl(C, r, name, kind);
    return r;
}

static Type *bi_pointee(CC *C, Tok *t, Node *p, int write) { /* checks a pointer argument */
    if (p->ty->kind != PTR) cc_error(C, t, "'%s' needs a pointer, not '%s'", t->id->s, ty_str(C, p->ty));
    if (write && (p->ty->base->q & Q_CONST || p->ty->base->as == RH_CONSTANT)) cc_error(C, t, "'%s' cannot write to constant memory", t->id->s);
    return p->ty->base;
}

static int bi_string(CC *C, Node *n) { /* the index of a string literal among the strings of the module */
    int g;
    while (n->op == N_DECAY || n->op == N_CAST) n = n->a;
    if (n->op == N_STR) g = (int)n->i;
    else if (n->op == N_VAR && n->sym->global && n->ty->kind == ARRAY && n->ty->base->kind == CHAR) g = n->sym->global - 1;
    else return -1;
    GROW(C->str, C->nstr, C->cstr);
    C->str[C->nstr].s = C->glob[g].data;
    C->str[C->nstr].len = (int)strlen(C->glob[g].data);
    return C->nstr++;
}

/* ---- images ---- */

static const char *const image_names[] = {"image1d_t", "image1d_array_t", "image1d_buffer_t", "image2d_t", "image2d_array_t", "image2d_depth_t", "image2d_array_depth_t", "image3d_t"};
enum { K1D, K1DA, K1DB, K2D, K2DA, K2DD, K2DAD, K3D };
static int bi_image(const Type *t) { int i; for (i = 0; strcmp(image_names[i], t->base->rec->tag->s + 5); i++) {} return i; }

static Node *bi_four(CC *C, Tok *t, Node *v, int kind) { /* a vector of 4, with 0 for what is not there */
    int n = ty_lanes(v->ty);
    Node *l, **end;
    v = nd_conv(C, t, v, n == 1 ? C->base[kind] : ty_vec(C, kind, n), "argument");
    if (n == 4) return v;
    l = nd_new(C, N_VECLIT, t, ty_vec(C, kind, 4), NULL, NULL);
    l->a = NEW(C, Node); *l->a = *v; l->a->next = NULL;
    for (end = &l->a->next; n < 4; n++, end = &(*end)->next) { Node *z = nd_conv(C, t, nd_int(C, t, C->base[INT], 0), C->base[kind], "argument"); *end = NEW(C, Node); **end = *z; (*end)->next = NULL; }
    return l;
}

static Node *bi_imagecall(CC *C, Tok *t, Node **v, int nargs, int op) {
    static const uint8_t lanes[] = {1, 2, 1, 2, 4, 2, 4, 4};
    static const char *const fn[] = {"__rh_read_imagef", "__rh_read_imageui", "__rh_read_imageui", "__rh_write_imagef", "__rh_write_imagei", "__rh_write_imageui"};
    char name[64];
    Node *w[4], *n;
    int kind, k, depth, c, want;
    Sym *s;
    if (!nargs || !ty_isimage(v[0]->ty)) cc_error(C, t, "'%s' needs an image", t->id->s);
    kind = bi_image(v[0]->ty);
    depth = kind == K2DD || kind == K2DAD;
    k = depth ? kind - 2 : kind;
    if (op >= 6) {
        bi_count(C, t, nargs, 1);
        if ((!strcmp(t->id->s, "get_image_height") && k < K2D) || (!strcmp(t->id->s, "get_image_depth") && k != K3D) || (!strcmp(t->id->s, "get_image_array_size") && k != K1DA && k != K2DA) || (op == 7 && k < K2D)) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
        sprintf(name, "__rh_%s", t->id->s);
        s = bi_lazy(C, cc_id(C, name));
        w[0] = nd_ccast(C, t, s->ty->params->ty, v[0]);
        n = px_call(C, t, s, bi_list(C, w, 1), 1);
        if (op == 7 && k != K3D) { Node *q = nd_new(C, N_SWZ, t, ty_vec(C, INT, 2), n, NULL); q->swz[1] = 1; return q; }
        return n;
    }
    if (op >= 3 || nargs != 2) bi_count(C, t, nargs, 3);
    if (depth && op != 0 && op != 3) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
    if (nargs == 3 && op < 3 && kind == K1DB) cc_error(C, t, "an image1d_buffer_t is read without a sampler");
    n = op < 3 ? v[nargs - 1] : v[1];
    want = lanes[kind];
    c = ty_elem(n->ty)->kind;
    if (ty_lanes(n->ty) != want || (n->ty->kind != VEC && !ty_isarith(n->ty)) || (c >= FLOAT && (op >= 3 || nargs == 2)) || c == HALF || c == DOUBLE) cc_error(C, t, "'%s' cannot use '%s' as coordinates for '%s'", t->id->s, ty_str(C, n->ty), ty_str(C, v[0]->ty));
    w[1] = nd_int(C, t, C->base[INT], k);
    if (op < 3) {
        w[2] = nargs == 3 ? v[1] : nd_int(C, t, C->base[UINT], 0);
        w[3] = bi_four(C, t, n, c == FLOAT ? FLOAT : INT);
    } else {
        w[2] = bi_four(C, t, n, INT);
        c = op == 3 ? FLOAT : op == 4 ? INT : UINT;
        if (!depth && ty_isarith(v[2]->ty)) v[2] = nd_conv(C, t, v[2], ty_vec(C, c, 4), "argument"); /* as in an assignment */
        if (ty_lanes(v[2]->ty) != (depth ? 1 : 4)) cc_error(C, t, "'%s' cannot write '%s' to '%s'", t->id->s, ty_str(C, v[2]->ty), ty_str(C, v[0]->ty));
        w[3] = bi_four(C, t, v[2], c);
    }
    sprintf(name, "%s%s", fn[op], op >= 3 ? "" : c == FLOAT ? "_f" : "_i");
    s = bi_lazy(C, cc_id(C, name));
    w[0] = nd_ccast(C, t, s->ty->params->ty, v[0]);
    n = px_call(C, t, s, bi_list(C, w, 4), 4);
    if (op == 1) return nd_new(C, N_BITS, t, ty_vec(C, INT, 4), n, NULL);
    if (depth && op == 0) return nd_new(C, N_SWZ, t, C->base[FLOAT], n, NULL);
    return n;
}

static Node *bi_call(CC *C, Tok *t, Node *args, int nargs) {
    int i, idx = bi_find(C, t->id), kind;
    Node *v[64], *n, *a;
    Type *ty;
    BName b;
    const char *sig = "";
    if (nargs > 64) cc_error(C, t, "too many arguments");
    for (i = 0, a = args; a; a = a->next) v[i++] = a;
    if (idx > 0) { kind = builtins[idx - 1].kind; sig = builtins[idx - 1].sig; } else { kind = bn_parse(t->id->s, &b); if (kind && b.kind == DOUBLE && C->o->no_double && !C->inprelude) cc_error(C, t, "this device has no double"); }
    if (kind == B_ELEM) return bi_elem(C, t, t->id->s, sig, v, nargs);
    for (i = 0; i < nargs; i++) v[i] = nd_rval(C, v[i]);
    switch (kind) {
    case B_AS:
        bi_count(C, t, nargs, 1);
        ty = b.len > 1 ? ty_vec(C, b.kind, b.len) : C->base[b.kind];
        if (v[0]->ty->kind != VEC && !ty_isarith(v[0]->ty)) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
        if (ty_size(C, t, ty) != ty_size(C, t, v[0]->ty)) cc_error(C, t, "'%s' and '%s' differ in size", ty_str(C, v[0]->ty), ty_str(C, ty));
        return nd_new(C, N_BITS, t, ty, v[0], NULL);
    case B_CONVERT:
        bi_count(C, t, nargs, 1);
        ty = b.len > 1 ? ty_vec(C, b.kind, b.len) : C->base[b.kind];
        if ((v[0]->ty->kind != VEC && !ty_isarith(v[0]->ty)) || ty_lanes(v[0]->ty) != b.len) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
        if (b.sat && b.kind >= FLOAT) cc_error(C, t, "only a conversion to an integer can saturate");
        n = nd_new(C, N_CONVERT, t, ty, v[0], NULL);
        n->sat = (uint8_t)b.sat;
        n->rnd = (uint8_t)b.rnd;
        return n;
    case B_NAN:
        bi_count(C, t, nargs, 1);
        kind = ty_elem(v[0]->ty)->kind;
        if (!ty_isint(ty_elem(v[0]->ty)) || kind < SHORT) cc_error(C, t, "'nan' cannot take '%s'", ty_str(C, v[0]->ty));
        a = nd_bin(C, t, O_OR, v[0], nd_int(C, t, C->base[ty_intof(kind, 1)], kind >= LONG ? (int64_t)0x7ff8000000000000 : kind >= INT ? 0x7fc00000 : 0x7e00));
        if (kind < INT) return nd_new(C, N_BITS, t, ty_like(C, v[0]->ty, HALF), bi_as(C, t, a, USHORT), NULL);
        return nd_new(C, N_BITS, t, ty_like(C, a->ty, kind >= LONG ? DOUBLE : FLOAT), a, NULL);
    case B_ANY: case B_ALL:
        bi_count(C, t, nargs, 1);
        if (!ty_isint(ty_elem(v[0]->ty))) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
        break;
    case B_GEOM: {
        Sym *s;
        int lanes = 1, half = 0;
        bi_count(C, t, nargs, sig[0] - '0');
        ty = v[0]->ty;
        if (nargs == 2 && v[1]->ty->kind == VEC) ty = v[1]->ty;
        if (ty->kind != VEC && !ty_isflo(ty)) ty = C->base[FLOAT];
        for (i = 0; i < nargs; i++) v[i] = nd_conv(C, t, v[i], ty, "argument");
        if (ty_elem(ty)->kind == HALF) { half = 1; ty = ty_like(C, ty, FLOAT); for (i = 0; i < nargs; i++) v[i] = bi_as(C, t, v[i], FLOAT); }
        lanes = ty_lanes(ty);
        s = ty_isflo(ty_elem(ty)) ? bi_prelude(C, t->id->s, ty_elem(ty)->kind, lanes) : NULL;
        if (!s) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, ty));
        n = px_call(C, t, s, bi_list(C, v, nargs), nargs);
        return half ? bi_as(C, t, n, HALF) : n;
    }
    case B_WI:
        bi_count(C, t, nargs, sig[0] - '0');
        if (nargs) v[0] = nd_conv(C, t, v[0], C->base[UINT], "argument");
        n = bi_node(C, t, B_WI, builtins[idx - 1].i == WI_DIM ? C->base[UINT] : C->t_size, bi_list(C, v, nargs));
        n->i = builtins[idx - 1].i;
        return n;
    case B_GROUP: { /* in group.cl; i: 0 a truth, 1 a number, 2 and 3 a number and which work-item */
        char name[64];
        int how = builtins[idx - 1].i;
        Sym *s;
        if (how != 2) bi_count(C, t, nargs, how == 3 ? 2 : 1);
        else if (nargs < 2 || nargs > 4) bi_count(C, t, nargs, 2);
        if (!ty_isarith(v[0]->ty)) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
        if (how && v[0]->ty->kind == HALF) { v[0] = bi_as(C, t, v[0], FLOAT); return bi_as(C, t, bi_call(C, t, bi_list(C, v, nargs), nargs), HALF); }
        ty = how == 0 || v[0]->ty->kind < INT ? C->base[INT] : v[0]->ty;
        v[0] = nd_conv(C, t, v[0], ty, "argument");
        if (how == 2) { for (i = 1; i < 4; i++) v[i] = i < nargs ? nd_conv(C, t, v[i], C->base[ULONG], "argument") : nd_int(C, t, C->base[ULONG], 0); nargs = 4; }
        if (how == 3) v[1] = nd_conv(C, t, v[1], C->base[UINT], "argument");
        if (C->o->waves && t->id->s[0] == 's') {
            const char *q = t->id->s + 10; /* after sub_group_ */
            n = bi_node(C, t, B_WAVE, ty, bi_list(C, v, nargs));
            n->i = how == 0 ? (q[1] == 'l' ? W_ALL : W_ANY) : how == 3 ? W_CAST : (strstr(q, "_add") ? W_ADD : strstr(q, "_min") ? W_MIN : W_MAX) + (strstr(q, "inclusive") ? W_INCLUSIVE : strstr(q, "exclusive") ? W_EXCLUSIVE : 0);
            return n;
        }
        sprintf(name, "wg_%s%s", how == 3 ? "sub" : "", strstr(t->id->s, "group_") + 6);
        if (!(s = bi_prelude(C, name, ty->kind, 0))) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, ty));
        n = px_call(C, t, s, bi_list(C, v, nargs), nargs);
        return t->id->s[0] == 's' ? nd_new(C, N_COMMA, t, n->ty, bi_node(C, t, B_SUBGROUP, C->base[UINT], NULL), n) : n;
    }
    case B_WAVE: n = bi_node(C, t, kind, C->base[UINT], NULL); n->i = builtins[idx - 1].i; return n;
    case B_SUBGROUP: return bi_node(C, t, kind, C->base[UINT], NULL); /* 0; the kernel uses sub-groups */
    case B_BARRIER: case B_FENCE:
        if (nargs != 2 || kind == B_FENCE) bi_count(C, t, nargs, 1);
        v[0] = nd_conv(C, t, v[0], C->base[UINT], "argument");
        n = bi_node(C, t, kind == B_BARRIER && C->o->waves && t->id->s[0] == 's' ? B_WAVE : kind, C->base[VOID], bi_list(C, v, 1));
        if (n->sub == B_WAVE) n->i = W_BARRIER;
        return n;
    case B_VLOAD: case B_VLOADH:
        bi_count(C, t, nargs, 2);
        v[0] = nd_conv(C, t, v[0], C->t_size, "argument");
        ty = bi_pointee(C, t, v[1], 0);
        if (kind == B_VLOADH ? ty->kind != HALF : !ty_isarith(ty)) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[1]->ty));
        i = kind == B_VLOADH ? FLOAT : ty->kind;
        n = bi_node(C, t, kind, b.len > 1 ? ty_vec(C, i, b.len) : C->base[i], bi_list(C, v, 2));
        n->label = b.aligned && b.len == 3 ? 4 : b.len; /* distance between vectors */
        return n;
    case B_VSTORE: case B_VSTOREH:
        bi_count(C, t, nargs, 3);
        v[1] = nd_conv(C, t, v[1], C->t_size, "argument");
        ty = bi_pointee(C, t, v[2], 1);
        if (kind == B_VSTOREH) {
            i = ty_elem(v[0]->ty)->kind;
            if (ty->kind != HALF || i < FLOAT) cc_error(C, t, "'%s' cannot store '%s' to '%s'", t->id->s, ty_str(C, v[0]->ty), ty_str(C, v[2]->ty));
        } else { i = ty->kind; if (!ty_isarith(ty)) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[2]->ty)); }
        v[0] = nd_conv(C, t, v[0], b.len > 1 ? ty_vec(C, i, b.len) : C->base[i], "argument");
        n = bi_node(C, t, kind, C->base[VOID], bi_list(C, v, 3));
        n->label = b.aligned && b.len == 3 ? 4 : b.len;
        n->i = b.rnd ? b.rnd : RND_RTE;
        if (kind == B_VSTOREH) n->sym = bi_prelude(C, "f2h", i, 0);
        return n;
    case B_ATOMIC: {
        int k, op = builtins[idx - 1].i;
        bi_count(C, t, nargs, 1 + sig[0] - '0');
        ty = bi_pointee(C, t, v[0], 1);
        k = ty->kind;
        if (!(k == INT || k == UINT || k == LONG || k == ULONG || (k == FLOAT && op == AT_XCHG)) || ty->as == RH_PRIVATE) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
        for (i = 1; i < nargs; i++) v[i] = nd_conv(C, t, v[i], ty_plain(C, ty), "argument");
        if (nargs == 1) v[nargs++] = nd_int(C, t, ty_plain(C, ty), 1);
        n = bi_node(C, t, kind, ty_plain(C, ty), bi_list(C, v, nargs));
        n->i = op;
        return n;
    }
    case B_ATOMIC2: { /* n->hi: 1 if there is more to it than the atomic operation, n->label: the type is atomic_flag */
        int k, op = builtins[idx - 1].i, want = 1 + sig[0] - '0', flag = !strncmp(t->id->s, "atomic_flag", 11), relaxed = 0, order = want + (op == AT_CMPXCHG);
        if (op == AT_FENCE) {
            bi_count(C, t, nargs, 3);
            n = bi_node(C, t, B_FENCE, C->base[VOID], nd_conv(C, t, v[0], C->base[UINT], "argument"));
            return n;
        }
        if (sig[1] == 'e') {
            if (nargs != order + 1 && nargs != order + 2) bi_count(C, t, nargs, order + 1);
            relaxed = v[want]->op == N_ICONST && !v[want]->i && (op != AT_CMPXCHG || (v[order]->op == N_ICONST && !v[order]->i));
        } else { bi_count(C, t, nargs, want); relaxed = sig[1] == 'i'; }
        ty = bi_pointee(C, t, v[0], op != AT_LOAD);
        k = ty->kind;
        if (!(k == INT || k == UINT || k == LONG || k == ULONG || ((k == FLOAT || k == DOUBLE) && (op < AT_AND ? op != AT_CAS : op >= AT_LOAD))) || (ty->as == RH_PRIVATE && sig[1] != 'i')) cc_error(C, t, "'%s' cannot take '%s'", t->id->s, ty_str(C, v[0]->ty));
        if (want == 3 && (v[1]->ty->kind != PTR || !ty_same(ty_plain(C, v[1]->ty->base), ty_plain(C, ty), 0) || v[1]->ty->base->as == RH_CONSTANT)) cc_error(C, t, "'%s' needs a pointer to '%s' here, not '%s'", t->id->s, ty_str(C, ty_plain(C, ty)), ty_str(C, v[1]->ty));
        for (i = want == 3 ? 2 : 1; i < want; i++) v[i] = nd_conv(C, t, v[i], ty_plain(C, ty), "argument");
        if (flag) v[want++] = nd_int(C, t, ty_plain(C, ty), op == AT_XCHG);
        n = bi_node(C, t, kind, op == AT_STORE ? C->base[VOID] : flag || op == AT_CMPXCHG ? C->base[INT] : ty_plain(C, ty), bi_list(C, v, want));
        n->i = op;
        n->hi = !relaxed;
        return n;
    }
    case B_COPY: case B_SCOPY:
        bi_count(C, t, nargs, kind == B_COPY ? 4 : 5);
        ty = bi_pointee(C, t, v[0], 1);
        if (!ty_same(ty, bi_pointee(C, t, v[1], 0), 0)) cc_error(C, t, "'%s' copies between different types", t->id->s);
        if (ty->as == v[1]->ty->base->as || ty->as == RH_PRIVATE || v[1]->ty->base->as == RH_PRIVATE) cc_error(C, t, "'%s' copies between local and global memory", t->id->s);
        for (i = 2; i < nargs; i++) v[i] = nd_conv(C, t, v[i], C->t_size, "argument");
        n = bi_node(C, t, kind, C->t_size, bi_list(C, v, nargs));
        n->i = ty_size(C, t, ty);
        n->label = ty_align(C, t, ty);
        return n;
    case B_WAIT: bi_count(C, t, nargs, 2); return bi_node(C, t, kind, C->base[VOID], bi_list(C, v, 2));
    case B_PREFETCH: bi_count(C, t, nargs, 2); return bi_node(C, t, kind, C->base[VOID], bi_list(C, v, 2));
    case B_SHUFFLE: case B_SHUFFLE2: {
        Type *m = v[nargs ? nargs - 1 : 0] ? v[nargs - 1]->ty : NULL;
        bi_count(C, t, nargs, kind == B_SHUFFLE ? 2 : 3);
        ty = v[0]->ty;
        if (ty->kind != VEC || m->kind != VEC || !ty_isint(m->base) || ty_bits(m->base) != ty_bits(ty->base) || (nargs == 3 && !ty_same(ty, v[1]->ty, 0))) cc_error(C, t, "invalid arguments for '%s'", t->id->s);
        return bi_node(C, t, kind, ty_vec(C, ty->base->kind, (int)m->len), bi_list(C, v, nargs));
    }
    case B_IMAGE:
        i = builtins[idx - 1].i;
        if (i == 9 && nargs == 3) v[2] = bi_as(C, t, v[2], FLOAT);
        n = bi_imagecall(C, t, v, nargs, i == 8 ? 0 : i == 9 ? 3 : i);
        return i == 8 ? bi_as(C, t, n, HALF) : n;
    case B_DUAL: /* (x, dx, k) or (y, k), see dual.c */
        if (!C->dual) { C->wantdual = 1; longjmp(C->err, 1); }
        i = builtins[idx - 1].i;
        bi_count(C, t, nargs, 3 - i);
        ty = ty_plain(C, v[0]->ty);
        if (ty_elem(ty)->kind != FLOAT && ty_elem(ty)->kind != DOUBLE) cc_error(C, t, "%s takes float or double numbers, not %s", t->id->s, ty_str(C, ty));
        if (v[2 - i]->op != N_ICONST || v[2 - i]->i < 0 || v[2 - i]->i > 63) cc_error(C, t, "the direction of a derivative has to be a constant from 0 to 63");
        if (!i) v[1] = nd_conv(C, t, v[1], ty, "argument");
        n = bi_node(C, t, kind, ty, bi_list(C, v, 2 - i));
        n->i = i; n->label = (int)v[2 - i]->i;
        return n;
    case B_PRINTF:
        if (!nargs || (i = bi_string(C, v[0])) < 0) cc_error(C, t, "the format must be a string literal");
        n = bi_node(C, t, kind, C->base[INT], NULL);
        n->i = i;
        for (i = 1; i < nargs; i++) {
            Type *y = v[i]->ty;
            int s;
            if (ty_elem(y)->kind == HALF) { v[i] = bi_as(C, t, v[i], FLOAT); y = v[i]->ty; }
            if ((s = y->kind == PTR ? bi_string(C, v[i]) : -1) >= 0) v[i] = nd_int(C, t, C->base[LONG], s);
            else if (ty_isint(y)) v[i] = nd_cast(C, t, nd_promote(C, v[i]), C->base[ty_isuns(nd_promote(C, v[i])->ty->kind) ? ULONG : LONG]);
            else if (ty_elem(y)->kind == FLOAT && C->o->no_double) { Node *x = NEW(C, Node); *x = *v[i]; x->next = NULL; v[i] = px_call(C, t, bi_prelude(C, "widen", FLOAT, ty_lanes(y)), x, 1); }
            else if (ty_isflo(y)) v[i] = nd_cast(C, t, v[i], C->base[DOUBLE]);
            else if (y->kind != PTR && y->kind != VEC) cc_error(C, t, "'printf' cannot take '%s'", ty_str(C, y));
        }
        n->a = bi_list(C, v + 1, nargs - 1);
        return n;
    }
    return bi_node(C, t, kind, C->base[INT], bi_list(C, v, nargs));
}
