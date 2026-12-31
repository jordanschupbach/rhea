/* Declarations of the C++ parser. It reads C++ and makes the syntax tree of C, so that what
   comes after it is the same for both: a reference is a pointer, a member function a function
   with one more parameter. See plans/cpp.md. */

typedef struct Scope Scope;
typedef struct Decl Decl;
typedef struct Class Class;
typedef struct TArg TArg;
typedef struct Param Param;
typedef struct Cxx Cxx;

/* Type.cx: what a type is in C++; Type.kind is what the machine sees */
enum {
    XT_NONE,
    XT_LREF, XT_RREF,       /* PTR; base: what it refers to */
    XT_NULL,                /* PTR: std::nullptr_t */
    XT_MPTR,                /* LONG: a pointer to a member of type base in the class cls */
    XT_MFN,                 /* STRUCT: to a member function */
    XT_ENUM,                /* x: the Decl */
    XT_SCHAR, XT_LLONG, XT_WCHAR, XT_C8, XT_C16, XT_C32, /* types of their own with the values of another */
    XT_DEP,                 /* this and those that follow depend on template parameters; this: an array whose size (x: TArg) does */
    XT_TPARAM,              /* x: the Decl of the parameter */
    XT_TID,                 /* x: a template, args: its arguments */
    XT_NAME,                /* typename cls::x, with args if it is a template */
    XT_EXPR,                /* decltype of the tokens from x to y */
    XT_AUTO,                /* to be found out; len 1: decltype(auto) */
    XT_PACK                 /* base... */
};

struct TArg {               /* a template argument */
    uint8_t kind;           /* TA_.. */
    uint8_t pack;           /* TA_DEP, TA_TYPE: followed by "..." */
    int n;                  /* TA_PACK */
    Type *ty;               /* the type; of a value: its type */
    int64_t v;              /* the value, or an offset from d */
    Decl *d;                /* a template, or an object or function whose address this is */
    TArg *arg;              /* TA_PACK */
    Tok *from, *to;         /* TA_DEP: an expression that depends on parameters */
    struct Scope *sc;       /* and where its names are looked up */
    Node *fn;               /* TA_VAL: functions, of which the type of the parameter chooses one */
    Ident *id;              /* TA_DEP: it is the member id of the type ty */
};
enum { TA_NONE, TA_TYPE, TA_VAL, TA_TMPL, TA_PACK, TA_DEP };

struct Param {              /* of a function */
    Param *next;
    Tok *tok; Ident *id;
    Type *ty;
    Tok *def;               /* the default argument */
    Scope *defsc;           /* and where its names are looked up */
    int pack;
    Decl *d;
};

typedef struct TParam {     /* of a template */
    struct TParam *next;
    uint8_t kind;           /* TA_TYPE, TA_VAL, TA_TMPL */
    uint8_t pack;
    int depth, at;
    Ident *id;
    Tok *tyfrom;            /* TA_VAL: where its type is */
    Tok *def;
    Decl *d;                /* that stands for it where the template is declared */
    struct TParam *sub;     /* TA_TMPL: its own parameters */
    Type *ty;               /* TA_VAL: as it was read first */
    struct TParam *defpar;  /* the names that def uses, if they were others */
} TParam;

typedef struct Tmpl {
    TParam *par; int npar;
    int depth;
    Tok *from;              /* the declaration after "template <..>" */
    Tok *body, *bodyend;    /* classes: from '{' or ':' on */
    Scope *sc;              /* where it is */
    Decl *first;            /* made from it */
    Decl **hash; int nhash, chash;
    Decl *spec;             /* partial specializations, by Decl.nextspec */
    TArgs args;             /* of a partial specialization */
    Decl *of;               /* and what it specializes; for members of templates: the member that this one was made from */
    Decl *member;           /* the class that has it */
    Tok *pfrom;             /* where the parameters are */
    int isunion;
    Tok *argtok;            /* partial specializations: their arguments */
    struct OutDef *out;     /* members that are defined outside of the class */
    Decl *guides;           /* deduction guides, by Decl.nextspec */
    struct Ctor *ctors;     /* see tmpl.c */
    int extern_;
} Tmpl;

enum { D_VAR = 1, D_FUNC, D_TYPE, D_NS, D_CONST, D_FIELD, D_TMPL /* sub: what it makes */, D_USING, D_PACK };
struct Decl {
    uint8_t kind, sub;
    unsigned adl, adlarg;        /* a class: when it was last looked at for functions that belong to arguments, and with its own arguments */
    Tok *first;             /* where it was first declared */
    uint8_t access;         /* 0 public, 1 protected, 2 private */
    uint8_t isstatic, isvirtual, ispure, isexplicit, isfriend /* only found through its arguments */, isdeleted, isdefaulted, defout /* that was said outside of the class */, own /* its initial value is being read */, isconstexpr, isinline, isfinal;
    uint8_t isctor, isdtor, isconv, isextern, externc, nothrow, used, defined, busy, istag /* a class or enum, not a typedef */, istparam, isparam, implicit, tentative, noret, islambda, scoped, inherited, reach, expl /* template <> */, isguide;
    Ident *id;
    Tok *tok;
    Decl *over;             /* the next with this name in the scope */
    Decl *next;             /* the next in the scope */
    Scope *in;              /* where it is a member */
    Type *ty;               /* with references; Sym.ty is what the machine sees */
    Sym *sym, *sym2;        /* functions: sym2 is the variant for base classes of constructors and destructors */
    Scope *sc;              /* namespaces, classes, enums: their members */
    Class *cls;
    Param *param;           /* functions */
    Tok *body;              /* where the body begins: '{', ':' or "try" */
    Scope *bodysc;          /* where it is looked up from: the scope of its parameters */
    Node *val;              /* D_CONST; constant variables */
    int64_t off;            /* D_FIELD */
    Field *fld;
    Tok *init;              /* D_FIELD: the default initial value; static members of templates */
    Tmpl *t;
    Tmpl *made; TArg *bind; int nbind; /* classes: the template or partial specialization that they were read from, and its arguments */
    Tok *late; struct TParam *latepar; /* function templates: the declaration that has the default arguments, if it is another one */
    struct Vinit *ready;    /* the value of a variable template, if it can be read only once (a lambda) */
    uint8_t attached; /* a member template: tm_attach was here */
    uint8_t nua; /* [[no_unique_address]] */
    Tok *lazy; Attr lazyattr; uint8_t lazykind; /* a class in a class from a template: where it begins */
    struct TParam *defs;    /* a template bound to a template template parameter: that one's own parameters, which may have defaults */
    Tok *cleanup;           /* the function that is called at the end of the life of a variable */
    Decl *from;             /* made from this template */
    TArgs args;
    Decl *nextspec, *nexthash;
    unsigned hash;
    Decl *to;               /* D_USING */
    Decl **pack; int npack; /* D_PACK: parameters that a pack became */
    TArg targ;              /* D_PACK of template arguments, and bound parameters */
    int vslot;              /* in the virtual table, or -1 */
    const char *mangled;
    Decl *thisfn;           /* local classes and lambdas: the function around them */
    int discr;              /* the how manieth with this name */
    int nlam;               /* functions: how many lambdas are in it */
    Decl *prev;             /* the declaration before, with another scope */
    const char *section, *alias, *asmname;
    int weak, hidden, align, extern_ /* a template that is instantiated elsewhere */;
    Sym *tlsinit, *tlswrap; /* thread_local variables: the function that makes it (and the others of the file), and the one that gives its address */
    Sym *guard;             /* classes: the virtual table; destructors: the variant that also frees the memory */
    Type *bty;              /* a name of auto [a, b]: its type; ty is a reference to that */
    struct CMem *cmem;      /* constants: their value, see const.c */
};

enum { SC_NS, SC_CLASS, SC_BLOCK, SC_PARAM, SC_TMPL, SC_ENUM };
struct Scope {
    uint8_t kind, anon, isinline;
    Scope *up;
    Decl *d;                /* the namespace, class or function */
    Decl **tab; int ntab, ctab;
    Decl *first, **last;
    Scope **use; int nuse, cuse; /* using namespace */
    unsigned mark;
};

typedef struct { Decl *cls; int64_t off; uint8_t access, isvirt, dep /* it depends on template parameters */; } Base;
typedef struct { Decl *fn; int64_t adj, vadj; } VSlot;
struct Class {
    Decl *inh;              /* constructors of base classes that this class uses, by nexthash */
    int pack;               /* #pragma pack */
    uint8_t hasfriend; uint8_t primvirt;       /* the primary base class is a virtual one */
    Decl *d;
    Rec *rec;
    Type *ty;
    Base *base; int nbase;
    Base *vb; int nvb;      /* all virtual base classes, with their offsets in a complete object */
    Decl **vfn; int nvfn;   /* the primary virtual table: the functions that are new or replace others */
    int64_t dsize;          /* without the padding at the end */
    int64_t nvsize; int nvalign;
    Decl *primary;          /* shares its virtual table pointer */
    uint8_t complete, busy, poly, abstract, empty, isunion, isfinal, isclosure;
    uint8_t hasvptr, hasvb;
    uint8_t userctor /* the program has written a constructor */, userdef /* also the one without arguments */, userdtor, usercopy, trivcopy /* can be passed in registers */, trivdtor, trivctor, trivassign, tcopy, trivmove, aggr, nsdmi, hasconst, literal;
    Decl *dtor;
    Decl *vtab, *vtt, *ti;
    int vbase0;             /* entries before the address point */
    Decl *key;              /* its first virtual function that is not inline: where that is, the table is */
    struct Cap *cap;        /* closures */
    Type *thisty; int capdef; /* the "this" around it; [=]: 1, [&]: 2 */
    Decl **pend; int npend, cpend; /* friends */
    struct Emp *emp;
    void *tt;               /* see vtab.c */
};

/* what the C++ parser adds to the operations of Node */
enum {
    N_OBJ = 100,            /* a new object in the variable sym: a makes it */
    N_CLEAN,                /* a, after which the temporary objects of it are destroyed */
    N_GUARD,                /* a; if it throws, b */
    N_THROW,
    N_VARIANT,              /* in constructors and destructors: a in those for complete objects, b in those for base classes */
    X_SET,                  /* functions; x: a DSet, a: the object */
    X_LIST,                 /* {a, ..}; i: how many */
    X_PACK,                 /* a pack that is not expanded */
    X_TYPE,                 /* in template arguments */
    S_TRY = 120, S_CATCH, S_SCOPE
};

typedef struct { Decl **v; int n, cap; TArgs args; int targs /* f<..> was written */; Scope *sc; int qual; Decl *cls /* the class it was found from */; int adl; Ident *id; Node *ptr; } DSet;

/* why an implicit conversion works */
enum { CV_NONE, CV_ID, CV_PROMOTE, CV_STD, CV_USER, CV_ELL };
typedef struct Conv {
    uint8_t rank;
    uint8_t ref, rref, tolval;   /* binds a reference; to an rvalue; from an lvalue */
    uint8_t qual;                /* only adds qualifiers */
    uint8_t null2bool;
    uint8_t list, ambiguous;
    uint8_t second;              /* the rank of what follows a user's conversion */
    uint8_t funcnoex;
    int dist;                    /* steps to a base class; 1000: to void */
    int toptr;
    Decl *fn;                    /* the constructor or conversion function */
    Type *to;
} Conv;

#define FN_MADEUP(f) ((f)->implicit || (f)->isdefaulted || (f)->inherited) /* a function without a body in the program */
typedef struct Soft { jmp_buf j; struct Soft *up; size_t log; Tok *t; Scope *sc; Decl *fn, *cls; Decl *lam; int depth, uneval, inst, access, nopack, each, elpack, ntemps, externc; Sym *thisp, *vttp; } Soft; /* a place where errors are caught */

typedef struct Cap { struct Cap *next; Ident *id; Decl *var, *field; int byref, isthis; Node *init; } Cap;

struct Cxx {
    CC *C;
    Tok *v, *end;           /* all tokens */
    Scope *global, *std, *abi, *sc;
    Decl *globald, *cls, *fn; /* the class and the function around this place */
    Sym *thisp;             /* its parameter "this" */
    Sym *vttp;              /* and the table of virtual tables, in constructors and destructors for base classes */
    Decl *lam;              /* the lambda being read */
    Soft *soft;
    int dep;                /* in a template: names may depend on its parameters */
    int uneval;             /* in sizeof and decltype */
    Tok *site;              /* the call whose default arguments are read */
    int anywhere;           /* names are found wherever they are declared */
    int inst;               /* nested instantiations */
    int noangle;            /* '>' ends the expression */
    int externc;
    int access;             /* 1: do not check */
    int warned;
    Type *t_null, *t_schar, *t_llong, *t_ullong, *t_wchar, *t_c8, *t_c16, *t_c32, *t_auto, *t_dauto;
    Rec mfnrec;
    Ident *i_ctor, *i_dtor, *i_conv, *i_this, *i_std, *i_op[64], *i_final, *i_override;
    Decl **todo; int ntodo, ctodo;   /* functions whose bodies are to be read */
    int done;
    Node *inits, **initend;          /* initial values of variables that are calculated when the program starts */
    Node *tlsinits, **tlsend;        /* the same for thread_local variables */
    int asbase;                      /* cx_construct: what it makes is a part of a derived class */
    Sym *tlsfn;                      /* the function that calculates them */
    Decl **tls; int ntls, ctls;            /* the variables with a tlswrap */
    Sym *live;                       /* the last variable with a destructor */
    Decl **late; int nlate, clate;   /* member functions, default arguments: read when the class is complete */
    int nlambda, ntemp, nstat;
    unsigned mark;
    Node *rets; Type *retty; int autoret; Decl *rvo;
    int inloop, inswitch;
    Scope *fnsc;
    int evsteps;
    struct Subst { const void *p; int kind; } *sub; int nsub, csub; Buf *mb;
    Decl *typeinfo;
    int incond;
    Node **keep; int nkeep, ckeep, keeping; /* the temporary objects that members of the variable being made are bound to; see cx_initplace */
    Sym **temps; int ntemps, ctemps; /* temporary objects of this full expression that have to be destroyed */
    Sym *retp;                       /* where the result of the function is made, or NULL */
    Scope *attach; /* see tm_attach */
    Sym *retflag; /* set when the returned object exists, if something may throw after that */
    Ident *rvname; Decl *rvvar;      /* the variable that is made there at once */
    int nopack;
    struct TInfo *tinfo; Sym *thunks;
    struct LamSeen *lams; int elpack, each, neach; /* each: which element of packs is being read */
    Decl **vtabs; int nvtabs, cvtabs;
};

#define XC CC *C = X->C
#define ISREF(t) ((t)->cx == XT_LREF || (t)->cx == XT_RREF)
#define ISCLASS(t) ((t)->kind == STRUCT && (t)->cx == XT_NONE && (t)->rec && (t)->rec->cx) /* not the struct of a va_list */
#define ISENUM(t) ((t)->cx == XT_ENUM)
