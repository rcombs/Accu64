/* VR4300 UM ch. 16 ADD/ADDI/DADD/DADDI/SUB/DSUB and trap instructions.
 * Keep the original positive-overflow and small-predicate arms in their
 * owning callbacks; these add signed minima, valid neighbors, immediate
 * extrema, aliases and annulled likely slots. Expected predicates below
 * are fixed host-integer comparisons, independent of the CPU under test. */
static void overflow_boundary_arms(struct semantic_log *l)
{
    static const unsigned destinations[] = {10, 8, 9, 0};
    unsigned arm = 24;
    for (unsigned op = 0; op < 6; ++op)
        for (unsigned value = 0; value < 8; ++value)
            for (unsigned dest = 0; dest < 4; ++dest)
                for (unsigned shape = 0; shape < 3; ++shape, ++arm) {
                    const bool wide = op & 1, sub = op >= 4, immediate = op >= 2 && op < 4;
                    const uint64_t minimum = wide ? UINT64_C(0x8000000000000000) : UINT64_C(0xffffffff80000000);
                    const uint64_t maximum = wide ? UINT64_C(0x7fffffffffffffff) : 0x7fffffffu;
                    uint64_t a = minimum, b = sub ? 1 : UINT64_MAX, out = 0;
                    bool overflow = value == 0 || value == 5 || value == 7;
                    switch (value) {
                    case 0: break;
                    case 1: a = minimum + 1; out = minimum; break;
                    case 2: a = maximum - 1; b = sub ? UINT64_MAX : 1; out = maximum; break;
                    case 3:
                        if (immediate) { a = 1; b = UINT64_MAX; out = 0; }
                        else { b = sub ? minimum : maximum; out = sub ? 0 : UINT64_MAX; }
                        break;
                    case 4: a = minimum + 32768; b = sub ? 32768 : UINT64_C(0xffffffffffff8000); out = minimum; break;
                    case 5: a = minimum + 32767; b = sub ? 32768 : UINT64_C(0xffffffffffff8000); break;
                    case 6: a = maximum - 32767; b = sub ? UINT64_C(0xffffffffffff8001) : 32767; out = maximum; break;
                    case 7: a = maximum - 32766; b = sub ? UINT64_C(0xffffffffffff8001) : 32767; break;
                    }
                    const unsigned rd = destinations[dest];
                    const uint32_t instruction = immediate ? SEM_I(wide ? 0x18 : 8, 8, rd, b) :
                        SEM_R(8, 9, rd, 0, sub ? (wide ? 0x2e : 0x22) : (wide ? 0x2c : 0x20));
                    /* All selected rs values are nonzero, so BEQL rs,zero
                     * is false and annuls the faulting slot in shape 2. */
                    const uint32_t code[] = {
                        shape ? SEM_I(shape == 2 ? 0x14 : 4, shape == 2 ? 8 : 0, 0, 1) : instruction,
                        shape ? instruction : 0, SEM_I(9, 0, 11, 1), 0,
                    };
                    init(); s.gpr[0] = a; s.gpr[1] = b; s.gpr[3] = 0;
                    const bool trap = overflow && shape != 2;
                    run(l, arm, code, 4, trap ? 12 : 0, shape == 1);
                    const uint64_t before[] = {a, b, SEM_SENTINEL};
                    for (unsigned i = 0; i < 3; ++i)
                        semantic_check(l, arm, 8 + i, s.gpr[i],
                            !trap && shape != 2 && rd == 8 + i ? out : before[i]);
                    semantic_check(l, arm, 11, s.gpr[3], !trap);
                    semantic_check(l, arm, 12, s.hi, SEM_SENTINEL);
                    semantic_check(l, arm, 13, s.lo, SEM_SENTINEL);
                    semantic_check(l, arm, 14, trap ? semantic_cpu_trap()->fcsr : s.fcsr, 0);
                    if (trap) semantic_check(l, arm, 15, semantic_cpu_trap()->vector, 2);
                }
}

struct trap_boundary_pair { uint64_t a, b; unsigned register_mask, immediate_mask; };
/* Mask bit order: TGE, TGEU, TLT, TLTU, TEQ, TNE. The immediate mask
 * compares against sign_extend_16(b), including for unsigned predicates. */
static const struct trap_boundary_pair trap_boundary_pairs[] = {
    {UINT64_C(0x8000000000000000), UINT64_C(0xffffffffffffffff), 0x2c, 0x2c},
    {UINT64_C(0x7fffffffffffffff), UINT64_C(0xffffffffffffffff), 0x29, 0x29},
    {UINT64_C(0x0000000100000000), UINT64_C(0x0000000000000000), 0x23, 0x23},
    {UINT64_C(0xffffffff00000000), UINT64_C(0x0000000000000000), 0x26, 0x26},
    {UINT64_C(0xffffffffffff8000), UINT64_C(0xffffffffffff8000), 0x13, 0x13},
    {UINT64_C(0xffffffffffff7fff), UINT64_C(0xffffffffffff8000), 0x2c, 0x2c},
    {UINT64_C(0x0000000000000000), UINT64_C(0xffffffffffff8000), 0x29, 0x29},
    {UINT64_C(0x0000000000007fff), UINT64_C(0x0000000000007fff), 0x13, 0x13},
    {UINT64_C(0x0000000000008000), UINT64_C(0x0000000000007fff), 0x23, 0x23},
    {UINT64_C(0xffffffffffff8000), UINT64_C(0xffffffffffffffff), 0x2c, 0x2c},
    {UINT64_C(0x7fffffffffffffff), UINT64_C(0x8000000000000000), 0x29, 0x23},
    {UINT64_C(0x8000000000000000), UINT64_C(0x7fffffffffffffff), 0x26, 0x2c},
};

static void trap_boundary_arms(struct semantic_log *l)
{
    static const unsigned funcs[] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x36};
    static const unsigned immediates[] = {8, 9, 10, 11, 12, 14};
    unsigned arm = 96;
    for (unsigned kind = 0; kind < 6; ++kind)
        for (unsigned form = 0; form < 2; ++form)
            for (unsigned value = 0; value < sizeof trap_boundary_pairs / sizeof *trap_boundary_pairs; ++value)
                for (unsigned shape = 0; shape < 3; ++shape, ++arm) {
                    const struct trap_boundary_pair *p = &trap_boundary_pairs[value];
                    const uint32_t instruction = form ? SEM_I(1, 8, immediates[kind], p->b) :
                        SEM_R(8, 9, 0, 0x15, funcs[kind]); /* nonzero trap code */
                    /* BEQL zero,t1 is false: every selected rt is nonzero.
                     * For zero rt, use BEQL zero,t0 (all such rs are nonzero). */
                    const unsigned branch_reg = p->b ? 9 : 8;
                    const uint32_t code[] = {
                        shape ? SEM_I(shape == 2 ? 0x14 : 4, shape == 2 ? branch_reg : 0, 0, 1) : instruction,
                        shape ? instruction : 0, SEM_I(9, 0, 11, 1), 0,
                    };
                    const unsigned mask = form ? p->immediate_mask : p->register_mask;
                    const bool trap = (mask & (1u << kind)) && shape != 2;
                    init(); s.gpr[0] = p->a; s.gpr[1] = p->b; s.gpr[3] = 0;
                    run(l, arm, code, 4, trap ? 13 : 0, shape == 1);
                    semantic_check(l, arm, 8, s.gpr[0], p->a);
                    semantic_check(l, arm, 9, s.gpr[1], p->b);
                    semantic_check(l, arm, 10, s.gpr[2], SEM_SENTINEL);
                    semantic_check(l, arm, 11, s.gpr[3], !trap);
                    semantic_check(l, arm, 12, s.hi, SEM_SENTINEL);
                    semantic_check(l, arm, 13, s.lo, SEM_SENTINEL);
                    semantic_check(l, arm, 14, trap ? semantic_cpu_trap()->fcsr : s.fcsr, 0);
                    if (trap) semantic_check(l, arm, 15, semantic_cpu_trap()->vector, 2);
                }
}
