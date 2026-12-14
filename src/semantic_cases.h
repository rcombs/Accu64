#ifndef ACCU64_SEMANTIC_CASES_H
#define ACCU64_SEMANTIC_CASES_H
#include "semantic.h"

/* Shared encoding/frame checks for the independently scored completion matrices. */
static inline uint32_t semantic_jump(unsigned opcode, uintptr_t target)
{
    return opcode << 26 | ((target >> 2) & 0x03ffffffu);
}
static inline void semantic_li64(uint32_t *code, unsigned *n, unsigned reg, uint64_t value)
{
    code[(*n)++] = SEM_I(15, 0, reg, value >> 48);
    code[(*n)++] = SEM_I(13, reg, reg, value >> 32);
    code[(*n)++] = SEM_R(0, reg, reg, 16, 0x38);
    code[(*n)++] = SEM_I(13, reg, reg, value >> 16);
    code[(*n)++] = SEM_R(0, reg, reg, 16, 0x38);
    code[(*n)++] = SEM_I(13, reg, reg, value);
}
static inline void semantic_frame(struct semantic_log *l, unsigned arm,
                                  const struct semantic_cpu *s, unsigned exception, unsigned ce,
                                  uint32_t epc, bool delay)
{
    const volatile struct semantic_trap *t = semantic_cpu_trap();
    unsigned before = l->failures;
    semantic_check(l, arm, 0, s->normal, 1);
    semantic_check(l, arm, 1, t->hits, exception != 0);
    if (t->hits) {
        semantic_check(l, arm, 2, (t->cause >> 2) & 31, exception);
        semantic_check(l, arm, 3, t->cause >> 31, delay);
        semantic_check(l, arm, 4, t->epc, epc);
        if (exception == 11)
            semantic_check(l, arm, 5, (t->cause >> 28) & 3, ce);
        semantic_check(l, arm, 6, t->status & 6, 2);
    }
    if (!before && l->failures) {
        l->cause = t->cause;
        l->epc = t->epc;
        l->status = t->status;
        l->fcsr = t->fcsr;
        l->badvaddr = t->badvaddr;
    }
}
#endif
