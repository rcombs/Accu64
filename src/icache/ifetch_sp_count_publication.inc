#include "ifetch_sp_count_publication_layout.h"

/* SCP2 holds the Count instruction at SAC1's PC while crossing the
   older store with the immediate use and the subsequent branch. */
enum {
    SCP_ID = 4056, SCP_MAGIC = 0x53435032, /* SCP2 */
    SCP_GAPS = 3, SCP_CONSUMERS = 3, SCP_NEAR = SCP_GAPS * SCP_CONSUMERS,
    SCP_EXACT = 2 * SCP_NEAR, SCP_CASES = SCP_EXACT + 4,
    SCP_ROWS = 2 * SCR_PHASES * SCP_CASES * 2,
    SCP_SOR_SOURCE = 0xb0305a00u, /* SOR1's operand, with no cartridge load in any arm. */
};
enum { SCP_COPY_COUNT, SCP_COPY_INDEPENDENT, SCP_ADDIU };
static const uint8_t scp_compact_geometry[] = {
    0, 1, 2, 4, 7, SCP_NEAR + 7, SCP_EXACT, SCP_EXACT + 1,
};

struct scp_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, origin, hsync, ri, status[2], compare[2], busy[2];
    uint32_t memory[2], claimed;
    struct sac_row rows[SCP_ROWS];
};

#define SCP_PACKET (*(struct scp_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof SCP_PACKET <= ACCU_probe_packet_BYTES &&
               offsetof(struct scp_packet, rows) == 80, "SCP2 packet layout");

extern const uint32_t scp_tail[], scp_taps[], scp_ops[];

static unsigned scp_cases(unsigned argument)
{
    return argument == 0 || argument == ACCU_RECIPROCAL_COMPACT ? sizeof scp_compact_geometry : SCP_CASES;
}

static struct sac_row scp_visit(unsigned cases, unsigned visit)
{
    const unsigned cell = visit / 2;
    unsigned geometry = cell / SCR_PHASES % cases;
    if (cases != SCP_CASES)
        geometry = scp_compact_geometry[geometry];
    return (struct sac_row){
        .geometry = geometry,
        .run = {.pc = cell / (SCR_PHASES * cases) ? SCR_IMEM : SCR_DMEM,
                .phase = cell % SCR_PHASES, .count = geometry >= SCP_EXACT + 2 ? 4 : 1,
                .arm = visit & 1 ? SCS_STORE : SCS_ALU, .source = SCP_SOR_SOURCE},
    };
}

static void scp_words(const struct sac_row *r, uint32_t code[])
{
    memcpy(code, sac_body, SCR_BODY_BYTES);
    scs_source_address(code, r->run.source);
    const uint32_t alu = sac_body[SCP_GAP_FIRST_OFF / 4];
    const uint32_t store = r->run.arm == SCS_STORE ? scs_slots[1] : alu;

    if (r->geometry >= SCP_EXACT) {
        /* Exact SAC1/SOR1 store-only body, with one separately selected
           substitution for the earlier pair-open Count tap. */
        code[SAC_AFTER_1_OFF / 4] = store;
        if ((r->geometry - SCP_EXACT) & 1)
            code[SCP_PRIOR_OFF / 4] = scp_ops[2];
        return;
    }

    const unsigned gap = r->geometry % SCP_GAPS;
    const unsigned consumer = r->geometry / SCP_GAPS % SCP_CONSUMERS;
    const unsigned branch = r->geometry < SCP_NEAR ? SCP_BRANCH_OFF : SCP_BRANCH_LATE_OFF;
    if (!gap)
        code[(SCP_ACCUM_OFF - 4) / 4] = code[SCP_ACCUM_OFF / 4];
    code[(SCP_ACCUM_OFF - 4 * gap) / 4] = store;

    memcpy(code + SCP_SUCCESSOR_OFF / 4, scp_tail, SCR_BODY_BYTES - SCP_SUCCESSOR_OFF);
    const uint32_t bnez = sac_body[SCP_BRANCH_OFF / 4];
    code[branch / 4] = (bnez & 0xffff0000u) | ((bnez - (branch - SCP_BRANCH_OFF) / 4) & 0xffffu);
    if (consumer != SCP_ADDIU) {
        code[SCP_SUCCESSOR_OFF / 4] = scp_ops[consumer];
        code[SCP_COPY_OFF / 4] = 0;
    }
}

static void scp_measure(const struct scp_packet *p, struct sac_row *r)
{
    struct scs_row *const run = &r->run;
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    scp_words(r, code);
    if (!scs_stage(run, code))
        return;
    if (!strobe_edge(&r->before[0], true) || !strobe_edge(&r->before[1], false) ||
        !strobe_edge(&r->before[2], false)) {
        run->flags |= SCR_BAD_EDGE;
        return;
    }

    /* The fixed SCR assembly warms its own path again, reacquires the
       rising BANK edge and carries every interior sample in a GPR. */
    scs_launch(run->pc, p->origin, run->phase);
    const bool held = strobe_edge(&r->held, false);
    if (!scs_collect_timing(run, p->origin, SCR_AGE))
        return;
    const struct scr_sample *const s = &run->s;
    scs_verify(run, 0, code);
    if (!held || !strobe_fit_window(s, r->before, r->held, p->hsync, p->ri, &r->ordinals, r->period) ||
        s->ri[0] != s->ri[1] || !scs_prefix_quiet(4 * ((int32_t)(r->period[0] / STROBE_Q) - 1),
                                                  s->close[2] - s->edge[0]))
        run->flags |= SCR_BAD_EDGE;
    const uint32_t taps[] = {s->open[2], s->late, s->early, run->terminal, s->gpr, s->close[0]};
    for (unsigned i = 1; i < sizeof taps / sizeof *taps; ++i)
        if (taps[i] - taps[i - 1] > 2048)
            run->flags |= SCR_BAD_EDGE;

    /* The ALU sham and ADDIU arm preserve the immediately written
       value independently of the Count timestamp. */
    if (r->geometry < SCP_EXACT) {
        const unsigned consumer = r->geometry / SCP_GAPS % SCP_CONSUMERS;
        if ((consumer == SCP_COPY_INDEPENDENT && s->seed != SCR_PRIME_WORD) ||
            (consumer == SCP_ADDIU && s->seed != run->source + 4) ||
            (consumer == SCP_COPY_COUNT && s->seed - s->late > s->gpr - s->late))
            run->flags |= SCR_BAD_WORD;
    } else if ((r->geometry - SCP_EXACT) & 1) {
        if (s->seed != SCR_PRIME_WORD)
            run->flags |= SCR_BAD_WORD;
    } else if (s->seed - s->late > s->early - s->late) {
        run->flags |= SCR_BAD_EDGE;
    }
}

static uint32_t scp_memory(void)
{
    volatile const uint32_t *const regions[] = {
        scs_source - 1, scs_dest - 1, (void *)SCR_DMEM, (void *)SCR_IMEM, scr_ledger,
    };
    const unsigned words[] = {SCS_WORDS + 2, SCS_WORDS + 2, SCR_BODY_BYTES / 4, SCR_BODY_BYTES / 4, 1};
    uint32_t checksum = 0;
    for (unsigned region = 0; region < sizeof words / sizeof *words; ++region)
        for (unsigned i = 0; i < words[region]; ++i)
            checksum = (checksum << 5 | checksum >> 27) + regions[region][i];
    return checksum;
}

static void scp_capture(struct accu_result *result)
{
    struct scp_packet *const p = &SCP_PACKET;
    p->status[1] = C0_STATUS();
    p->compare[1] = C0_COMPARE();
    if (p->claimed)
        p->memory[1] = scp_memory();
    if (p->status[0] != p->status[1] || p->compare[0] != p->compare[1] ||
        (p->claimed && p->memory[0] != p->memory[1]))
        p->flags |= SCR_BAD_RESTORE;
    if ((p->flags & ~CBI_BAD_TIMING) && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags & ~CBI_BAD_TIMING, 0);
    accu_probe_capture(SCP_ID, p, offsetof(struct scp_packet, rows) + p->complete * sizeof *p->rows);
}

static void scp_grade(struct scp_packet *p, struct accu_result *result)
{
    static const uint8_t entry[] = {44, 46, 45, 45, 45, 45};
    static const uint8_t bias[] = {0, 2, 1};
    for (unsigned i = 0; i < p->complete; ++i) {
        struct sac_row *const r = &p->rows[i];
        struct scs_row *const run = &r->run;
        const struct scr_sample *const s = &run->s;
        const bool store = run->arm == SCS_STORE;
        const bool control = r->geometry >= SCP_EXACT;
        const unsigned gap = r->geometry % SCP_GAPS;
        const bool immediate = !control && r->geometry / SCP_GAPS % SCP_CONSUMERS == SCP_COPY_COUNT;
        const bool high = run->phase == 0 || run->phase >= 4;

        /* VR4300 UM §6.3.3: Count advances at half PClock. Derive
           the ordinary taps from the elapsed instruction stream.
           The early consumer and the late Count GPR can use different
           apertures after a store, even at the same elapsed clocks. */
        const unsigned store_cost = 3 * store;
        const unsigned prior = (run->count - 1) * (390 + store_cost);
        const unsigned boost = store && !control && (!gap || (gap == 1 && immediate));
        const unsigned target = (480 + prior + store_cost + high + boost) / 2;
        const unsigned terminal = ((control ? 630 : 720) + prior + store_cost + high) / 2;
        const unsigned drain = terminal + (control ? 90 : 75);
        const unsigned closing = drain + 1 + (high ^ ((run->count * store_cost) & 1));
        const unsigned measured[] = {run->clocks, s->late - s->open[2], s->early - s->late,
                                     run->terminal - s->late, s->gpr - s->late, s->close[0] - s->late};
        const unsigned expected[] = {512 + run->count * (390 + store_cost) + (control ? 0 : 60)
                                         + bias[run->phase % 3], entry[run->phase],
                                     target, terminal, drain, closing};
        for (unsigned tap = 0; tap < sizeof measured / sizeof *measured; ++tap) {
            const unsigned scale = tap == 0 ? 1 : 2;
            accu_timing_check(result, scale * measured[tap], scale * expected[tap], scale * expected[tap]);
            if (measured[tap] != expected[tap])
                run->flags |= CBI_BAD_TIMING;
        }
        if (immediate || (control && !(r->geometry & 1))) {
            unsigned sample = (control ? (240 + prior + high) / 2 : 225 + high);
            if (immediate && store && gap)
                sample = gap == 1 ? sample + 2 : 227;
            const unsigned observed = s->seed - s->late;
            accu_timing_check(result, 2 * observed, 2 * sample, 2 * sample);
            if (observed != sample)
                run->flags |= CBI_BAD_TIMING;
        }
        p->flags |= run->flags;
    }
}

static void scp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct scp_packet *const p = &SCP_PACKET;
    memset(p, 0, offsetof(struct scp_packet, rows));
    p->magic = SCP_MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->stride = sizeof *p->rows;
    const unsigned cases = scp_cases(p->profile);
    p->expected = 2 * cases * SCR_PHASES * 2;
    p->runner = SCR_RUNNER;
    p->status[0] = C0_STATUS();
    p->compare[0] = C0_COMPARE();
    accu_after_cleanup(scp_capture);
    if (!accu_probe_claim_rdp_sp_video(result)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->claimed = 1;
    p->memory[0] = scp_memory();
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || (p->busy[0] = accu_refresh_devices_busy()) ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    p->hsync = refresh_read(0xa440001cu);
    p->ri = refresh_read(0xa4700010u);
    if (p->hsync != REFRESH_NTSC_TOTAL || !(p->ri & RI_ENABLE)) {
        p->flags = SCR_BAD_SETUP;
        return;
    }
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    const uint32_t *active_taps = NULL;
    const uintptr_t taps_pc = SCR_RUNNER + (scr_ledger_capture - scr_runner) * sizeof(uint32_t);
    const bool reverse = p->profile == ACCU_RECIPROCAL_REVERSE;
    for (unsigned i = 0; i < p->expected; ++i) {
        struct sac_row *const r = &p->rows[p->complete++];
        *r = scp_visit(cases, reverse ? p->expected - 1 - i : i);
        const uint32_t *const taps = r->geometry >= SCP_EXACT ? sac_taps : scp_taps;
        if (taps != active_taps) {
            accu_install_code((void *)taps_pc, taps, 2 * sizeof *taps);
            active_taps = taps;
        }
        scp_measure(p, r);
        p->flags |= r->run.flags;
    }
    p->busy[1] = accu_refresh_devices_busy();
    if (p->busy[1])
        p->flags |= SCR_BAD_SETUP;
    for (unsigned i = 0; i < p->complete; i += 2)
        if (!sac_matched(p->rows + i, 2))
            p->flags |= SCR_BAD_MATCH;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        scp_grade(p, result);
}
