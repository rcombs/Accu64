/* The RSP executes a straight local runway and reads CURRENT once. The
 * inactive and running shams share the CPU launch and all subsequent cuts. */
enum {
    DIPUB_MAGIC = 0x44524f32, /* DRO2 */
    DIPUB_ORDERED = 2, DIPUB_DEFERRED = 3,
};
enum { DIPUB_PARK = 0, DIPUB_SHAM = 1, DIPUB_CURRENT = 2, DIPUB_MI_SP = 1, DIPUB_IP2 = 0x400 };
static const uint16_t dipub_slots[] = {248, 256, 264, 272, 284};
enum {
    DIPUB_TAPS = 1 + 2 * (sizeof dipub_slots / sizeof *dipub_slots),
    DIPUB_PASS = 2 * 2 * DRO_TRAIN_ROUTES * DIPUB_TAPS,
    DIPUB_ROWS = 2 * DIPUB_PASS,
    DIPUB_BAD_SP = 128,
    DIPUB_BAD_CPU_VALUE = 256,
    DIPUB_BAD_RSP_VALUE = 512,
    DIPUB_BAD_APERTURE = 1024,
};
struct dipub_clock {
    uint32_t release, release_status, release_close, cause_open, cause, cause_close;
    uint32_t fast_open, fast_cause, fast_close;
};
struct dipub_live {
    struct work body;
    struct dipub_clock clock;
};
struct dipub_row {
    struct dro_row cpu;
    struct dipub_clock clock;
    uint32_t mode, slot, rsp, pc, status, mi, sp_ack;
};
struct dipub_report {
    uint32_t magic, version, parameter, count, expected, stride, flags;
    uint32_t command, code, start_pc, edit_pc, freeze_pc, read_pc, scratch;
    uint32_t rsp_pc, cause_age, fast_age;
    struct dipub_row row[];
};
#define DIPUB_REPORT (*(struct dipub_report *)ACCU_SCRATCH(probe_packet))
#define DIPUB_LIVE (*(struct dipub_live *)ACCU_SCRATCH(dcr_work))
_Static_assert(offsetof(struct dipub_live, clock) == DRO_RELEASE &&
               offsetof(struct dipub_live, clock.fast_close) == DRO_FAST_CLOSE &&
               sizeof(struct dipub_live) <= ACCU_dcr_work_BYTES &&
               sizeof(struct dipub_row) == 368 && sizeof(struct dipub_report) == 68 &&
               sizeof(struct dipub_report) + DIPUB_ROWS * sizeof(struct dipub_row) <= ACCU_probe_packet_BYTES,
               "DRO2 fixed work and mailbox layout");
_Static_assert(DRO_SP_SAMPLE + 24 <= 4096 && DRO_SP_RESULT % 4 == 0 && DRO_SP_RESULT + 8 <= 4096,
               "DRO2 SP-local code and guards");

extern const uint32_t dro_warm_limit[], dro_before_settle[];
extern const uint32_t dro_release_worker[], dro_release_store[], dro_release_age[];
extern const uint32_t dro_after_tail[], dro_cpu_end[], dro_tail_templates[];
extern const uint32_t dro_rsp_sample[], dro_rsp_done[];

static volatile uint32_t *const dipub_sp = (void *)0xa4040000u, *const dipub_pc = (void *)0xa4080000u;
static volatile uint32_t *const dipub_dmem = (void *)0xa4000000u, *const dipub_imem = (void *)0xa4001000u;
static volatile uint32_t *const dipub_mask = (void *)0xa430000cu;

static void dipub_restore(void)
{
    recover_dpc();
    accu_probe_restore_rdp_sp_video();
}

static uint32_t dipub_branch(const uint32_t *from, const uint32_t *to)
{
    return 0x10000000u | (uint16_t)(to - from - 1);
}

static void dipub_install(const struct dipub_row *r, size_t bytes)
{
    uint32_t image[RFC_CODE_BYTES / 4];
    const unsigned route = r->cpu.trial.route;
    dro_image(image, route, r->cpu.gap, bytes);
    image[dro_warm_limit - rfc_cpu] += 4 * (dro_cpu_end - rfc_cpu_end);
    image[dro_release_age - rfc_cpu] = image[rfc_bank_age - rfc_cpu];
    image[rfc_bank_age - rfc_cpu] = dipub_branch(rfc_bank_age, dro_release_worker);
    if (r->mode == DIPUB_PARK)
        image[dro_release_store - rfc_cpu] = 0;
    if (route & DRO_CACHED) {
        /* Keep the first-load PC and the early Count taps. None of the
           three operations in the early snapshot request RCP service. */
        image[rfc_current - rfc_cpu + 1] = dro_tail_templates[0];
        image[rfc_current - rfc_cpu + 3] = dro_tail_templates[1];
        image[rfc_current - rfc_cpu + 5] = dro_tail_templates[2];
        image[dro_before_settle - rfc_cpu] = dipub_branch(dro_before_settle, dro_after_tail);
    }
    accu_install_code((void *)(uintptr_t)RFC_CODE, image, bytes);
}

static bool dipub_stage(const struct dipub_row *r)
{
    dipub_sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                  SP_WSTATUS_SET_INTR_BREAK | SP_WSTATUS_CLEAR_SSTEP;
    sync_bus();
    if ((dipub_sp[4] & 15u) != SP_STATUS_HALTED || (*mi_interrupt & DIPUB_MI_SP))
        return false;
    dipub_imem[DRO_SP_SAMPLE / 4] = r->mode == DIPUB_CURRENT ? dro_rsp_sample[0] : 0x00006025u; /* or $12,$0,$0 */
    dipub_dmem[DRO_SP_RESULT / 4 - 1] = GUARD;
    dipub_dmem[DRO_SP_RESULT / 4] = ~GUARD;
    dipub_dmem[DRO_SP_RESULT / 4 + 1] = GUARD;
    *dipub_pc = DRO_SP_SAMPLE - 4 * r->slot;
    sync_bus();
    return true;
}

static unsigned dipub_finish_sp(struct dipub_row *r)
{
    r->status = dipub_sp[4];
    r->pc = *dipub_pc;
    r->mi = *mi_interrupt;
    r->rsp = dipub_dmem[DRO_SP_RESULT / 4];
    unsigned flags = 0;
    const bool park = r->mode == DIPUB_PARK;
    const unsigned stop = park ? DRO_SP_SAMPLE : DRO_SP_SAMPLE + 4 * (dro_rsp_done - dro_rsp_sample);
    if ((r->status & 15u) != (park ? SP_STATUS_HALTED : SP_STATUS_HALTED | SP_STATUS_BROKE) ||
        r->pc != stop || !!(r->mi & DIPUB_MI_SP) == park ||
        dipub_dmem[DRO_SP_RESULT / 4 - 1] != GUARD || dipub_dmem[DRO_SP_RESULT / 4 + 1] != GUARD)
        flags |= DIPUB_BAD_SP;
    if (r->mode == DIPUB_CURRENT) {
        const unsigned end = RFC_WORD_PHYS + (r->cpu.trial.route & DRO_EMPTY ? 0 : 8);
        if (r->rsp != PRIME_ADDR + 8 && r->rsp != RFC_WORD_PHYS && r->rsp != end)
            flags |= BAD_SNAPSHOT;
    } else if (r->rsp != (park ? ~GUARD : 0u)) {
        flags |= BAD_SNAPSHOT;
    }
    dipub_sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    sync_bus();
    r->sp_ack = *mi_interrupt;
    if (r->sp_ack & DIPUB_MI_SP)
        flags |= DIPUB_BAD_SP;
    return flags;
}

static unsigned dipub_visit(struct dipub_row *r, size_t bytes)
{
    if (!dro_prepare(&r->cpu) || !dipub_stage(r))
        return BAD_SETUP;
    dipub_install(r, bytes);
    struct row *const q = &r->cpu.trial;
    const unsigned phase = (q->phase + r->cpu.gap) % PHASES;
    q->before = state();
    if (!quiet(&q->before) || (q->before.mi & (MI_DP | DIPUB_MI_SP)))
        return BAD_SETUP;
    DIPUB_LIVE = (struct dipub_live){0};
    ((void (*)(struct work *, unsigned, uint32_t, unsigned))(uintptr_t)RFC_CODE)(
        &DIPUB_LIVE.body, q->bank * RFC_BANK, FULLSYNC, phase);
    q->w = DIPUB_LIVE.body;
    r->clock = DIPUB_LIVE.clock;
    unsigned flags = dipub_finish_sp(r);

    const uint32_t end = RFC_WORD_PHYS + (q->route & DRO_EMPTY ? 0 : 8);
    const bool drained = finish(q, end);
    dro_scratch_read(r->cpu.scratch_after);
    const struct dipub_clock *const c = &r->clock;
    if (!q->w.done || c->release_close - c->release >= 128 ||
        q->w.stamp[3] - c->release_close >= 512 ||
        !!(c->release_status & SP_STATUS_HALTED) != (r->mode == DIPUB_PARK))
        flags |= BAD_CLOCK;
    if (q->route & DRO_CACHED) {
        if (c->cause_open - q->w.stamp[3] - DRO_CAUSE_AGE >= 16 ||
            c->cause_close - c->cause_open > 2 ||
            c->fast_open - q->w.stamp[3] - DRO_FAST_AGE >= 16 ||
            c->fast_close - c->fast_open > 2 ||
            q->w.held.open - c->cause_close >= RFC_SETTLE ||
            ((c->fast_cause & DIPUB_IP2) && !(c->cause & DIPUB_IP2)) ||
            (r->mode == DIPUB_PARK && ((c->fast_cause | c->cause) & DIPUB_IP2)))
            flags |= BAD_CLOCK;
    }
    /* Retain validity independently from the post-capture aperture and
       value grades. This also preserves the diagnostic raw records. */
    return flags | dro_check(&r->cpu, RFC_WORD_PHYS, end, drained, phase);
}

static unsigned dipub_score_values(const struct dipub_report *p)
{
    unsigned flags = 0;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct dipub_row *const r = &p->row[i];
        const struct row *const q = &r->cpu.trial;
        const unsigned end = RFC_WORD_PHYS + (q->route & DRO_EMPTY ? 0 : 8);
        const uint32_t origin = q->w.stamp[3];
        if (q->w.early.open - origin != 2 + r->cpu.gap / 2)
            flags |= DIPUB_BAD_APERTURE;
        if (!(q->route & (DRO_CACHED | DRO_RI)) && q->w.early.current != end)
            flags |= DIPUB_BAD_CPU_VALUE;
        if (r->mode != DIPUB_CURRENT)
            continue;

        const uint32_t lead = origin - r->clock.release;
        const uint32_t close_lead = origin - r->clock.release_close;
        if (lead < 184 || lead > 188 || close_lead < 169 || close_lead > 173) {
            /* 256 also sees a later launch class on both physical boots.
               Keep those taps as observations. 264 supplies an independent
               scored START sample in every cohort. */
            if (r->slot != 256)
                flags |= DIPUB_BAD_APERTURE;
            continue;
        }
        const uint32_t expected = r->slot == 248 ? PRIME_ADDR + 8 :
                                  r->slot == 284 ? end : RFC_WORD_PHYS;
        if (r->rsp != expected && (r->slot != 272 || r->rsp != end))
            flags |= DIPUB_BAD_RSP_VALUE;
    }
    return flags;
}

static void dipub_score_timing(struct accu_result *result, const struct dipub_report *p)
{
    const bool cached = p->parameter == DIPUB_DEFERRED;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct dipub_row *const r = &p->row[i];
        const struct row *const q = &r->cpu.trial;
        const bool empty = q->route & DRO_EMPTY;
        const int elapsed = (int)(q->w.early.current_close - q->w.stamp[3]);
        const int nominal = cached ? 3 + (int)r->cpu.gap / 2 : empty ? 37 : 46;
        accu_timing_check(result, elapsed, nominal, nominal);
        if (!empty) {
            const unsigned advance = DRO_EMPTY * DIPUB_TAPS;
            const struct work *const peer = &p->row[q->pass ? i - advance : i + advance].cpu.trial.w;
            const int difference = elapsed - (int)(peer->early.current_close - peer->stamp[3]);
            accu_timing_check(result, difference, cached ? 0 : 9, cached ? 0 : 9);
        }
    }
}

static void dro_independent_publication(struct accu_result *result, unsigned parameter)
{
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_on_cleanup(dipub_restore);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    *dipub_mask = 0x556; /* Enable MI.SP and mask the five other MI sources. */
    sync_bus();

    struct dipub_report *const p = &DIPUB_REPORT;
    *p = (struct dipub_report){.magic = DIPUB_MAGIC, .version = 2, .parameter = parameter,
        .expected = DIPUB_ROWS, .stride = sizeof(struct dipub_row), .command = RFC_WORD_PHYS,
        .scratch = RFC_WORD_PHYS + DRO_STORE_OFFSET, .code = RFC_CODE,
        .start_pc = RFC_CODE + 4 * (rfc_start - rfc_cpu),
        .edit_pc = RFC_CODE + 4 * (rfc_rewrite - rfc_cpu),
        .freeze_pc = RFC_CODE + 4 * (rfc_freeze - rfc_cpu),
        .read_pc = RFC_CODE + 4 * (rfc_current - rfc_cpu) + 4,
        .rsp_pc = DRO_SP_SAMPLE, .cause_age = DRO_CAUSE_AGE, .fast_age = DRO_FAST_AGE};
    const size_t bytes = 4 * (dro_cpu_end - rfc_cpu);
    if (!accu_probe_quiet_ntsc_video() || bytes > RFC_CODE_BYTES || *dipub_mask != DIPUB_MI_SP) {
        p->flags = BAD_SETUP;
        goto publish;
    }
    for (unsigned i = DRO_SP_ENTRY / 4; i < DRO_SP_SAMPLE / 4; ++i)
        dipub_imem[i] = 0;
    for (unsigned i = 0; i < (unsigned)(dro_rsp_done - dro_rsp_sample); ++i)
        dipub_imem[DRO_SP_SAMPLE / 4 + i] = dro_rsp_sample[i];
    sync_bus();

    for (unsigned i = 0; i < DIPUB_ROWS; ++i) {
        const bool reverse = i >= DIPUB_PASS;
        const unsigned cell = reverse ? DIPUB_ROWS - i - 1 : i;
        const unsigned tap = cell % DIPUB_TAPS;
        const unsigned arm = cell / DIPUB_TAPS;
        const unsigned route = DRO_INDEPENDENT | arm % DRO_TRAIN_ROUTES |
                               (parameter == DIPUB_DEFERRED ? DRO_CACHED : 0);
        struct dipub_row *const r = &p->row[p->count++];
        *r = (struct dipub_row){.cpu = {.gap = arm & 8 ? 32 : 0,
                .trial = {.pass = reverse, .phase = 0, .bank = arm / 16, .route = route}},
            .mode = tap ? DIPUB_SHAM + ((tap - 1) & 1) : DIPUB_PARK,
            .slot = tap ? dipub_slots[(tap - 1) / 2] : 0};
        r->cpu.trial.flags = dipub_visit(r, bytes);
        p->flags |= r->cpu.trial.flags;
        if (p->flags & (BAD_SETUP | BAD_DRAIN | DIPUB_BAD_SP))
            break;
    }
publish:
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    const unsigned flags = p->flags ? p->flags : dipub_score_values(p);
    accu_exact(result, flags, 0);
    if (!flags)
        dipub_score_timing(result, p);
    accu_probe_capture(DRO_ID, p, sizeof(*p) + p->count * sizeof(struct dipub_row));
}
