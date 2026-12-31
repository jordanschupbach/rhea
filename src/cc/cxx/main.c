/* A C++ source file: the state of the parser, and what is left to do at the end of the file. */

static const char cxx_defs[] =
    "#undef __STDC_VERSION__\n#undef __GNUC_STDC_INLINE__\n#define __cplusplus 201703L\n#undef __GNUC__\n#undef __GNUC_MINOR__\n#define __GNUC__ 9\n#define __GNUC_MINOR__ 1\n#define __GNUG__ 9\n#define _GNU_SOURCE 1\n#define __EXCEPTIONS 1\n#define __GXX_RTTI 1\n#define __GXX_WEAK__ 1\n#define __GXX_ABI_VERSION 1016\n#define __GXX_EXPERIMENTAL_CXX0X__ 1\n#define __STDCPP_THREADS__ 1\n#define __GLIBCXX_TYPE_INT_N_0 __int128\n#define __GLIBCXX_BITSIZE_INT_N_0 128\n#define __has_cpp_attribute(x) 0\n#undef __has_builtin\n#define __has_builtin(x) __rhea_has_##x\n#define __STDCPP_DEFAULT_NEW_ALIGNMENT__ 16UL\n"
    "#define __cpp_rtti 199711L\n#define __cpp_aligned_new 201606L\n#define __cpp_exceptions 199711L\n#define __cpp_unicode_characters 201411L\n#define __cpp_raw_strings 200710L\n#define __cpp_unicode_literals 200710L\n#define __cpp_user_defined_literals 200809L\n#define __cpp_lambdas 200907L\n#define __cpp_range_based_for 201603L\n#define __cpp_static_assert 201411L\n"
    "#define __cpp_decltype 200707L\n#define __cpp_attributes 200809L\n#define __cpp_rvalue_reference 200610L\n#define __cpp_rvalue_references 200610L\n#define __cpp_variadic_templates 200704L\n#define __cpp_initializer_lists 200806L\n#define __cpp_delegating_constructors 200604L\n#define __cpp_nsdmi 200809L\n#define __cpp_inheriting_constructors 201511L\n#define __cpp_ref_qualifiers 200710L\n#define __cpp_alias_templates 200704L\n"
    "#define __cpp_return_type_deduction 201304L\n#define __cpp_init_captures 201304L\n#define __cpp_generic_lambdas 201304L\n#define __cpp_constexpr 201603L\n#define __cpp_decltype_auto 201304L\n#define __cpp_aggregate_nsdmi 201304L\n#define __cpp_variable_templates 201304L\n#define __cpp_digit_separators 201309L\n#define __cpp_binary_literals 201304L\n#define __cpp_sized_deallocation 201309L\n"
    "#define __cpp_fold_expressions 201603L\n#define __cpp_nontype_template_args 201411L\n#define __cpp_if_constexpr 201606L\n#define __cpp_capture_star_this 201603L\n#define __cpp_inline_variables 201606L\n#define __cpp_aggregate_bases 201603L\n#define __cpp_noexcept_function_type 201510L\n#define __cpp_structured_bindings 201606L\n#define __cpp_template_auto 201606L\n#define __cpp_deduction_guides 201703L\n#define __cpp_threadsafe_static_init 200806L\n#define __cpp_namespace_attributes 201411L\n#define __cpp_enumerator_attributes 201411L\n#define __cpp_nested_namespace_definitions 201411L\n#define __cpp_guaranteed_copy_elision 201606L\n#define __cpp_hex_float 201603L\n";

static const char *cx_defs(CC *C) { /* and what __has_builtin says */
    static const char *const more[] = {"__underlying_type", "__make_integer_seq", "__builtin_addressof", "__builtin_launder", "__builtin_is_constant_evaluated", "__builtin_add_overflow", "__builtin_sub_overflow", "__builtin_mul_overflow", "__builtin_unreachable", "__builtin_expect", "__builtin_memcpy", "__builtin_memmove", "__builtin_memcmp", "__builtin_strlen", "__builtin_toupper", "__builtin_sprintf"};
    Buf b = {0};
    size_t i;
    char *s;
    buf_put(&b, cxx_defs, strlen(cxx_defs));
    for (i = 0; i < sizeof tr_name / sizeof *tr_name; i++) buf_f(&b, "#define __rhea_has___%s 1\n", tr_name[i]);
    for (i = 0; i < sizeof more / sizeof *more; i++) buf_f(&b, "#define __rhea_has_%s 1\n", more[i]);
    s = cc_strn(C, b.p, b.n);
    free(b.p);
    return s;
}

static Cxx *cx_new_(CC *C) {
    Cxx *X = NEW(C, Cxx);
    int i;
    Field *a, *b;
    X->C = C;
    X->t_null = xt_new(X, XT_NULL, PTR, C->base[VOID]);
    X->t_schar = xt_new(X, XT_SCHAR, CHAR, NULL);
    X->t_llong = xt_new(X, XT_LLONG, LONG, NULL);
    X->t_ullong = xt_new(X, XT_LLONG, ULONG, NULL);
    X->t_wchar = xt_new(X, XT_WCHAR, INT, NULL);
    X->t_c8 = xt_new(X, XT_C8, UCHAR, NULL);
    X->t_c16 = xt_new(X, XT_C16, USHORT, NULL);
    X->t_c32 = xt_new(X, XT_C32, UINT, NULL);
    X->t_auto = xt_new(X, XT_AUTO, VOID, NULL);
    X->t_dauto = xt_new(X, XT_AUTO, VOID, NULL);
    X->t_dauto->len = 1;
    a = NEW(C, Field); b = NEW(C, Field); /* pointers to member functions: the function, or 1 + its place in the virtual table; what is added to "this" */
    a->ty = b->ty = C->base[LONG];
    a->name = cc_id(C, "ptr"); b->name = cc_id(C, "adj");
    b->off = 8; a->next = b;
    X->mfnrec.fields = a; X->mfnrec.size = 16; X->mfnrec.align = 8; X->mfnrec.complete = 1;
    X->i_ctor = cc_id(C, "constructor:"); X->i_dtor = cc_id(C, "destructor:"); X->i_conv = cc_id(C, "conversion:");
    X->i_this = cc_id(C, "this"); X->i_std = cc_id(C, "std"); X->i_final = cc_id(C, "final"); X->i_override = cc_id(C, "override");
    for (i = 0; i < OPS; i++) { char s[24]; snprintf(s, sizeof s, i < 4 ? "operator %s" : "operator%s", opnames[i]); X->i_op[i] = cc_id(C, s); }
    X->initend = &X->inits; X->tlsend = &X->tlsinits;
    X->global = sc_new(X, SC_NS, NULL, NULL);
    X->globald = d_new(X, D_NS, NULL, NULL, NULL);
    X->globald->sc = X->global;
    X->sc = X->global;
    { /* namespace std is there from the start */
        Decl *d = d_new(X, D_NS, X->i_std, NULL, NULL);
        d->sc = sc_new(X, SC_NS, X->global, d);
        sc_add(X, X->global, d);
        X->std = d->sc;
    }
    { /* template <template <class T, T...> class S, class T, T N> using __make_integer_seq = S<T, 0 .. N - 1>, see cx_tid */
        Decl *d = d_new(X, D_TMPL, cc_id(C, "__make_integer_seq"), NULL, NULL);
        d->sub = D_USING; d->t = NEW(C, Tmpl);
        d->t->sc = X->global;
        sc_add(X, X->global, d);
    }
    return X;
}

static void cx_finish(Cxx *X) { /* everything that is used, until nothing new turns up */
    XC;
    int nv = 0, again = 1;
    while (again) {
        TInfo *i;
        again = 0;
        while (X->done < X->ntodo) {
            Decl *f = X->todo[X->done++];
            again = 1;
            if (!f->body && !f->inherited) cx_defineinst(X, f);
            if (f->defined || f->busy || (!f->body && !FN_MADEUP(f)) || f->isdeleted) continue;
            cx_funcbody(X, f);
        }
        for (; nv < X->nvtabs; nv++) { vt_emit(X, X->vtabs[nv]); again = 1; }
        for (i = X->tinfo; i; i = i->next) if (!i->done) { ti_emit(X, i); again = 1; }
    }
    cx_tlsfinish(X);
    if (X->inits) { /* the values that are calculated when the program starts */
        Sym *s = sym_new(C, SY_FUNC, C->t, ty_new(C, FUNC, C->base[VOID]));
        s->name = cc_id(C, "_GLOBAL__I_a"); s->asmname = s->name->s;
        s->prelude = 0; s->isstatic = s->external = s->start = 1;
        s->body = nd_new(C, S_BLOCK, C->t, NULL, X->inits, NULL);
        *C->funcend = s; C->funcend = &s->next;
    }
}

static void cx_program(CC *C) { /* reads the file */
    Cxx *X;
    cx_keywords(C);
    X = cx_new_(C);
    cx_read(X);
    C->cx = X;
    cx_opnews(X);
    cx_typedef(X, X->global, C->t, cc_id(C, "__int128_t"), C->base[INT128]);
    cx_typedef(X, X->global, C->t, cc_id(C, "__uint128_t"), C->base[UINT128]);
    while (C->t->k != T_EOF) cx_toplevel(X);
    cx_finish(X);
}
