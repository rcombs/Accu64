/* Read-only CPU work over the existing sustained-DMA guest. */

enum { REFILL_LINES = CPU_WORDS / 4 };
static const uint32_t phase_count[] = {16384, 106496};

static __attribute__((noinline)) struct burst refill_burst(uint32_t target, uint32_t invalidate)
{
    struct burst b;
    /* All 48 lines are clean and resident before the hit-invalidate pass.
     * XOR 0x2000 changes the physical tag and retains the 8 KiB D index.
     * No cached stack or global accesses occur inside either counted loop. */
    __asm__ volatile(
        ".set push\n"
        ".set noreorder\n"
        "move $8,%7\n"
        "li $9,%9\n"
        "1: lw $10,0($8)\n"
        "addiu $9,$9,-1\n"
        "bnez $9,1b\n"
        " addiu $8,$8,16\n"
        "move $8,%8\n"
        "li $9,%9\n"
        "2: cache 0x11,0($8)\n"
        "addiu $9,$9,-1\n"
        "bnez $9,2b\n"
        " addiu $8,$8,16\n"
        "sync\n"
        "lui $11,0xa404\n"
        "move $8,%7\n"
        "li $9,%9\n"
        "move %6,$0\n"
        "mfc0 %0,$9\n"
        "lw %1,4($11)\n"
        "mfc0 %2,$9\n"
        "3: lw $10,0($8)\n"
        "addiu $9,$9,-1\n"
        "addu %6,%6,$10\n"
        "bnez $9,3b\n"
        " addiu $8,$8,16\n"
        "mfc0 %3,$9\n"
        "lw %4,4($11)\n"
        "mfc0 %5,$9\n"
        "nop\n"
        ".set pop\n"
        : "=&r"(b.lo0), "=&r"(b.dram0), "=&r"(b.hi0), "=&r"(b.lo1),
          "=&r"(b.dram1), "=&r"(b.hi1), "=&r"(b.checksum)
        : "r"(target), "r"(invalidate), "i"(REFILL_LINES)
        : "$8", "$9", "$10", "$11", "memory");
    return b;
}

static void measure(struct trial *t, unsigned arm, unsigned visit)
{
    const uint32_t horizontal = arm & VISIBLE ? 0x006c02ec : 0;
    const uint32_t target = (uintptr_t)cached(CPU);
    const uint32_t invalidate = arm & INVALIDATE ? target : target ^ 0x2000u;
    if (!wait_line(2) || !wait_line(0)) {
        t->failed = BEAM;
        return;
    }
    vi[9] = horizontal;
    fence();
    if (!wait_line(LAUNCH_LINE - 2) || !wait_line(LAUNCH_LINE)) {
        t->failed = BEAM;
        return;
    }
    t->hstart = vi[9];
    t->launch_beam = vi[4];
    *pc = ENTRY;
    fence();
    const uint32_t origin = TICKS_READ();
    sp[4] = SP_WSTATUS_CLEAR_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    fence();
    t->release.hi = TICKS_READ() - origin;

    const uint32_t phase = phase_count[visit >> 1];
    while (TICKS_READ() - origin < phase) {}
    snapshot(&t->cuts[0], origin, 0, 0);
    struct burst b = refill_burst(target, invalidate);
    b.lo0 -= origin;
    b.hi0 -= origin;
    b.lo1 -= origin;
    b.hi1 -= origin;
    t->burst = b;
    snapshot(&t->cuts[1], origin, REFILL_LINES, b.checksum);
    for (unsigned i = 2; i < CUTS; ++i) {
        while (TICKS_READ() - origin < phase + (i - 1) * 16384) {}
        snapshot(&t->cuts[i], origin, REFILL_LINES, b.checksum);
    }
    while ((sp[4] & 0xfu) != 3 && TICKS_READ() - origin < LIMIT) {}
    snapshot(&t->terminal, origin, REFILL_LINES, b.checksum);
    t->pc = *pc;
    if (!coherent_terminal(&t->terminal) || t->pc != ENTRY + sizeof producer || !(t->terminal.mi & 1))
        t->failed |= SP_STATE;
    if (b.checksum != (uint32_t)REFILL_LINES * CPU_WORD)
        t->failed |= CPU_DATA;
    if (!dp_idle(&t->terminal))
        t->failed |= DP_STATE;
    for (unsigned i = 0; i < CUTS; ++i)
        if (!dp_idle(&t->cuts[i]))
            t->failed |= DP_STATE;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_INTR;
    fence();
    t->ack = mi[2];
    if (t->ack & 1)
        t->failed |= SP_STATE;
    if (t->failed & SP_STATE)
        return;

    t->tags[0] = dmem[0];
    t->tags[1] = dmem[WIDTH / 4 - 1];
    for (unsigned i = 0; i < WIDTH / 4; ++i)
        t->wrong += dmem[((LOCAL / 4) + i) & (WIDTH / 4 - 1)] != tag((ROWS - 1) * WIDTH / 4 + i);
    volatile const uint32_t *const source = uncached(SOURCE);
    volatile const uint32_t *const cpu = uncached(CPU);
    volatile const uint32_t *const screen = uncached(SCANOUT);
    for (unsigned i = 0; i < CPU_WORDS; ++i)
        if (cpu[i] != CPU_WORD)
            t->failed |= CPU_DATA;
    if (t->wrong || source[-1] != GUARD || source[SPAN / 4] != GUARD ||
        cpu[-1] != GUARD || cpu[CPU_WORDS] != GUARD ||
        screen[-1] != GUARD || screen[PIXELS / 2] != GUARD)
        t->failed |= GUARD_DATA;
    if ((t->launch_beam & 0x3feu) != LAUNCH_LINE || t->hstart != horizontal)
        t->failed |= BEAM;
}
