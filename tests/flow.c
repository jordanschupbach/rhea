/* Control flow: random kernels, compared with an interpreter of the same
   programs. Half of the work-items' neighbours take other ways, and all meet at a
   barrier in the end. FLOW_SEED=n chooses other programs. */
#include "test.h"

enum { ITEMS = 256, GROUP = 32, TREES = 40, GRAPHS = 8 };
enum { SET, IF, FOR, DO, SWITCH, BREAK, CONTINUE, RETURN, GOTO, BLOCK, LAST };
typedef struct Stmt Stmt;
struct Stmt { int op, a, b, label, used; Stmt *body, *other, *next; }; /* a block has a label at its end */

static uint64_t seed;
static unsigned rnd(unsigned n) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (unsigned)(seed >> 20) % n; }
static char src[1 << 20], *out = src;
static int labels;
static Stmt *open_[32]; static int nopen; /* blocks around the current place */

static Stmt *list(int depth, int loop, int sw);
static Stmt *stmt(int depth, int loop, int sw) {
    Stmt *s = calloc(1, sizeof *s);
    s->op = (int)rnd(depth > 0 ? LAST : BLOCK);
    if (depth <= 0 && s->op >= IF && s->op <= SWITCH) s->op = SET;
    if ((s->op == BREAK && !loop && !sw) || (s->op == CONTINUE && !loop) || (s->op == GOTO && !nopen)) s->op = SET;
    s->a = (int)rnd(1000); s->b = (int)rnd(6) + 1;
    switch (s->op) {
    case IF: s->body = list(depth - 1, loop, sw); if (rnd(2)) s->other = list(depth - 1, loop, sw); break;
    case FOR: case DO: s->body = list(depth - 1, 1, 0); break;
    case SWITCH: s->body = list(depth - 1, loop, 1); break;
    case BLOCK: s->label = ++labels; open_[nopen++] = s; s->body = list(depth - 1, loop, sw); nopen--; break;
    case GOTO: { Stmt *t = open_[rnd((unsigned)nopen)]; s->label = t->label; t->used = 1; break; }
    }
    return s;
}
static Stmt *list(int depth, int loop, int sw) {
    Stmt *head = NULL, **end = &head;
    int n = (int)rnd(4) + 1;
    while (n--) {
        *end = stmt(depth, loop, sw);
        if ((*end)->op >= BREAK && (*end)->op <= GOTO) { Stmt *s = calloc(1, sizeof *s); s->op = IF; s->a = (int)rnd(1000); s->b = (int)rnd(6) + 1; s->body = *end; *end = s; } /* so that what follows is reached */
        end = &(*end)->next;
    }
    return head;
}

#define P(...) (out += sprintf(out, __VA_ARGS__))
static char round_[16] = "0"; /* the counter of the loop around it */
/* conditions: some with && and ||, which are jumps too */
static void cond(const Stmt *s) {
    switch (s->a % 7) {
    case 4: P("(u >> %d & 1)", s->b); break; /* from here on: the same for all, if they are in the same round */
    case 5: P("((u + %s) %% %d == 0)", round_, s->b + 1); break;
    case 6: P("(u & %d && %s != %d)", s->a & 31, round_, s->b % 3); break;
    case 0: P("(x >> %d & 1)", s->b); break;
    case 1: P("(x & %d && y %% 3 != %d)", s->a & 31, s->b % 3); break;
    case 2: P("(x %% %u == 0 || (y & %d && x %% 5 < 3))", (unsigned)s->b + 1, s->a & 15); break;
    default: P("(!(y & %d) || x & %d)", 1 << s->b, s->a & 7);
    }
}
static int test(const Stmt *s, uint32_t x, uint32_t y, uint32_t u, uint32_t round) {
    switch (s->a % 7) {
    case 4: return u >> s->b & 1;
    case 5: return (u + round) % ((uint32_t)s->b + 1) == 0;
    case 6: return u & (uint32_t)(s->a & 31) && round != (uint32_t)s->b % 3;
    case 0: return x >> s->b & 1;
    case 1: return x & (uint32_t)(s->a & 31) && y % 3 != (uint32_t)s->b % 3;
    case 2: return x % ((uint32_t)s->b + 1) == 0 || (y & (uint32_t)(s->a & 15) && x % 5 < 3);
    }
    return !(y & 1u << s->b) || x & (uint32_t)(s->a & 7);
}

static void print(const Stmt *s) {
    static int n;
    char old[16];
    const Stmt *c;
    int i;
    for (; s; s = s->next) switch (s->op) {
    case SET: P("x = x * 33 + %d; y ^= x >> 7;\n", s->a); break;
    case IF: P("if "); cond(s); P(" {\n"); print(s->body); if (s->other) { P("} else {\n"); print(s->other); } P("}\n"); break;
    case FOR: n++; P("for (int i%d = 0; i%d < %d; i%d++) {\nif (fuel-- <= 0) return x ^ y;\n", n, n, s->b, n); strcpy(old, round_); sprintf(round_, "i%d", n); print(s->body); strcpy(round_, old); P("}\n"); break;
    case DO: P("do {\nif (fuel-- <= 0) return x ^ y;\n"); print(s->body); P("} while "); cond(s); P(";\n"); break;
    case SWITCH: /* each statement is a case, and goes on with the next */
        P("switch (y %% %d) {\n", s->b + 2);
        for (i = 0, c = s->body; c; c = c->next, i++) { Stmt one = *c; one.next = NULL; if (i == s->a % 3 + 1) P("default:\n"); P("case %d:;\n", i); print(&one); }
        P("}\n");
        break;
    case BREAK: P("break;\n"); break;
    case CONTINUE: P("continue;\n"); break;
    case RETURN: P("return x + %d;\n", s->a); break;
    case GOTO: P("goto L%d;\n", s->label); break;
    case BLOCK: P("{\n"); print(s->body); P("}\n"); if (s->used) P("L%d:;\n", s->label); break;
    }
}

typedef struct { uint32_t x, y, ret, u, round; int fuel, label; } State;
static int run(const Stmt *s, State *v) { /* gives how it was left: 0 at the end, or BREAK, CONTINUE, RETURN, GOTO */
    int r = 0, i, n;
    uint32_t round;
    const Stmt *c;
    for (; s && !r; s = s->next) switch (s->op) {
    case SET: v->x = v->x * 33 + (uint32_t)s->a; v->y ^= v->x >> 7; break;
    case IF: r = run(test(s, v->x, v->y, v->u, v->round) ? s->body : s->other, v); break;
    case FOR: case DO:
        round = v->round;
        for (i = 0; s->op == DO || i < s->b; i++) {
            if (v->fuel-- <= 0) { v->ret = v->x ^ v->y; return RETURN; }
            if (s->op == FOR) v->round = (uint32_t)i;
            r = run(s->body, v);
            if (r == CONTINUE) r = 0;
            if (r || (s->op == DO && !test(s, v->x, v->y, v->u, v->round))) break;
        }
        v->round = round;
        if (r == BREAK) r = 0;
        break;
    case SWITCH:
        for (n = 0, c = s->body; c; c = c->next) n++;
        i = (int)(v->y % (uint32_t)(s->b + 2));
        if (i >= n) i = s->a % 3 + 1; /* the default label, if there is one */
        for (c = s->body; c && i > 0; c = c->next) i--;
        r = c ? run(c, v) : 0;
        if (r == BREAK) r = 0;
        break;
    case RETURN: v->ret = v->x + (uint32_t)s->a; return RETURN;
    case GOTO: v->label = s->label; return GOTO;
    case BLOCK: r = run(s->body, v); if (r == GOTO && v->label == s->label) r = 0; break;
    default: r = s->op;
    }
    return r;
}

/* the other kind: any block may jump to any two others */
enum { NODES = 9 };
static int to[GRAPHS][NODES][2];
static uint32_t graph(int g, State *v) {
    int at = 0;
    for (;;) {
        v->x = v->x * 33 + (uint32_t)at;
        if (v->fuel-- <= 0) return v->x;
        at = to[g][at][v->x >> 9 & 1];
    }
}

int main(void) {
    static Stmt *tree[TREES];
    static uint32_t in[ITEMS], res[ITEMS], want[ITEMS];
    const char *from = getenv("FLOW_SEED");
    size_t global = ITEMS, local = GROUP;
    cl_program p;
    cl_mem a, b;
    int i, j, k;
    seed = 88172645463325252ull + (from ? strtoull(from, NULL, 10) * 0x9e3779b97f4a7c15ull : 0);
    start();
    for (i = 0; i < TREES; i++) {
        tree[i] = list(5, 0, 0);
        P("uint t%d(uint x, uint u) {\nuint y = x ^ 0x5555; int fuel = 60;\n", i);
        print(tree[i]);
        P("return x * 3 + y;\n}\n");
    }
    for (i = 0; i < GRAPHS; i++) {
        P("uint g%d(uint x, uint u) {\nint fuel = 50;\n", i);
        for (j = 0; j < NODES; j++) {
            for (k = 0; k < 2; k++) to[i][j][k] = (int)rnd(NODES);
            P("N%d: x = x * 33 + %d; if (fuel-- <= 0) return x; if (x >> 9 & 1) goto N%d; goto N%d;\n", j, j, to[i][j][1], to[i][j][0]);
        }
        P("}\n");
    }
    for (i = 0; i < TREES + GRAPHS; i++) /* the barrier is after different ways through the function */
        P("kernel void k%d(global const uint *in, global uint *out, local uint *l) {\nsize_t i = get_global_id(0), j = get_local_id(0);\nuint s = 0;\nfor (uint r = 0; r < 2; r++) {\nl[j] = %c%d(in[i] + r * 77, r * 21 + 5);\nbarrier(CLK_LOCAL_MEM_FENCE);\ns = s * 3 + l[j] + 7 * l[(j + 1) %% %d];\nbarrier(CLK_LOCAL_MEM_FENCE);\n}\nout[i] = s;\n}\n", i, i < TREES ? 't' : 'g', i < TREES ? i : i - TREES, GROUP);
    p = build(src, "");
    for (i = 0; i < ITEMS; i++) in[i] = rnd(1u << 30);
    a = buffer(sizeof in, in);
    b = buffer(sizeof res, NULL);
    for (i = 0; i < TREES + GRAPHS; i++) {
        char name[16];
        cl_kernel q;
        uint32_t v[ITEMS];
        int bad = 0, r;
        sprintf(name, "k%d", i);
        q = kernel(p, name);
        MUST(clSetKernelArg(q, 0, sizeof a, &a)); MUST(clSetKernelArg(q, 1, sizeof b, &b)); MUST(clSetKernelArg(q, 2, GROUP * 4, NULL));
        MUST(clEnqueueNDRangeKernel(Q, q, 1, NULL, &global, &local, 0, NULL, NULL));
        MUST(clEnqueueReadBuffer(Q, b, CL_TRUE, 0, sizeof res, res, 0, NULL, NULL));
        memset(want, 0, sizeof want);
        for (r = 0; r < 2; r++) {
            for (j = 0; j < ITEMS; j++) {
                State s;
                uint32_t x = in[j] + (uint32_t)r * 77;
                memset(&s, 0, sizeof s);
                s.x = x; s.u = (uint32_t)r * 21 + 5;
                if (i < TREES) { s.y = x ^ 0x5555; s.fuel = 60; v[j] = run(tree[i], &s) == RETURN ? s.ret : s.x * 3 + s.y; }
                else { s.fuel = 50; v[j] = graph(i - TREES, &s); }
            }
            for (j = 0; j < ITEMS; j++) want[j] = want[j] * 3 + v[j] + 7 * v[j - j % GROUP + (j + 1) % GROUP];
        }
        for (j = 0; j < ITEMS; j++) bad += want[j] != res[j];
        checks++;
        if (bad) { failures++; printf("kernel %s: %d of %d results are wrong\n", name, bad, ITEMS); }
        clReleaseKernel(q);
    }
    if (getenv("FLOW_PRINT")) fputs(src, stdout);
    clReleaseMemObject(a); clReleaseMemObject(b); clReleaseProgram(p);
    return finish();
}
