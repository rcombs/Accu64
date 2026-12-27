/* Change the two SP data transactions independently at a fixed code length.
   The final MFC0 has CSS1's immediate register consumer and later GPR read. */
enum {
    CTS_MAGIC = 0x43325331, /* C2S1 */
    CTS_FORWARD = 0x3c, CTS_REVERSE = 0x40,
    CTS_SPACINGS = 3, CTS_COUNT_GAPS = 2, CTS_ARMS = 4,
    CTS_PAD = 4,
    CTS_ROWS = CBI_BANKS * SCR_PHASES * CTS_SPACINGS * CTS_COUNT_GAPS * CTS_ARMS,
};
struct cts_row {
    uint32_t pc, phase, spacing, count_gap, stores, flags, clocks;
    struct scr_sample s;
    uint32_t second_word, consumer_copy, sp_before, sp_after;
};
struct cts_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, ledger, origin, busy[2], compare[2];
    struct cts_row rows[CTS_ROWS];
};
#define CTS_PACKET (*(struct cts_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof CTS_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct cts_packet, rows) == 56 && sizeof(struct cts_row) == 116 &&
               SCR_DMEM + SCR_BODY_BYTES <= SCR_LEDGER - 12,
               "C2S1 packet and guarded SP layout");

extern const uint32_t cts_ops[];

static bool cts_prepare(const struct cts_row *r, uint32_t *code)
{
    const unsigned first = cbi_offset(cbi_open_store);
    const unsigned words = cbi_offset(cbi_body_end);
    if (words != first + 6 || words + 1 + CTS_PAD > SCR_BODY_BYTES / sizeof *code)
        return false;

    /* Preserve the branch, delay slot and body opening at their CSS1 PCs.
       Only the two treatment words vary within a spacing cell. Move unused
       slots past the terminal consumer so JR and the caller close stay fixed. */
    memcpy(code, cbi_body, first * sizeof *code);
    unsigned next = first;
    code[next++] = cts_ops[r->stores & 1u];
    next += r->spacing;
    code[next++] = cts_ops[2 + !!(r->stores & 2u)];
    next += r->count_gap;
    code[next++] = cbi_body[first + 1];
    code[next++] = scr_body_ops[4];
    code[next++] = cbi_consumers[CBI_ALU];
    next += CTS_PAD - r->spacing - r->count_gap;
    code[next++] = cbi_body[first + 4];
    code[next] = cbi_body[first + 5];
    return true;
}

static void cts_measure(struct cts_row *r, uint32_t origin)
{
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)] = {0};
    if (!cts_prepare(r, code)) {
        r->flags = SCR_BAD_CODE;
        return;
    }
    r->sp_before = *cbi_sp_status;
    if (!cbi_halted(r->sp_before)) {
        r->flags = SCR_BAD_SETUP;
        return;
    }
    volatile uint32_t *const body = (void *)(uintptr_t)r->pc;
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        body[i] = code[i];
    *(volatile uint32_t *)UncachedAddr((void *)SCR_PRIME) = SCR_PRIME_WORD;
    scr_ledger[-3] = ~SCR_GUARD;
    scr_ledger[-2] = SCR_SENTINEL;
    scr_ledger[-1] = SCR_GUARD;
    scr_ledger[0] = SCR_SENTINEL;
    scr_ledger[1] = ~SCR_GUARD;
    SCR_LIVE.sample = (struct scr_sample){0};
    __asm__ volatile("sync" ::: "memory");
    /* The unchanged runner fills its entire I-cache footprint before
       acquiring the RI bracket and making the fixed, phased JALR. Its
       uncached prime is the last data access before the opening stamp. */
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCR_LIVE, r->pc, origin, r->phase);

    r->s = SCR_LIVE.sample;
    r->second_word = scr_ledger[-2];
    r->consumer_copy = SCR_LIVE.early_copy;
    r->sp_after = *cbi_sp_status;
    const struct scr_sample *const s = &r->s;
    if (!s->done) {
        r->flags = SCR_BAD_EDGE;
        return;
    }
    /* Count runs at half PClock, including stalls (VR4300 UM §6.3.3). */
    const uint32_t stamps[] = {s->open[0], s->open[1], s->open[2], s->close[0], s->close[1], s->close[2]};
    const unsigned half = s->open[1] - s->open[0] - 1;
    if (!accu_count_phase_cycles(stamps, &r->clocks) ||
        2 * ((s->open[2] - origin) % 3) + half != r->phase)
        r->flags |= SCR_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < SCR_AGE ||
        s->open[2] - s->edge[0] > SCR_AGE + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        s->ri[1] != s->ri[0] || s->vi || s->prime != SCR_PRIME_WORD)
        r->flags |= SCR_BAD_EDGE;
    if (r->sp_before != r->sp_after || !cbi_halted(r->sp_after))
        r->flags |= SCR_BAD_SETUP;
    const uint32_t first = r->stores & 1u ? SCR_PRIME_WORD : SCR_SENTINEL;
    const uint32_t second = r->stores & 2u ? SCR_TAG : SCR_SENTINEL;
    if (s->marker != SCR_TAG || s->early != first || r->second_word != second ||
        scr_ledger[-3] != ~SCR_GUARD || scr_ledger[-1] != SCR_GUARD || scr_ledger[1] != ~SCR_GUARD)
        r->flags |= SCR_BAD_WORD;
    for (unsigned i = 0; i < sizeof code / sizeof *code; ++i)
        if (body[i] != code[i])
            r->flags |= SCR_BAD_CODE;
}

static bool cts_matched(const struct cts_row *group)
{
    uint32_t lower = 0, upper = UINT32_MAX;
    for (unsigned i = 0; i < CTS_ARMS; ++i) {
        const struct scr_sample *const s = &group[i].s;
        const uint32_t lo = s->open[2] - s->edge[1], hi = s->open[2] - s->edge[0];
        if (group[i].flags || s->ri[0] != group[0].s.ri[0])
            return false;
        if (lo > lower)
            lower = lo;
        if (hi < upper)
            upper = hi;
    }
    return lower <= upper;
}

static bool cts_timing(const struct cts_row *r)
{
    static const uint8_t opening[SCR_PHASES] = {119, 121, 120, 120, 120, 120};
    static const uint16_t closing[3] = {572, 574, 573};
    const bool first = r->stores & 1u, second = r->stores & 2u;
    const unsigned high_half = r->phase == 0 || r->phase >= 4;
    const unsigned position = 15 * (1 + r->spacing + r->count_gap);
    unsigned early = 45 + high_half, late = 60;

    /* With a slot adjacent to MFC0, its SW alone leaves the immediate
       copy at the ALU value. Two slots before MFC0 expose either SW in
       the immediate copy. The delayed value can be on the other Count
       half even when the CPU-clock close is exactly additive. */
    if (r->count_gap) {
        if (r->stores)
            early = first && second ? 48 + high_half : 47;
        late += first && second ? 3 : 0;
        if (first != second)
            late += 1 + high_half;
    } else {
        if (first)
            early = 47 + (!r->spacing && high_half);
        late += 2 * (first + second);
        if (first && !high_half && (second || r->spacing))
            --late;
    }
    return r->s.late - r->s.open[2] == opening[r->phase] &&
           r->consumer_copy - r->s.late == early + position &&
           r->s.gpr - r->s.late == late + position &&
           r->clocks == closing[r->phase % 3] + 3 * (first + second);
}

static void cts_capture(struct accu_result *result)
{
    struct cts_packet *const p = &CTS_PACKET;
    p->compare[1] = C0_COMPARE();
    if (p->compare[1] != p->compare[0]) {
        p->flags |= SCR_BAD_RESTORE;
        if (result->kind != ACCU_FAULT)
            accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct cts_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void cts_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct cts_packet *const p = &CTS_PACKET;
    memset(p, 0, offsetof(struct cts_packet, rows));
    p->magic = CTS_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = CTS_ROWS;
    p->stride = sizeof p->rows[0];
    p->runner = SCR_RUNNER;
    p->ledger = SCR_LEDGER;
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        accu_probe_capture(PROBE_ID, p, offsetof(struct cts_packet, rows));
        return;
    }
    p->compare[0] = C0_COMPARE();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    accu_after_cleanup(cts_capture);
    if (!accu_probe_quiet_ntsc_video()) {
        p->flags = SCR_BAD_SETUP;
    } else {
        p->busy[0] = accu_refresh_devices_busy();
        if (!p->busy[0] && accu_rdp_entry_phase(&p->origin)) {
            accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
            const unsigned cells = CTS_ARMS * CTS_COUNT_GAPS * CTS_SPACINGS;
            for (unsigned i = 0; i < CTS_ROWS; ++i) {
                const unsigned k = profile == CTS_REVERSE ? CTS_ROWS - 1 - i : i;
                struct cts_row row = {
                    .pc = k / (cells * SCR_PHASES) ? SCR_IMEM : SCR_DMEM,
                    .phase = k / cells % SCR_PHASES,
                    .spacing = k / (CTS_ARMS * CTS_COUNT_GAPS) % CTS_SPACINGS,
                    .count_gap = 2 * (k / CTS_ARMS % CTS_COUNT_GAPS),
                    .stores = k % CTS_ARMS,
                };
                cts_measure(&row, p->origin);
                p->flags |= row.flags;
                p->rows[p->complete++] = row;
            }
        } else {
            p->flags = SCR_BAD_SETUP;
        }
        p->busy[1] = accu_refresh_devices_busy();
        if (p->busy[1])
            p->flags |= SCR_BAD_SETUP;
    }
    for (unsigned i = 0; i < p->complete; i += CTS_ARMS) {
        if (!cts_matched(p->rows + i))
            p->flags |= SCR_BAD_MATCH;
    }
    for (unsigned i = 0; i < p->complete; ++i) {
        struct cts_row *const row = &p->rows[i];
        if (!row->flags && !cts_timing(row)) {
            row->flags |= CBI_BAD_TIMING;
            p->flags |= CBI_BAD_TIMING;
        }
    }
    accu_exact(result, p->flags, 0);
}
