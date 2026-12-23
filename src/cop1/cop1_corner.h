#ifndef ACCU64_COP1_CORNER_H
#define ACCU64_COP1_CORNER_H

#include "cpu/semantic_cases.h"

enum {
    CORNER_IX = 4, CORNER_UF = 8, CORNER_OF = 16, CORNER_DZ = 32, CORNER_IV = 64,
    CORNER_E = 0x20000, CORNER_FS = 0x1000000, CORNER_CC = 0x800000,
};

/* Untimed, exact instruction probes use the existing copied semantic guest and
 * exception recovery. No host IEEE operation supplies a verdict. Shape bits
 * select direct/delay-slot execution and distinct/source-alias destinations.
 * VR4300 UM 7.4, ch. 8 and ch. 17: a trapped operation replaces Cause, keeps
 * sticky Flags, and must not write its destination or execute the successor. */
static inline void cop1_corner_run(struct semantic_log *l, unsigned arm, unsigned fmt,
                                    unsigned fn, uint64_t a, uint64_t b, uint64_t out,
                                    uint32_t initial, unsigned flags, bool unimplemented,
                                    unsigned shape)
{
    const bool delay = shape & 1, alias = shape & 2;
    const unsigned fd = alias ? 0 : 4;
    const bool trap = unimplemented || (flags & (initial >> 5) & 0x7c);
    const bool move = fn == 6 && (fmt == 16 || fmt == 17);
    const uint32_t fcsr = move ? initial :
        (initial & ~0x3f000u) | (unimplemented ? CORNER_E : flags << 10) |
        (trap ? 0 : flags);
    struct semantic_cpu s = semantic_cpu_init();
    s.fp[0] = a; s.fp[1] = b; s.fp[2] = SEM_SENTINEL;
    s.fp[3] = UINT64_C(0xfedcba9876543210);
    s.gpr[0] = UINT64_C(0x123456789abcdef0);
    s.gpr[1] = UINT64_C(0x8765432101234567);
    s.gpr[2] = SEM_SENTINEL; s.gpr[3] = 0;
    s.hi = UINT64_C(0x55aa55aa33cc33cc);
    s.lo = UINT64_C(0xaa55aa55cc33cc33);
    s.fcsr = initial;
    const uint32_t op = SEM_COP1(fmt, fn < 4 ? 2 : 0, 0, fd, fn);
    const uint32_t code[] = {delay ? SEM_I(4, 0, 0, 1) : op, delay ? op : 0,
                             SEM_I(9, 0, 11, 1), 0};
    semantic_cpu_run(&s, code, 4);
    const struct semantic_trap t = *semantic_cpu_trap();
    const unsigned before = l->failures;
    semantic_frame(l, arm, &s, trap ? 15 : 0, 0, SEM_CODE, delay);
    semantic_check(l, arm, 8, trap ? t.fcsr : s.fcsr, fcsr);
    semantic_check(l, arm, 9, s.fp[alias ? 0 : 2], trap ? (alias ? a : SEM_SENTINEL) : out);
    semantic_check(l, arm, 10, s.fp[0], alias && !trap ? out : a);
    semantic_check(l, arm, 11, s.fp[1], b);
    semantic_check(l, arm, 12, s.fp[3], UINT64_C(0xfedcba9876543210));
    semantic_check(l, arm, 13, s.gpr[0], UINT64_C(0x123456789abcdef0));
    semantic_check(l, arm, 14, s.gpr[1], UINT64_C(0x8765432101234567));
    semantic_check(l, arm, 15, s.gpr[2], SEM_SENTINEL);
    semantic_check(l, arm, 16, s.gpr[3], !trap);
    semantic_check(l, arm, 17, s.hi, UINT64_C(0x55aa55aa33cc33cc));
    semantic_check(l, arm, 18, s.lo, UINT64_C(0xaa55aa55cc33cc33));
    if (alias) semantic_check(l, arm, 19, s.fp[2], SEM_SENTINEL);
    if (trap) semantic_check(l, arm, 20, t.vector, 2);
    if (!before && l->failures) {
        l->cause = t.cause; l->epc = t.epc; l->status = t.status;
        l->fcsr = trap ? t.fcsr : s.fcsr;
    }
}

#endif
