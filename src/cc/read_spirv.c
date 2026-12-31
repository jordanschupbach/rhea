/* SPIR-V as input: a module for OpenCL becomes OpenCL C, which then goes the way of any other source. Every
   number of the module is a variable _vN; blocks are labels and goto. SPIR-V has no signs: all integers are
   unsigned here, and what needs a sign casts. The text is only for our own compiler: it starts with SR_MARK,
   which allows __local variables outside of functions. */

enum { /* instructions, by their number */
    Si_Undef = 1, Si_Name = 5, Si_ExtInstImport = 11, Si_ExtInst, Si_MemoryModel = 14, Si_EntryPoint, Si_ExecutionMode, Si_Capability, Si_TypeVoid = 19, Si_TypeBool,
    Si_TypeInt, Si_TypeFloat, Si_TypeVector, Si_TypeImage = 25, Si_TypeSampler, Si_TypeSampledImage, Si_TypeArray, Si_TypeStruct = 30, Si_TypeOpaque, Si_TypePointer,
    Si_TypeFunction, Si_TypeEvent, Si_TypeForwardPointer = 39, Si_ConstantTrue = 41, Si_ConstantFalse, Si_Constant, Si_ConstantComposite, Si_ConstantSampler, Si_ConstantNull,
    Si_SpecConstantTrue = 48, Si_SpecConstantFalse, Si_SpecConstant, Si_SpecConstantComposite, Si_SpecConstantOp, Si_Function = 54, Si_FunctionParameter, Si_FunctionEnd,
    Si_FunctionCall, Si_Variable = 59, Si_Load = 61, Si_Store, Si_CopyMemory, Si_CopyMemorySized, Si_AccessChain, Si_InBoundsAccessChain, Si_PtrAccessChain,
    Si_InBoundsPtrAccessChain = 70, Si_Decorate, Si_MemberDecorate, Si_DecorationGroup, Si_GroupDecorate, Si_VectorExtractDynamic = 77, Si_VectorInsertDynamic,
    Si_VectorShuffle, Si_CompositeConstruct, Si_CompositeExtract, Si_CompositeInsert, Si_CopyObject, Si_SampledImage = 86, Si_ImageSampleExplicitLod = 88, Si_ImageFetch = 95,
    Si_ImageRead = 98, Si_ImageWrite, Si_ImageQueryFormat = 101, Si_ImageQueryOrder, Si_ImageQuerySizeLod, Si_ImageQuerySize, Si_ConvertFToU = 109, Si_ConvertFToS, Si_ConvertSToF,
    Si_ConvertUToF, Si_UConvert, Si_SConvert, Si_FConvert, Si_ConvertPtrToU = 117, Si_SatConvertSToU, Si_SatConvertUToS, Si_ConvertUToPtr, Si_Bitcast = 124, Si_SNegate = 126, Si_FNegate,
    Si_IAdd, Si_FAdd, Si_ISub, Si_FSub, Si_IMul, Si_FMul, Si_UDiv, Si_SDiv, Si_FDiv, Si_UMod, Si_SRem, Si_SMod, Si_FRem, Si_FMod, Si_VectorTimesScalar, Si_Dot = 148, Si_IAddCarry,
    Si_ISubBorrow, Si_UMulExtended, Si_SMulExtended, Si_Any = 154, Si_All, Si_IsNan, Si_IsInf, Si_IsFinite, Si_IsNormal, Si_SignBitSet, Si_LessOrGreater, Si_Ordered, Si_Unordered,
    Si_LogicalEqual, Si_LogicalNotEqual, Si_LogicalOr, Si_LogicalAnd, Si_LogicalNot, Si_Select, Si_IEqual, Si_INotEqual, Si_UGreaterThan, Si_SGreaterThan, Si_UGreaterThanEqual,
    Si_SGreaterThanEqual, Si_ULessThan, Si_SLessThan, Si_ULessThanEqual, Si_SLessThanEqual, Si_FOrdEqual, Si_FUnordEqual, Si_FOrdNotEqual, Si_FUnordNotEqual, Si_FOrdLessThan,
    Si_FUnordLessThan, Si_FOrdGreaterThan, Si_FUnordGreaterThan, Si_FOrdLessThanEqual, Si_FUnordLessThanEqual, Si_FOrdGreaterThanEqual, Si_FUnordGreaterThanEqual,
    Si_ShiftRightLogical = 194, Si_ShiftRightArithmetic, Si_ShiftLeftLogical, Si_BitwiseOr, Si_BitwiseXor, Si_BitwiseAnd, Si_Not, Si_BitCount = 205, Si_ControlBarrier = 224,
    Si_MemoryBarrier, Si_AtomicLoad = 227, Si_AtomicStore, Si_AtomicExchange, Si_AtomicCompareExchange, Si_AtomicCompareExchangeWeak, Si_AtomicIIncrement, Si_AtomicIDecrement,
    Si_AtomicIAdd, Si_AtomicISub, Si_AtomicSMin, Si_AtomicUMin, Si_AtomicSMax, Si_AtomicUMax, Si_AtomicAnd, Si_AtomicOr, Si_AtomicXor, Si_Phi = 245, Si_LoopMerge, Si_SelectionMerge,
    Si_Label, Si_Branch, Si_BranchConditional, Si_Switch, Si_Return = 253, Si_ReturnValue, Si_Unreachable, Si_LifetimeStart, Si_LifetimeStop, Si_GroupAsyncCopy = 259,
    Si_GroupWaitEvents, Si_GroupAll, Si_GroupAny, Si_GroupBroadcast, Si_GroupIAdd, Si_GroupFAdd, Si_GroupFMin, Si_GroupUMin, Si_GroupSMin, Si_GroupFMax, Si_GroupUMax, Si_GroupSMax,
    Si_AtomicFlagTestAndSet = 318, Si_AtomicFlagClear, Si_SizeOf = 321, Si_ExecutionModeId = 331, Si_CopyLogical = 400, Si_PtrEqual, Si_PtrNotEqual, Si_PtrDiff,
    Si_AssumeTrue = 5630, Si_Expect
};
enum { SS_UNIFORMCONSTANT, SS_INPUT, SS_WORKGROUP = 4, SS_CROSSWORKGROUP, SS_FUNCTION = 7 };

typedef struct {
    const uint32_t *w;     /* the instruction that defines it, or NULL */
    const char *name;      /* from OpName */
    const char *link;      /* the name for others */
    int linktype;          /* 1 export, 2 import, 3 once */
    int builtin, spec;     /* + 1 */
    int align, round;      /* round: + 1 */
    uint8_t sat, packed, byval, vol, state, seen;
} SrId;
typedef struct { uint32_t fn; const char *name; int reqd[3], hint[3]; const char *veclen; } SrEntry;
typedef struct {
    CC *C;
    uint32_t *code; size_t n;
    uint32_t bound;
    SrId *id;
    SrEntry *ent; int nent;
    uint32_t ocl, nonsem;  /* the sets of extended instructions */
    int nocontract, depth;
    rh_Spec *spec; int nspec;
    Buf types, protos, funcs, decl, body;
    uint32_t block;        /* the label of the current one */
} SR;

static void sr_error(SR *S, const char *fmt, ...) {
    char s[300];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    buf_f(&S->C->log, "error: SPIR-V: %s\n", s);
    longjmp(S->C->err, 1);
}

static const char *sf(SR *S, const char *fmt, ...) { /* a new string */
    va_list ap;
    char *p;
    int n;
    va_start(ap, fmt); n = vsnprintf(NULL, 0, fmt, ap); va_end(ap);
    if (n > 1 << 24) sr_error(S, "too large");
    p = cc_alloc(S->C, (size_t)n + 1);
    va_start(ap, fmt); vsnprintf(p, (size_t)n + 1, fmt, ap); va_end(ap);
    return p;
}

static int sr_len(const uint32_t *w) { return (int)(w[0] >> 16); }
static int sr_op(const uint32_t *w) { return (int)(w[0] & 65535); }
static uint32_t sr_w(SR *S, const uint32_t *w, int i) { if (i >= sr_len(w)) sr_error(S, "instruction %d is too short", sr_op(w)); return w[i]; }
static SrId *sr_id(SR *S, uint32_t id) { if (!id || id >= S->bound) sr_error(S, "the number %u is out of range", (unsigned)id); return &S->id[id]; }
static const uint32_t *sr_def(SR *S, uint32_t id) { SrId *i = sr_id(S, id); if (!i->w) sr_error(S, "the number %u is not defined", (unsigned)id); return i->w; }
static const char *sr_str(SR *S, const uint32_t *w, int i, int *end) { /* the text at word i; *end: the word after it */
    const char *s = (const char *)(w + i);
    size_t max = i < sr_len(w) ? (size_t)(sr_len(w) - i) * 4 : 0, n = 0;
    while (n < max && s[n]) n++;
    if (n == max) sr_error(S, "a text has no end");
    if (end) *end = i + (int)n / 4 + 1;
    return cc_strn(S->C, s, n);
}
static int sr_isname(SR *S, const char *s) { /* can be a name in OpenCL C */
    const char *p;
    if (!*s || pp_isdigit((unsigned char)*s) || cc_id(S->C, s)->kw) return 0;
    for (p = s; *p; p++) if (!pp_isid((unsigned char)*p) || *p == '$') return 0;
    return 1;
}

/* ---- types ---- */

static uint32_t sr_base(SR *S, uint32_t t) { const uint32_t *w = sr_def(S, t); return sr_op(w) == Si_TypeVector ? sr_w(S, w, 2) : t; }
static int sr_lanes(SR *S, uint32_t t) { const uint32_t *w = sr_def(S, t); return sr_op(w) == Si_TypeVector ? (int)sr_w(S, w, 3) : 1; }
static int sr_kind(SR *S, uint32_t t) { return sr_op(sr_def(S, sr_base(S, t))); }
static int sr_bits(SR *S, uint32_t t) { const uint32_t *w = sr_def(S, sr_base(S, t)); return sr_op(w) == Si_TypeInt || sr_op(w) == Si_TypeFloat ? (int)sr_w(S, w, 2) : sr_op(w) == Si_TypeBool ? 32 : 64; }
static const char *sr_as(SR *S, uint32_t sc) {
    switch (sc) {
    case SS_UNIFORMCONSTANT: return "__constant";
    case SS_WORKGROUP: return "__local";
    case SS_CROSSWORKGROUP: return "__global";
    case SS_INPUT: case SS_FUNCTION: return "__private";
    }
    sr_error(S, sc == 8 ? "generic pointers are not supported" : "storage class %u is not supported", (unsigned)sc);
    return "";
}

static const char *sr_num(SR *S, int bits, int sgn, int flo, int lanes) {
    const char *b = flo ? bits == 16 ? "half" : bits == 32 ? "float" : bits == 64 ? "double" : NULL : bits == 8 ? "char" : bits == 16 ? "short" : bits == 32 ? "int" : bits == 64 ? "long" : NULL;
    if (!b) sr_error(S, "numbers of %d bits are not supported", bits);
    if (lanes == 1) return sf(S, "%s%s", flo || sgn ? "" : "u", b);
    if (lanes != 2 && lanes != 3 && lanes != 4 && lanes != 8 && lanes != 16) sr_error(S, "vectors of %d numbers are not supported", lanes);
    return sf(S, "%s%s%d", flo || sgn ? "" : "u", b, lanes);
}

static const char *sr_type(SR *S, uint32_t t) { /* its name in C */
    const uint32_t *w = sr_def(S, t);
    switch (sr_op(w)) {
    case Si_TypeVoid: return "void";
    case Si_TypeBool: return "bool";
    case Si_TypeInt: return sr_num(S, (int)sr_w(S, w, 2), 0, 0, 1);
    case Si_TypeFloat: return sr_num(S, (int)sr_w(S, w, 2), 0, 1, 1);
    case Si_TypeVector: return sr_kind(S, t) == Si_TypeBool ? sr_num(S, 32, 1, 0, sr_lanes(S, t)) : sr_num(S, sr_bits(S, t), 0, sr_kind(S, t) == Si_TypeFloat, sr_lanes(S, t)); /* true is -1 in vectors */
    case Si_TypeSampler: return "sampler_t";
    case Si_TypeEvent: return "event_t";
    case Si_TypeImage: {
        static const char *const dims[] = {"1d", "2d", "3d"}, *const acc[] = {"read_only", "write_only", "read_write"};
        uint32_t d = sr_w(S, w, 3), a = sr_len(w) > 9 ? w[9] : 0;
        if ((d > 2 && d != 5) || sr_w(S, w, 6) || a > 2) sr_error(S, "this type of image is not supported");
        return sf(S, "%s image%s%s%s_t", acc[a], d == 5 ? "1d_buffer" : dims[d], sr_w(S, w, 5) ? "_array" : "", sr_w(S, w, 4) == 1 ? "_depth" : "");
    }
    case Si_TypePointer: case Si_TypeArray: case Si_TypeStruct: case Si_TypeOpaque: return sf(S, "_t%u", (unsigned)t);
    }
    sr_error(S, "type %d is not supported", sr_op(w));
    return "";
}

static const char *sr_stype(SR *S, uint32_t t) { return sr_kind(S, t) == Si_TypeInt ? sr_num(S, sr_bits(S, t), 1, 0, sr_lanes(S, t)) : sr_type(S, t); } /* with a sign */

static const char *sr_x(SR *S, uint32_t id, int init);
static int sr_align(SR *S, uint32_t t) { /* in bytes */
    const uint32_t *w = sr_def(S, t);
    int i, a = 1, n;
    switch (sr_op(w)) {
    case Si_TypeInt: case Si_TypeFloat: return (int)sr_w(S, w, 2) / 8;
    case Si_TypeVector: n = (int)sr_w(S, w, 3); return sr_bits(S, t) / 8 * (n == 3 ? 4 : n);
    case Si_TypeArray: return sr_align(S, sr_w(S, w, 2));
    case Si_TypeStruct:
        if (sr_id(S, t)->packed || S->depth > 50) return 1;
        S->depth++;
        for (i = 2; i < sr_len(w); i++) { int m = sr_align(S, w[i]); if (m > a) a = m; }
        S->depth--;
        return a;
    case Si_TypeBool: return 1;
    }
    return 8;
}

static void sr_pointer(SR *S, uint32_t t) { /* defines the type of a pointer */
    const uint32_t *w = sr_def(S, t);
    SrId *i = sr_id(S, t);
    if (i->state) return;
    i->state = 1;
    if (sr_op(sr_def(S, sr_w(S, w, 3))) == Si_TypeFunction) sr_error(S, "pointers to functions are not supported");
    buf_f(&S->types, "typedef %s %s *_t%u;\n", sr_as(S, sr_w(S, w, 2)), sr_type(S, w[3]), (unsigned)t);
}

static void sr_deftype(SR *S, uint32_t t) {
    const uint32_t *w = sr_def(S, t);
    int i;
    switch (sr_op(w)) {
    case Si_TypePointer: sr_pointer(S, t); break;
    case Si_TypeOpaque: buf_f(&S->types, "typedef struct _s%u _t%u;\n", (unsigned)t, (unsigned)t); break;
    case Si_TypeArray: buf_f(&S->types, "typedef struct { %s a[%s]; } _t%u;\n", sr_type(S, sr_w(S, w, 2)), sr_x(S, sr_w(S, w, 3), 0), (unsigned)t); break;
    case Si_TypeStruct:
        for (i = 2; i < sr_len(w); i++) if (sr_op(sr_def(S, w[i])) == Si_TypePointer) { /* it may be declared before what it points to */
            uint32_t to = sr_w(S, sr_def(S, w[i]), 3);
            if (!sr_id(S, w[i])->state && sr_op(sr_def(S, to)) == Si_TypeStruct && !sr_id(S, to)->state) { sr_id(S, to)->state = 1; buf_f(&S->types, "typedef struct _s%u _t%u;\n", (unsigned)to, (unsigned)to); }
            sr_pointer(S, w[i]);
        }
        if (!sr_id(S, t)->state) buf_f(&S->types, "typedef struct _s%u _t%u;\n", (unsigned)t, (unsigned)t);
        sr_id(S, t)->state = 1;
        buf_f(&S->types, "struct %s_s%u {", sr_id(S, t)->packed ? "__attribute__((packed)) " : "", (unsigned)t);
        for (i = 2; i < sr_len(w); i++) buf_f(&S->types, " %s m%d;", sr_type(S, w[i]), i - 2);
        buf_f(&S->types, "%s };\n", sr_len(w) == 2 ? " char none;" : "");
        break;
    default: break;
    }
}

/* ---- values ---- */

static uint32_t sr_typeof(SR *S, uint32_t id) { /* the type of a value */
    const uint32_t *w = sr_def(S, id);
    int op = sr_op(w);
    if ((op >= Si_TypeVoid && op <= Si_TypeForwardPointer) || op == Si_Label || op == Si_ExtInstImport || op == Si_DecorationGroup) sr_error(S, "the number %u is not a value", (unsigned)id);
    return sr_w(S, w, 1);
}
static const char *sr_expr(SR *S, uint32_t rt, uint32_t id, int op, const uint32_t *a, int n);
static uint64_t sr_int(SR *S, uint32_t id, int *ok) { /* the value of a constant */
    const uint32_t *w = sr_def(S, id);
    int op = sr_op(w), i;
    *ok = 1;
    if (op == Si_ConstantNull || op == Si_ConstantFalse) return 0;
    if (op == Si_ConstantTrue) return 1;
    if (op == Si_Constant || op == Si_SpecConstant) {
        uint64_t v = sr_w(S, w, 3);
        if (sr_len(w) > 4) v |= (uint64_t)w[4] << 32;
        if (sr_id(S, id)->spec) for (i = 0; i < S->nspec; i++) if (S->spec[i].id == (uint32_t)sr_id(S, id)->spec - 1 && S->spec[i].set) v = S->spec[i].value;
        return v;
    }
    *ok = 0;
    return 0;
}

static const char *sr_const(SR *S, uint32_t t, uint64_t v) { /* a number */
    int bits = sr_bits(S, t);
    const char *ty = sr_type(S, t);
    if (sr_kind(S, t) == Si_TypeFloat) {
        double d;
        if (bits == 64) memcpy(&d, &v, 8);
        else if (bits == 32) { float f; uint32_t u = (uint32_t)v; memcpy(&f, &u, 4); d = f; }
        else { sr_error(S, "calculating with half is not supported"); return ""; }
        if (d != d || d - d != 0) return bits == 64 ? sf(S, "as_double(0x%llxul)", (unsigned long long)v) : sf(S, "as_float(0x%xu)", (unsigned)v);
        return sf(S, bits == 64 ? "(%a)" : "(%af)", d);
    }
    if (sr_kind(S, t) != Si_TypeInt) sr_error(S, "a constant that is not a number");
    if (bits < 32) return sf(S, "((%s)%u)", ty, (unsigned)(v & ((1u << bits) - 1)));
    return bits == 32 ? sf(S, "%uu", (unsigned)v) : sf(S, "%lluul", (unsigned long long)v);
}

static const char *sr_null(SR *S, uint32_t t) {
    int k = sr_op(sr_def(S, t));
    if (k == Si_TypeStruct || k == Si_TypeArray) return sf(S, "((%s){0})", sr_type(S, t));
    return sf(S, "((%s)0)", sr_type(S, t));
}

static uint32_t sr_varof(SR *S, uint32_t t) { const uint32_t *w = sr_def(S, t); if (sr_op(w) != Si_TypePointer) sr_error(S, "expected a pointer"); return sr_w(S, w, 3); } /* what it points to */
static uint32_t sr_classof(SR *S, uint32_t t) { sr_varof(S, t); return sr_def(S, t)[2]; }

static const char *sr_varname(SR *S, uint32_t id) {
    SrId *i = sr_id(S, id);
    if (i->link && !i->builtin) { if (!sr_isname(S, i->link)) sr_error(S, "'%.100s' cannot be a name", i->link); return i->link; }
    return sf(S, "_x%u", (unsigned)id);
}

static const char *sr_x(SR *S, uint32_t id, int init) { /* a value, or an initial value between braces */
    SrId *i = sr_id(S, id);
    const uint32_t *w = sr_def(S, id);
    const char *r;
    int op = sr_op(w), k, j, ok;
    if (S->depth > 100) sr_error(S, "it is nested too deeply");
    switch (op) {
    case Si_Undef: case Si_ConstantNull: return init && (k = sr_op(sr_def(S, sr_typeof(S, id))), k == Si_TypeStruct || k == Si_TypeArray) ? "{0}" : sr_null(S, sr_typeof(S, id));
    case Si_ConstantTrue: case Si_ConstantFalse: return op == Si_ConstantTrue ? "((bool)1)" : "((bool)0)";
    case Si_SpecConstantTrue: case Si_SpecConstantFalse:
        k = op == Si_SpecConstantTrue;
        if (i->spec) for (j = 0; j < S->nspec; j++) if (S->spec[j].id == (uint32_t)i->spec - 1 && S->spec[j].set) k = (S->spec[j].value & 255) != 0;
        return k ? "((bool)1)" : "((bool)0)";
    case Si_Constant: case Si_SpecConstant: { uint64_t v = sr_int(S, id, &ok); return sr_const(S, sr_typeof(S, id), v); }
    case Si_ConstantSampler: { /* CLK_.. */
        static const int adr[] = {0, 2, 4, 6, 8};
        if (sr_w(S, w, 3) > 4) sr_error(S, "invalid sampler");
        return sf(S, "%d", adr[w[3]] | (sr_w(S, w, 4) ? 1 : 0) | (sr_w(S, w, 5) ? 32 : 16));
    }
    case Si_ConstantComposite: case Si_SpecConstantComposite: {
        uint32_t t = sr_typeof(S, id);
        Buf b = {0};
        k = sr_op(sr_def(S, t));
        buf_f(&b, "%s%s%s", init && k != Si_TypeVector ? "" : "((", init && k != Si_TypeVector ? "" : sr_type(S, t), k == Si_TypeVector ? ")(" : init ? "{" : "){");
        if (k == Si_TypeArray) buf_f(&b, "{");
        S->depth++;
        for (j = 3; j < sr_len(w); j++) { r = k == Si_TypeVector && sr_kind(S, t) == Si_TypeBool ? sf(S, "-(int)%s", sr_x(S, w[j], 0)) : sr_x(S, w[j], k != Si_TypeVector); buf_f(&b, "%s%s", j > 3 ? ", " : "", r); }
        S->depth--;
        buf_f(&b, "%s%s", k == Si_TypeArray ? "}" : "", k == Si_TypeVector ? "))" : init ? "}" : "})");
        r = cc_strn(S->C, b.p, b.n);
        free(b.p);
        return r;
    }
    case Si_SpecConstantOp: {
        S->depth++;
        r = sr_expr(S, sr_typeof(S, id), id, (int)sr_w(S, w, 3), w + 4, sr_len(w) - 4);
        S->depth--;
        if (!r) sr_error(S, "the instruction %u is not supported in constants", (unsigned)w[3]);
        return sf(S, "((%s)%s)", sr_type(S, sr_typeof(S, id)), r);
    }
    case Si_Variable: return sf(S, "(&%s)", sr_varname(S, id));
    case Si_Function: sr_error(S, "the address of a function is not supported"); break;
    default: break;
    }
    sr_typeof(S, id);
    if (op < Si_Function && op != Si_ExtInst) sr_error(S, "the number %u is not a value", (unsigned)id);
    return sf(S, "_v%u", (unsigned)id);
}
#define X(id) sr_x(S, id, 0)
static const char *sr_sx(SR *S, uint32_t id) { /* an integer with a sign */
    uint32_t t = sr_typeof(S, id);
    if (sr_kind(S, t) != Si_TypeInt) return X(id);
    return sf(S, sr_lanes(S, t) > 1 ? "as_%s(%s)" : "((%s)%s)", sr_stype(S, t), X(id));
}
#define SX(id) sr_sx(S, id)

static const char *sr_as_type(SR *S, uint32_t t, const char *x) { return sf(S, sr_lanes(S, t) > 1 ? "as_%s(%s)" : "((%s)(%s))", sr_type(S, t), x); } /* takes away the sign */
static const char *sr_truth(SR *S, uint32_t t, const char *x) { return sr_lanes(S, t) > 1 ? sf(S, "convert_%s(%s)", sr_type(S, t), x) : sf(S, "((%s) != 0)", x); }

static const char *sr_step(SR *S, const char *x, uint32_t *t, uint32_t k) { /* a part of a composite value */
    const uint32_t *w = sr_def(S, *t);
    switch (sr_op(w)) {
    case Si_TypeVector: if (k >= sr_w(S, w, 3)) break; *t = w[2]; return sf(S, "%s.s%x", x, (unsigned)k);
    case Si_TypeArray: *t = sr_w(S, w, 2); return sf(S, "%s.a[%u]", x, (unsigned)k);
    case Si_TypeStruct: if (k + 2 >= (uint32_t)sr_len(w)) break; *t = w[k + 2]; return sf(S, "%s.m%u", x, (unsigned)k);
    }
    sr_error(S, "there is no such part");
    return "";
}

static const char *sr_chain(SR *S, uint32_t p, const uint32_t *a, int n, int elem) { /* the address of a part; elem: the first index counts whole ones */
    uint32_t t = sr_varof(S, sr_typeof(S, p));
    const char *as = sr_as(S, sr_classof(S, sr_typeof(S, p))), *x = X(p);
    int i = 0, ok;
    if (elem) {
        if (n < 1) sr_error(S, "an index is missing");
        if (sr_int(S, a[0], &ok) || !ok) x = sf(S, "(%s + (long)%s)", x, SX(a[0]));
        i = 1;
    }
    for (; i < n; i++) {
        const uint32_t *w = sr_def(S, t);
        uint64_t k;
        switch (sr_op(w)) {
        case Si_TypeStruct: k = sr_int(S, a[i], &ok); if (!ok || k + 2 >= (uint64_t)sr_len(w)) sr_error(S, "there is no such member"); x = sf(S, "(&%s->m%u)", x, (unsigned)k); t = w[k + 2]; break;
        case Si_TypeArray: x = sf(S, "(&%s->a[(long)%s])", x, SX(a[i])); t = sr_w(S, w, 2); break;
        case Si_TypeVector: t = sr_w(S, w, 2); x = sf(S, "((%s %s *)%s + (long)%s)", as, sr_type(S, t), x, SX(a[i])); break;
        default: sr_error(S, "there is no such part");
        }
    }
    return x;
}

static const char *sr_convert(SR *S, uint32_t rt, uint32_t id, const char *x, int sgn, int sat) {
    static const char *const rnd[] = {"", "_rte", "_rtz", "_rtp", "_rtn"};
    const char *r = sf(S, "convert_%s%s%s(%s)", sgn ? sr_stype(S, rt) : sr_type(S, rt), sat || (sr_kind(S, rt) == Si_TypeInt && sr_id(S, id)->sat) ? "_sat" : "", rnd[sr_id(S, id)->round], x);
    return sgn ? sr_as_type(S, rt, r) : r;
}

/* What needs no more than an expression of type rt, or NULL. a: the n operands. */
static const char *sr_expr(SR *S, uint32_t rt, uint32_t id, int op, const uint32_t *a, int n) {
    static const struct { short op; char sign; const char *f; } two[] = { /* sign: 1 with signs, 2 a truth */
        {Si_IAdd, 0, "+"}, {Si_FAdd, 0, "+"}, {Si_ISub, 0, "-"}, {Si_FSub, 0, "-"}, {Si_IMul, 0, "*"}, {Si_FMul, 0, "*"}, {Si_VectorTimesScalar, 0, "*"}, {Si_UDiv, 0, "/"}, {Si_FDiv, 0, "/"},
        {Si_SDiv, 1, "/"}, {Si_UMod, 0, "%"}, {Si_SRem, 1, "%"}, {Si_BitwiseOr, 0, "|"}, {Si_BitwiseXor, 0, "^"}, {Si_BitwiseAnd, 0, "&"},
        {Si_IEqual, 2, "=="}, {Si_INotEqual, 2, "!="}, {Si_UGreaterThan, 2, ">"}, {Si_SGreaterThan, 3, ">"}, {Si_UGreaterThanEqual, 2, ">="}, {Si_SGreaterThanEqual, 3, ">="},
        {Si_ULessThan, 2, "<"}, {Si_SLessThan, 3, "<"}, {Si_ULessThanEqual, 2, "<="}, {Si_SLessThanEqual, 3, "<="}, {Si_FOrdEqual, 2, "=="}, {Si_FUnordNotEqual, 2, "!="},
        {Si_FOrdLessThan, 2, "<"}, {Si_FOrdGreaterThan, 2, ">"}, {Si_FOrdLessThanEqual, 2, "<="}, {Si_FOrdGreaterThanEqual, 2, ">="},
        {Si_FUnordLessThan, 4, ">="}, {Si_FUnordGreaterThan, 4, "<="}, {Si_FUnordLessThanEqual, 4, ">"}, {Si_FUnordGreaterThanEqual, 4, "<"}, /* not the opposite */
        {Si_LogicalEqual, 2, "=="}, {Si_LogicalNotEqual, 2, "!="}, {Si_LogicalOr, 2, "|"}, {Si_LogicalAnd, 2, "&"}, {Si_PtrEqual, 2, "=="}, {Si_PtrNotEqual, 2, "!="}, {Si_PtrDiff, 0, "-"}};
    static const struct { short op, n; const char *f; } call[] = {{Si_IsNan, 1, "isnan"}, {Si_IsInf, 1, "isinf"}, {Si_IsFinite, 1, "isfinite"}, {Si_IsNormal, 1, "isnormal"}, {Si_SignBitSet, 1, "signbit"},
        {Si_LessOrGreater, 2, "islessgreater"}, {Si_FOrdNotEqual, 2, "islessgreater"}, {Si_Ordered, 2, "isordered"}, {Si_Unordered, 2, "isunordered"}};
    int lanes = sr_lanes(S, rt), i;
    uint32_t t;
    for (i = 0; i < n && i < 3; i++) if ((op < Si_VectorShuffle || op > Si_CompositeInsert) && (op < Si_AccessChain || op > Si_InBoundsPtrAccessChain)) sr_def(S, a[i]);
#define NEEDS(k) if (n < (k)) sr_error(S, "instruction %d is too short", op)
    for (i = 0; i < (int)(sizeof two / sizeof *two); i++) if (two[i].op == op) {
        int s = two[i].sign;
        const char *r;
        NEEDS(2);
        t = sr_typeof(S, a[0]);
        if (s == 0 && lanes == 1 && sr_kind(S, rt) == Si_TypeInt && sr_kind(S, t) == Si_TypeInt && sr_bits(S, rt) < 32) return sf(S, "((%s)((uint)%s %s (uint)%s))", sr_type(S, rt), X(a[0]), two[i].f, X(a[1]));
        r = sf(S, "(%s %s %s)", s & 1 ? SX(a[0]) : X(a[0]), two[i].f, s & 1 ? SX(a[1]) : X(a[1]));
        return s == 1 ? sr_as_type(S, rt, r) : s == 4 ? sr_truth(S, rt, sf(S, "!%s", r)) : s ? sr_truth(S, rt, r) : r;
    }
    for (i = 0; i < (int)(sizeof call / sizeof *call); i++) if (call[i].op == op) {
        NEEDS(call[i].n);
        return sr_truth(S, rt, call[i].n == 1 ? sf(S, "%s(%s)", call[i].f, X(a[0])) : sf(S, "%s(%s, %s)", call[i].f, X(a[0]), X(a[1])));
    }
    switch (op) {
    case Si_FUnordEqual: NEEDS(2); return sr_truth(S, rt, sf(S, "!islessgreater(%s, %s)", X(a[0]), X(a[1])));
    case Si_LogicalNot: NEEDS(1); return sf(S, "(!%s)", X(a[0]));
    case Si_CopyObject: case Si_Expect: NEEDS(1); return X(a[0]);
    case Si_SNegate: case Si_FNegate: NEEDS(1); return sf(S, lanes == 1 ? "((%s)-%s)" : "(-%s)%s", lanes == 1 ? sr_type(S, rt) : X(a[0]), lanes == 1 ? X(a[0]) : "");
    case Si_Not: NEEDS(1); return sf(S, lanes == 1 ? "((%s)~%s)" : "(~%s)%s", lanes == 1 ? sr_type(S, rt) : X(a[0]), lanes == 1 ? X(a[0]) : "");
    case Si_ShiftLeftLogical: case Si_ShiftRightLogical: case Si_ShiftRightArithmetic: {
        const char *b;
        NEEDS(2);
        b = X(a[1]);
        if (lanes > 1 && sr_bits(S, sr_typeof(S, a[1])) != sr_bits(S, rt)) b = sf(S, "convert_%s(%s)", sr_type(S, rt), b);
        if (op == Si_ShiftRightArithmetic) return sr_as_type(S, rt, sf(S, "%s >> %s", SX(a[0]), b));
        return sf(S, lanes > 1 ? "%s(%s %s %s)" : "((%s)(%s %s %s))", lanes > 1 ? "" : sr_type(S, rt), X(a[0]), op == Si_ShiftLeftLogical ? "<<" : ">>", b);
    }
    case Si_FRem: NEEDS(2); return sf(S, "fmod(%s, %s)", X(a[0]), X(a[1]));
    case Si_Dot: NEEDS(2); return sf(S, "dot(%s, %s)", X(a[0]), X(a[1]));
    case Si_BitCount: NEEDS(1); return sf(S, "convert_%s(popcount(%s))", sr_type(S, rt), X(a[0]));
    case Si_Any: case Si_All: NEEDS(1); return sf(S, "(%s(%s) != 0)", op == Si_Any ? "any" : "all", X(a[0]));
    case Si_Select:
        NEEDS(3);
        if (sr_lanes(S, sr_typeof(S, a[0])) == 1) return sr_kind(S, rt) == Si_TypeInt && lanes == 1 ? sf(S, "((%s)(%s ? %s : %s))", sr_type(S, rt), X(a[0]), X(a[1]), X(a[2])) : sf(S, "(%s ? %s : %s)", X(a[0]), X(a[1]), X(a[2]));
        return sf(S, "select(%s, %s, convert_%s(%s))", X(a[2]), X(a[1]), sr_num(S, sr_bits(S, rt), 1, 0, lanes), X(a[0]));
    case Si_ConvertFToU: case Si_ConvertUToF: case Si_UConvert: case Si_FConvert: NEEDS(1); return sr_convert(S, rt, id, X(a[0]), 0, 0);
    case Si_SConvert: case Si_ConvertFToS: NEEDS(1); return sr_convert(S, rt, id, SX(a[0]), 1, 0);
    case Si_ConvertSToF: NEEDS(1); return sr_convert(S, rt, id, SX(a[0]), 0, 0);
    case Si_SatConvertSToU: NEEDS(1); return sr_convert(S, rt, id, SX(a[0]), 0, 1);
    case Si_SatConvertUToS: NEEDS(1); return sr_convert(S, rt, id, X(a[0]), 1, 1);
    case Si_ConvertPtrToU: case Si_ConvertUToPtr: NEEDS(1); return sf(S, "((%s)(ulong)%s)", sr_type(S, rt), X(a[0]));
    case Si_Bitcast: {
        int from, to = sr_kind(S, rt);
        NEEDS(1);
        t = sr_typeof(S, a[0]);
        from = sr_kind(S, t);
        if (from == Si_TypePointer || to == Si_TypePointer) {
            const char *x = X(a[0]);
            if (from != Si_TypePointer) x = sf(S, "as_ulong(%s)", x);
            return to == Si_TypePointer ? sf(S, "((%s)%s)", sr_type(S, rt), x) : sf(S, "as_%s((ulong)%s)", sr_type(S, rt), x);
        }
        return sf(S, "as_%s(%s)", sr_type(S, rt), X(a[0]));
    }
    case Si_SizeOf: NEEDS(1); return sf(S, "((uint)sizeof(%s))", sr_type(S, sr_varof(S, sr_typeof(S, a[0]))));
    case Si_AccessChain: case Si_InBoundsAccessChain: NEEDS(1); return sf(S, "((%s)%s)", sr_type(S, rt), sr_chain(S, a[0], a + 1, n - 1, 0));
    case Si_PtrAccessChain: case Si_InBoundsPtrAccessChain: NEEDS(2); return sf(S, "((%s)%s)", sr_type(S, rt), sr_chain(S, a[0], a + 1, n - 1, 1));
    case Si_CompositeExtract: {
        const char *x;
        NEEDS(1);
        t = sr_typeof(S, a[0]);
        x = X(a[0]);
        if (n > 1 && sr_kind(S, t) == Si_TypeBool) { x = sr_step(S, x, &t, a[1]); return sf(S, "(%s != 0)", x); }
        for (i = 1; i < n; i++) x = sr_step(S, x, &t, a[i]);
        return x;
    }
    case Si_VectorShuffle: {
        uint32_t u;
        int m, same = 1;
        const char *x, *y;
        NEEDS(2);
        t = sr_typeof(S, a[0]); u = sr_typeof(S, a[1]);
        m = sr_lanes(S, t);
        if (n - 2 != lanes) sr_error(S, "wrong number of lanes");
        x = X(a[0]); y = X(a[1]);
        for (i = 2; i < n; i++) if (a[i] != ~0u) { if (a[i] >= (uint32_t)(m + sr_lanes(S, u))) sr_error(S, "there is no such lane"); if (a[i] >= (uint32_t)m) same = 0; }
        if (same) x = sf(S, "%s.s", x); else x = sf(S, "((%s)(", sr_type(S, rt));
        for (i = 2; i < n; i++) {
            uint32_t l = a[i] == ~0u ? 0 : a[i];
            if (same) x = sf(S, "%s%x", x, (unsigned)l);
            else x = sf(S, "%s%s%s.s%x", x, i > 2 ? ", " : "", l < (uint32_t)m ? X(a[0]) : y, (unsigned)(l < (uint32_t)m ? l : l - (uint32_t)m));
        }
        return same ? x : sf(S, "%s))", x);
    }
    }
    return NULL;
}

/* ---- the instructions of functions ---- */

#define W(i) sr_w(S, w, i)
#define OUT(...) buf_f(&S->body, __VA_ARGS__)

static int sr_consti(SR *S, uint32_t id, int other) { int ok; uint64_t v = sr_int(S, id, &ok); return ok ? (int)v : other; }
static const char *sr_order(SR *S, uint32_t id, int what) { /* what: 1 it reads, 2 it writes */
    int s = sr_consti(S, id, 16);
    if (s & 16) return "memory_order_seq_cst";
    if (s & 8) return what == 1 ? "memory_order_acquire" : what == 2 ? "memory_order_release" : "memory_order_acq_rel";
    if (s & 2) return what == 2 ? "memory_order_relaxed" : "memory_order_acquire";
    if (s & 4) return what == 1 ? "memory_order_relaxed" : "memory_order_release";
    return "memory_order_relaxed";
}
static const char *sr_scope(SR *S, uint32_t id) {
    int s = sr_consti(S, id, 1);
    return s == 4 ? "memory_scope_work_item" : s == 3 ? "memory_scope_sub_group" : s == 2 ? "memory_scope_work_group" : "memory_scope_device";
}
static int sr_fences(SR *S, uint32_t id) { int s = sr_consti(S, id, 0xb00); return (s & 0x100 ? 1 : 0) | (s & 0x200 ? 2 : 0) | (s & 0x800 ? 4 : 0); }

static const uint32_t *sr_next(SR *S, const uint32_t *w) { w += sr_len(w); return w < S->code + S->n ? w : NULL; }

static void sr_phis(SR *S, uint32_t to) { /* gives the phis of the block their values, before a jump to it */
    const uint32_t *w = sr_def(S, to);
    int i;
    if (sr_op(w) != Si_Label) sr_error(S, "a jump to something else than a block");
    for (w = sr_next(S, w); w && (sr_op(w) == Si_Phi || sr_op(w) == 8 || sr_op(w) == 317); w = sr_next(S, w)) {
        if (sr_op(w) != Si_Phi) continue;
        for (i = 3; i + 1 < sr_len(w); i += 2) if (w[i + 1] == S->block) { if (sr_op(sr_def(S, w[i])) != Si_Undef) OUT("_i%u = %s; ", (unsigned)w[2], X(w[i])); break; }
    }
}

static void sr_put(SR *S, uint32_t t, uint32_t id, const char *x) { /* id = x */
    if (sr_op(sr_def(S, t)) == Si_TypeVoid) { OUT("%s;\n", x); return; }
    OUT("_v%u = %s;\n", (unsigned)id, x);
}

static const char *sr_place(SR *S, uint32_t p, const uint32_t *w, int i) { /* what a pointer points to; i: the word with the way of access, if any */
    const uint32_t *d = sr_def(S, p);
    uint32_t pt = sr_typeof(S, p), t = sr_varof(S, pt);
    uint32_t m = i < sr_len(w) ? w[i] : 0;
    int un = m & 2 && (int)sr_w(S, w, i + 1) < sr_align(S, t) && sr_op(d) != Si_Variable;
    if (un) { /* through a packed structure */
        SrId *k = sr_id(S, t);
        if (!(k->seen & 1)) { k->seen |= 1; buf_f(&S->types, "typedef struct __attribute__((packed)) { %s v; } _u%u;\n", sr_type(S, t), (unsigned)t); }
        return sf(S, "((%s%s _u%u *)%s)->v", m & 1 ? "volatile " : "", sr_as(S, sr_classof(S, pt)), (unsigned)t, X(p));
    }
    if (m & 1) return sf(S, "*(volatile %s %s *)%s", sr_as(S, sr_classof(S, pt)), sr_type(S, t), X(p));
    if (sr_op(d) == Si_Variable) return sr_varname(S, p);
    return sf(S, "*%s", X(p));
}

static const char *sr_text(SR *S, uint32_t id) { /* the string that a constant pointer points to, as a literal; or NULL */
    const uint32_t *w = sr_def(S, id), *v;
    Buf b = {0};
    const char *r;
    int i, ok, op = sr_op(w), at = 3;
    if (op == Si_SpecConstantOp) { op = (int)W(3); at = 4; }
    if (S->depth > 50) return NULL;
    if (op == Si_Bitcast || op == Si_CopyObject || op == Si_AccessChain || op == Si_InBoundsAccessChain || op == Si_PtrAccessChain || op == Si_InBoundsPtrAccessChain) {
        for (i = at + 1; i < sr_len(w); i++) if (sr_int(S, w[i], &ok) || !ok) return NULL;
        S->depth++; r = sr_text(S, W(at)); S->depth--;
        return r;
    }
    if (op != Si_Variable || W(3) != SS_UNIFORMCONSTANT || sr_len(w) < 5) return NULL;
    v = sr_def(S, w[4]);
    if (sr_op(v) == Si_ConstantNull) return "\"\"";
    if (sr_op(v) != Si_ConstantComposite || sr_kind(S, sr_varof(S, w[1])) != Si_TypeArray) return NULL;
    buf_f(&b, "\"");
    for (i = 3; i < sr_len(v); i++) { int c = (int)sr_int(S, v[i], &ok) & 255; if (!ok) { free(b.p); return NULL; } if (!c) break; buf_f(&b, "\\%03o", c); }
    buf_f(&b, "\"");
    r = cc_strn(S->C, b.p, b.n);
    free(b.p);
    return r;
}

static const char *sr_extinst(SR *S, const uint32_t *w) { /* a function of OpenCL.std */
    static const char *const names[] = { /* the first letter: f as it is, u and s with integers */
        "facos", "facosh", "facospi", "fasin", "fasinh", "fasinpi", "fatan", "fatan2", "fatanh", "fatanpi", "fatan2pi", "fcbrt", "fceil", "fcopysign", "fcos", "fcosh", "fcospi", "ferfc", "ferf", "fexp",
        "fexp2", "fexp10", "fexpm1", "ffabs", "ffdim", "ffloor", "ffma", "ffmax", "ffmin", "ffmod", "ffract", "sfrexp", "fhypot", "silogb", "sldexp", "flgamma", "slgamma_r", "flog", "flog2", "flog10",
        "flog1p", "flogb", "fmad", "fmaxmag", "fminmag", "fmodf", "fnan", "fnextafter", "fpow", "spown", "fpowr", "fremainder", "sremquo", "frint", "srootn", "fround", "frsqrt", "fsin", "fsincos", "fsinh",
        "fsinpi", "fsqrt", "ftan", "ftanh", "ftanpi", "ftgamma", "ftrunc", "fhalf_cos", "fhalf_divide", "fhalf_exp", "fhalf_exp2", "fhalf_exp10", "fhalf_log", "fhalf_log2", "fhalf_log10", "fhalf_powr",
        "fhalf_recip", "fhalf_rsqrt", "fhalf_sin", "fhalf_sqrt", "fhalf_tan", "fnative_cos", "fnative_divide", "fnative_exp", "fnative_exp2", "fnative_exp10", "fnative_log", "fnative_log2",
        "fnative_log10", "fnative_powr", "fnative_recip", "fnative_rsqrt", "fnative_sin", "fnative_sqrt", "fnative_tan", "fclamp", "fdegrees", "ffmax", "ffmin", "fmix", "fradians", "fstep",
        "fsmoothstep", "fsign", "fcross", "fdistance", "flength", "fnormalize", "ffast_distance", "ffast_length", "ffast_normalize"},
        *const ints[] = {"sabs", "sabs_diff", "sadd_sat", "uadd_sat", "shadd", "uhadd", "srhadd", "urhadd", "sclamp", "uclamp", "uclz", "uctz", "smad_hi", "umad_sat", "smad_sat", "smax", "umax", "smin", "umin",
        "smul_hi", "urotate", "ssub_sat", "usub_sat", "uupsample", "uupsample", "upopcount", "smad24", "umad24", "smul24", "umul24"},
        *const more[] = {"uabs", "uabs_diff", "umul_hi", "umad_hi"}, *const rnd[] = {"_rte", "_rtz", "_rtp", "_rtn"};
    uint32_t f = W(4), rt = w[1];
    int n = sr_len(w) - 5, i, lanes;
    const uint32_t *a = w + 5;
    const char *name = f < 111 ? names[f] : f >= 141 && f < 171 ? ints[f - 141] : f >= 201 && f < 205 ? more[f - 201] : f == 182 ? "ushuffle" : f == 183 ? "ushuffle2" : f == 186 ? "ubitselect" : f == 187 ? "uselect" : NULL, *x;
#define ARGS(k) if (n < (k)) sr_error(S, "instruction %d is too short", sr_op(w))
#define PTR(p, t) sf(S, "(%s %s *)%s", sr_as(S, sr_classof(S, sr_typeof(S, p))), t, X(p))
    if (name) {
        int s = *name == 's', first = 1;
        x = sf(S, "%s(", name + 1);
        for (i = 0; i < n; i++) {
            uint32_t t = sr_typeof(S, a[i]);
            const char *y;
            if (s && sr_op(sr_def(S, t)) == Si_TypePointer) y = PTR(a[i], sr_stype(S, sr_varof(S, t)));
            else y = s ? SX(a[i]) : X(a[i]);
            x = sf(S, "%s%s%s", x, first ? "" : ", ", y);
            first = 0;
        }
        x = sf(S, "%s)", x);
        return *name == 'f' || sr_kind(S, rt) != Si_TypeInt ? x : sr_as_type(S, rt, x);
    }
    switch (f) {
    case 171: ARGS(3); return sf(S, "vload%d(%s, %s)", sr_lanes(S, rt), X(a[0]), X(a[1]));
    case 172: ARGS(3); return sf(S, "vstore%d(%s, %s, %s)", sr_lanes(S, sr_typeof(S, a[0])), X(a[0]), X(a[1]), X(a[2]));
    case 173: ARGS(2); return sf(S, "vload_half(%s, %s)", X(a[0]), X(a[1]));
    case 174: case 179: ARGS(3); lanes = sr_lanes(S, rt); return lanes == 1 ? sf(S, "vload_half(%s, %s)", X(a[0]), X(a[1])) : sf(S, "vload%s_half%d(%s, %s)", f == 179 ? "a" : "", lanes, X(a[0]), X(a[1]));
    case 175: case 176: case 177: case 178: case 180: case 181:
        ARGS(3);
        lanes = sr_lanes(S, sr_typeof(S, a[0]));
        x = "";
        if (f == 176 || f == 178 || f == 181) { ARGS(4); if (a[3] > 3) sr_error(S, "invalid rounding"); x = rnd[a[3]]; }
        if (lanes == 1) return sf(S, "vstore_half%s(%s, %s, %s)", x, X(a[0]), X(a[1]), X(a[2]));
        return sf(S, "vstore%s_half%d%s(%s, %s, %s)", f >= 180 ? "a" : "", lanes, x, X(a[0]), X(a[1]), X(a[2]));
    case 184: {
        const char *s;
        ARGS(1);
        if (!(s = sr_text(S, a[0]))) sr_error(S, "the format of a printf is not a constant");
        x = sf(S, "((uint)printf(%s", s);
        for (i = 1; i < n; i++) { s = sr_op(sr_def(S, sr_typeof(S, a[i]))) == Si_TypePointer ? sr_text(S, a[i]) : NULL; x = sf(S, "%s, %s", x, s ? s : X(a[i])); }
        return sf(S, "%s))", x);
    }
    case 185: ARGS(2); return sf(S, "prefetch(%s, %s)", X(a[0]), X(a[1]));
    }
    sr_error(S, "the extended instruction %u is not supported", (unsigned)f);
    return NULL;
}

static uint32_t sr_imagetype(SR *S, uint32_t t) { const uint32_t *w = sr_def(S, t); if (sr_op(w) == Si_TypeSampledImage) { t = sr_w(S, w, 2); w = sr_def(S, t); } if (sr_op(w) != Si_TypeImage) sr_error(S, "expected an image"); return t; }
static const char *sr_coord(SR *S, uint32_t it, uint32_t c) { /* coordinates, with as many lanes as the functions want */
    const uint32_t *w = sr_def(S, it);
    uint32_t t = sr_typeof(S, c);
    int have = sr_lanes(S, t), dim = (int)w[3], want = dim == 5 ? 1 : dim + 1 + (w[5] ? 1 : 0), flo = sr_kind(S, t) == Si_TypeFloat;
    const char *x = flo ? X(c) : SX(c);
    if (want == 3) want = 4;
    if (have == want) return x;
    if (have == 3 && want == 4) return sf(S, "(%s4)(%s, 0)", flo ? "float" : "int", x);
    if (have > want) return sf(S, "%s.%s", x, want == 1 ? "s0" : want == 2 ? "s01" : "s0123");
    sr_error(S, "wrong coordinates for an image");
    return "";
}

static void sr_atomic(SR *S, const uint32_t *w) {
    int op = sr_op(w), st = op == Si_AtomicStore || op == Si_AtomicFlagClear, at = st ? 1 : 3, f = op == Si_AtomicFlagTestAndSet || op == Si_AtomicFlagClear;
    uint32_t p = W(at), t = sr_varof(S, sr_typeof(S, p));
    const char *o = sr_order(S, W(at + 2), op == Si_AtomicLoad ? 1 : st ? 2 : 3), *s = sr_scope(S, W(at + 1)), *g = "", *x, *ty;
    int sgn = op == Si_AtomicSMin || op == Si_AtomicSMax;
    if (sr_lanes(S, t) != 1 || (sr_kind(S, t) != Si_TypeInt && sr_kind(S, t) != Si_TypeFloat) || sr_bits(S, t) < 32) sr_error(S, "atomics need numbers of 32 or 64 bits");
    ty = sgn ? sr_stype(S, t) : sr_type(S, t);
    x = sf(S, "(volatile %s %s%s *)%s", sr_as(S, sr_classof(S, sr_typeof(S, p))), "atomic_", f ? "flag" : ty, X(p));
    switch (op) {
    case Si_AtomicLoad: sr_put(S, w[1], w[2], sf(S, "atomic_load_explicit(%s, %s, %s)", x, o, s)); return;
    case Si_AtomicStore: OUT("atomic_store_explicit(%s, %s, %s, %s);\n", x, X(W(4)), o, s); return;
    case Si_AtomicExchange: sr_put(S, w[1], w[2], sf(S, "atomic_exchange_explicit(%s, %s, %s, %s)", x, X(W(6)), o, s)); return;
    case Si_AtomicCompareExchange: case Si_AtomicCompareExchangeWeak: /* what was there comes back in v */
        OUT("_v%u = %s; atomic_compare_exchange_strong_explicit(%s, &_v%u, %s, %s, %s, %s);\n", (unsigned)w[2], X(W(8)), x, (unsigned)w[2], X(w[7]), o, sr_order(S, w[6], 1), s);
        return;
    case Si_AtomicFlagTestAndSet: sr_put(S, w[1], w[2], sf(S, "atomic_flag_test_and_set_explicit(%s, %s, %s)", x, o, s)); return;
    case Si_AtomicFlagClear: OUT("atomic_flag_clear_explicit(%s, %s, %s);\n", x, o, s); return;
    case Si_AtomicIIncrement: case Si_AtomicIDecrement: sr_put(S, w[1], w[2], sf(S, "atomic_fetch_%s_explicit(%s, 1, %s, %s)", op == Si_AtomicIIncrement ? "add" : "sub", x, o, s)); return;
    case Si_AtomicIAdd: g = "add"; break;
    case Si_AtomicISub: g = "sub"; break;
    case Si_AtomicSMin: case Si_AtomicUMin: g = "min"; break;
    case Si_AtomicSMax: case Si_AtomicUMax: g = "max"; break;
    case Si_AtomicAnd: g = "and"; break;
    case Si_AtomicOr: g = "or"; break;
    case Si_AtomicXor: g = "xor"; break;
    }
    x = sf(S, "atomic_fetch_%s_explicit(%s, %s, %s, %s)", g, x, sgn ? SX(W(6)) : X(W(6)), o, s);
    sr_put(S, w[1], w[2], sgn ? sr_as_type(S, w[1], x) : x);
}

static void sr_group(SR *S, const uint32_t *w) {
    static const char *const f[] = {"add", "add", "min", "min", "min", "max", "max", "max"}, *const how[] = {"reduce", "scan_inclusive", "scan_exclusive"};
    int op = sr_op(w), sgn = op == Si_GroupSMin || op == Si_GroupSMax, i, scope = sr_consti(S, W(3), 2);
    const char *g = scope == 3 ? "sub_group" : "work_group", *x;
    uint32_t t = w[1];
    if (op == Si_GroupAll || op == Si_GroupAny) { sr_put(S, t, w[2], sf(S, "(%s_%s(%s) != 0)", g, op == Si_GroupAll ? "all" : "any", X(W(4)))); return; }
    if (op == Si_GroupBroadcast) {
        uint32_t lt = sr_typeof(S, W(5));
        int n = sr_lanes(S, lt);
        x = sf(S, "%s_broadcast(%s", g, X(w[4]));
        if (n == 1) x = sf(S, "%s, %s", x, X(w[5])); else for (i = 0; i < n; i++) x = sf(S, "%s, %s.s%d", x, X(w[5]), i);
        sr_put(S, t, w[2], sf(S, "%s)", x));
        return;
    }
    if (W(4) > 2 || sr_lanes(S, t) != 1) sr_error(S, "this operation of a group is not supported");
    x = sgn ? SX(W(5)) : X(W(5));
    if (sr_bits(S, t) < 32) x = sf(S, "(%s)%s", sgn ? "int" : "uint", x);
    sr_put(S, t, w[2], sr_as_type(S, t, sf(S, "%s_%s_%s(%s)", g, how[w[4]], f[op - Si_GroupIAdd], x)));
}

static void sr_ins(SR *S, const uint32_t *w, uint32_t ret) {
    int op = sr_op(w), i, n;
    const char *x;
    uint32_t t;
    switch (op) {
    case 0: case 8: case 317: case Si_Undef: case Si_LoopMerge: case Si_SelectionMerge: case Si_LifetimeStart: case Si_LifetimeStop: case Si_AssumeTrue: return;
    case Si_Variable: /* declared before; the initial value is set when it is reached */
        if (sr_len(w) > 4) OUT("_x%u = %s;\n", (unsigned)w[2], X(w[4]));
        return;
    case Si_Label: S->block = W(1); OUT("L%u: ;\n", (unsigned)w[1]); return;
    case Si_Phi: OUT("_v%u = _i%u;\n", (unsigned)W(2), (unsigned)w[2]); return;
    case Si_Branch: sr_phis(S, W(1)); OUT("goto L%u;\n", (unsigned)w[1]); return;
    case Si_BranchConditional: x = X(W(1)); sr_phis(S, W(2)); if (W(3) != w[2]) sr_phis(S, w[3]); OUT("if (%s) goto L%u; else goto L%u;\n", x, (unsigned)w[2], (unsigned)w[3]); return;
    case Si_Switch: {
        int wide;
        t = sr_typeof(S, W(1));
        if (sr_kind(S, t) != Si_TypeInt) sr_error(S, "invalid switch");
        wide = sr_bits(S, t) == 64;
        sr_phis(S, W(2));
        for (i = 3; i + 1 + wide < sr_len(w); i += 2 + wide) sr_phis(S, w[i + 1 + wide]);
        OUT("switch (%s) {", X(w[1]));
        for (i = 3; i + 1 + wide < sr_len(w); i += 2 + wide) OUT(" case %s: goto L%u;", sr_const(S, t, w[i] | (wide ? (uint64_t)w[i + 1] << 32 : 0)), (unsigned)w[i + 1 + wide]);
        OUT(" default: goto L%u; }\n", (unsigned)w[2]);
        return;
    }
    case Si_Return: OUT("return;\n"); return;
    case Si_Unreachable: if (sr_op(sr_def(S, ret)) == Si_TypeVoid) OUT("return;\n"); else OUT("return %s;\n", sr_null(S, ret)); return;
    case Si_ReturnValue: OUT("return %s;\n", X(W(1))); return;
    case Si_Load: {
        SrId *v = sr_id(S, W(3));
        (void)v;
        sr_put(S, w[1], w[2], sr_place(S, w[3], w, 4));
        return;
    }
    case Si_Store: x = sr_place(S, W(1), w, 3); OUT("%s = %s;\n", x, X(W(2))); return;
    case Si_CopyMemory: x = sr_place(S, W(1), w, 3); OUT("%s = %s;\n", x, sr_place(S, W(2), w, 3)); return;
    case Si_CopyMemorySized: {
        int al = sr_len(w) > 5 && w[4] & 2 ? (int)w[5] : 1, ok;
        uint64_t size = sr_int(S, W(3), &ok);
        const char *b = al >= 4 && ok && !(size & 3) ? "uint" : "uchar";
        OUT("{ ulong i_, n_ = (ulong)%s / sizeof(%s); for (i_ = 0; i_ < n_; i_++) ((%s %s *)%s)[i_] = ", X(w[3]), b, sr_as(S, sr_classof(S, sr_typeof(S, W(1)))), b, X(w[1]));
        OUT("((%s %s *)%s)[i_]; }\n", sr_as(S, sr_classof(S, sr_typeof(S, W(2)))), b, X(w[2]));
        return;
    }
    case Si_FunctionCall: {
        const uint32_t *f = sr_def(S, W(3));
        SrId *k = sr_id(S, w[3]);
        if (sr_op(f) != Si_Function) sr_error(S, "a call of something else than a function");
        x = sf(S, "%s(", k->link ? k->link : sf(S, "_f%u", (unsigned)w[3]));
        for (i = 4; i < sr_len(w); i++) x = sf(S, "%s%s%s", x, i > 4 ? ", " : "", X(w[i]));
        sr_put(S, w[1], w[2], sf(S, "%s)", x));
        return;
    }
    case Si_ExtInst:
        if (W(3) != S->ocl) { if (S->id[w[3] < S->bound ? w[3] : 0].seen & 4) return; sr_error(S, "unknown set of extended instructions"); }
        if (W(4) == 184 || (W(4) >= 171 && w[4] <= 185) || sr_op(sr_def(S, w[1])) == Si_TypeVoid) { sr_put(S, w[1], w[2], sr_extinst(S, w)); return; }
        sr_put(S, w[1], w[2], sr_extinst(S, w));
        return;
    case Si_CopyLogical: OUT("{ %s q_ = %s; _v%u = *(__private %s *)&q_; }\n", sr_type(S, sr_typeof(S, W(3))), X(w[3]), (unsigned)w[2], sr_type(S, w[1])); return; /* another type with the same layout */
    case Si_VectorExtractDynamic:
        t = sr_typeof(S, W(3));
        OUT("{ %s q_ = %s; _v%u = ((__private %s *)&q_)[%s]%s; }\n", sr_type(S, t), X(w[3]), (unsigned)w[2], sr_kind(S, t) == Si_TypeBool ? "int" : sr_type(S, sr_base(S, t)), X(W(4)), sr_kind(S, t) == Si_TypeBool ? " != 0" : "");
        return;
    case Si_VectorInsertDynamic:
        t = sr_typeof(S, W(3));
        OUT("{ %s q_ = %s; ((__private %s *)&q_)[%s] = %s%s; _v%u = q_; }\n", sr_type(S, t), X(w[3]), sr_kind(S, t) == Si_TypeBool ? "int" : sr_type(S, sr_base(S, t)), X(W(5)), sr_kind(S, t) == Si_TypeBool ? "-(int)" : "", X(w[4]), (unsigned)w[2]);
        return;
    case Si_CompositeConstruct:
        t = W(1);
        if (sr_op(sr_def(S, t)) == Si_TypeVector) {
            int b = sr_kind(S, t) == Si_TypeBool;
            x = sf(S, "(%s)(", sr_type(S, t));
            for (i = 3; i < sr_len(w); i++) x = sf(S, "%s%s%s%s", x, i > 3 ? ", " : "", b && sr_lanes(S, sr_typeof(S, w[i])) == 1 ? "-(int)" : "", X(w[i]));
            sr_put(S, t, W(2), sf(S, "%s)", x));
            return;
        }
        for (i = 3; i < sr_len(w); i++) { uint32_t p = t; x = sr_step(S, sf(S, "_v%u", (unsigned)w[2]), &p, (uint32_t)i - 3); OUT("%s = %s;\n", x, X(w[i])); }
        return;
    case Si_CompositeInsert: {
        int b;
        t = W(1);
        b = sr_op(sr_def(S, t)) == Si_TypeVector && sr_kind(S, t) == Si_TypeBool;
        OUT("_v%u = %s; ", (unsigned)w[2], X(W(4)));
        x = sf(S, "_v%u", (unsigned)w[2]);
        for (i = 5; i < sr_len(w); i++) x = sr_step(S, x, &t, w[i]);
        OUT("%s = %s%s;\n", x, b ? "-(int)" : "", X(w[3]));
        return;
    }
    case Si_SMod: case Si_FMod: { /* the remainder with the sign of the second number */
        const char *b = X(W(4)), *v = sf(S, "_v%u", (unsigned)w[2]);
        t = w[1];
        if (op == Si_FMod) {
            OUT("%s = fmod(%s, %s); ", v, X(w[3]), b);
            if (sr_lanes(S, t) == 1) OUT("if (%s != 0 && (%s < 0) != (%s < 0)) %s += %s;\n", v, v, b, v, b);
            else OUT("%s = select(%s, %s + %s, (%s != 0) & ((%s < 0) != (%s < 0)));\n", v, v, v, b, v, v, b);
        } else {
            OUT("%s = %s; ", v, sr_as_type(S, t, sf(S, "%s %% %s", SX(w[3]), SX(w[4]))));
            if (sr_lanes(S, t) == 1) OUT("if (%s != 0 && (%s)(%s ^ %s) < 0) %s += %s;\n", v, sr_stype(S, t), v, b, v, b);
            else OUT("%s = select(%s, %s + %s, (%s != 0) & (as_%s(%s ^ %s) < 0));\n", v, v, v, b, v, sr_stype(S, t), v, b);
        }
        return;
    }
    case Si_IAddCarry: case Si_ISubBorrow: case Si_UMulExtended: case Si_SMulExtended: {
        const char *a = X(W(3)), *b = X(W(4));
        t = sr_typeof(S, w[3]);
        x = sr_type(S, t);
        if (op == Si_UMulExtended) OUT("_v%u.m0 = (%s)(%s * %s); _v%u.m1 = mul_hi(%s, %s);\n", (unsigned)w[2], x, a, b, (unsigned)w[2], a, b);
        else if (op == Si_SMulExtended) OUT("_v%u.m0 = (%s)(%s * %s); _v%u.m1 = %s;\n", (unsigned)w[2], x, a, b, (unsigned)w[2], sr_as_type(S, t, sf(S, "mul_hi(%s, %s)", SX(w[3]), SX(w[4]))));
        else {
            const char *r = sf(S, "_v%u.m0", (unsigned)w[2]), *c = op == Si_IAddCarry ? sf(S, "%s < %s", r, a) : sf(S, "%s < %s", a, b);
            OUT("%s = (%s)(%s %s %s); _v%u.m1 = %s;\n", r, x, a, op == Si_IAddCarry ? "+" : "-", b, (unsigned)w[2], sr_lanes(S, t) > 1 ? sf(S, "as_%s(%s) & (%s)1", x, c, x) : c);
        }
        return;
    }
    case Si_SampledImage: return; /* see its uses */
    case Si_ImageSampleExplicitLod: case Si_ImageRead: case Si_ImageFetch: {
        const uint32_t *d = sr_def(S, W(3));
        uint32_t it = sr_imagetype(S, sr_typeof(S, w[3])), img = w[3];
        int ops = sr_len(w) > 5 ? (int)w[5] : 0, depth = sr_def(S, it)[4] == 1;
        const char *smp = "", *c = sr_coord(S, it, W(4)), *f = sr_kind(S, w[1]) == Si_TypeFloat ? "f" : ops & 0x1000 ? "i" : "ui";
        if (sr_op(d) == Si_SampledImage) { img = sr_w(S, d, 3); smp = sf(S, ", %s", X(sr_w(S, d, 4))); }
        x = sf(S, "read_image%s(%s%s, %s)", f, X(img), smp, c);
        if (depth && sr_lanes(S, w[1]) > 1) x = sf(S, "(%s)(%s, 0, 0, 1)", sr_type(S, w[1]), x);
        sr_put(S, w[1], w[2], *f == 'i' ? sr_as_type(S, w[1], x) : x);
        return;
    }
    case Si_ImageWrite: {
        uint32_t it = sr_imagetype(S, sr_typeof(S, W(1)));
        int ops = sr_len(w) > 4 ? (int)w[4] : 0, k = sr_kind(S, sr_typeof(S, W(3))) == Si_TypeFloat;
        OUT("write_image%s(%s, %s, %s);\n", k ? "f" : ops & 0x1000 ? "i" : "ui", X(w[1]), sr_coord(S, it, w[2]), !k && ops & 0x1000 ? SX(w[3]) : X(w[3]));
        return;
    }
    case Si_ImageQueryFormat: sr_put(S, W(1), W(2), sf(S, "(uint)get_image_channel_data_type(%s) - 0x10D0", X(W(3)))); return;
    case Si_ImageQueryOrder: sr_put(S, W(1), W(2), sf(S, "(uint)get_image_channel_order(%s) - 0x10B0", X(W(3)))); return;
    case Si_ImageQuerySizeLod: case Si_ImageQuerySize: {
        uint32_t it = sr_imagetype(S, sr_typeof(S, W(3)));
        const uint32_t *d = sr_def(S, it);
        const char *g = X(w[3]), *b = sr_type(S, sr_base(S, w[1]));
        int dim = d[3] == 5 ? 1 : (int)d[3] + 1;
        n = sr_lanes(S, w[1]);
        x = sf(S, "(%s)get_image_width(%s)", b, g);
        if (dim > 1) x = sf(S, "%s, (%s)get_image_height(%s)", x, b, g);
        if (dim > 2) x = sf(S, "%s, (%s)get_image_depth(%s)", x, b, g);
        if (d[5]) { x = sf(S, "%s, (%s)get_image_array_size(%s)", x, b, g); dim++; }
        for (; dim < n; dim++) x = sf(S, "%s, 0", x);
        if (dim != n) sr_error(S, "wrong type for the size of an image");
        sr_put(S, w[1], w[2], n > 1 ? sf(S, "(%s)(%s)", sr_type(S, w[1]), x) : x);
        return;
    }
    case Si_ControlBarrier:
        if (sr_consti(S, W(1), 2) == 3) OUT("sub_group_barrier(%d, %s);\n", sr_fences(S, W(3)), sr_scope(S, W(2)));
        else OUT("work_group_barrier(%d, %s);\n", sr_fences(S, W(3)), sr_scope(S, W(2)));
        return;
    case Si_MemoryBarrier: OUT("atomic_work_item_fence(%d, %s, %s);\n", sr_fences(S, W(2)), sr_order(S, w[2], 3), sr_scope(S, W(1))); return;
    case Si_AtomicLoad: case Si_AtomicStore: case Si_AtomicExchange: case Si_AtomicCompareExchange: case Si_AtomicCompareExchangeWeak: case Si_AtomicIIncrement: case Si_AtomicIDecrement:
    case Si_AtomicIAdd: case Si_AtomicISub: case Si_AtomicSMin: case Si_AtomicUMin: case Si_AtomicSMax: case Si_AtomicUMax: case Si_AtomicAnd: case Si_AtomicOr: case Si_AtomicXor:
    case Si_AtomicFlagTestAndSet: case Si_AtomicFlagClear: sr_atomic(S, w); return;
    case Si_GroupAll: case Si_GroupAny: case Si_GroupBroadcast: case Si_GroupIAdd: case Si_GroupFAdd: case Si_GroupFMin: case Si_GroupUMin: case Si_GroupSMin: case Si_GroupFMax:
    case Si_GroupUMax: case Si_GroupSMax: sr_group(S, w); return;
    case Si_GroupAsyncCopy: sr_put(S, W(1), W(2), sf(S, "async_work_group_strided_copy(%s, %s, %s, %s, %s)", X(W(4)), X(W(5)), X(W(6)), X(W(7)), X(W(8)))); return;
    case Si_GroupWaitEvents: OUT("wait_group_events(%s, %s);\n", X(W(2)), X(W(3))); return;
    }
    if (sr_len(w) < 3 || !(x = sr_expr(S, W(1), W(2), op, w + 3, sr_len(w) - 3))) sr_error(S, "instruction %d is not supported", op);
    sr_put(S, w[1], w[2], x);
}

/* ---- the module ---- */

static int sr_result(int op) { /* the word with the number that an instruction defines, or 0 */
    if ((op >= Si_TypeVoid && op <= 38) || op == 7 || op == Si_ExtInstImport || op == Si_DecorationGroup || op == Si_Label || op == 322 || op == 327) return 1;
    if (op == Si_Undef || op == Si_ExtInst || (op >= Si_ConstantTrue && op <= Si_FunctionParameter) || op == Si_FunctionCall || (op >= Si_Variable && op <= Si_Load) || (op >= Si_AccessChain && op <= Si_InBoundsPtrAccessChain)
        || (op >= Si_VectorExtractDynamic && op <= Si_ImageRead) || (op >= 100 && op <= 215) || op == Si_AtomicLoad || (op >= Si_AtomicExchange && op <= Si_Phi) || op == Si_GroupAsyncCopy
        || (op >= Si_GroupAll && op <= 279) || (op >= 282 && op <= 286) || (op >= 291 && op <= 296) || op == 299 || op == 300 || (op >= 303 && op <= 316) || op == Si_AtomicFlagTestAndSet || (op >= 320 && op <= 328 && op != 322 && op != 327)
        || (op >= 333 && op <= 366) || (op >= Si_CopyLogical && op <= Si_PtrDiff) || op == Si_Expect || op == 5614 || op == 5615 || op == 6035) return 2;
    return 0;
}

static void sr_decorate(SR *S, SrId *i, const uint32_t *w, int at) {
    uint32_t v = at + 1 < sr_len(w) ? w[at + 1] : 0;
    switch (W(at)) {
    case 1: i->spec = (int)v + 1; break;
    case 10: i->packed = 1; break;
    case 11: i->builtin = (int)v + 1; break;
    case 21: i->vol = 1; break;
    case 28: i->sat = 1; break;
    case 38: if (v == 2) i->byval = 1; break;
    case 39: if (v > 3) sr_error(S, "invalid rounding"); i->round = (int)v + 1; break;
    case 41: { int e; i->link = sr_str(S, w, at + 1, &e); v = W(e); i->linktype = v == 1 ? 2 : v == 2 ? 3 : 1; break; }
    case 44: i->align = v && !(v & (v - 1)) && v <= 4096 ? (int)v : 0; break;
    }
}

static const char *sr_builtin(SR *S, uint32_t id, uint32_t t) { /* the value of a variable that is built in */
    static const struct { int b; const char *f; } three[] = {{24, "get_num_groups"}, {25, "get_local_size"}, {26, "get_group_id"}, {27, "get_local_id"}, {28, "get_global_id"}, {31, "get_global_size"},
        {32, "get_enqueued_local_size"}, {33, "get_global_offset"}},
        one[] = {{29, "get_local_linear_id"}, {30, "get_work_dim"}, {34, "get_global_linear_id"}, {36, "get_sub_group_size"}, {37, "get_max_sub_group_size"}, {38, "get_num_sub_groups"},
        {39, "get_enqueued_num_sub_groups"}, {40, "get_sub_group_id"}, {41, "get_sub_group_local_id"}};
    int b = sr_id(S, id)->builtin - 1, i;
    const char *e = sr_type(S, sr_base(S, t));
    for (i = 0; i < 8; i++) if (three[i].b == b) {
        if (sr_lanes(S, t) != 3 || sr_kind(S, t) != Si_TypeInt) break;
        return sf(S, "(%s)((%s)%s(0), (%s)%s(1), (%s)%s(2))", sr_type(S, t), e, three[i].f, e, three[i].f, e, three[i].f);
    }
    for (i = 0; i < 9; i++) if (one[i].b == b && sr_lanes(S, t) == 1) return sf(S, "(%s)%s()", e, one[i].f);
    sr_error(S, "the built-in variable %d is not supported", b);
    return "";
}

typedef struct { const char *p, *sub[40]; int n; } Mangled;
static const char *sr_mangled(SR *S, Mangled *m) { /* reads the next type of a mangled name; returns it in C, or "" for one with a name */
    static const char codes[] = "vbcahstijlmfd", *const types[] = {"void", "bool", "char", "char", "uchar", "short", "ushort", "int", "uint", "long", "ulong", "float", "double"};
    static const char *const spaces[] = {"__private ", "__global ", "__constant ", "__local "};
    const char *r = "", *q;
    int c = *m->p, n = 0;
    if (!c || S->depth > 50) sr_error(S, "invalid mangled name");
    S->depth++;
#define NUMBER() for (n = 0; pp_isdigit((unsigned char)*m->p); m->p++) if (n < 1000) n = n * 10 + *m->p - '0'
    if (c == 'P') { m->p++; r = sr_mangled(S, m); r = *r ? sf(S, "%s *", r) : r; }
    else if (c == 'D' && m->p[1] == 'v') { m->p += 2; NUMBER(); if (*m->p == '_') m->p++; r = sr_mangled(S, m); r = *r ? sf(S, "%s%d", r, n) : r; }
    else if (c == 'U' || c == 'K' || c == 'V' || c == 'r') {
        const char *as = "", *vol = "";
        for (; *m->p == 'U' || *m->p == 'K' || *m->p == 'V' || *m->p == 'r'; ) {
            if (*m->p == 'V') vol = "volatile ";
            if (*m->p++ != 'U') continue;
            NUMBER();
            if (n == 3 && !strncmp(m->p, "AS", 2) && m->p[2] >= '0' && m->p[2] <= '3') as = spaces[m->p[2] - '0'];
            for (; n && *m->p; n--) m->p++;
        }
        r = sr_mangled(S, m);
        r = *r ? sf(S, "%s%s%s", as, vol, r) : r;
    } else if (c == 'S') { /* the same as one before */
        for (m->p++; pp_isdigit((unsigned char)*m->p); m->p++) n = n * 10 % 1000 + *m->p - '0' + 1;
        if (*m->p == '_') m->p++;
        S->depth--;
        return n < m->n ? m->sub[n] : "";
    } else if (pp_isdigit(c)) { NUMBER(); for (; n && *m->p; n--) m->p++; }
    else {
        m->p += c == 'D' && m->p[1] ? 2 : 1;
        S->depth--;
        return (q = strchr(codes, c)) != NULL ? types[q - codes] : "";
    }
#undef NUMBER
    if (m->n < 40) m->sub[m->n++] = r;
    S->depth--;
    return r;
}

/* Clang leaves some built-in functions as calls of functions with their C++ names, such as _Z14convert_doublec. Defines
   such a function; returns 0 if it is something else. */
static int sr_leftover(SR *S, const uint32_t *w, const char *link) {
    const uint32_t *ft = sr_def(S, W(4)), *p = w;
    Mangled m = {0};
    const char *name, *call, *head;
    int n = 0, i, k = sr_kind(S, W(1)) == Si_TypeInt;
    if (strncmp(link, "_Z", 2)) return 0;
    for (m.p = link + 2; pp_isdigit((unsigned char)*m.p); m.p++) if (n < 1000) n = n * 10 + *m.p - '0';
    if (!n || strlen(m.p) < (size_t)n) return 0;
    name = cc_strn(S->C, m.p, (size_t)n);
    m.p += n;
    if (!bi_find(S->C, cc_id(S->C, name)) && strncmp(name, "sub_group_", 10) && strncmp(name, "get_", 4)) return 0;
    call = sf(S, "%s(", name);
    head = sf(S, "static %s _f%u(", sr_type(S, w[1]), (unsigned)w[2]);
    for (i = 0; i < sr_len(ft) - 3; i++) {
        uint32_t t = ft[i + 3];
        const char *want = sr_mangled(S, &m);
        const char *x = sf(S, "a%d", i);
        p = sr_next(S, p);
        if (!p || sr_op(p) != Si_FunctionParameter) sr_error(S, "wrong number of parameters");
        head = sf(S, "%s%s%s %s", head, i ? ", " : "", sr_type(S, t), x);
        if (*want) x = sf(S, sr_lanes(S, t) > 1 ? "as_%s(%s)" : "(%s)%s", want, x);
        call = sf(S, "%s%s%s", call, i ? ", " : "", x);
    }
    call = sf(S, "%s)", call);
    buf_f(&S->protos, "%s%s) { %s%s; }\n", head, sr_len(ft) > 3 ? "" : "void", sr_op(sr_def(S, w[1])) == Si_TypeVoid ? "" : "return ", k ? sr_as_type(S, w[1], call) : call);
    return 1;
}

static const uint32_t *sr_function(SR *S, const uint32_t *w) { /* returns the last instruction */
    uint32_t id = W(2), ret = W(1), ty = W(4);
    const uint32_t *ft = sr_def(S, ty), *p = w, *end;
    SrId *f = sr_id(S, id);
    const char *head;
    int n = 0, i, body = 0;
    if (sr_op(ft) != Si_TypeFunction) sr_error(S, "a function with the type of something else");
    for (i = 0; i < S->nent; i++) if (f->link && !strcmp(S->ent[i].name, f->link)) f->link = NULL; /* that is the name of the kernel */
    if (f->link && !sr_isname(S, f->link)) { if (f->linktype != 1) sr_error(S, "'%.100s' cannot be a name", f->link); f->link = NULL; }
    if (f->link && f->linktype == 2 && sr_leftover(S, w, f->link)) {
        f->link = NULL;
        for (p = sr_next(S, w); p && sr_op(p) != Si_FunctionEnd; p = sr_next(S, p)) if (sr_op(p) != Si_FunctionParameter) sr_error(S, "an imported function with a body");
        if (!p) sr_error(S, "a function without an end");
        return p;
    }
    head = sf(S, "%s%s %s(", f->link ? "" : "static ", sr_type(S, ret), f->link ? f->link : sf(S, "_f%u", (unsigned)id));
    S->decl.n = S->body.n = 0;
    while ((p = sr_next(S, p)) && sr_op(p) != Si_FunctionEnd) {
        int op = sr_op(p);
        if (op == Si_Function) sr_error(S, "a function without an end");
        if (op == Si_FunctionParameter) { head = sf(S, "%s%s%s _v%u", head, n++ ? ", " : "", sr_type(S, sr_w(S, p, 1)), (unsigned)sr_w(S, p, 2)); continue; }
        if (op == Si_Label) body = 1;
        if (op == Si_Variable) {
            SrId *v = sr_id(S, sr_w(S, p, 2));
            uint32_t t = sr_varof(S, p[1]);
            if (sr_w(S, p, 3) != SS_FUNCTION) sr_error(S, "a variable of this storage class in a function");
            buf_f(&S->decl, "%s _x%u%s;\n", sr_type(S, t), (unsigned)p[2], v->align > sr_align(S, t) ? sf(S, " __attribute__((aligned(%d)))", v->align) : "");
        } else if (op != Si_SampledImage && op != Si_Undef && sr_result(op) == 2) {
            uint32_t t = sr_w(S, p, 1);
            int k = sr_op(sr_def(S, t));
            if (k == Si_TypeImage || k == Si_TypeSampler) sr_error(S, "images and samplers cannot be calculated");
            if (k != Si_TypeVoid) buf_f(&S->decl, "%s _v%u;\n", sr_type(S, t), (unsigned)sr_w(S, p, 2));
            if (op == Si_Phi) buf_f(&S->decl, "%s _i%u;\n", sr_type(S, t), (unsigned)p[2]);
        }
        for (i = 1; i < sr_len(p); i++) if (p[i] < S->bound && S->id[p[i]].builtin && S->id[p[i]].w && S->id[p[i]].seen != 2) { /* a copy of the variable; if the word is something else, that does no harm */
            uint32_t t = sr_varof(S, sr_typeof(S, p[i]));
            S->id[p[i]].seen = 2;
            buf_f(&S->decl, "%s _x%u = %s;\n", sr_type(S, t), (unsigned)p[i], sr_builtin(S, p[i], t));
        }
    }
    if (!(end = p)) sr_error(S, "a function without an end");
    if (n != sr_len(ft) - 3) sr_error(S, "wrong number of parameters");
    head = sf(S, "%s%s)", head, n ? "" : "void");
    buf_f(&S->protos, "%s%s;\n", f->linktype == 2 && f->link ? "extern " : "", head);
    if (body) {
        for (p = sr_next(S, w); p != end; p = sr_next(S, p)) if (sr_op(p) != Si_FunctionParameter) sr_ins(S, p, ret);
        buf_f(&S->funcs, "%s {\n", head);
        buf_put(&S->funcs, S->decl.p ? S->decl.p : "", S->decl.n);
        buf_put(&S->funcs, S->body.p, S->body.n);
        buf_f(&S->funcs, "}\n");
    } else if (!f->link) sr_error(S, "a function without a body");
    for (i = 1; i < (int)S->bound; i++) if (S->id[i].seen == 2) S->id[i].seen = 0;
    return end;
}

static void sr_kernel(SR *S, SrEntry *e) { /* the function that can be launched */
    const uint32_t *w = sr_def(S, e->fn), *p;
    const char *call = "";
    int n = 0;
    if (sr_op(w) != Si_Function) sr_error(S, "an entry point that is not a function");
    if (!sr_isname(S, e->name)) sr_error(S, "'%.100s' cannot be the name of a kernel", e->name);
    buf_f(&S->funcs, "__kernel ");
    if (e->veclen) buf_f(&S->funcs, "__attribute__((vec_type_hint(%s))) ", e->veclen);
    if (e->reqd[0]) buf_f(&S->funcs, "__attribute__((reqd_work_group_size(%d, %d, %d))) ", e->reqd[0], e->reqd[1], e->reqd[2]);
    if (e->hint[0]) buf_f(&S->funcs, "__attribute__((work_group_size_hint(%d, %d, %d))) ", e->hint[0], e->hint[1], e->hint[2]);
    buf_f(&S->funcs, "void %s(", e->name);
    for (p = sr_next(S, w); p && sr_op(p) == Si_FunctionParameter; p = sr_next(S, p)) {
        SrId *a = sr_id(S, sr_w(S, p, 2));
        uint32_t t = p[1];
        const uint32_t *d = sr_def(S, t);
        const char *name = a->name && sr_isname(S, a->name) && strcmp(a->name, e->name) ? a->name : sf(S, "a%d", n), *ty = sr_type(S, t);
        if (sr_op(d) == Si_TypePointer) {
            int k = sr_op(sr_def(S, d[3]));
            if (d[2] == SS_FUNCTION) { if (!a->byval) sr_error(S, "a kernel cannot take a pointer to private memory"); ty = sr_type(S, d[3]); }
            else if (k == Si_TypeInt || k == Si_TypeFloat || k == Si_TypeVector) ty = sf(S, "%s %s *", sr_as(S, d[2]), sr_type(S, d[3])); /* readable, for clGetKernelArgInfo */
        }
        buf_f(&S->funcs, "%s%s %s", n ? ", " : "", ty, name);
        call = sf(S, "%s%s%s%s", call, n++ ? ", " : "", a->byval ? "&" : "", name);
    }
    buf_f(&S->funcs, ") { %s(%s); }\n", sr_id(S, e->fn)->link ? sr_id(S, e->fn)->link : sf(S, "_f%u", (unsigned)e->fn), call);
}

static void sr_module(SR *S) {
    const uint32_t *w, *end = S->code + S->n;
    int i, op, model = 0;
    /* all numbers and decorations first */
    for (w = S->code + 5; w < end; w += sr_len(w)) {
        if (!sr_len(w) || sr_len(w) > end - w) sr_error(S, "an instruction does not end inside of the module");
        op = sr_op(w);
        if ((i = sr_result(op))) { SrId *d = sr_id(S, W(i)); if (d->w) sr_error(S, "the number %u is defined twice", (unsigned)w[i]); d->w = w; }
        switch (op) {
        case Si_Capability: {
            static const struct { int c; const char *s; } no[] = {{1, "Shader"}, {17, "Pipes"}, {19, "DeviceEnqueue"}, {38, "GenericPointer"}};
            for (i = 0; i < 4; i++) if (W(1) == (uint32_t)no[i].c) sr_error(S, "the capability %s is not supported", no[i].s);
            break;
        }
        case Si_MemoryModel: if (W(1) != 2 || W(2) != 2) sr_error(S, "it is not for OpenCL with addresses of 64 bits"); model = 1; break;
        case Si_ExtInstImport: { const char *s = sr_str(S, w, 2, NULL); if (!strcmp(s, "OpenCL.std")) S->ocl = w[1]; else if (!strncmp(s, "NonSemantic.", 12) || strstr(s, "DebugInfo")) sr_id(S, w[1])->seen |= 4; break; }
        case Si_Name: sr_id(S, W(1))->name = sr_str(S, w, 2, NULL); break;
        case Si_Decorate: sr_decorate(S, sr_id(S, W(1)), w, 2); break;
        case Si_EntryPoint: if (W(1) != 6) sr_error(S, "an entry point that is not a kernel"); S->nent++; break;
        }
    }
    if (!model) sr_error(S, "it has no memory model");
    S->ent = cc_alloc(S->C, (size_t)(S->nent + 1) * sizeof *S->ent);
    memset(S->ent, 0, (size_t)(S->nent + 1) * sizeof *S->ent);
    S->nent = 0;
    for (w = S->code + 5; w < end; w += sr_len(w)) switch (sr_op(w)) {
        case Si_GroupDecorate: {
            SrId *g = sr_id(S, W(1));
            for (i = 2; i < sr_len(w); i++) {
                SrId *d = sr_id(S, w[i]);
                if (g->spec) d->spec = g->spec;
                if (g->builtin) d->builtin = g->builtin;
                if (g->link) { d->link = g->link; d->linktype = g->linktype; }
                if (g->align) d->align = g->align;
                if (g->round) d->round = g->round;
                d->sat |= g->sat; d->packed |= g->packed; d->byval |= g->byval; d->vol |= g->vol;
            }
            break;
        }
        case Si_EntryPoint: S->ent[S->nent].fn = W(2); S->ent[S->nent++].name = sr_str(S, w, 3, NULL); break;
        case Si_ExecutionMode: case Si_ExecutionModeId:
            for (i = 0; i < S->nent; i++) if (S->ent[i].fn == W(1)) {
                uint32_t m = W(2);
                int k;
                if (m == 17 || m == 18 || m == 38 || m == 39) for (k = 0; k < 3; k++) (m == 17 || m == 38 ? S->ent[i].reqd : S->ent[i].hint)[k] = m > 18 ? sr_consti(S, W(3 + k), 1) : (int)W(3 + k);
                if (m == 30) { /* the type: in the lower half 0 to 5 are char to long, half, float, double; the upper half is the number of lanes */
                    static const char *const ty[] = {"char", "short", "int", "long", "half", "float", "double"};
                    uint32_t v = W(3) & 65535, l = w[3] >> 16;
                    if (v < 7 && (l == 0 || l == 1 || l == 2 || l == 3 || l == 4 || l == 8 || l == 16)) S->ent[i].veclen = l < 2 ? ty[v] : sf(S, "%s%u", ty[v], (unsigned)l);
                }
                if (m == 31) S->nocontract = 1;
            }
            break;
    }
    /* then everything in order */
    for (w = S->code + 5; w && w < end; w = sr_next(S, w)) {
        op = sr_op(w);
        if (op >= Si_TypeVoid && op <= 38) sr_deftype(S, W(1));
        else if (op == Si_Function) w = sr_function(S, w);
        else if (op == Si_Variable) {
            uint32_t id = W(2), sc = W(3), t = sr_varof(S, w[1]);
            SrId *v = sr_id(S, id);
            const char *al = v->align > sr_align(S, t) ? sf(S, " __attribute__((aligned(%d)))", v->align) : "";
            if (v->builtin) continue;
            if (sc != SS_UNIFORMCONSTANT && sc != SS_WORKGROUP && sc != SS_CROSSWORKGROUP) sr_error(S, "a variable of storage class %u outside of functions", (unsigned)sc);
            if (sc == SS_WORKGROUP) buf_f(&S->types, "__local %s _x%u%s;\n", sr_type(S, t), (unsigned)id, al);
            else if (v->linktype == 2) buf_f(&S->types, "extern %s %s %s;\n", sr_as(S, sc), sr_type(S, t), sr_varname(S, id));
            else buf_f(&S->types, "%s%s %s %s%s = %s;\n", v->link ? "" : "static ", sr_as(S, sc), sr_type(S, t), sr_varname(S, id), al, sr_len(w) > 4 ? sr_x(S, w[4], 1) : sr_kind(S, t) == Si_TypeArray || sr_kind(S, t) == Si_TypeStruct ? "{0}" : sr_null(S, t));
        }
    }
    for (i = 0; i < S->nent; i++) sr_kernel(S, &S->ent[i]);
}

static uint32_t *sr_load(const void *il, size_t size, size_t *n) { /* a copy in the order of bytes of this machine, or NULL */
    uint32_t *c, m;
    size_t i;
    if (!il || size < 20 || size % 4 || size / 4 > 1u << 28) return NULL;
    if (!(c = malloc(size))) return NULL;
    memcpy(c, il, size);
    *n = size / 4;
    m = c[0];
    if (m == 0x03022307) for (i = 0; i < *n; i++) c[i] = c[i] >> 24 | (c[i] >> 8 & 0xff00) | (c[i] << 8 & 0xff0000) | c[i] << 24;
    if (c[0] != 0x07230203 || c[1] >> 16 != 1 || (c[1] >> 8 & 255) > 6 || !c[3] || c[3] > 1u << 22) { free(c); return NULL; }
    return c;
}

int rh_spirv_specs(const void *il, size_t size, rh_Spec *out, int cap) {
    size_t n;
    uint32_t *c = sr_load(il, size, &n), *w, *d;
    int count = 0;
    if (!c) return -1;
    for (w = c + 5; w < c + n; w += w[0] >> 16) {
        if (!(w[0] >> 16) || w[0] >> 16 > (size_t)(c + n - w)) { free(c); return -1; }
        if ((w[0] & 65535) == Si_Decorate && w[0] >> 16 > 3 && w[2] == 1) {
            uint32_t bytes = 1; /* the constant and its type */
            for (d = w; d < c + n && d[0] >> 16 && d[0] >> 16 <= (size_t)(c + n - d); d += d[0] >> 16)
                if ((d[0] & 65535) == Si_SpecConstant && d[0] >> 16 > 3 && d[2] == w[1]) {
                    uint32_t *t;
                    for (t = c + 5; t < d; t += t[0] >> 16) if (((t[0] & 65535) == Si_TypeInt || (t[0] & 65535) == Si_TypeFloat) && t[0] >> 16 > 2 && t[1] == d[1]) bytes = t[2] / 8;
                    break;
                }
            if (count < cap) { out[count].id = w[3]; out[count].size = bytes; out[count].value = 0; out[count].set = 0; }
            count++;
        }
    }
    free(c);
    return count;
}

char *rh_read_spirv(const void *il, size_t size, rh_Spec *spec, int nspec, char **log) {
    static const rh_Options none = {0};
    CC *C = cc_new(&none);
    SR *S = cc_xalloc(NULL, sizeof *S);
    char *volatile text = NULL;
    memset(S, 0, sizeof *S);
    S->C = C;
    S->spec = spec;
    S->nspec = nspec;
    if (!(S->code = sr_load(il, size, &S->n))) buf_f(&C->log, "error: this is not SPIR-V\n");
    else if (!setjmp(C->err)) {
        Buf out = {0};
        S->bound = S->code[3];
        S->id = cc_xalloc(NULL, S->bound * sizeof *S->id);
        memset(S->id, 0, S->bound * sizeof *S->id);
        sr_module(S);
        buf_f(&out, "%s%s", SR_MARK, S->nocontract ? "#pragma OPENCL FP_CONTRACT OFF\n" : "");
        if (S->types.n) buf_put(&out, S->types.p, S->types.n);
        if (S->protos.n) buf_put(&out, S->protos.p, S->protos.n);
        if (S->funcs.n) buf_put(&out, S->funcs.p, S->funcs.n);
        buf_put(&out, "", 1);
        text = out.p;
    }
    if (log) *log = cc_takelog(C);
    free(S->code); free(S->id); free(S->types.p); free(S->protos.p); free(S->funcs.p); free(S->decl.p); free(S->body.p);
    free(S);
    cc_delete(C);
    return text;
}
#undef X
#undef SX
#undef W
#undef OUT
#undef NEEDS
#undef ARGS
#undef PTR
