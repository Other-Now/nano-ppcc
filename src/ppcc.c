#include "ppcc.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ========================================================================
 * nano-ppcc implementation.
 * ========================================================================

/* ---------------------------------------------------------------- helpers */
static void *xrealloc(void *p, size_t n){
    void *q = realloc(p, n ? n : 1);
    if (!q){ perror("realloc"); exit(1); }
    return q;
}
static char *xstrdup(const char *s){
    size_t n = strlen(s)+1;
    char *q = (char*)malloc(n);
    if (!q){ perror("malloc"); exit(1); }
    memcpy(q,s,n);
    return q;
}

/* ---------------------------------------------------------------- tokens */
typedef enum {
    TOK_EOF, TOK_ID, TOK_ILIT,
    TOK_FUNC, TOK_RETURN, TOK_IF, TOK_ELSE, TOK_WHILE, TOK_PRINT,
    TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH,
    TOK_EQEQ, TOK_NE, TOK_LT, TOK_GT, TOK_LE, TOK_GE,
    TOK_BANG, TOK_ASSIGN,
    TOK_LPAREN, TOK_RPAREN, TOK_LBRACE, TOK_RBRACE, TOK_SEMI, TOK_COMMA
} tok_kind;

typedef struct { tok_kind kind; int64_t ival; char *name; } tok;
typedef struct { const char *p; tok cur; } lexer;

static int is_id_start(char c){ return isalpha((unsigned char)c) || c=='_'; }
static int is_id_char(char c){ return isalnum((unsigned char)c) || c=='_'; }

static void lex_next(lexer *lx){
    while (*lx->p && isspace((unsigned char)*lx->p)) lx->p++;
    if (!*lx->p){ lx->cur.kind = TOK_EOF; lx->cur.ival = 0; lx->cur.name = NULL; return; }
    char c = *lx->p;
    if (isdigit((unsigned char)c)){
        int64_t v = 0;
        while (isdigit((unsigned char)*lx->p)){ v = v*10 + (*lx->p - '0'); lx->p++; }
        lx->cur.kind = TOK_ILIT; lx->cur.ival = v; lx->cur.name = NULL; return;
    }
    if (is_id_start(c)){
        char buf[128]; int i = 0;
        while (is_id_char(*lx->p) && i < (int)sizeof(buf)-1) buf[i++] = *lx->p++;
        buf[i] = 0;
        tok_kind k = TOK_ID;
        if (!strcmp(buf,"func")) k=TOK_FUNC; else if (!strcmp(buf,"return")) k=TOK_RETURN;
        else if (!strcmp(buf,"if")) k=TOK_IF; else if (!strcmp(buf,"else")) k=TOK_ELSE;
        else if (!strcmp(buf,"while")) k=TOK_WHILE; else if (!strcmp(buf,"print")) k=TOK_PRINT;
        lx->cur.kind = k;
        lx->cur.name = (k==TOK_ID) ? xstrdup(buf) : NULL;
        return;
    }
    lx->p++;
    if (c=='=' && *lx->p=='='){ lx->p++; lx->cur.kind = TOK_EQEQ; return; }
    if (c=='!' && *lx->p=='='){ lx->p++; lx->cur.kind = TOK_NE; return; }
    if (c=='<' && *lx->p=='='){ lx->p++; lx->cur.kind = TOK_LE; return; }
    if (c=='>' && *lx->p=='='){ lx->p++; lx->cur.kind = TOK_GE; return; }
    switch(c){
        case '+': lx->cur.kind = TOK_PLUS; return;
        case '-': lx->cur.kind = TOK_MINUS; return;
        case '*': lx->cur.kind = TOK_STAR; return;
        case '/': lx->cur.kind = TOK_SLASH; return;
        case '=': lx->cur.kind = TOK_ASSIGN; return;
        case '<': lx->cur.kind = TOK_LT; return;
        case '>': lx->cur.kind = TOK_GT; return;
        case '!': lx->cur.kind = TOK_BANG; return;
        case '(': lx->cur.kind = TOK_LPAREN; return;
        case ')': lx->cur.kind = TOK_RPAREN; return;
        case '{': lx->cur.kind = TOK_LBRACE; return;
        case '}': lx->cur.kind = TOK_RBRACE; return;
        case ';': lx->cur.kind = TOK_SEMI; return;
        case ',': lx->cur.kind = TOK_COMMA; return;
        default: lx->cur.kind = TOK_EOF; return;
    }
}
static int lex_is(lexer *lx, tok_kind k){ return lx->cur.kind == k; }
static void lex_eat(lexer *lx, tok_kind k){
    if (!lex_is(lx,k)){ fprintf(stderr,"parse error: expected %d got %d\n",(int)k,(int)lx->cur.kind); exit(1); }
    lex_next(lx);
}

/* ---------------------------------------------------------------- AST */
struct ast {
    int kind;
    int64_t ival;
    char *name;
    char op;
    ast *lhs, *rhs, *cond, *thenb, *elseb;
    char **args;
    size_t nargs;
    ast **stmts;
    size_t nstmts;
};
enum { AST_INT, AST_VAR, AST_ASSIGN, AST_CALL, AST_PRINT, AST_BIN,
       AST_UN, AST_IF, AST_WHILE, AST_BLOCK, AST_RETURN, AST_FUNC };

static ast *ast_new(int kind){
    ast *a = (ast*)calloc(1,sizeof(ast));
    if(!a){perror("calloc");exit(1);}
    a->kind = kind;
    return a;
}

typedef struct { lexer lx; ast *arena[MAX_AST]; size_t nac; } parser;
static ast *arena_alloc(parser *p, ast *a){
    if (p->nac >= MAX_AST){ fprintf(stderr,"ast arena full\n"); exit(1); }
    p->arena[p->nac++] = a;
    return a;
}
#define ANEW(p,k) arena_alloc(p, ast_new(k))

/* ---------------------------------------------------------------- parser */
static ast *parse_expr(parser *p);
static ast *parse_stmt(parser *p);
static ast *parse_block(parser *p);

static ast *parse_primary(parser *p){
    lexer *lx = &p->lx;
    if (lex_is(lx, TOK_ILIT)){
        ast *a = ANEW(p, AST_INT); a->ival = lx->cur.ival; lex_next(lx); return a;
    }
    if (lex_is(lx, TOK_ID)){
        char *name = xstrdup(lx->cur.name); lex_next(lx);
        if (lex_is(lx, TOK_LPAREN)){
            lex_next(lx);
            ast *a = ANEW(p, AST_CALL);
            a->name = name; a->args = NULL; a->nargs = 0;
            if (!lex_is(lx, TOK_RPAREN)){
                for (;;){
                    ast *e = parse_expr(p);
                    if (a->nargs >= MAX_ARGS){ fprintf(stderr,"too many args\n"); exit(1); }
                    a->args[a->nargs++] = (char*)(intptr_t)e;
                    if (lex_is(lx, TOK_COMMA)){ lex_next(lx); continue; }
                    break;
                }
            }
            lex_eat(lx, TOK_RPAREN);
            return a;
        }
        ast *a = ANEW(p, AST_VAR); a->name = name; return a;
    }
    if (lex_is(lx, TOK_LPAREN)){
        lex_next(lx);
        ast *a = parse_expr(p);
        lex_eat(lx, TOK_RPAREN);
        return a;
    }
    if (lex_is(lx, TOK_MINUS)){ lex_next(lx); ast *a = ANEW(p, AST_UN); a->op = '-'; a->lhs = parse_primary(p); return a; }
    if (lex_is(lx, TOK_BANG)){ lex_next(lx); ast *a = ANEW(p, AST_UN); a->op = '!'; a->lhs = parse_primary(p); return a; }
    fprintf(stderr,"parse error: unexpected token in expression\n"); exit(1);
}

static int bin_op_char(tok_kind k){
    switch(k){
        case TOK_EQEQ: return '='; case TOK_NE: return '!';
        case TOK_LT: return '<'; case TOK_GT: return '>';
        case TOK_LE: return 'l'; case TOK_GE: return 'g';
        case TOK_PLUS: return '+'; case TOK_MINUS: return '-';
        case TOK_STAR: return '*'; case TOK_SLASH: return '/';
        default: return 0;
    }
}
static int bin_prec(tok_kind k){
    switch(k){
        case TOK_EQEQ: case TOK_NE: return 4;
        case TOK_LT: case TOK_GT: case TOK_LE: case TOK_GE: return 5;
        case TOK_PLUS: case TOK_MINUS: return 6;
        case TOK_STAR: case TOK_SLASH: return 7;
        default: return 0;
    }
}
static ast *parse_bin(parser *p, int minprec, ast *lhs){
    lexer *lx = &p->lx;
    for (;;){
        int pr = bin_prec(lx->cur.kind);
        if (pr < minprec) break;
        tok_kind k = lx->cur.kind;
        lex_next(lx);
        ast *rhs = parse_primary(p);
        if (bin_prec(lx->cur.kind) > pr){
            rhs = parse_bin(p, pr + 1, rhs);
        }
        ast *a = ANEW(p, AST_BIN);
        a->op = (char)bin_op_char(k);
        a->lhs = lhs; a->rhs = rhs;
        lhs = a;
    }
    return lhs;
}
static ast *parse_expr(parser *p){
    ast *lhs = parse_primary(p);
    return parse_bin(p, 1, lhs);
}

static ast *parse_stmt(parser *p){
    lexer *lx = &p->lx;
    if (lex_is(lx, TOK_RETURN)){
        lex_next(lx);
        ast *a = ANEW(p, AST_RETURN);
        if (!lex_is(lx, TOK_SEMI)) a->lhs = parse_expr(p);
        lex_eat(lx, TOK_SEMI);
        return a;
    }
    if (lex_is(lx, TOK_PRINT)){
        lex_next(lx); lex_eat(lx, TOK_LPAREN);
        ast *a = ANEW(p, AST_PRINT); a->lhs = parse_expr(p);
        lex_eat(lx, TOK_RPAREN); lex_eat(lx, TOK_SEMI);
        return a;
    }
    if (lex_is(lx, TOK_IF)){
        lex_next(lx); lex_eat(lx, TOK_LPAREN);
        ast *cond = parse_expr(p);
        lex_eat(lx, TOK_RPAREN);
        ast *thenb = parse_stmt(p);
        ast *elseb = NULL;
        if (lex_is(lx, TOK_ELSE)){ lex_next(lx); elseb = parse_stmt(p); }
        ast *a = ANEW(p, AST_IF); a->cond = cond; a->thenb = thenb; a->elseb = elseb; return a;
    }
    if (lex_is(lx, TOK_WHILE)){
        lex_next(lx); lex_eat(lx, TOK_LPAREN);
        ast *cond = parse_expr(p);
        lex_eat(lx, TOK_RPAREN);
        ast *body = parse_stmt(p);
        ast *a = ANEW(p, AST_WHILE); a->cond = cond; a->thenb = body; return a;
    }
    if (lex_is(lx, TOK_LBRACE)) return parse_block(p);
    if (lex_is(lx, TOK_ID)){
        char *name = xstrdup(lx->cur.name); lex_next(lx);
        if (lex_is(lx, TOK_LPAREN)){
            ast *a = ANEW(p, AST_CALL);
            a->name = name; a->args = NULL; a->nargs = 0;
            lex_eat(lx, TOK_LPAREN);
            if (!lex_is(lx, TOK_RPAREN)){
                for (;;){
                    ast *e = parse_expr(p);
                    if (a->nargs >= MAX_ARGS){ fprintf(stderr,"too many args\n"); exit(1); }
                    a->args[a->nargs++] = (char*)(intptr_t)e;
                    if (lex_is(lx, TOK_COMMA)){ lex_next(lx); continue; }
                    break;
                }
            }
            lex_eat(lx, TOK_RPAREN);
            lex_eat(lx, TOK_SEMI);
            return a;
        }
        if (lex_is(lx, TOK_ASSIGN)){
            lex_next(lx);
            ast *a = ANEW(p, AST_ASSIGN); a->name = name; a->lhs = parse_expr(p);
            lex_eat(lx, TOK_SEMI);
            return a;
        }
        fprintf(stderr,"parse error: unexpected identifier %s\n", name); exit(1);
    }
    fprintf(stderr,"parse error: unexpected statement\n"); exit(1);
}

static ast *parse_block(parser *p){
    lexer *lx = &p->lx;
    lex_eat(lx, TOK_LBRACE);
    ast *a = ANEW(p, AST_BLOCK);
    a->stmts = NULL; a->nstmts = 0;
    while (!lex_is(lx, TOK_RBRACE) && !lex_is(lx, TOK_EOF)){
        if (a->nstmts >= MAX_STMTS){ fprintf(stderr,"too many stmts\n"); exit(1); }
        a->stmts[a->nstmts++] = parse_stmt(p);
    }
    lex_eat(lx, TOK_RBRACE);
    return a;
}

static ast *parse_func(parser *p){
    lexer *lx = &p->lx;
    lex_eat(lx, TOK_FUNC);
    lex_eat(lx, TOK_ID);
    char *name = xstrdup(lx->cur.name); lex_next(lx);
    lex_eat(lx, TOK_LPAREN);
    char **args = (char **)calloc(MAX_ARGS, sizeof(char *));
    if (!args){ perror("calloc"); exit(1); }
    size_t nargs = 0;
    if (!lex_is(lx, TOK_RPAREN)){
        for (;;){
            lex_eat(lx, TOK_ID);
            if (nargs >= MAX_ARGS){ fprintf(stderr,"too many params\n"); exit(1); }
            args[nargs++] = xstrdup(lx->cur.name); lex_next(lx);
            if (lex_is(lx, TOK_COMMA)){ lex_next(lx); continue; }
            break;
        }
    }
    lex_eat(lx, TOK_RPAREN);
    ast *body = parse_block(p);
    ast *f = ANEW(p, AST_FUNC);
    f->name = name;
    f->args = args; f->nargs = nargs;
    f->thenb = body;
    return f;
}

typedef struct { ast **funcs; size_t nfuncs; } ast_prog;
static ast_prog *parse_program(lexer *lx){
    parser p; p.lx = *lx; p.nac = 0;
    ast_prog *ap = (ast_prog*)calloc(1,sizeof(ast_prog));
    ap->funcs = (ast**)calloc(MAX_FUNCS, sizeof(ast*));
    if (!ap->funcs){ perror("calloc"); exit(1); }
    while (!lex_is(lx, TOK_EOF)){
        if (!lex_is(lx, TOK_FUNC)){ fprintf(stderr,"parse error: expected func\n"); exit(1); }
        ast *f = parse_func(&p);
        if (ap->nfuncs >= MAX_FUNCS){ fprintf(stderr,"too many funcs\n"); exit(1); }
        ap->funcs[ap->nfuncs++] = f;
    }
    return ap;
}

/* ======================================================================== codegen: AST -> SSA IR */
typedef struct {
    ir_func *f;
    int cur_block;
    char *var_names[MAX_VARS];
    int var_reg[MAX_VARS];
    int nvars;
    int next_reg;
} cg;

static int cg_var_index(cg *g, const char *name){
    for (int i = 0; i < g->nvars; i++) if (!strcmp(g->var_names[i], name)) return i;
    return -1;
}
static int cg_new_reg(cg *g){
    if (g->next_reg >= MAX_REGS){ fprintf(stderr,"too many vregs\n"); exit(1); }
    return g->next_reg++;
}
static int cg_var_reg(cg *g, const char *name){
    int i = cg_var_index(g, name);
    if (i < 0){
        if (g->nvars >= MAX_VARS){ fprintf(stderr,"too many vars\n"); exit(1); }
        i = g->nvars++;
        g->var_names[i] = xstrdup(name);
        g->var_reg[i] = -1;
    }
    if (g->var_reg[i] < 0) g->var_reg[i] = cg_new_reg(g);
    return g->var_reg[i];
}
static void cg_set_var(cg *g, const char *name, int r){
    int i = cg_var_index(g, name);
    if (i < 0){
        if (g->nvars >= MAX_VARS){ fprintf(stderr,"too many vars\n"); exit(1); }
        i = g->nvars++;
        g->var_names[i] = xstrdup(name);
        g->var_reg[i] = -1;
    }
    g->var_reg[i] = r;
}

/* ---------------------------------------------------------------- block helpers */
static void ir_block_add(ir_block *b, ir_instr ins){
    if (b->ninstr >= MAX_INSTRS){ fprintf(stderr,"too many instrs in block\n"); exit(1); }
    b->instrs[b->ninstr++] = ins;
}

static int ir_func_add_block(ir_func *f){
    if (f->nblocks >= f->cap){
        f->cap = f->cap ? f->cap * 2 : 8;
        f->blocks = (ir_block *)xrealloc(f->blocks, f->cap * sizeof(ir_block));
    }
    int id = (int)f->nblocks++;
    ir_block *blk = &f->blocks[id];
    blk->id = id;
    blk->ninstr = 0; blk->nsucc = 0; blk->npred = 0;
    return id;
}

static ir_func *ir_func_new(const char *name, int nargs, char **argnames){
    ir_func *f = (ir_func *)calloc(1, sizeof(ir_func));
    if (!f){ perror("calloc"); exit(1); }
    f->name = (char*)name;
    f->nargs = nargs;
    f->blocks = NULL; f->nblocks = 0; f->cap = 0;
    for (int i = 0; i < nargs; i++) f->argnames[i] = xstrdup(argnames[i]);
    int e = ir_func_add_block(f);
    f->entry = e;
    return f;
}

static void ib_add_succ(ir_block *b, int s);
static void ib_add_pred(ir_block *b, int s);

/* ---------------------------------------------------------------- emitters for codegen */
static void emit_expr(cg *g, ast *e, int *out);
static void emit_stmt(cg *g, ast *s);

static void emit_expr(cg *g, ast *e, int *out){
    ir_func *f = g->f;
    switch (e->kind){
        case AST_INT: {
            int r = cg_new_reg(g);
            ir_block_add(&f->blocks[g->cur_block], (ir_instr){I_CONST, r, -1, -1, e->ival, -1, -1});
            *out = r; break; }
        case AST_VAR: *out = cg_var_reg(g, e->name); break;
        case AST_BIN: {
            int a, b; emit_expr(g, e->lhs, &a); emit_expr(g, e->rhs, &b);
            int r = cg_new_reg(g);
            ir_op op;
            switch(e->op){
                case '+': op = I_ADD; break;
                case '-': op = I_SUB; break;
                case '*': op = I_MUL; break;
                case '/': op = I_DIV; break;
                case '<': op = I_LT; break;
                case '>': op = I_GT; break;
                case 'l': op = I_LE; break;
                case 'g': op = I_GE; break;
                case '=': op = I_EQ; break;
                case '!': op = I_NE; break;
                default: op = I_ADD;
            }
            ir_block_add(&f->blocks[g->cur_block], (ir_instr){op, r, a, b, 0, -1, -1});
            *out = r; break; }
        case AST_UN: {
            int a; emit_expr(g, e->lhs, &a);
            int r = cg_new_reg(g);
            ir_op op = (e->op == '-') ? I_NEG : I_NOT;
            ir_block_add(&f->blocks[g->cur_block], (ir_instr){op, r, a, -1, 0, -1, -1});
            *out = r; break; }
        case AST_CALL: {
            int argregs[MAX_ARGS];
            for (size_t i = 0; i < e->nargs; i++){
                ast *ea = (ast*)(intptr_t)e->args[i];
                emit_expr(g, ea, &argregs[i]);
            }
            int r = cg_new_reg(g);
            ir_block_add(&f->blocks[g->cur_block], (ir_instr){I_CALL, r, -1, -1, (int64_t)(intptr_t)e->name, -1, -1});
            *out = r; break; }
        default: *out = -1;
    }
}

static void emit_stmt(cg *g, ast *s){
    ir_func *f = g->f;
    switch (s->kind){
        case AST_BLOCK:
            for (size_t i = 0; i < s->nstmts; i++) emit_stmt(g, s->stmts[i]);
            break;
        case AST_ASSIGN: {
            int r; emit_expr(g, s->lhs, &r);
            cg_set_var(g, s->name, r);
            break; }
        case AST_RETURN: {
            int r = -1;
            if (s->lhs) emit_expr(g, s->lhs, &r);
            ir_block_add(&f->blocks[g->cur_block], (ir_instr){I_RET, r, -1, -1, 0, -1, -1});
            break; }
        case AST_PRINT: {
            int r; emit_expr(g, s->lhs, &r);
            ir_block_add(&f->blocks[g->cur_block], (ir_instr){I_PRINT, r, -1, -1, 0, -1, -1});
            break; }
        case AST_IF: {
            int cr; emit_expr(g, s->cond, &cr);
            int b_then = ir_func_add_block(f);
            int b_else = ir_func_add_block(f);
            int b_merge = ir_func_add_block(f);
            ir_block *cb = &f->blocks[g->cur_block];
            ir_block_add(cb, (ir_instr){I_CBR, cr, -1, -1, 0, b_then, b_else});
            ib_add_succ(cb, b_then); ib_add_succ(cb, b_else);
            ib_add_pred(&f->blocks[b_then], g->cur_block);
            ib_add_pred(&f->blocks[b_else], g->cur_block);
            g->cur_block = b_then;
            emit_stmt(g, s->thenb);
            ir_block *tb = &f->blocks[b_then];
            if (tb->ninstr == 0 || tb->instrs[tb->ninstr-1].op != I_RET){
                ir_block_add(tb, (ir_instr){I_BR, -1, -1, -1, 0, b_merge, -1});
                ib_add_succ(tb, b_merge); ib_add_pred(&f->blocks[b_merge], b_then);
            }
            g->cur_block = b_else;
            if (s->elseb) emit_stmt(g, s->elseb);
            ir_block *eb = &f->blocks[b_else];
            if (eb->ninstr == 0 || eb->instrs[eb->ninstr-1].op != I_RET){
                ir_block_add(eb, (ir_instr){I_BR, -1, -1, -1, 0, b_merge, -1});
                ib_add_succ(eb, b_merge); ib_add_pred(&f->blocks[b_merge], b_else);
            }
            g->cur_block = b_merge;
            break; }
        case AST_WHILE: {
            int b_head = ir_func_add_block(f);
            int b_body = ir_func_add_block(f);
            int b_exit = ir_func_add_block(f);
            ir_block *cb = &f->blocks[g->cur_block];
            ir_block_add(cb, (ir_instr){I_BR, -1, -1, -1, 0, b_head, -1});
            ib_add_succ(cb, b_head); ib_add_pred(&f->blocks[b_head], g->cur_block);
            g->cur_block = b_head;
            int cr; emit_expr(g, s->cond, &cr);
            ir_block_add(&f->blocks[b_head], (ir_instr){I_CBR, cr, -1, -1, 0, b_body, b_exit});
            ib_add_succ(&f->blocks[b_head], b_body); ib_add_succ(&f->blocks[b_head], b_exit);
            ib_add_pred(&f->blocks[b_body], b_head);
            ib_add_pred(&f->blocks[b_exit], b_head);
            g->cur_block = b_body;
            emit_stmt(g, s->thenb);
            ir_block *bb = &f->blocks[b_body];
            if (bb->ninstr == 0 || bb->instrs[bb->ninstr-1].op != I_RET){
                ir_block_add(bb, (ir_instr){I_BR, -1, -1, -1, 0, b_head, -1});
                ib_add_succ(bb, b_head); ib_add_pred(&f->blocks[b_head], b_body);
            }
            g->cur_block = b_exit;
            break; }
        case AST_CALL: {
            int argregs[MAX_ARGS];
            for (size_t i = 0; i < s->nargs; i++){
                ast *ea = (ast*)(intptr_t)s->args[i];
                emit_expr(g, ea, &argregs[i]);
            }
            int r = cg_new_reg(g);
            ir_block_add(&f->blocks[g->cur_block], (ir_instr){I_CALL, r, -1, -1, (int64_t)(intptr_t)s->name, -1, -1});
            break; }
        default: break;
    }
}

static ir_func *lower_func(ast *af){
    ir_func *f = ir_func_new(af->name, (int)af->nargs, af->args);
    /* ir_func_new already created block 0 as the entry block */
    cg g; memset(&g, 0, sizeof(g));
    g.f = f; g.cur_block = 0; g.next_reg = 0;
    for (int i = 0; i < f->nargs; i++) cg_set_var(&g, f->argnames[i], i);
    emit_stmt(&g, af->thenb);
    ir_block *eb = &f->blocks[0];
    if (eb->ninstr == 0 || eb->instrs[eb->ninstr-1].op != I_RET){
        ir_block_add(eb, (ir_instr){I_RET, -1, -1, -1, 0, -1, -1});
    }
    return f;
}

static ir_prog *lower_ast(ast_prog *ap){
    ir_prog *prog = (ir_prog*)calloc(1,sizeof(ir_prog));
    for (size_t i = 0; i < ap->nfuncs; i++){
        prog->funcs[prog->nfuncs++] = lower_func(ap->funcs[i]);
    }
    return prog;
}

/* ======================================================================== helpers for succ/pred (used in emit_stmt) */
static void ib_add_succ(ir_block *b, int s){
    for (size_t i = 0; i < b->nsucc; i++) if (b->succs[i] == s) return;
    b->succs[b->nsucc++] = s;
}
static void ib_add_pred(ir_block *b, int s){
    for (size_t i = 0; i < b->npred; i++) if (b->preds[i] == s) return;
    b->preds[b->npred++] = s;
}

/* ======================================================================== analyses */
static int dom[MAX_BLOCKS][MAX_BLOCKS];
static void compute_dominators(ir_func *f){
    int n = (int)f->nblocks;
    for (int b = 0; b < n; b++)
        for (int d = 0; d < n; d++) dom[b][d] = 1;
    for (int d = 0; d < n; d++) dom[f->entry][d] = (d == f->entry);
    int changed = 1;
    while (changed){
        changed = 0;
        for (int b = 0; b < n; b++){
            if (b == f->entry) continue;
            int newd[MAX_BLOCKS]; int first = 1;
            for (size_t p = 0; p < f->blocks[b].npred; p++){
                int pred = f->blocks[b].preds[p];
                if (first){ for (int d = 0; d < n; d++) newd[d] = dom[pred][d]; first = 0; }
                else { for (int d = 0; d < n; d++) newd[d] &= dom[pred][d]; }
            }
            newd[b] = 1;
            for (int d = 0; d < n; d++) if (newd[d] != dom[b][d]){ dom[b][d] = newd[d]; changed = 1; }
        }
    }
}

static int liveness_in[MAX_BLOCKS][MAX_REGS], liveness_out[MAX_BLOCKS][MAX_REGS];
static void compute_liveness(ir_func *f){
    int n = (int)f->nblocks;
    int R = MAX_REGS;
    for (int b = 0; b < n; b++)
        for (int r = 0; r < R; r++){ liveness_in[b][r] = 0; liveness_out[b][r] = 0; }
    int changed = 1;
    while (changed){
        changed = 0;
        for (int b = n-1; b >= 0; b--){
            int out[MAX_REGS]; memset(out, 0, sizeof(out));
            for (size_t s = 0; s < f->blocks[b].nsucc; s++){
                int sb = f->blocks[b].succs[s];
                for (int r = 0; r < R; r++) out[r] |= liveness_in[sb][r];
            }
            int use[MAX_REGS], def[MAX_REGS];
            memset(use,0,sizeof(use)); memset(def,0,sizeof(def));
            for (size_t i = 0; i < f->blocks[b].ninstr; i++){
                ir_instr *ii = &f->blocks[b].instrs[i];
                if (ii->src1 >= 0) use[ii->src1] = 1;
                if (ii->src2 >= 0) use[ii->src2] = 1;
                if (ii->dst >= 0) def[ii->dst] = 1;
            }
            int in[MAX_REGS];
            for (int r = 0; r < R; r++) in[r] = use[r] || (out[r] && !def[r]);
            for (int r = 0; r < R; r++){
                if (out[r] != liveness_out[b][r]){ liveness_out[b][r] = out[r]; changed = 1; }
                if (in[r] != liveness_in[b][r]){ liveness_in[b][r] = in[r]; changed = 1; }
            }
        }
    }
}

/* ---------------------------------------------------------------- SSA destruction (placeholder) */
static void destroy_ssa(ir_func *f){
    (void)f;
}

/* ======================================================================== instruction selection (DAG) */
static void m_isel(ir_func *f, mfunc *mf){
    for (int b = 0; b < (int)f->nblocks; b++){
        ir_block *ib = &f->blocks[b];
        mblock *mb = &mf->blocks[b];
        mb->ninstr = 0;
        for (size_t i = 0; i < ib->ninstr; i++){
            ir_instr *ii = &ib->instrs[i];
            switch (ii->op){
                case I_ADD: mb->instrs[mb->ninstr++] = (minstr){M_ADD, ii->dst, ii->src1, ii->src2, 0, -1, -1}; break;
                case I_SUB: mb->instrs[mb->ninstr++] = (minstr){M_SUB, ii->dst, ii->src1, ii->src2, 0, -1, -1}; break;
                case I_MUL: mb->instrs[mb->ninstr++] = (minstr){M_MUL, ii->dst, ii->src1, ii->src2, 0, -1, -1}; break;
                case I_DIV: mb->instrs[mb->ninstr++] = (minstr){M_DIV, ii->dst, ii->src1, ii->src2, 0, -1, -1}; break;
                case I_LT: mb->instrs[mb->ninstr++] = (minstr){M_CMP, ii->dst, ii->src1, ii->src2, 0, -1, -1}; break;
                case I_GT: mb->instrs[mb->ninstr++] = (minstr){M_CMP, ii->dst, ii->src1, ii->src2, 1, -1, -1}; break;
                case I_LE: mb->instrs[mb->ninstr++] = (minstr){M_CMP, ii->dst, ii->src1, ii->src2, 2, -1, -1}; break;
                case I_GE: mb->instrs[mb->ninstr++] = (minstr){M_CMP, ii->dst, ii->src1, ii->src2, 3, -1, -1}; break;
                case I_EQ: mb->instrs[mb->ninstr++] = (minstr){M_CMP_EQ, ii->dst, ii->src1, ii->src2, 0, -1, -1}; break;
                case I_NE: mb->instrs[mb->ninstr++] = (minstr){M_CMP_NE, ii->dst, ii->src1, ii->src2, 0, -1, -1}; break;
                case I_NEG: mb->instrs[mb->ninstr++] = (minstr){M_NEG, ii->dst, ii->src1, -1, 0, -1, -1}; break;
                case I_NOT: mb->instrs[mb->ninstr++] = (minstr){M_NOT, ii->dst, ii->src1, -1, 0, -1, -1}; break;
                case I_CONST: mb->instrs[mb->ninstr++] = (minstr){M_LI, ii->dst, -1, -1, ii->imm, -1, -1}; break;
                case I_COPY: mb->instrs[mb->ninstr++] = (minstr){M_COPY, ii->dst, ii->src1, -1, 0, -1, -1}; break;
                case I_BR: mb->instrs[mb->ninstr++] = (minstr){M_BR, -1, -1, -1, 0, ii->t1, -1}; break;
                case I_CBR: mb->instrs[mb->ninstr++] = (minstr){M_CBR, ii->src1, -1, -1, 0, ii->t1, ii->t2}; break;
                case I_RET: mb->instrs[mb->ninstr++] = (minstr){M_RET, ii->src1, -1, -1, 0, -1, -1}; break;
                case I_CALL: mb->instrs[mb->ninstr++] = (minstr){M_CALL, ii->dst, -1, -1, ii->imm, -1, -1}; break;
                case I_PRINT: mb->instrs[mb->ninstr++] = (minstr){M_PRINT, ii->src1, -1, -1, 0, -1, -1}; break;
                case I_PHI: break;
            }
        }
    }
    mf->nblocks = f->nblocks;
}

/* ======================================================================== register allocation */
static void ra_linear(mfunc *mf, int nphys){
    int assigned[MAX_REGS]; memset(assigned, -1, sizeof(assigned));
    int next_free = 0;
    for (int b = 0; b < (int)mf->nblocks; b++){
        mblock *mb = &mf->blocks[b];
        for (size_t i = 0; i < mb->ninstr; i++){
            minstr *mi = &mb->instrs[i];
            int rlist[3]; int rn = 0;
            if (mi->d >= 0) rlist[rn++] = mi->d;
            if (mi->s1 >= 0) rlist[rn++] = mi->s1;
            if (mi->s2 >= 0) rlist[rn++] = mi->s2;
            for (int k = 0; k < rn; k++){
                int v = rlist[k];
                if (assigned[v] < 0){ assigned[v] = next_free % nphys; next_free++; }
            }
        }
    }
    for (int b = 0; b < (int)mf->nblocks; b++){
        mblock *mb = &mf->blocks[b];
        for (size_t i = 0; i < mb->ninstr; i++){
            minstr *mi = &mb->instrs[i];
            if (mi->d >= 0) mi->d = assigned[mi->d];
            if (mi->s1 >= 0) mi->s1 = assigned[mi->s1];
            if (mi->s2 >= 0) mi->s2 = assigned[mi->s2];
        }
    }
}

typedef struct { int adj[MAX_REGS]; int nadj; int color; } gnode;
static void ra_graph(mfunc *mf, int nphys){
    static gnode gn[MAX_REGS];
    memset(gn, 0, sizeof(gn));
    int nv = 0;
    for (int b = 0; b < (int)mf->nblocks; b++){
        mblock *mb = &mf->blocks[b];
        int blockregs[MAX_REGS]; int brn = 0;
        int seen[MAX_REGS]; memset(seen, 0, sizeof(seen));
        for (size_t i = 0; i < mb->ninstr; i++){
            minstr *mi = &mb->instrs[i];
            int rlist[3]; int rn = 0;
            if (mi->d >= 0) rlist[rn++] = mi->d;
            if (mi->s1 >= 0) rlist[rn++] = mi->s1;
            if (mi->s2 >= 0) rlist[rn++] = mi->s2;
            for (int k = 0; k < rn; k++){
                int v = rlist[k];
                if (!seen[v]){ seen[v] = 1; blockregs[brn++] = v; if (v+1 > nv) nv = v+1; }
            }
        }
        for (int i = 0; i < brn; i++)
            for (int j = i+1; j < brn; j++){
                int a = blockregs[i], c = blockregs[j];
                int found = 0;
                for (int t = 0; t < gn[a].nadj; t++) if (gn[a].adj[t] == c){ found = 1; break; }
                if (!found && gn[a].nadj < MAX_REGS) gn[a].adj[gn[a].nadj++] = c;
                found = 0;
                for (int t = 0; t < gn[c].nadj; t++) if (gn[c].adj[t] == a){ found = 1; break; }
                if (!found && gn[c].nadj < MAX_REGS) gn[c].adj[gn[c].nadj++] = a;
            }
    }
    for (int v = 0; v < nv; v++){
        int used[MAX_REGS]; memset(used, 0, sizeof(used));
        for (int t = 0; t < gn[v].nadj; t++){
            int u = gn[v].adj[t];
            if (gn[u].color >= 0) used[gn[u].color] = 1;
        }
        int c = 0;
        while (c < nphys && used[c]) c++;
        gn[v].color = (c < nphys) ? c : (nphys - 1);
    }
    for (int b = 0; b < (int)mf->nblocks; b++){
        mblock *mb = &mf->blocks[b];
        for (size_t i = 0; i < mb->ninstr; i++){
            minstr *mi = &mb->instrs[i];
            if (mi->d >= 0) mi->d = gn[mi->d].color;
            if (mi->s1 >= 0) mi->s1 = gn[mi->s1].color;
            if (mi->s2 >= 0) mi->s2 = gn[mi->s2].color;
        }
    }
}

/* ======================================================================== list scheduler */
static void schedule(mfunc *mf){
    for (int b = 0; b < (int)mf->nblocks; b++){
        mblock *mb = &mf->blocks[b];
        if (mb->ninstr <= 1) continue;
        int slot[MAX_INSTRS];
        size_t idx[MAX_INSTRS];
        for (size_t i = 0; i < mb->ninstr; i++){
            minstr *mi = &mb->instrs[i];
            int s = 0;
            /* crude: use original position of defining instr as dependency depth */
            for (size_t j = 0; j < i; j++){
                minstr *mj = &mb->instrs[j];
                if (mj->d >= 0 && (mj->d == mi->s1 || mj->d == mi->s2)){
                    if ((int)j + 1 > s) s = (int)j + 1;
                }
            }
            slot[i] = s;
            idx[i] = i;
        }
        for (size_t i = 0; i < mb->ninstr; i++)
            for (size_t j = i+1; j < mb->ninstr; j++)
                if (slot[idx[j]] < slot[idx[i]]){ size_t t = idx[i]; idx[i] = idx[j]; idx[j] = t; }
        minstr out[MAX_INSTRS];
        for (size_t i = 0; i < mb->ninstr; i++) out[i] = mb->instrs[idx[i]];
        memcpy(mb->instrs, out, mb->ninstr * sizeof(minstr));
    }
}

/* ======================================================================== ppc64le ELFv2 emitter */
static const char *PREGS[NPREGS] = {
    "r3","r4","r5","r6","r7","r8","r9","r10",
    "r11","r12","r0",
    "r14","r15","r16","r17","r18","r19","r20",
    "r21","r22","r23","r24","r25","r26","r27","r28","r29","r30","r31"
};

static void emit_func_asm(FILE *o, mfunc *mf, const char *name, int nargs){
    (void)nargs;
    fprintf(o, "\t.text\n");
    fprintf(o, "\t.globl\t%s\n", name);
    fprintf(o, "\t.align\t2\n");
    fprintf(o, "%s:\n", name);
    fprintf(o, "\tstdu\t-16, r1\n");
    fprintf(o, "\tstd\tr2, 0(r1)\n");
    fprintf(o, "\taddis\tr2, r2, .TOC.-.@ha\n");
    fprintf(o, "\taddi\tr2, r2, .TOC.-.@l\n");
    fprintf(o, "\tld\tr2, 0(r2)\n");
    for (int b = 0; b < (int)mf->nblocks; b++){
        mblock *mb = &mf->blocks[b];
        fprintf(o, ".L%d:\n", b);
        for (size_t i = 0; i < mb->ninstr; i++){
            minstr *mi = &mb->instrs[i];
            const char *r  = (mi->d >= 0) ? PREGS[mi->d % NPREGS] : "r0";
            const char *s1 = (mi->s1 >= 0) ? PREGS[mi->s1 % NPREGS] : "r0";
            const char *s2 = (mi->s2 >= 0) ? PREGS[mi->s2 % NPREGS] : "r0";
            switch (mi->op){
                case M_ADD:  fprintf(o, "\tadd\t%s, %s, %s\n", r, s1, s2); break;
                case M_SUB:  fprintf(o, "\tsubf\t%s, %s, %s\n", r, s2, s1); break;
                case M_MUL:  fprintf(o, "\tmullw\t%s, %s, %s\n", r, s1, s2); break;
                case M_DIV:  fprintf(o, "\tdivw\t%s, %s, %s\n", r, s1, s2); break;
                case M_CMP:  fprintf(o, "\tcmpw\tcr0, %s, %s\n", s1, s2); break;
                case M_CMP_EQ: fprintf(o, "\tcmplw\tcr0, %s, %s\n", s1, s2); break;
                case M_CMP_NE: fprintf(o, "\tcmpw\tcr0, %s, %s\n", s1, s2); break;
                case M_NEG:  fprintf(o, "\tneg\t%s, %s\n", r, s1); break;
                case M_NOT:  fprintf(o, "\tnor\t%s, %s, %s\n", r, s1, s1); break;
                case M_LI:   fprintf(o, "\tli\t%s, %lld\n", r, mi->imm); break;
                case M_COPY: fprintf(o, "\tmr\t%s, %s\n", r, s1); break;
                case M_BR:   fprintf(o, "\tb\t.L%d\n", mi->t1); break;
                case M_CBR:
                    fprintf(o, "\tcmpwi\tcr0, %s, 0\n", s1);
                    fprintf(o, "\tbc\t12, 2, .L%d\n", mi->t2);   /* zero -> false */
                    fprintf(o, "\tb\t.L%d\n", mi->t1);            /* nonzero -> true */
                    break;
                case M_RET: {
                    if (mi->d >= 0) fprintf(o, "\tmr\tr3, %s\n", PREGS[mi->d % NPREGS]);
                    fprintf(o, "\tld\tr2, 0(r1)\n");
                    fprintf(o, "\taddi\tr1, r1, 16\n");
                    fprintf(o, "\tblr\n");
                    break; }
                case M_CALL: fprintf(o, "\tbl\t%s\n", (const char*)(intptr_t)mi->imm); break;
                case M_PRINT: fprintf(o, "\tnop\n"); break;
            }
        }
    }
    fprintf(o, "\t.section\t.rodata\n");
    fprintf(o, ".TOC:\n");
    fprintf(o, "\t.quad\t.TOC\n");
}

/* ======================================================================== IR interpreter (host validation) */
typedef struct { long long reg[MAX_REGS]; } interp_state;
static long long interp_func(ir_prog *prog, int findex, long long *args, int nargs){
    ir_func *f = prog->funcs[findex];
    interp_state st; memset(&st, 0, sizeof(st));
    for (int i = 0; i < nargs; i++) st.reg[i] = args[i];
    int pc = f->entry;
    while (pc >= 0){
        ir_block *blk = &f->blocks[pc];
        int nextpc = -1;
        for (size_t i = 0; i < blk->ninstr; i++){
            ir_instr *ii = &blk->instrs[i];
            long long a = (ii->src1 >= 0) ? st.reg[ii->src1] : 0;
            long long b = (ii->src2 >= 0) ? st.reg[ii->src2] : 0;
            long long r = 0;
            switch (ii->op){
                case I_ADD: r = a + b; break;
                case I_SUB: r = a - b; break;
                case I_MUL: r = a * b; break;
                case I_DIV: r = (b != 0) ? a / b : 0; break;
                case I_LT: r = (a < b); break;
                case I_GT: r = (a > b); break;
                case I_LE: r = (a <= b); break;
                case I_GE: r = (a >= b); break;
                case I_EQ: r = (a == b); break;
                case I_NE: r = (a != b); break;
                case I_NEG: r = -a; break;
                case I_NOT: r = !a; break;
                case I_CONST: r = ii->imm; break;
                case I_COPY: r = a; break;
                case I_RET: return (ii->src1 >= 0) ? st.reg[ii->src1] : 0;
                case I_PRINT: printf("%lld\n", a); break;
                case I_CALL: r = 0; break;
                case I_BR: nextpc = ii->t1; goto done;
                case I_CBR: nextpc = (a != 0) ? ii->t1 : ii->t2; goto done;
            }
            if (ii->dst >= 0) st.reg[ii->dst] = r;
        }
        done:;
        if (nextpc < 0) break;
        pc = nextpc;
    }
    return 0;
}

static int find_main(ir_prog *prog){
    for (size_t i = 0; i < prog->nfuncs; i++)
        if (!strcmp(prog->funcs[i]->name, "main")) return (int)i;
    return -1;
}

/* ======================================================================== public API */
void ppcc_dump_ir(const ir_prog *p){
    for (size_t f = 0; f < p->nfuncs; f++){
        const ir_func *fn = p->funcs[f];
        printf("func %s:\n", fn->name);
        for (int b = 0; b < (int)fn->nblocks; b++){
            const ir_block *blk = &fn->blocks[b];
            printf("  B%d:", b);
            for (size_t i = 0; i < blk->ninstr; i++){
                const ir_instr *ii = &blk->instrs[i];
                printf(" [op%d d%d s1%d s2%d imm%lld t1%d t2%d]",
                       ii->op, ii->dst, ii->src1, ii->src2, ii->imm, ii->t1, ii->t2);
            }
            printf("\n");
        }
    }
}

void ppcc_free_prog(ir_prog *p){
    (void)p;
}

static void emit_start(FILE *o){
    fprintf(o, "\t.text\n");
    fprintf(o, "\t.globl\t_start\n");
    fprintf(o, "\t.align\t2\n");
    fprintf(o, "_start:\n");
    fprintf(o, "\tbl\tmain\n");
    fprintf(o, "\tli\tr0, 1\n");   /* exit syscall */
    fprintf(o, "\tsc\n");
}

static void compile_to_file(const char *path, ir_prog *prog, int ra_graph_mode, int no_sched, FILE *out){
    (void)path;
    int maini = find_main(prog);
    if (maini >= 0){
        long long result = interp_func(prog, maini, NULL, 0);
        printf("; interpreter: main returns %lld\n", result);
    }
    for (size_t f = 0; f < prog->nfuncs; f++){
        ir_func *fn = prog->funcs[f];
        compute_dominators(fn);
        compute_liveness(fn);
        destroy_ssa(fn);
        mfunc *mf = (mfunc *)calloc(1, sizeof(mfunc));
        if (!mf){ perror("calloc"); exit(1); }
        m_isel(fn, mf);
        if (ra_graph_mode) ra_graph(mf, NPREGS);
        else ra_linear(mf, NPREGS);
        if (!no_sched) schedule(mf);
        emit_func_asm(out, mf, fn->name, fn->nargs);
        free(mf);
    }
    if (maini >= 0) emit_start(out);
}

void ppcc_compile_file(const char *path, const ppcc_options *opt){
    FILE *fi = fopen(path, "r");
    if (!fi){ perror(path); exit(1); }
    fseek(fi, 0, SEEK_END); long n = ftell(fi); fseek(fi, 0, SEEK_SET);
    char *buf = (char*)malloc(n + 1);
    if (fread(buf, 1, n, fi) != (size_t)n){ perror("fread"); exit(1); }
    buf[n] = 0;
    fclose(fi);

    lexer lx; lx.p = buf; lex_next(&lx);
    ast_prog *ap = parse_program(&lx);
    ir_prog *prog = lower_ast(ap);

    FILE *out = stdout;
    if (opt->output && strcmp(opt->output, "-")) out = fopen(opt->output, "w");
    if (!out){ perror(opt->output); exit(1); }
    compile_to_file(path, prog, opt->ra == RA_GRAPH, opt->no_schedule, out);
    if (out != stdout) fclose(out);
    ppcc_free_prog(prog);
    free(buf);
}

int main(int argc, char **argv){
    ppcc_options opt; memset(&opt, 0, sizeof(opt));
    opt.ra = RA_LINEAR;
    const char *input = NULL;
    for (int i = 1; i < argc; i++){
        if (!strcmp(argv[i], "--graph")) opt.ra = RA_GRAPH;
        else if (!strcmp(argv[i], "--linear")) opt.ra = RA_LINEAR;
        else if (!strcmp(argv[i], "--no-sched")) opt.no_schedule = 1;
        else if (!strcmp(argv[i], "-o") && i+1 < argc){ opt.output = argv[++i]; }
        else if (!strcmp(argv[i], "--dump")) { opt.verbose = 1; }
        else if (argv[i][0] != '-') input = argv[i];
        else { fprintf(stderr,"unknown option %s\n", argv[i]); return 1; }
    }
    if (!input){ fprintf(stderr,"usage: ppcc <file> [--linear|--graph] [--no-sched] [-o out.s] [--dump]\n"); return 1; }
    opt.input = input;
    ppcc_compile_file(input, &opt);
    return 0;
}
