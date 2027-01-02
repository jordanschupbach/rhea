/* Declarations shared by the parts of the compiler. They are all included by
   cc.c, so that everything but the interface in rhcc.h is static. */
#include "rhcc.h"
#include <float.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Ident Ident;
typedef struct Type Type;
typedef struct Sym Sym;
typedef struct Node Node;
typedef struct Tok Tok;
typedef struct Macro Macro;
typedef struct CC CC;

typedef struct { char *p; size_t n, cap; } Buf;

/* ---- tokens ---- */

enum {
    /* single characters stand for themselves */
    T_SHL = 128, T_SHR, T_LE, T_GE, T_EQ, T_NE, T_LAND, T_LOR, T_INC, T_DEC, T_ARROW, T_ELLIPSIS, T_PASTE,
    T_ADDA, T_SUBA, T_MULA, T_DIVA, T_MODA, T_SHLA, T_SHRA, T_ANDA, T_ORA, T_XORA,
    T_ID, T_NUM, T_STR, T_CHR, T_EOF
};

typedef struct File { struct File *next; const char *name, *buf; int once, fromdisk, dir; } File; /* dir: the number of the directory it was found in + 1 */
typedef struct Hide { struct Hide *next; Ident *id; } Hide;

struct Tok {
    Tok *next;
    const char *s;     /* spelling */
    Ident *id;
    File *file;
    const char *at;    /* where in the file, for messages */
    Hide *hide;
    int len, line;     /* line: as changed by #line */
    uint8_t k, bol, sp, pack; /* pack: #pragma pack where it stands, in C++ */
};

struct Macro {
    Ident **param; int nparam; /* -1: object-like */
    int variadic, special;
    Tok *body;
};

/* ---- keywords ---- */

#define KEYWORDS(X) \
    X(void) X(bool) X(char) X(short) X(int) X(long) X(float) X(double) X(half) X(signed) X(unsigned) \
    X(uchar) X(ushort) X(uint) X(ulong) \
    X(struct) X(union) X(enum) X(typedef) X(extern) X(static) X(auto) X(register) X(inline) \
    X(const) X(volatile) X(restrict) X(global) X(local) X(constant) X(private) X(kernel) \
    X(read_only) X(write_only) X(read_write) X(thread_local) X(typeof) X(alignas) X(atomic) X(int128) X(complex) X(auto_type) X(attribute) \
    X(if) X(else) X(while) X(do) X(for) X(switch) X(case) X(default) X(break) X(continue) X(goto) X(return) \
    X(sizeof) X(alignof) X(vec_step) X(static_assert) X(generic) X(asm) X(real) X(imag) X(label) X(vector) /* vector: uchar4 and so on */
#define X(k) K_##k,
enum { K_NONE, KEYWORDS(X) K_END };
#undef X

struct Ident {
    Ident *next;
    unsigned hash;
    int len, kw;
    uint8_t vkind, vlen; /* K_vector */
    Macro *mac;
    Sym *sym;            /* variable, function, typedef or enumerator */
    Type *tag;
    Sym *label;          /* a label of the block: __label__ */
    int at[3];           /* of each kind: 1 + where it was bound last */
    Sym *flabel, *ffn;   /* the label of function ffn with this name */
    int builtin;         /* index into builtins + 1 */
    char s[1];
};

/* ---- types ---- */

enum { VOID, BOOL, CHAR, UCHAR, SHORT, USHORT, INT, UINT, LONG, ULONG, HALF, FLOAT, DOUBLE,
       PTR, ARRAY, FUNC, STRUCT, VEC,
       LDBL, INT128, UINT128, CPLX /* host programs only: long double, __int128, _Complex of base; see gen_wide.c */ };
enum { Q_CONST = 1, Q_VOLATILE = 2, Q_RESTRICT = 4, Q_ATOMIC = 8 };

typedef struct Field { struct Field *next; Ident *name; Type *ty; int64_t off; Tok *tok; int bits, pos, isbit, packed; } Field; /* bits from bit pos on, if isbit; 2: not inside of one number of its type */
typedef struct { Field *fields; int64_t size; int align, complete, isunion, packed; Ident *tag; struct Class *cx; } Rec; /* cx: C++ */
typedef struct { struct TArg *v; int n; } TArgs; /* C++: the arguments of a template */

struct Type {
    uint8_t kind, q, as;
    int align;      /* set by an attribute, or 0 */
    int64_t len;    /* arrays: -1 if not known yet; vectors: lanes */
    Node *vsize;    /* arrays whose size is known when the program runs: the bytes; len is -1 */
    Type *base;     /* element, pointee, or result */
    Rec *rec;
    Field *params;  /* functions */
    int variadic;       /* 2: "()", which says nothing */
    /* C++, see cxx/cxx.h */
    uint8_t cx, nothrow; /* cx: XT_..; nothrow: 1, or 2 if the tokens from x on say so */
    Type *cls;
    void *x, *y;
    TArgs args;
};

/* ---- syntax trees ---- */

enum { /* also IR operations */
    O_ADD, O_SUB, O_MUL, O_DIV, O_REM, O_AND, O_OR, O_XOR, O_SHL, O_SHR,
    O_EQ, O_NE, O_LT, O_LE, O_GT, O_GE, O_NEG, O_NOT
};
#define ISCMP(o) ((o) >= O_EQ && (o) <= O_GE)

enum {
    N_ICONST = 32, N_FCONST, N_STR, N_VAR, N_DEREF, N_MEMBER, N_SWZ, N_ADDR, N_CAST, N_SPLAT, N_BIN, N_UN, N_LNOT,
    N_LAND, N_LOR, N_COND, N_ASSIGN, N_ASGOP, N_INCDEC, N_COMMA, N_CALL, N_BUILTIN, N_VECLIT, N_COMPLIT,
    N_PADD, N_PDIFF, N_DECAY, N_BITS, N_CONVERT, N_ZERO, N_FUNC, N_VASTART, N_VAARG, N_BLOCK, N_TRAP,
    N_ATOMIC, N_CPLX, N_LABADDR, N_ALLOCA, N_FRAMEADDR, N_CONSTP,
    S_EXPR, S_IF, S_LOOP, S_SWITCH, S_CASE, S_BREAK, S_CONTINUE, S_GOTO, S_LABEL, S_RETURN, S_BLOCK, S_DECL, S_ASM
};

struct Node {
    uint8_t op, sub;      /* sub: O_.. */
    uint8_t post, sat, rnd;
    uint8_t swz[16];
    Tok *tok;
    Type *ty;
    Type *cty;            /* N_ASGOP: the type of the calculation */
    Node *a, *b, *c, *d;
    Node *next;           /* in lists of arguments and statements */
    Sym *sym;
    int64_t i, hi;        /* hi: the upper half of an __int128; the last value of a range of cases */
    long double f;
    int bits, pos;        /* N_MEMBER: a bit-field */
    int label;            /* S_CASE, during code generation */
    Sym *vla;             /* statements: the last array of variable size that exists there */
    struct Asm *as;       /* S_ASM */
    /* C++ */
    uint8_t cat;          /* 1: an lvalue, 2: an expiring value, 0: C's rules or a new value */
    Type *dty;            /* names: the type in the declaration */
    void *x;
};

/* Initial values, flattened: one scalar, vector or structure at an offset. */
typedef struct Init { struct Init *next; int64_t off; Type *ty; Node *n; int bits, pos, split; } Init; /* split: a bit-field as in Field.isbit 2 */

typedef struct { int64_t off; int global; int64_t add; int minus, size, pc; } Reloc; /* minus: the address of this global + 1 is subtracted; size: of the number then; pc: the distance from here, 2 in the same section, 3 to this very function */
typedef struct {
    int64_t size; int align, isstr; char *data; Reloc *rel; int nrel, crel, used, out; int64_t at;
    /* host programs */
    const char *name;     /* NULL: none that others can see */
    uint8_t isfunc, def, isstatic, hidden, tls, readonly, weak;
    const char *section, *alias;
    int isvar;            /* OpenCL: a variable at at in the block of variables, not a constant */
    int label;            /* of the function fn: the address of a label */
    int sym;              /* in the object file */
    struct Sym *fn;
} Global;

enum { SY_VAR, SY_FUNC, SY_TYPEDEF, SY_ENUM, SY_LABEL };
struct Sym {
    uint8_t kind, isglobal, isstatic, isextern, isparam, addrtaken, iskernel, busy, prelude, istls, hidden, weak, queued, isinline, external, gnuinline, defined, tentative, noinline, small, hasvla, hasalloca, start, end, isvla, knr;
    int access;          /* parameters that are images: K_read_only and so on, or 0 */
    const char *asmname, *section, *alias;
    Ident *name;
    Type *ty;
    Tok *tok;
    Sym *next;
    int64_t val;
    /* variables */
    Init *init;
    int hasinit;
    int global;          /* index + 1 */
    int reg, slot;       /* while generating code */
    int kern;            /* SPIR-V: a __local variable outside of functions; the last kernel that has a place for it, or -1; else 0 */
    /* functions */
    Sym *params;
    Node *body;
    Sym *labels;
    Tok *brace;          /* the end of the body */
    int reqd[3], hint[3];
    const char *attrs;
    /* C++ */
    struct Decl *cxd;    /* its declaration */
    uint8_t externc_;    /* extern "C" */
    uint8_t life;        /* a variable with a declaration, not a temporary object */
    uint8_t sret;        /* returns its first argument, where it made its result */
    Sym *vtt;            /* constructors for base classes: the parameter after "this" */
    Sym *fwd;            /* the object is made in this variable instead */
    Sym *outer; Node *dtor; /* the variable before it that has a destructor; what destroys this one */
    Sym *flag;           /* a temporary object that is only made sometimes, but stays: an int that says so */
};

/* ---- IR: a list of instructions per kernel, over typed registers ---- */

/* Registers are I32, I64, F32 or F64. Smaller integers are kept extended to 32
   bits by their own signedness. The unsigned types only choose the operation. */
enum { TNONE, I8, U8, I16, U16, I32, U32, I64, U64, F32, F64, F80, V128 /* these two are only in memory: I_X87 and places of the C ABI */, F16 /* only in gen.c: a float that half can hold */ };

enum { /* after O_NOT; d is the result, a b c the operands */
    I_LABEL = 32, I_JMP, I_BR, I_BRZ, I_RET,   /* imm: the label */
    I_MOV, I_ICONST, I_FCONST,
    I_SLOT, I_LOCAL, I_GLOBAL,                 /* addresses: slot, offset in local memory, global variable */
    I_ARG,                                     /* loads mt from the argument block at imm */
    I_CTX,                                     /* imm: CX_.. */
    I_SEL,                                     /* a ? b : c */
    I_EXT,                                     /* to the small type mt */
    I_CVT,                                     /* from mt to ty */
    I_BITS,
    I_LOAD, I_STORE,                           /* memory type mt, address a + imm, value b */
    I_ATOM,                                    /* sub: AT_..; address a, operands b, c */
    I_BARRIER, I_FENCE,                        /* imm: flags */
    I_WAVE,                                    /* GPUs: work-items of a sub-group together. sub: W_..; value a of type mt, work-item b */
    I_MATH,                                    /* sub: M_.. */
    I_MULHI, I_CLZ, I_POPC,
    I_F2H, I_H2F,                              /* a float to the 16 bits of the nearest half, and back */
    /* host programs only */
    I_ENTRY,                                   /* call[0]: where the arguments arrive */
    I_TRAP,
    I_CALL,                                    /* imm: index of the Call */
    I_ALLOCA, I_SETSP,                         /* d: the address of a new bytes on the stack; the stack pointer is a, or that at the entry */
    I_X87,                                     /* on long doubles in memory: a op b to c, see gen_wide.c */
    I_ADDC, I_SUBC,                            /* 1 if a + b, a - b carry; c: a carry that is added, or 0 */
    I_ASM, I_IJMP, I_FADDR,                    /* imm: index of the Asm; to the address a of a label; the frame (0) or return address (1) */
    I_EDGE,                                    /* C++: the call before it may throw and continue at the label imm */
    I_FRAME,  /* address: imm bytes into the registers saved at the entry, or 1 << 20 and more into the arguments on the stack */
    I_DUAL                                     /* derivatives: sub: DU_..; only until dual.c is done */
};
enum { DU_SEED, DU_PART, DU_OFF, DU_ON, DU_RULE, DU_END, DU_CHAIN, DU_DONE, DU_NONE }; /* see dual.c */
enum { CX_LID, CX_GROUP = 3, CX_LSIZE = 6, CX_NGROUPS = 9, CX_OFFSET = 12, CX_DIM = 15, CX_PRINTF };
enum { W_ADD, W_MIN, W_MAX, W_INCLUSIVE = 3, W_EXCLUSIVE = 6 /* these two plus one of the first three */, W_CAST = 9, W_BARRIER, W_ELECT /* 1 for one of them */, W_SIZE, W_MOST, W_COUNT, W_ID, W_LID, W_ALL, W_ANY /* only in the syntax tree */ };
enum { AT_ADD, AT_SUB, AT_XCHG, AT_CAS, AT_MIN, AT_MAX, AT_AND, AT_OR, AT_XOR, AT_NAND, AT_LOAD, AT_STORE, AT_CMPXCHG, AT_FENCE /* the last four only in the syntax tree */ };

typedef struct {
    uint8_t op, ty, mt, as, sub, vol;
    int d, a, b, c;
    union { int64_t i; double f; } u;
    uint32_t loc;           /* where it comes from, see dwarf.c */
} Ins;

typedef struct { int64_t size; int align; } Slot;
/* Where the C ABI wants a value: 0 to 5 general registers for arguments, 16 to 23 xmm registers, 32 and more
   an offset on the stack + 32. For results 0 is rax, 1 rdx, 16 xmm0, 17 xmm1. */
typedef struct { int r, at; uint8_t ty; } Place;
typedef struct { Place *arg; int narg, nres, fn, global, nfp; int64_t stack; Place res[2]; int x87[2]; int pad, act; uint8_t mode, landing; } Call; /* fn: a register, or 0 and global + 1; x87: where to store long doubles that come back in st(0) and st(1) */
/* C++: pad: the label where an exception from it goes, act: what may catch it; mode: 1 it may throw, 2 and then the
   program ends; landing: no call, but what the registers have when an exception arrives */
/* asm("template" : outputs : inputs : clobbers). r: a register of the IR with the value, or the address for 'm'. */
typedef struct { const char *con, *name; Node *n; int r, in, out, kind, ty, tie, hw, sz, early, low; int64_t i; int glob; } AsmOp;
/* kind: 'r', 'x', 'm', 'i', or 'M' for one that is where its tie is; in: the value before, for "+"; tie: an operand that has
   to be in the same place + 1; hw: the register it wants, or -1; early: written before all inputs are read; low: rax to rdx only */
typedef struct Asm { const char *text; AsmOp *op; int nop, nout; unsigned clob; } Asm;
typedef struct {
    const char *name;
    Ins *ins; int nins, cins;
    uint8_t *reg; int nreg, creg;   /* types; register 0 is not used */
    Slot *slot; int nslot, cslot;
    int nlabel;
    Call *call; int ncall, ccall;   /* host programs */
    Place ret[2]; int nret, x87[2];
    Asm **as; int nas, cas;
    int *taken; int ntaken, ctaken; /* labels whose address is used: pairs of label and global */
    int tuser;                      /* those from here on belong to the program, the others to switches; see op_ijmp */
    int npin;                       /* in opt.c */
    int variadic, global;           /* global: index + 1 */
    int lsda, ehp, ehs, *ehty, nehty, cehty, *act, nact, cact; /* C++: see gen_cxx.c */
    int vagp, vafp, vastack;        /* the places taken by the arguments before "..." */
    struct { Sym *s; int slot, scope; } *dv; int ndv, cdv; /* for debuggers: variables, */
    struct { int up, from, to; } *ds; int nds, cds, scope;  /* and blocks, from one instruction to another */
    uint32_t loc; int body;
} Func;

/* The math functions that a target may have: name, number of operands, and
   whether GPUs have it for float and for double. */
#define MATH(X) \
    X(SQRT, sqrt, 1, 1, 1) X(FABS, fabs, 1, 1, 1) X(FLOOR, floor, 1, 1, 1) X(CEIL, ceil, 1, 1, 1) \
    X(TRUNC, trunc, 1, 1, 1) X(RINT, rint, 1, 1, 1) X(FMA, fma, 3, 1, 1) X(FMIN, fmin, 2, 1, 1) \
    X(FMAX, fmax, 2, 1, 1) X(COPYSIGN, copysign, 2, 1, 1) \
    X(ROUND, round, 1, 0, 0) X(FMOD, fmod, 2, 0, 0) X(REMAINDER, remainder, 2, 0, 0) \
    X(ACOS, acos, 1, 0, 0) X(ACOSH, acosh, 1, 0, 0) X(ASIN, asin, 1, 0, 0) X(ASINH, asinh, 1, 0, 0) \
    X(ATAN, atan, 1, 0, 0) X(ATAN2, atan2, 2, 0, 0) X(ATANH, atanh, 1, 0, 0) X(CBRT, cbrt, 1, 0, 0) \
    X(COS, cos, 1, 0, 0) X(COSH, cosh, 1, 0, 0) X(ERF, erf, 1, 0, 0) X(ERFC, erfc, 1, 0, 0) \
    X(EXP, exp, 1, 0, 0) X(EXP2, exp2, 1, 0, 0) X(EXP10, exp10, 1, 0, 0) X(EXPM1, expm1, 1, 0, 0) \
    X(HYPOT, hypot, 2, 0, 0) X(LGAMMA, lgamma, 1, 0, 0) X(LOG, log, 1, 0, 0) X(LOG2, log2, 1, 0, 0) \
    X(LOG10, log10, 1, 0, 0) X(LOG1P, log1p, 1, 0, 0) X(NEXTAFTER, nextafter, 2, 0, 0) \
    X(POW, pow, 2, 0, 0) X(SIN, sin, 1, 0, 0) X(SINH, sinh, 1, 0, 0) X(TAN, tan, 1, 0, 0) \
    X(TANH, tanh, 1, 0, 0) X(TGAMMA, tgamma, 1, 0, 0) \
    X(NSIN, native_sin, 1, 1, 0) X(NCOS, native_cos, 1, 1, 0) X(NEXP2, native_exp2, 1, 1, 0) \
    X(NLOG2, native_log2, 1, 1, 0) X(NRSQRT, native_rsqrt, 1, 1, 0) X(NRECIP, native_recip, 1, 1, 0) \
    X(NDIV, native_divide, 2, 1, 1)
#define X(id, name, n, f, d) M_##id,
enum { MATH(X) M_END };
#undef X

/* the kinds of N_BUILTIN */
enum {
    B_NONE, B_ELEM,  /* works on every lane alone */
    B_GEOM, B_WI, B_BARRIER, B_FENCE, B_NAN, B_ANY, B_ALL, B_VLOAD, B_VSTORE, B_VLOADH, B_VSTOREH, B_ATOMIC, B_ATOMIC2, /* that of OpenCL C 2.0 */
    B_COPY, B_SCOPY, B_WAIT, B_PREFETCH, B_PRINTF, B_IMAGE, B_GROUP, B_SUBGROUP, B_WAVE, B_SHUFFLE, B_SHUFFLE2, B_CONVERT, B_AS, B_DUAL
};

/* ---- the compiler ---- */

typedef struct SavedMacro { struct SavedMacro *next; Ident *id; Macro *mac; } SavedMacro;

typedef struct Chunk { struct Chunk *next; } Chunk;
typedef struct Bind { int kind; Ident *id; void *old; int oldat; } Bind; /* kind 0 symbol, 1 tag */

struct CC {
    const rh_Options *o;
    jmp_buf err;
    Buf log;
    Chunk *chunks; char *ap, *aend;
    Ident *tab[1024];
    char *opts;                         /* own copy of the options */
    const char **ipath; int nipath, cipath;
    int fp32const, nowarn, werror, kernel_arg_info, std;

    /* preprocessor */
    File *files, *file;
    const char *lp;                     /* while reading a file */
    int line, lineadd;
    const char *linename;
    int counter;
    Tok *in;                            /* tokens still to be expanded */
    int *ifs; int nifs, cifs;           /* states of open #if groups */
    struct Inc { File *f; int nifs; } inc[64]; int ninc;
    struct SavedMacro *saved;           /* #pragma push_macro */
    int pack, packs[32], npacks;        /* #pragma pack: the most that a member is aligned to, or 0 */
    int inprelude;
    int plain;                          /* the input has no macros: it is a text of bi_table */
    int nbuiltin;                       /* bind has names of the program from here on; before it are our own types, and what bi_lazy hides */
    int host;                           /* C for this computer, not OpenCL C */
    int nofuse, nocontract;  /* no x * y + z in one step: in our own functions; in the program */
    struct Attr *preattr;               /* attributes read before a declaration */
    void *sattr;                        /* where pd_specs leaves attributes */

    /* parser */
    Tok *t;
    struct Cxx *cx; jmp_buf *soft;      /* C++: its parser; where errors are caught that only mean "does not fit" */
    Type *base[UINT128 + 1], *t_size, *t_str;
    Bind *bind; int nbind, cbind, scope;  /* scope: where the names of the block begin */
    Sym *fn;                            /* the function being parsed */
    Sym *funcs, **funcend;
    int inloop, inswitch;
    int access;                         /* read_only and so on: the last one that was read, K_.. */
    Node **vlapre; int inproto;         /* where declarations of hidden variables go, or NULL */
    Sym *vlasp;                         /* the last array of variable size of the block */
    Node *sw; Type *swty;
    Global *glob; int nglob, cglob; int64_t ndata; /* ndata: bytes in all, for kernels */
    int64_t varsize;                    /* bytes of the program-scope variables */
    int hidden;                         /* where the hidden arguments of the kernel are */
    int subgroups, waves;               /* the kernel uses them; as whole work-groups, and those of the device */
    int spirv;                          /* the source was made by read_spirv.c */
    int groupmem;                       /* local memory for the functions of group.cl, + 1 */
    rh_Str *str; int nstr, cstr;
    Sym **todo; int ntodo, ctodo;       /* functions of the host to generate */
    Sym *externs;                       /* functions of all sources, for linking */

    /* code generation */
    Func *f;
    rh_Kernel *k;
    int brk, cont, retlab, retreg, hasvla; /* hasvla: the function being generated gives back memory of the stack */
    Type *retty;
    int localsize, barrier, printfs, depth;
    struct Eh *eh, *brkeh, *conteh, *reteh; /* C++, gen_cxx.c: what to do at the end of blocks */
    int cxsrc; /* the file is C++ */
    struct Dwarf *dwarf; int debug; uint32_t loc; Tok *brace; /* debug: 1 lines, 2 variables too; loc: of what is being generated; brace: the end of the last block */
    int dual, wantdual, nodual; /* the program takes derivatives, see dual.c; it does, but that was not known; while generating what has none to follow */
    int cond, cleancond, basevar; /* basevar: the constructor or destructor is that for base classes */
    Ins *cold; int ncold, ccold;
    Ins *duin; void *dutape;            /* what dual.c is working on */
    int *word, nword, cword, cie[2];

    Func **fnv; int nfn, cfn;
    rh_Kernel *kern; int nkern, ckern;
};

static void *cc_alloc(CC *C, size_t n);
static _Noreturn void cc_error(CC *C, Tok *t, const char *fmt, ...);
static void cc_warn(CC *C, Tok *t, const char *fmt, ...);
#define NEW(C, T) ((T *)cc_alloc((C), sizeof(T)))
#define GROW(p, n, cap) ((n) < (cap) ? (void)0 : (void)((p) = cc_grow((p), &(cap), sizeof *(p))))
#define ALIGN(x, a) (((x) + (a) - 1) / (a) * (a))
/* the operations of C++, see cxx/cxx.h */
enum { G_OBJ = 100, G_CLEAN, G_GUARD, G_THROW, G_VARIANT, G_TRY = 120 };
