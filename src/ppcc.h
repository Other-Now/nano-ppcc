#ifndef PPCC_H
#define PPCC_H

#include <stddef.h>
#include <stdint.h>

/* nano-ppcc: small C subset -> SSA IR -> ppc64le (ELFv2) assembly.
 *
 *   parse -> AST -> SSA IR (CFG, dominators, liveness)
 *   destroy SSA -> instruction selection (DAG) -> register allocation
 *      (linear scan or graph colouring) -> list scheduling -> emit asm
 */

/* ---------------------------------------------------------------- limits */
#define MAX_FUNCS   16
#define MAX_ARGS     8
#define MAX_BLOCKS  32
#define MAX_VARS   128
#define MAX_REGS  2048
#define MAX_INSTRS 512
#define MAX_STMTS  256
#define MAX_AST   1024
#define NPREGS     29

/* ---------------------------------------------------------------- IR */
typedef enum {
    I_ADD, I_SUB, I_MUL, I_DIV,
    I_LT, I_GT, I_LE, I_GE, I_EQ, I_NE,
    I_NEG, I_NOT,
    I_CONST, I_COPY, I_PHI,
    I_LOAD, I_STORE,
    I_BR, I_CBR, I_RET, I_CALL,
    I_PRINT
} ir_op;

typedef struct {
    ir_op   op;
    int     dst, src1, src2;
    int64_t imm;
    int     t1, t2;
} ir_instr;

typedef struct {
    int     id;
    ir_instr instrs[MAX_INSTRS];
    size_t  ninstr;
    int     succs[MAX_BLOCKS];
    size_t  nsucc;
    int     preds[MAX_BLOCKS];
    size_t  npred;
} ir_block;

typedef struct {
    char   *name;
    int     nargs;
    char   *argnames[MAX_ARGS];
    ir_block *blocks;
    size_t  nblocks, cap;
    int     entry;
} ir_func;

typedef struct {
    ir_func *funcs[MAX_FUNCS];
    size_t   nfuncs;
} ir_prog;

/* ---------------------------------------------------------------- machine (DAG isel output) */
typedef enum {
    M_ADD, M_SUB, M_MUL, M_DIV, M_CMP, M_CMP_EQ, M_CMP_NE,
    M_NEG, M_NOT, M_LI, M_COPY, M_BR, M_CBR, M_RET, M_CALL, M_PRINT
} mop;

typedef struct {
    mop     op;
    int     d, s1, s2;
    int64_t imm;
    int     t1, t2;
} minstr;

typedef struct {
    minstr instrs[MAX_INSTRS];
    size_t ninstr;
} mblock;

typedef struct {
    mblock blocks[MAX_BLOCKS];
    size_t nblocks;
} mfunc;

/* ---------------------------------------------------------------- front-end AST (internal to ppcc.c) */
typedef struct ast ast;

/* ---------------------------------------------------------------- options */
typedef enum { RA_LINEAR, RA_GRAPH } ra_kind;

typedef struct {
    ra_kind    ra;
    int        verbose;
    int        no_schedule;
    const char *input;
    const char *output;
} ppcc_options;

/* ---------------------------------------------------------------- public API */
void ppcc_compile_file(const char *path, const ppcc_options *opt);
void ppcc_dump_ir(const ir_prog *p);
void ppcc_free_prog(ir_prog *p);

#endif /* PPCC_H */
