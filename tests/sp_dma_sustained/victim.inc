/* Match the requested read, cache index, DMA region and beam. Prepare
 * clean or dirty victims before releasing the independent RSP producer. */
enum { LINES = CPU_WORDS / 4, ALIAS = CPU + 0x2000, PHASE = 106496, BURST_AT = 108544 };
#define DIRTY_WORD UINT32_C(0xa16c9357)
_Static_assert((ALIAS - SOURCE) % STRIDE >= WIDTH &&
               (ALIAS - SOURCE) % STRIDE + CPU_WORDS * 4 + 4 <= STRIDE,
               "Disjoint alias in the same 1 MiB region and source gap");

static bool prime_victim(unsigned kind)
{
    volatile uint32_t *const cpu = cached(CPU), *const alias = cached(ALIAS);
    volatile uint32_t *const ram = uncached(ALIAS);
    data_cache_hit_writeback_invalidate((void *)cpu, CPU_WORDS * 4);
    data_cache_hit_writeback_invalidate((void *)alias, CPU_WORDS * 4);
    for (unsigned i = 0; i < CPU_WORDS; ++i)
        ram[i] = CPU_WORD;
    fence();
    for (unsigned i = 0; i < CPU_WORDS; i += 4) {
        if (kind == 0)
            (void)cpu[i];
        else if (kind == 1)
            (void)alias[i];
        else
            alias[i] = DIRTY_WORD;
    }
    /* An uncached read cannot satisfy or evict the prepared line.
     * The dirty arm must still differ from its backing value. */
    fence();
    for (unsigned i = 0; i < CPU_WORDS; i += 4)
        if (ram[i] != CPU_WORD)
            return false;
    return true;
}

static uint32_t resident_lines(uint32_t victim)
{
    uint32_t matches = 0;
    for (unsigned i = 0; i < LINES; ++i) {
        const uint32_t address = victim + i * 16;
        uint32_t tag;
        __asm__ volatile(
            ".set push\n"
            ".set noreorder\n"
            "cache 0x05,0(%1)\n"
            "nop\nnop\nnop\n"
            "mfc0 %0,$28\n"
            "nop\n"
            ".set pop\n"
            : "=r"(tag) : "r"(address) : "memory");
        /* Use the primary valid bit. The observable backing words
         * independently establish dirty eviction in the scored arm. */
        matches += (tag & 0xffffff80u) == (((address & 0x1ffff000u) >> 4) | 0x80u);
    }
    return matches;
}

static __attribute__((noinline)) struct burst measured_reads(uint32_t target)
{
    struct burst b;
    /* Every arm executes the same cached LW and pointer progression.
     * The assembly performs no stores or cached stack accesses. */
    __asm__ volatile(
        ".set push\n"
        ".set noreorder\n"
        "lui $11,0xa404\n"
        "lui $12,0xa440\n"
        "move $8,%9\n"
        "li $9,%10\n"
        "move %8,$0\n"
        "mfc0 %0,$9\n"
        "lw %1,4($11)\n"
        "lw %2,16($12)\n"
        "mfc0 %3,$9\n"
        "1: lw $10,0($8)\n"
        "addiu $9,$9,-1\n"
        "addu %8,%8,$10\n"
        "bnez $9,1b\n"
        " addiu $8,$8,16\n"
        "mfc0 %4,$9\n"
        "lw %5,4($11)\n"
        "lw %6,16($12)\n"
        "mfc0 %7,$9\n"
        "nop\n"
        ".set pop\n"
        : "=&r"(b.lo0), "=&r"(b.dram0), "=&r"(b.beam0), "=&r"(b.hi0),
          "=&r"(b.lo1), "=&r"(b.dram1), "=&r"(b.beam1), "=&r"(b.hi1), "=&r"(b.sum)
        : "r"(target), "i"(LINES)
        : "$8", "$9", "$10", "$11", "$12", "memory");
    return b;
}

static void measure(volatile struct trial *t, unsigned arm)
{
    const unsigned kind = arm % 3;
    const uint32_t horizontal = arm >= 3 ? 0x006c02ec : 0;
    if (!prime_victim(kind)) {
        t->failed = CPU_DATA;
        return;
    }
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

    while (TICKS_READ() - origin < PHASE) {}
    snapshot(&t->cuts[0], origin, 0, 0);
    t->resident = resident_lines((uint32_t)(uintptr_t)cached(kind == 0 ? CPU : ALIAS));
    while (TICKS_READ() - origin < BURST_AT) {}
    struct burst b = measured_reads((uint32_t)(uintptr_t)cached(CPU));
    b.lo0 -= origin;
    b.hi0 -= origin;
    b.lo1 -= origin;
    b.hi1 -= origin;
    t->burst = b;
    snapshot(&t->cuts[1], origin, LINES, b.sum);
    for (unsigned i = 2; i < CUTS; ++i) {
        while (TICKS_READ() - origin < PHASE + (i - 1) * 8192) {}
        snapshot(&t->cuts[i], origin, LINES, b.sum);
    }
    while ((sp[4] & 0xfu) != 3 && TICKS_READ() - origin < LIMIT) {}
    snapshot(&t->terminal, origin, LINES, b.sum);
    t->pc = *pc;
    if (!coherent_terminal(&t->terminal) || t->pc != ENTRY + sizeof producer || !(t->terminal.mi & 1))
        t->failed |= SP_STATE;
    if (b.sum != (uint32_t)LINES * CPU_WORD || t->resident != LINES)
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
    volatile const uint32_t *const source = uncached(SOURCE), *const cpu = uncached(CPU);
    volatile const uint32_t *const alias = uncached(ALIAS), *const screen = uncached(SCANOUT);
    for (unsigned i = 0; i < CPU_WORDS; ++i) {
        const uint32_t want = kind == 2 && !(i & 3) ? DIRTY_WORD : CPU_WORD;
        t->updated += alias[i] == DIRTY_WORD;
        if (cpu[i] != CPU_WORD || alias[i] != want)
            t->failed |= CPU_DATA;
    }
    if (t->wrong || source[-1] != GUARD || source[SPAN / 4] != GUARD ||
        cpu[-1] != GUARD || cpu[CPU_WORDS] != GUARD ||
        screen[-1] != GUARD || screen[PIXELS / 2] != GUARD)
        t->failed |= GUARD_DATA;
    if ((t->launch_beam & 0x3feu) != LAUNCH_LINE || t->hstart != horizontal)
        t->failed |= BEAM;
}
