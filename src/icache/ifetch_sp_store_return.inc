/* SHR1. Move a store within a fixed four-slot window before the same
   JR. Land on an identical suffix either hot in RAM or resident in
   halted SP memory. The shared SCR runner timestamps the entire path. */
enum {
    SRT_ID = 4038, SRT_MAGIC = 0x53485231, SRT_REVERSE = 2,
    SRT_CACHED = 0, SRT_RESIDENT, SRT_ROUTES,
    SRT_PLAIN = 0, SRT_COUNT_INDEPENDENT, SRT_COUNT_DEPENDENT, SRT_MODES,
    SRT_PREFIX_WORDS = 3, SRT_TAIL_WORDS = 4, SRT_JUMP_WORDS = 2,
    SRT_SUFFIX_OFF = 0x40, SRT_SUFFIX_TAG = 5,
    SRT_COMP_GAPS = 3, SRT_WORDS = SCR_BODY_BYTES / sizeof(uint32_t),
    SRT_ROWS = CBI_BANKS * SCR_PHASES * SRT_ROUTES * SRT_TAIL_WORDS * SRT_MODES * 2,
    SRT_COMPACT_ROWS = CBI_BANKS * SCR_PHASES * SRT_ROUTES * (SRT_COMP_GAPS + SRT_MODES - 1) * 2,
    SRT_BAD_TIMING = 128, SRT_BAD_DELTA = 256,
};

struct srt_row {
    uint32_t pc, suffix, phase, route, gap, mode, active, flags, clocks;
    struct scr_sample sample;
    uint32_t prefix_count, sp_before, sp_after;
};

struct srt_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride, elapsed;
    uint32_t runner, cached_suffix, origin, ledger, suffix_offset, store_end[2], busy[2], compare[2];
    uint32_t ri[3], restored_ri[3], beam[6], original[7], restored[7];
    struct srt_row rows[SRT_ROWS];
};

#define SRT_PACKET (*(struct srt_packet *)ACCU_SCRATCH(probe_packet))

static volatile const uint32_t *const srt_ri = (void *)0xa4700000;
static volatile const uint32_t *const srt_vi = (void *)0xa4400000;
extern const uint32_t srt_prefix[], srt_body_ops[], srt_jump[], srt_suffix[], srt_suffix_end[];

_Static_assert(sizeof SRT_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct srt_packet, rows) == 180 && sizeof(struct srt_row) == 120 &&
               (SRT_PREFIX_WORDS + SRT_TAIL_WORDS + SRT_JUMP_WORDS) * 4 <= SRT_SUFFIX_OFF &&
               SRT_SUFFIX_OFF + 32 < SCR_BODY_BYTES && SCR_DMEM + SCR_BODY_BYTES + 4 <= SCR_LEDGER - 4,
               "SHR1 copied code, export and disjoint SP ledger");

static void srt_stage_suffix(uint32_t *code, unsigned route)
{
    memcpy(code, srt_suffix, (srt_suffix_end - srt_suffix) * sizeof *code);
    code[SRT_SUFFIX_TAG] = (code[SRT_SUFFIX_TAG] & 0xffff0000u) | (SCR_TAG + route);
}

static void srt_stage(const struct srt_row *r, uint32_t code[SRT_WORDS])
{
    /* The four slots are filled with the same independent ALU word.
       For the Count-dependent control the selected slot uses the
       Count GPR in both its ALU and SW variants. */
    memcpy(code, srt_prefix, SRT_PREFIX_WORDS * sizeof *code);
    code[0] = (code[0] & 0xffff0000u) | (r->suffix >> 16);
    code[1] = (code[1] & 0xffff0000u) | (r->suffix & 0xffff);
    if (r->mode != SRT_PLAIN)
        code[2] = srt_body_ops[0];
    for (unsigned i = 0; i < SRT_TAIL_WORDS; ++i)
        code[SRT_PREFIX_WORDS + i] = srt_body_ops[1];
    const unsigned op = r->mode == SRT_COUNT_DEPENDENT ? 3 : 1;
    code[SRT_PREFIX_WORDS + SRT_TAIL_WORDS - 1 - r->gap] = srt_body_ops[op + r->active];
    memcpy(code + SRT_PREFIX_WORDS + SRT_TAIL_WORDS, srt_jump, SRT_JUMP_WORDS * sizeof *code);
    srt_stage_suffix(code + SRT_SUFFIX_OFF / sizeof *code, SRT_RESIDENT);

    volatile uint32_t *const body = (void *)(uintptr_t)r->pc;
    body[-1] = SCR_GUARD;
    body[SRT_WORDS] = ~SCR_GUARD;
    for (unsigned i = 0; i < SRT_WORDS; ++i)
        body[i] = code[i];
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    SCR_LIVE.sample = (struct scr_sample){0};
    __asm__ volatile("sync" ::: "memory");
}

static unsigned srt_phase(const struct srt_row *r)
{
    const struct scr_sample *const s = &r->sample;
    const unsigned half = s->open[1] - s->open[0] - 1;
    if (!s->done || s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < SCR_AGE ||
        s->open[2] - s->edge[0] > SCR_AGE + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) || s->ri[1] != s->ri[0] ||
        s->vi || s->prime != SCR_PRIME_WORD)
        return SCR_BAD_EDGE;
    if (half > 1 || 2 * ((s->open[2] - SRT_PACKET.origin) % 3) + half != r->phase)
        return SCR_BAD_PHASE;
    return 0;
}

static void srt_measure(struct srt_row *r)
{
    uint32_t code[SRT_WORDS] = {0};
    r->sp_before = *cbi_sp_status;
    if (!cbi_halted(r->sp_before)) {
        r->flags = SCR_BAD_SETUP;
        return;
    }
    srt_stage(r, code);
    /* This is CSS1's unchanged fixed wrapper. It fills its own image
       and the cached suffix, brackets BANK, loads the independent SW
       operand and gates the JALR from the DPC Count origin. Between
       the outer stamps only the two instruction bodies can issue IO. */
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCR_LIVE, r->pc, SRT_PACKET.origin, r->phase);

    r->sample = SCR_LIVE.sample;
    r->prefix_count = SCR_LIVE.early_copy;
    r->sp_after = *cbi_sp_status;
    const struct scr_sample *const s = &r->sample;
    r->flags |= srt_phase(r);
    const uint32_t stamps[] = {
        s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2],
    };
    if (!accu_count_phase_cycles(stamps, &r->clocks))
        r->flags |= SCR_BAD_PHASE;
    if (r->sp_after != r->sp_before || !cbi_halted(r->sp_after))
        r->flags |= SCR_BAD_SETUP;

    if (s->marker != SCR_TAG + r->route || scr_ledger[-1] != SCR_GUARD || scr_ledger[1] != ~SCR_GUARD)
        r->flags |= SCR_BAD_WORD;
    if (!r->active && s->early != SCR_SENTINEL)
        r->flags |= SCR_BAD_WORD;
    if (r->active && r->mode != SRT_COUNT_DEPENDENT && s->early != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_WORD;
    if (r->mode == SRT_PLAIN && r->prefix_count != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_WORD;
    if (r->mode != SRT_PLAIN &&
        (r->prefix_count - s->open[2] > s->late - s->open[2] ||
         (r->active && r->mode == SRT_COUNT_DEPENDENT && s->early - s->open[2] > s->late - s->open[2])))
        r->flags |= SCR_BAD_WORD;
    volatile const uint32_t *const body = (void *)(uintptr_t)r->pc;
    if (body[-1] != SCR_GUARD || body[SRT_WORDS] != ~SCR_GUARD)
        r->flags |= SCR_BAD_CODE;
    for (unsigned i = 0; i < SRT_WORDS; ++i)
        if (body[i] != code[i])
            r->flags |= SCR_BAD_CODE;
}

static bool srt_matched(const struct srt_row *a, const struct srt_row *b)
{
    const struct scr_sample *x = &a->sample, *y = &b->sample;
    return x->ri[0] == y->ri[0] &&
        x->open[2] - x->edge[1] <= y->open[2] - y->edge[0] &&
        y->open[2] - y->edge[1] <= x->open[2] - x->edge[0];
}

static unsigned srt_store_cost(const struct srt_row *r)
{
    static const uint8_t cached_cost[SRT_TAIL_WORDS] = {0, 4, 3, 3};
    return r->route == SRT_CACHED ? cached_cost[r->gap] : 3;
}

static unsigned srt_grade_arm(const struct srt_row *r)
{
    /* The cached path's final eight CPU clocks are after its first
       suffix MFC0. For SP the next MFC0 is 45 Count later. Its first
       Count only bounds entry to one of two consecutive clocks. */
    static const uint16_t cached_sham[] = {280, 282, 281};
    static const uint8_t prefix_from_open[] = {74, 76, 75, 75, 75, 75};
    const struct scr_sample *const s = &r->sample;
    const unsigned sham = cached_sham[r->phase % 3] + 232 * r->route;
    const unsigned expected = sham + (r->active ? srt_store_cost(r) : 0);
    const unsigned half = s->open[1] - s->open[0] - 1;
    const unsigned tap_span = s->gpr - s->late;
    const unsigned suffix_open = 2 * (s->late - s->open[2]) - half;
    const unsigned tail = r->clocks - suffix_open;
    if (r->clocks != expected)
        return SRT_BAD_TIMING;
    if (r->route == SRT_CACHED) {
        if (tap_span < 1 || tap_span > 2 || tail != 8 + tap_span - 1)
            return SRT_BAD_TIMING;
    } else if (tap_span != 45 || (tail != 153 && tail != 154)) {
        return SRT_BAD_TIMING;
    }
    if (r->mode != SRT_PLAIN && r->prefix_count - s->open[2] != prefix_from_open[r->phase])
        return SRT_BAD_TIMING;
    if (r->active && r->mode == SRT_COUNT_DEPENDENT) {
        /* An adjacent SW sees the earlier Count publication. The
           later copy keeps the post-MFC0 value, as in CSS1. */
        const unsigned early = r->gap == SRT_TAIL_WORDS - 1 ? 15 - (r->phase == 0 || r->phase >= 4) : 0;
        if (r->prefix_count - s->early != early)
            return SCR_BAD_WORD;
    }
    return 0;
}

static void srt_grade(void)
{
    struct srt_packet *const p = &SRT_PACKET;
    for (unsigned i = 0; i + 1 < p->complete; i += 2) {
        struct srt_row *a = &p->rows[i], *b = a + 1;
        if (a->flags || b->flags)
            continue;
        if (!srt_matched(a, b)) {
            a->flags |= SCR_BAD_MATCH;
            b->flags |= SCR_BAD_MATCH;
            p->flags |= SCR_BAD_MATCH;
            continue;
        }
        struct srt_row *const store = a->active ? a : b;
        const struct srt_row *const sham = a->active ? b : a;
        if ((int32_t)(store->clocks - sham->clocks) != (int32_t)srt_store_cost(store))
            store->flags |= SRT_BAD_DELTA;
        a->flags |= srt_grade_arm(a);
        b->flags |= srt_grade_arm(b);
        p->flags |= a->flags | b->flags;
    }
}

static void srt_snapshot(uint32_t words[7])
{
    volatile const uint32_t *const dmem = (void *)SCR_DMEM;
    volatile const uint32_t *const imem = (void *)SCR_IMEM;
    words[0] = dmem[-1];
    words[1] = dmem[SRT_WORDS];
    words[2] = imem[-1];
    words[3] = imem[SRT_WORDS];
    words[4] = scr_ledger[-1];
    words[5] = scr_ledger[0];
    words[6] = scr_ledger[1];
}

static void srt_capture(struct accu_result *result)
{
    struct srt_packet *const p = &SRT_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    p->compare[1] = C0_COMPARE();
    p->restored_ri[0] = srt_ri[0];
    p->restored_ri[1] = srt_ri[1];
    p->restored_ri[2] = srt_ri[3];
    srt_snapshot(p->restored);
    if (p->compare[0] != p->compare[1] || memcmp(p->ri, p->restored_ri, sizeof p->ri) ||
        memcmp(p->original, p->restored, sizeof p->original)) {
        p->flags |= SCR_BAD_RESTORE;
        if (result->kind != ACCU_FAULT)
            accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(SRT_ID, p, offsetof(struct srt_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void srt_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const uint32_t entry = TICKS_READ();
    const unsigned profile = accu_test_argument();
    const unsigned per_route = SRT_TAIL_WORDS * 2;
    const unsigned per_mode = per_route * SRT_ROUTES;
    const unsigned per_phase = per_mode * SRT_MODES;
    struct srt_packet *const p = &SRT_PACKET;
    *p = (struct srt_packet){.magic = SRT_MAGIC, .version = 1, .profile = profile,
        .expected = profile ? SRT_ROWS : SRT_COMPACT_ROWS, .stride = sizeof p->rows[0],
        .elapsed = entry, .runner = SCR_RUNNER, .cached_suffix = SCR_BODY, .ledger = SCR_LEDGER,
        .suffix_offset = SRT_SUFFIX_OFF,
        .store_end = {SCR_DMEM + 4 * (SRT_PREFIX_WORDS + SRT_TAIL_WORDS - 1),
                      SCR_IMEM + 4 * (SRT_PREFIX_WORDS + SRT_TAIL_WORDS - 1)}};
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    p->compare[0] = C0_COMPARE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->ri[0] = srt_ri[0];
    p->ri[1] = srt_ri[1];
    p->ri[2] = srt_ri[3];
    srt_snapshot(p->original);
    accu_after_cleanup(srt_capture);
    if (srt_suffix_end - srt_suffix != 8 || !accu_probe_quiet_ntsc_video()) {
        p->flags = SCR_BAD_SETUP;
        goto done;
    }

    p->beam[0] = srt_vi[4];
    p->beam[1] = srt_vi[0];
    p->beam[2] = srt_vi[9];
    p->beam[3] = srt_vi[10];
    p->beam[4] = srt_vi[7];
    p->beam[5] = srt_vi[8];
    p->busy[0] = accu_refresh_devices_busy();
    if (p->busy[0] || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = SCR_BAD_SETUP;
        goto done;
    }
    uint32_t warm[SRT_WORDS] = {0};
    srt_stage_suffix(warm, SRT_CACHED);
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    accu_install_code((void *)SCR_BODY, warm, sizeof warm);

    for (unsigned i = 0; i < SRT_ROWS; ++i) {
        const unsigned k = profile == SRT_REVERSE ? SRT_ROWS - i - 1 : i;
        const unsigned pc = k / (SCR_PHASES * per_phase) ? SCR_IMEM : SCR_DMEM;
        const unsigned route = k / per_route % SRT_ROUTES;
        const unsigned gap = k / 2 % SRT_TAIL_WORDS;
        const unsigned mode = k / per_mode % SRT_MODES;
        if (!profile && (mode == SRT_PLAIN ? gap >= SRT_COMP_GAPS : gap != SRT_TAIL_WORDS - 1))
            continue;
        struct srt_row *const r = &p->rows[p->complete++];
        *r = (struct srt_row){.pc = pc, .suffix = route == SRT_RESIDENT ? pc + SRT_SUFFIX_OFF : SCR_BODY,
            .phase = k / per_phase % SCR_PHASES, .route = route, .gap = gap, .mode = mode, .active = k & 1};
        srt_measure(r);
        p->flags |= r->flags;
    }
    srt_grade();
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1])
        p->flags |= SCR_BAD_SETUP;

done:
    if (p->complete != p->expected && !p->flags)
        p->flags = SCR_BAD_SETUP;
    accu_exact(result, p->flags, 0);
}
