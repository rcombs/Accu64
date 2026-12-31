#include "rdp/rdp_clock_epoch.h"

/* Count and its two witnesses use independent domains. The only
   differences taken in Count are wholly before or wholly after MTC0. */
enum {
    SCE_FORWARD = 0x154, SCE_REVERSE, SCE_IMEM_FORWARD, SCE_IMEM_REVERSE,
    SCE_CONTROL_FORWARD, SCE_CONTROL_REVERSE,
    SCE_MAIN_FORWARD = 0x166, SCE_MAIN_REVERSE,
    SCE_LINE_FORWARD, SCE_LINE_REVERSE,
    SCE_BANK_FORWARD, SCE_BANK_REVERSE,
    SCE_ALIAS_FORWARD, SCE_ALIAS_REVERSE,
    SCE_MAGIC = 0x53434531,
    SCE_NOP = 0, SCE_COUNT, SCE_COMPARE, SCE_OPERATIONS,
};
enum {
    SCE_REPEAT = SCT_CONSUMERS,
    SCE_CONSUMER_CELLS = SCR_PHASES * SCT_GAPS * SCT_CONSUMERS * SCE_OPERATIONS,
    SCE_RAM_CELLS = SCR_PHASES * SCT_CONSUMERS * SCE_OPERATIONS,
    SCE_REPEAT_CELLS = SCR_PHASES * SCT_GAPS * SCE_OPERATIONS,
    SCE_CONTROL_CELLS = SCE_RAM_CELLS + SCE_REPEAT_CELLS,
    SCE_ROWS = SCE_PADS * SCE_CONSUMER_CELLS,
    SCE_SWEEP_GAPS = 7, SCE_SWEEP_DESTS = 2,
    SCE_SWEEP_ROWS = SCE_SWEEP_GAPS * SCE_SWEEP_DESTS * SCE_RAM_CELLS,
    SCE_CLOCK_MASK = 0xffffff, SCE_BAD_REFERENCE = 0x10000, SCE_RETURN_PAD = 107,
};

struct sce_live {
    struct scr_live scr;
    struct dce_ref reference[2];
    uint32_t repeat_late;
};
struct sce_row {
    struct scr_row scr;
    struct dce_ref ref[2];
    uint32_t consumer, copy, compare, cause;
    int32_t elapsed, epoch_at;
};
struct sce_sweep_row {
    struct sce_row witness;
    uint32_t after_read, destination, publication;
};
struct sce_packet {
    uint32_t magic, version, profile, complete, expected, stride, flags;
    uint32_t original[3], restored[3], sp[2], vi[2], dpc[2], boot[2];
    uint32_t saved, body[SCR_BODY_BYTES / sizeof(uint32_t)], ledger[3];
    union {
        struct sce_row rows[SCE_ROWS];
        struct sce_sweep_row sweep[SCE_SWEEP_ROWS];
    };
};

#define SCE_PACKET (*(struct sce_packet *)ACCU_SCRATCH(probe_packet))
#define SCE_LIVE (*(struct sce_live *)ACCU_SCRATCH(sce_live))
enum {
    ACCU_sce_runner_OFFSET = ACCU_scr_runner_OFFSET, ACCU_sce_runner_BYTES = SCE_RUN_BYTES,
    ACCU_sce_live_OFFSET = ACCU_scr_live_OFFSET, ACCU_sce_live_BYTES = SCE_LIVE_BYTES,
};
ACCU_SCRATCH_CHECK(sce_runner, SCE_RUN_BYTES, 32);
ACCU_SCRATCH_CHECK(sce_live, SCE_LIVE_BYTES, 16);
ACCU_SCRATCH_BEFORE(sce_runner, scr_body);
ACCU_SCRATCH_BEFORE(scr_body, sce_live);

_Static_assert(sizeof SCE_PACKET + 64 <= ACCU_probe_packet_BYTES &&
               sizeof SCE_LIVE == SCE_LIVE_BYTES &&
               sizeof(struct sce_row) == 180 && sizeof(struct sce_sweep_row) == 192 &&
               offsetof(struct sce_packet, rows) == 228 &&
               offsetof(struct sce_live, reference[0]) == SCE_BEFORE &&
               offsetof(struct sce_live, reference[1]) == SCE_AFTER &&
               offsetof(struct sce_live, repeat_late) == SCE_REPEAT_LATE &&
               SCE_RUN_BYTES <= SCR_BODY - SCR_RUNNER,
               "SCE1 packet and complete scratch timing path");

extern const uint32_t scr_page_prime[], scr_edge_ri_capture[], scr_warm_limit[];
extern const uint32_t sce_image[], sce_after[], sce_pad[], sce_pad_end[];
extern const uint32_t sce_prime_upper[], sce_prime_lower[];

static uint32_t sce_jump(uintptr_t destination)
{
    return 0x08000000u | ((destination >> 2) & 0x03ffffffu);
}

static void sce_caller(unsigned pad, uintptr_t primer)
{
    uint32_t code[SCE_RUN_BYTES / sizeof(uint32_t)];
    memcpy(code, scr_runner, SCR_RUN_BYTES);
    memcpy(code + SCR_RUN_BYTES / sizeof *code, sce_image, SCE_RUN_BYTES - SCR_RUN_BYTES);
    const unsigned pre = ccr_offset(scr_page_prime), post = ccr_offset(scr_edge_ri_capture);
    code[ccr_offset(scr_warm_limit)] = (code[ccr_offset(scr_warm_limit)] & 0xffff0000u) | SCE_RUN_BYTES;
    code[pre] = sce_jump(SCE_CODE);
    code[pre + 1] = 0;
    code[post] = sce_jump(SCE_CODE + (uintptr_t)sce_after - (uintptr_t)sce_image);
    code[post + 1] = 0;
    const unsigned skip = (sce_pad_end - sce_pad) - pad - 1;
    code[SCR_RUN_BYTES / sizeof *code + (sce_pad - sce_image)] = 0x10000000u | skip;
    const unsigned upper = SCR_RUN_BYTES / sizeof *code + (sce_prime_upper - sce_image);
    const unsigned lower = SCR_RUN_BYTES / sizeof *code + (sce_prime_lower - sce_image);
    code[upper] = (code[upper] & 0xffff0000u) | (primer >> 16);
    code[lower] = (code[lower] & 0xffff0000u) | (primer & 0xffffu);
    accu_install_code((void *)SCR_RUNNER, code, sizeof code);
}

static void sce_coordinates(struct sce_row *r, unsigned cell, unsigned profile)
{
    struct scr_row *const w = &r->scr;
    const bool controls = profile >= SCE_CONTROL_FORWARD;
    const bool repeat = controls && cell >= SCE_RAM_CELLS;
    if (repeat)
        cell -= SCE_RAM_CELLS;
    w->mode = cell % SCE_OPERATIONS;
    cell /= SCE_OPERATIONS;
    r->consumer = repeat ? SCE_REPEAT : cell % SCT_CONSUMERS;
    if (!repeat)
        cell /= SCT_CONSUMERS;
    w->phase = cell % SCR_PHASES;
    w->gap = controls && !repeat ? 1 : cell / SCR_PHASES;
    w->target = controls && !repeat ? SCR_RAM :
                profile < SCE_IMEM_FORWARD || repeat ? SCR_DATA : SCR_INST;
}

static void sce_body(uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)], const struct sce_row *r)
{
    const struct scr_row *const w = &r->scr;
    const uint32_t operation = w->mode == SCE_COUNT ? scr_body_ops[0] :
                               w->mode == SCE_COMPARE ? ccr_ops[CCR_COMPARE_OP] : 0;
    if (r->consumer == SCE_REPEAT) {
        /* CCR1's one-prior-read arm, followed by the three consecutive
           destinations and the same late Count tap. */
        memset(code, 0, SCR_BODY_BYTES);
        code[0] = ccr_ops[CCR_PRE_READ];
        code[3] = operation;
        const unsigned first = 4 + w->gap;
        code[first] = ccr_ops[CCR_FIRST];
        code[first + 1] = ccr_ops[CCR_MIDDLE];
        code[first + 2] = ccr_ops[CCR_THIRD];
        code[first + 5] = ccr_ops[CCR_LATE];
        code[first + 6] = ccr_ops[CCR_RETURN];
    } else {
        memcpy(code, scr_body, SCR_BODY_BYTES);
        code[0] = operation;
        code[1 + w->gap] = scr_body_ops[1];
        code[2 + w->gap] = scr_body_ops[2 + r->consumer];
    }
    scr_stage(code, w->target);
}

static int sce_half(const uint32_t stamp[3])
{
    return (int32_t)(stamp[1] - stamp[0]) - 1;
}

static int sce_cpu_clocks(int64_t ticks, int halves)
{
    const int64_t clocks = 2 * ticks + halves;
    if (clocks > INT32_MAX)
        return INT32_MAX;
    if (clocks < INT32_MIN)
        return INT32_MIN;
    return clocks;
}

static int sce_clocks(const uint32_t first[3], unsigned start, const uint32_t second[3], unsigned end)
{
    return sce_cpu_clocks((int32_t)(second[end] - first[start]), sce_half(second) - sce_half(first));
}

static bool sce_triplet(const uint32_t stamp[3], unsigned span)
{
    return (unsigned)sce_half(stamp) < 2 && stamp[2] - stamp[0] == span;
}

static int sce_prefix(const struct sce_row *r)
{
    return sce_clocks(r->ref[0].open, 2, r->scr.s.open, 2);
}

static int sce_suffix(const struct sce_row *r)
{
    return sce_clocks(r->scr.s.close, 0, r->ref[1].open, 2);
}

static unsigned sce_ticks(const struct sce_row *r)
{
    return (r->ref[1].value - r->ref[0].value) & SCE_CLOCK_MASK;
}

static unsigned sce_reference_phase(const struct sce_row *r)
{
    const uint32_t *const s = r->ref[0].open;
    return 2 * ((s[2] - r->scr.origin) % 3) + sce_half(s);
}

static int sce_service(const struct dce_ref *ref)
{
    return sce_clocks(ref->open, 2, ref->close, 0);
}

static int sce_elapsed(const struct sce_row *r)
{
    /* Same-PC idle probes are three CPU clocks per two DPC ticks.
       With a phase-zero opening and a 26-clock first read, an even
       delta admits residues 0 and 1. Their closing read costs 26
       and 25 respectively. An odd delta admits residue 2 at 25.
       Both Count subtractions stay within their own epoch. */
    const unsigned ticks = sce_ticks(r);
    const int end_service = sce_service(&r->ref[1]);
    if (sce_service(&r->ref[0]) != 26 ||
        (end_service != 25 && (end_service != 26 || (ticks & 1))))
        return -1;
    const unsigned residue = ticks & 1 ? 2 : end_service == 25;
    return (int)(3 * (ticks / 2) + residue) - sce_prefix(r) - sce_suffix(r);
}

static int sce_close(const struct sce_row *r)
{
    const struct scr_sample *const s = &r->scr.s;
    if (r->scr.mode == SCE_COUNT)
        return sce_cpu_clocks(s->close[0] - s->seed, sce_half(s->close));
    return sce_clocks(s->open, 2, s->close, 0);
}

static void sce_observe_seed(struct sce_row *r, uintptr_t target, uint32_t seed)
{
    struct scr_row *const w = &r->scr;
    C0_WRITE_COMPARE(CCR_COMPARE_IDLE);
    scr_write_count(SCR_OLD_COUNT);
    if (!accu_rdp_entry_phase(&w->origin)) {
        w->flags = SCR_BAD_PHASE;
        return;
    }
    memset(&SCE_LIVE, 0, sizeof SCE_LIVE);
    SCE_LIVE.scr.sample.seed = seed;
    ((void (*)(struct scr_live *, uintptr_t, uint32_t, unsigned))SCR_RUNNER)
        (&SCE_LIVE.scr, target, w->origin, w->phase);
    w->s = SCE_LIVE.scr.sample;
    memcpy(r->ref, SCE_LIVE.reference, sizeof r->ref);
    r->copy = SCE_LIVE.scr.early_copy;
    r->compare = C0_COMPARE();
    r->cause = C0_CAUSE();

    const struct scr_sample *const s = &w->s;
    if (!s->done) {
        w->flags |= SCR_BAD_EDGE;
        return;
    }
    if (!sce_triplet(s->open, 4) || !sce_triplet(s->close, 3) ||
        2 * ((s->open[2] - w->origin) % 3) + sce_half(s->open) != w->phase)
        w->flags |= SCR_BAD_PHASE;
    if (s->edge[1] - s->edge[0] > 96 || s->open[2] - s->edge[1] < SCR_AGE ||
        s->open[2] - s->edge[0] > SCR_AGE + 128 ||
        (s->ri[0] & (RI_ENABLE | RI_BANK)) != (RI_ENABLE | RI_BANK) ||
        s->ri[0] != s->ri[1] || s->vi || s->prime != SCR_PRIME_WORD)
        w->flags |= SCR_BAD_EDGE;
    if (r->compare != (w->mode == SCE_COMPARE ? CCR_COMPARE_WRITTEN : CCR_COMPARE_IDLE) ||
        (r->cause & SCR_TIMER) || scr_ledger[-1] != SCR_GUARD || scr_ledger[1] != ~SCR_GUARD)
        w->flags |= SCR_BAD_WORD;

    for (unsigned i = 0; i < 2; ++i)
        if (!sce_triplet(r->ref[i].open, 4) || !sce_triplet(r->ref[i].close, 3) ||
            r->ref[i].value > SCE_CLOCK_MASK)
            w->flags |= SCE_BAD_REFERENCE;
    if (sce_reference_phase(r) != 0 || sce_prefix(r) <= 0 || sce_prefix(r) > 700 ||
        sce_suffix(r) != (int)(SCE_RETURN_PAD + w->visit) || !sce_ticks(r) || sce_ticks(r) > 2048)
        w->flags |= SCE_BAD_REFERENCE;
    if (!w->flags) {
        r->elapsed = sce_elapsed(r);
        if (r->elapsed < 0)
            w->flags |= SCE_BAD_REFERENCE;
        if (w->mode == SCE_COUNT)
            r->epoch_at = r->elapsed - sce_close(r);
    }
}

static void sce_observe(struct sce_row *r, uintptr_t target)
{
    const uint32_t seed = r->scr.mode == SCE_COMPARE ? CCR_COMPARE_WRITTEN :
                          r->consumer == SCE_REPEAT ? 0 : SCR_NEW_COUNT;
    sce_observe_seed(r, target, seed);
}

static void sce_check_image(struct scr_row *w, uintptr_t target, const uint32_t *code)
{
    const volatile uint32_t *const body = (void *)(target | 0x20000000u);
    for (unsigned i = 0; i < SCR_BODY_BYTES / sizeof(uint32_t); ++i)
        if (body[i] != code[i])
            w->flags |= SCR_BAD_CODE;
}

static void sce_measure(struct sce_row *r)
{
    struct scr_row *const w = &r->scr;
    const struct scr_sample *const s = &w->s;
    uint32_t code[SCR_BODY_BYTES / sizeof(uint32_t)];
    const uintptr_t target = scr_targets[w->target];
    sce_body(code, r);
    sce_observe(r, target);
    if (!s->done)
        return;
    if (r->consumer == SCE_REPEAT) {
        /* The caller saved the fourth CCR1 tap before using a0. */
        w->s.early = SCE_LIVE.repeat_late;
        if (*scr_ledger != SCR_SENTINEL)
            w->flags |= SCR_BAD_WORD;
    } else {
        if (s->marker != SCR_TAG || s->late != s->gpr)
            w->flags |= SCR_BAD_WORD;
        const uint32_t early = r->consumer == SCT_INDEPENDENT ? SCR_PRIME_WORD : SCR_SENTINEL;
        if (r->consumer == SCT_DEPENDENT ? s->early == SCR_SENTINEL : s->early != early)
            w->flags |= SCR_BAD_WORD;
    }
    sce_check_image(w, target, code);
}

static void sce_restore_count(const uint32_t original[3], uint32_t restored[3])
{
    C0_WRITE_COMPARE(original[1]);
    if (original[2] & SCR_TIMER) {
        scr_write_count(original[1] - 64);
        const unsigned start = C0_COUNT();
        while (!(C0_CAUSE() & SCR_TIMER) && C0_COUNT() - start < 128) {}
    }
    scr_write_count(original[0]);
    restored[0] = C0_COUNT();
    restored[1] = C0_COMPARE();
    restored[2] = C0_CAUSE();
}

static void sce_restore(void)
{
    struct sce_packet *const p = &SCE_PACKET;
    if (p->saved) {
        volatile uint32_t *const body = (void *)(p->profile == SCE_IMEM_FORWARD ||
                                                p->profile == SCE_IMEM_REVERSE ? SCR_IMEM : SCR_DMEM);
        for (unsigned i = 0; i < sizeof p->body / sizeof *p->body; ++i)
            body[i] = p->body[i];
        for (unsigned i = 0; i < 3; ++i)
            scr_ledger[(int)i - 1] = p->ledger[i];
        __asm__ volatile("sync" ::: "memory");
        for (unsigned i = 0; i < sizeof p->body / sizeof *p->body; ++i)
            if (body[i] != p->body[i])
                p->flags |= SCR_BAD_RESTORE;
        for (unsigned i = 0; i < 3; ++i)
            if (scr_ledger[(int)i - 1] != p->ledger[i])
                p->flags |= SCR_BAD_RESTORE;
    }
    accu_probe_restore_rdp_sp_video();
    const volatile struct accu_ipl3_count *const boot = (void *)ACCU_IPL3_COUNT_ADDRESS;
    p->boot[1] = boot->after_reset;
    sce_restore_count(p->original, p->restored);
}

static int sce_expected_close(const struct sce_row *r, bool writes_count)
{
    const struct scr_row *const w = &r->scr;
    if (r->consumer == SCE_REPEAT)
        return ccr_expected(writes_count, w->phase, w->gap).close_clocks;
    struct scr_timing want = scr_expected_sample(w, writes_count ? SCR_NONZERO : SCR_RETAIN, r->consumer);
    if (!writes_count && w->target == SCR_RAM && w->mode != SCE_NOP &&
        (r->consumer == SCT_INDEPENDENT || r->consumer == SCT_NOP))
        want.close += 3;
    return want.close;
}

static void sce_exact_clocks(struct accu_result *result, int actual, int expected)
{
    accu_timing_check(result, actual, expected, expected);
}

static void sce_score(struct accu_result *result, const struct sce_row *r)
{
    const struct scr_row *const w = &r->scr;
    const struct scr_sample *const s = &w->s;
    const bool writes_count = w->mode == SCE_COUNT;
    const int duration = sce_expected_close(r, false);
    const uint32_t epoch = writes_count ? s->seed : s->open[2];
    sce_exact_clocks(result, r->elapsed, duration);
    if (writes_count)
        sce_exact_clocks(result, r->epoch_at, duration - sce_expected_close(r, true));
    else
        sce_exact_clocks(result, sce_close(r), duration);

    /* Count samples are ticks. Report every comparison in CPU clocks. */
    if (r->consumer == SCE_REPEAT) {
        const struct ccr_timing want = ccr_expected(writes_count, w->phase, w->gap);
        const uint32_t values[] = {s->gpr, s->late, r->copy, s->early};
        sce_exact_clocks(result, sce_cpu_clocks(s->marker - s->open[2], 0), 2 * want.prior[0]);
        for (unsigned i = 0; i < sizeof values / sizeof *values; ++i)
            sce_exact_clocks(result, sce_cpu_clocks(values[i] - epoch, 0), 2 * want.returned[i]);
    } else {
        struct scr_timing want = scr_expected_sample(w, writes_count ? SCR_NONZERO : SCR_RETAIN, r->consumer);
        const bool dependent = r->consumer == SCT_DEPENDENT || r->consumer == SCT_COPY;
        if (w->target == SCR_RAM && w->mode == SCE_COMPARE) {
            /* At RAM gap one, Compare delays the early immediate
               dependent sample by a tick. Its later tap crosses
               another Count increment in the second phase triplet.
               The independent arm uses the same later tap. */
            want.early += dependent;
            want.late += !dependent + (w->phase >= 3);
        } else if (w->mode == SCE_COMPARE && !w->gap && dependent) {
            /* The adjacent dependent SP path delays both taps by one
               CPU clock. The two taps occupy opposite Count halves. */
            const bool early_half = (w->phase % 3 == 2) ^ (w->phase & 1);
            want.early += early_half;
            want.late += !early_half;
        }
        if (dependent) {
            const uint32_t value = r->consumer == SCT_COPY ? r->copy : s->early;
            sce_exact_clocks(result, sce_cpu_clocks(value - epoch, 0), 2 * want.early);
        }
        sce_exact_clocks(result, sce_cpu_clocks(s->late - epoch, 0), 2 * want.late);
    }
}

#include "ifetch_count_epoch_sweep.inc"

static void sce_capture(struct accu_result *result)
{
    struct sce_packet *const p = &SCE_PACKET;
    if (p->complete != p->expected || p->original[1] != p->restored[1] ||
        ((p->original[2] ^ p->restored[2]) & SCR_TIMER) || p->boot[0] != p->boot[1])
        p->flags |= SCR_BAD_RESTORE;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        for (unsigned i = 0; !p->flags && i < p->complete; ++i) {
            if (p->version == 2)
                sce_sweep_score(result, &p->sweep[i]);
            else
                sce_score(result, &p->rows[i]);
        }
    }
    accu_probe_capture(PROBE_ID, p, offsetof(struct sce_packet, rows) + p->complete * p->stride);
}

static bool sce_begin(struct accu_result *result, unsigned profile, unsigned version,
                      unsigned visits, unsigned stride)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return false;
    }
    struct sce_packet *const p = &SCE_PACKET;
    memset(p, 0, offsetof(struct sce_packet, rows));
    p->magic = SCE_MAGIC;
    p->version = version;
    p->profile = profile;
    p->stride = stride;
    p->expected = visits;
    if (!accu_probe_claim_rdp_sp_video(result))
        return false;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    p->original[0] = C0_COUNT();
    p->original[1] = C0_COMPARE();
    p->original[2] = C0_CAUSE();
    p->boot[0] = ((volatile const struct accu_ipl3_count *)ACCU_IPL3_COUNT_ADDRESS)->after_reset;
    accu_on_cleanup(sce_restore);
    accu_after_cleanup(sce_capture);
    if (!accu_probe_quiet_ntsc_video() || accu_refresh_devices_busy()) {
        p->flags = SCR_BAD_SETUP;
        return false;
    }
    p->sp[0] = *sp_status;
    p->vi[0] = vi[0];
    p->dpc[0] = dpc[DPC_STATUS];
    if ((p->sp[0] & (SP_STATUS_HALTED | SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL)) != SP_STATUS_HALTED) {
        p->flags = SCR_BAD_SETUP;
        return false;
    }
    volatile const uint32_t *const body = (void *)(profile == SCE_IMEM_FORWARD ||
                                                  profile == SCE_IMEM_REVERSE ? SCR_IMEM : SCR_DMEM);
    for (unsigned i = 0; i < sizeof p->body / sizeof *p->body; ++i)
        p->body[i] = body[i];
    for (unsigned i = 0; i < 3; ++i)
        p->ledger[i] = scr_ledger[(int)i - 1];
    p->saved = true;
    return true;
}

static void sce_end(struct sce_packet *p)
{
    p->sp[1] = *sp_status;
    p->vi[1] = vi[0];
    p->dpc[1] = dpc[DPC_STATUS];
    if (p->sp[0] != p->sp[1] ||
        p->vi[0] || p->vi[1] || p->dpc[0] != p->dpc[1] || accu_refresh_devices_busy())
        p->flags |= SCR_BAD_SETUP;
}

static void sce_run(struct accu_result *result, unsigned profile)
{
    struct sce_packet *const p = &SCE_PACKET;
    const unsigned cells = profile >= SCE_CONTROL_FORWARD ? SCE_CONTROL_CELLS : SCE_CONSUMER_CELLS;
    if (!sce_begin(result, profile, 1, SCE_PADS * cells, sizeof p->rows[0]))
        return;
    unsigned previous = SCE_PADS;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned ordinal = profile & 1 ? p->expected - 1 - i : i;
        const unsigned pad = ordinal / cells;
        if (previous != pad) {
            sce_caller(pad, SCR_PRIME | 0x20000000u);
            previous = pad;
        }
        struct sce_row *const r = &p->rows[p->complete++];
        *r = (struct sce_row){.scr.visit = pad, .elapsed = -1, .epoch_at = -1};
        sce_coordinates(r, ordinal % cells, profile);
        sce_measure(r);
        p->flags |= r->scr.flags;
    }
    sce_end(p);
}

static void sce_sweep_run(struct accu_result *result, unsigned profile)
{
    struct sce_packet *const p = &SCE_PACKET;
    const bool alias = profile >= SCE_ALIAS_FORWARD;
    const uintptr_t body = profile < SCE_LINE_FORWARD ? SCR_BODY :
                           profile < SCE_BANK_FORWARD ? SCE_LINE_BODY :
                           alias ? SCR_BODY : SCE_BANK_BODY;
    const uintptr_t primer = ((body & ~(uintptr_t)0x7ff) + (SCR_PRIME & 0x7ff)) | 0x20000000u;
    const uintptr_t target = alias ? body : body | 0x20000000u;
    if (!sce_begin(result, profile, 2, SCE_SWEEP_ROWS, sizeof p->sweep[0]))
        return;
    unsigned previous = SCE_PADS;
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned ordinal = profile & 1 ? p->expected - 1 - i : i;
        struct sce_sweep_row *const r = &p->sweep[p->complete++];
        *r = (struct sce_sweep_row){.witness = {.elapsed = -1, .epoch_at = -1}};
        sce_sweep_coordinates(r, ordinal, alias ? SCR_WARM : SCR_RAM);
        const unsigned pad = r->witness.scr.visit;
        if (pad != previous) {
            sce_caller(pad, primer);
            previous = pad;
        }
        sce_sweep_measure(r, target, primer);
        p->flags |= r->witness.scr.flags;
    }
    sce_end(p);
}
