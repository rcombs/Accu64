#include "rdp_compare_scanout_layout.h"

#define BLEND_SCAN_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.3.blend_scanout")))
#define BLEND_SCAN_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.blend_scanout")))

enum {
    BLEND_SCAN_VISITS = 2, BLEND_SCAN_WINDOWS = 2, BLEND_SCAN_REGS = 14,
    BLEND_SCAN_H = 0x006c02ec, BLEND_SCAN_V = 0x002501ff, BLEND_SCAN_CONTROL = 0x13016,
    BLEND_SCAN_MAGIC = 0x42565331, BLEND_SCAN_TIME_BAD = 0x20000, BLEND_SCAN_PHASE_BAD = 0x10000,
};
static const uint32_t blend_late_targets[] BLEND_SCAN_DATA = {65536, 131072, 262144};
/* Visible minus H_START zero. Keep the fetch and raw IRQ bands separate. */
static const int32_t blend_scan_bands[BLEND_ARMS][2][2] BLEND_SCAN_DATA = {
    {{35000, 46000}, {38000, 50000}},
    {{23000, 32000}, {26000, 35000}},
    {{5200, 8800}, {5700, 9800}},
    {{80, 600}, {100, 650}},
};
enum { BLEND_SCAN_LATE = sizeof blend_late_targets / sizeof *blend_late_targets };

struct blend_scan_trial {
    uint32_t sequence, horizontal, command_hash, mi_before, pi, si;
    uint32_t sp_after, ai_len_after, ai_status_after, h_after, origin_after, v_after;
    struct blend_launch launch;
    struct bulk_trial bulk;
    struct sample late[BLEND_SCAN_LATE];
};

struct blend_scan_report {
    uint32_t magic, rows, completed, failed, code, scanout, color, depth, command, line, age;
    uint32_t mode[BLEND_SCAN_REGS], late_targets[BLEND_SCAN_LATE];
    struct blend_scan_trial trials[BLEND_SCAN_VISITS][BLEND_ARMS][BLEND_SCAN_WINDOWS];
};
_Static_assert(sizeof(struct blend_launch) == BLEND_LAUNCH_BYTES &&
               offsetof(struct blend_launch, offer_lo) == BLEND_OFFER_LO &&
               offsetof(struct blend_launch, beam_after) == BLEND_BEAM_AFTER &&
               sizeof(struct blend_scan_trial) == 524 &&
               offsetof(struct blend_scan_report, trials) == 112, "Blend scanout packet layout");
ACCU_SCRATCH_BEFORE(beam_counter_scanout, opaque_workspace);
_Static_assert(ACCU_beam_counter_scanout_BYTES == 320 * 240 * 2, "RGBA16 scanout backing");

static struct blend_scan_report blend_scan_layout ACCU_TRACE_LAYOUT;
static struct blend_scan_report *blend_scan_trace;
#define blend_scan (*blend_scan_trace)
static volatile const uint32_t *const blend_pi = (void *)0xa4600010, *const blend_si = (void *)0xa4800018;

static inline __attribute__((always_inline)) void
blend_scan_sample(volatile struct sample *out, uint32_t start)
{
    const struct sample s = sample_dpc(start);
    out->ticks.lo = s.ticks.lo;
    out->ticks.hi = s.ticks.hi;
    out->end = s.end;
    out->current = s.current;
    out->status = s.status;
    out->mi = s.mi;
}

BLEND_SCAN_CODE static void blend_scan_restore(void)
{
    restore_extensions();
    accu_probe_restore_video();
}

BLEND_SCAN_CODE static bool blend_scan_video(uint32_t horizontal)
{
    accu_vi_stop_scanout();
    for (unsigned i = 1; i < BLEND_SCAN_REGS; ++i)
        if (i != 4)
            vi[i] = blend_scan.mode[i];
    return accu_vi_start_scanout(blend_scan.mode[0], horizontal, blend_scan.mode[10]);
}

BLEND_SCAN_CODE static bool blend_scan_quiet(void)
{
    return (*sp_status & 0xfu) == 1 && !ai[1] && !(ai[3] & 0xc0000000u) &&
           !((*blend_pi | *blend_si) & 3u);
}

BLEND_SCAN_CODE static void blend_scan_check_progress(struct blend_scan_trial *run)
{
    struct bulk_trial *const r = &run->bulk;
    uint32_t previous = r->from;
    uint32_t last_cut = r->offered.hi;
    for (unsigned i = 0; i < BULK_SAMPLES + BLEND_SCAN_LATE; ++i) {
        const struct sample *const s = i < BULK_SAMPLES ? &r->fixed[i] : &run->late[i - BULK_SAMPLES];
        if (s->ticks.lo < last_cut || s->ticks.hi < s->ticks.lo ||
            s->end != r->end || s->current < previous || s->current > r->end || (s->current & 7u) ||
            (s->status & FREEZE) || ((s->mi & MI_DP) && s->current != r->end && s->ticks.hi < r->fetched.lo))
            r->failed |= REGISTER_STATE;
        last_cut = s->ticks.hi;
        previous = s->current;
        if (s->current != r->end && s->ticks.lo > r->fetched.lo)
            r->fetched.lo = s->ticks.lo;
        if (!(s->mi & MI_DP) && s->ticks.lo > r->dp.lo)
            r->dp.lo = s->ticks.lo;
    }
    if (r->fetched.lo > r->fetched.hi || r->dp.lo > r->dp.hi || r->dp.hi < r->fetched.lo)
        r->failed |= REGISTER_STATE;
}

BLEND_SCAN_CODE static bool blend_scan_measure(struct blend_scan_trial *run)
{
    struct bulk_trial *const r = &run->bulk;
    if (!blend_scan_video(run->horizontal) || !blend_scan_quiet() || !prime()) {
        r->failed |= SETUP;
        return false;
    }
    build_blend_list(r);
    const volatile uint32_t *const list = UncachedAddr(area(COMMANDS));
    run->command_hash = 2166136261u;
    for (unsigned i = 0; i < (r->end - r->from) / 4; ++i)
        run->command_hash = (run->command_hash ^ list[i]) * 16777619u;

    r->vi = vi[0];
    r->sp = *sp_status;
    r->ai_len = ai[1];
    r->ai_status = ai[3];
    run->mi_before = *mi_interrupt;
    if ((run->mi_before & MI_DP) || r->vi != BLEND_SCAN_CONTROL)
        r->failed |= SETUP;

    /* Warm the same bounded poll path against the settled primer before
       opening the measured range. The samples and CPU code are shared. */
    poll_bulk(r, TICKS_READ(), 0);
    const struct sample primer = observe(TICKS_READ());
    if (primer.current != primer.end || primer.mi & MI_DP)
        r->failed |= SETUP;
    r->fetched = r->dp = (struct bracket){0};

    struct blend_launch *const live = (void *)ACCU_SCRATCH(blend_scanout_live);
    *live = (struct blend_launch){.from = r->from, .end = r->end};
    inflight = true;
    ((void (*)(struct blend_launch *))ACCU_SCRATCH(blend_scanout_code))(live);
    const struct blend_launch *const l = live;
    if (!l->line) {
        run->launch = *live;
        r->failed |= SCHEDULE;
        return false;
    }
    if ((l->previous & 0x3fe) != BLEND_HALF_LINE - 2 || (l->line & 0x3fe) != BLEND_HALF_LINE ||
        (l->beam_before & 0x3fe) != BLEND_HALF_LINE || (l->beam_after & 0x3fe) != BLEND_HALF_LINE ||
        l->offer_lo - l->edge_hi < BLEND_OFFER_AGE || l->offer_lo - l->edge_hi >= BLEND_OFFER_AGE + 96 ||
        l->offer_hi - l->offer_lo > 64 || l->edge_hi - l->edge_lo > 128)
        r->failed |= SCHEDULE;

    const uint32_t start = l->offer_lo;
    r->offered.hi = l->offer_hi - start;
    for (unsigned i = 0; i < BULK_SAMPLES; ++i) {
        poll_bulk(r, start, bulk_targets[i]);
        blend_scan_sample(&r->fixed[i], start);
    }
    for (unsigned i = 0; i < BLEND_SCAN_LATE; ++i) {
        poll_bulk(r, start, blend_late_targets[i]);
        blend_scan_sample(&run->late[i], start);
    }
    poll_bulk(r, start, END_LIMIT);
    r->terminal = observe(start);
    if (r->dp.hi) {
        *mi_mode = CLEAR_DP;
        dma_barrier();
    }
    r->ack = *mi_interrupt;
    run->launch = *live;
    run->sp_after = *sp_status;
    run->ai_len_after = ai[1];
    run->ai_status_after = ai[3];
    run->pi = *blend_pi;
    run->si = *blend_si;
    run->h_after = vi[9];
    run->origin_after = vi[1];
    run->v_after = vi[10];

    if (!r->fetched.hi || !r->dp.hi || r->terminal.end != r->end || r->terminal.current != r->end ||
        (r->terminal.status & (DPC_BUSY | FREEZE)) || !(r->terminal.mi & MI_DP) || (r->ack & MI_DP)) {
        r->failed |= COMPLETION;
        return false;
    }
    inflight = false;
    if (!blend_scan_quiet() || run->h_after != run->horizontal ||
        run->origin_after != blend_scan.scanout || run->v_after != BLEND_SCAN_V)
        r->failed |= GUARDS;

    blend_scan_check_progress(run);
    read_bulk_surfaces(r, (Y_TOP * WIDTH + X + 16) / 2, ((Y_TOP + 48) * WIDTH + X + 12) / 2, clear_depth);
    check_blend_render(r);
    return true;
}

BLEND_SCAN_CODE static bool blend_scan_time(const struct bulk_trial *open, const struct bulk_trial *shut)
{
    const struct bracket a[] = {open->fetched, open->dp};
    const struct bracket b[] = {shut->fetched, shut->dp};
    for (unsigned i = 0; i < sizeof a / sizeof *a; ++i) {
        const int32_t lo = (int32_t)(a[i].lo - open->offered.hi) - (int32_t)b[i].hi;
        const int32_t hi = (int32_t)a[i].hi - (int32_t)(b[i].lo - shut->offered.hi);
        if ((!accu_timing_at_least(lo, blend_scan_bands[open->arm][i][0]) ||
             !accu_timing_at_most(hi, blend_scan_bands[open->arm][i][1])))
            return false;
    }
    return true;
}

BLEND_SCAN_CODE static void blend_scan_score(void)
{
    for (unsigned v = 0; v < BLEND_SCAN_VISITS; ++v)
        for (unsigned arm = 0; arm < BLEND_ARMS; ++arm) {
            const struct blend_scan_trial *const shut = &blend_scan.trials[v][arm][0];
            struct blend_scan_trial *const open = &blend_scan.trials[v][arm][1];
            const struct blend_launch *const a = &open->launch, *const b = &shut->launch;
            if (open->command_hash != shut->command_hash ||
                open->bulk.color_hash != shut->bulk.color_hash || open->bulk.depth_hash != shut->bulk.depth_hash)
                blend_scan.failed |= DRAW;
            if (a->offer_lo - a->edge_hi > b->offer_hi - b->edge_lo ||
                b->offer_lo - b->edge_hi > a->offer_hi - a->edge_lo)
                blend_scan.failed |= BLEND_SCAN_PHASE_BAD;
            else if (!blend_scan_time(&open->bulk, &shut->bulk)) {
                open->bulk.failed |= BLEND_TIMING;
                blend_scan.failed |= BLEND_SCAN_TIME_BAD << arm;
            }
        }
}

BLEND_SCAN_CODE static void blend_scanout_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!blend_scan_quiet()) {
        accu_skip(result, 1);
        return;
    }
    accu_probe_save_video();
    if (!prepare(result))
        return;
    accu_on_cleanup(blend_scan_restore);

    const unsigned per_visit = BLEND_ARMS * BLEND_SCAN_WINDOWS;
    const uint32_t scanout = bus(ACCU_SCRATCH(beam_counter_scanout));
    const uint32_t mode[BLEND_SCAN_REGS] = {
        BLEND_SCAN_CONTROL, scanout, 320, 1023, 0, 0x03e52239, 525, 3093, 0x0c150c15,
        0, BLEND_SCAN_V, 0x000e0204, 0x200, 0x400,
    };
    blend_scan_trace = accu_trace_work(&blend_scan_layout, sizeof blend_scan_layout);
    memset(&blend_scan, 0, sizeof blend_scan);
    blend_scan.magic = BLEND_SCAN_MAGIC;
    blend_scan.rows = BLEND_SCAN_VISITS * per_visit;
    blend_scan.code = (uintptr_t)ACCU_SCRATCH(blend_scanout_code);
    blend_scan.scanout = scanout;
    blend_scan.color = bus(area(COLOR));
    blend_scan.depth = bus(area(DEPTH));
    blend_scan.command = bus(area(COMMANDS));
    blend_scan.line = BLEND_HALF_LINE;
    blend_scan.age = BLEND_OFFER_AGE;
    memcpy(blend_scan.mode, mode, sizeof mode);
    memcpy(blend_scan.late_targets, blend_late_targets, sizeof blend_scan.late_targets);

    memset(ACCU_SCRATCH(beam_counter_scanout), 0, ACCU_beam_counter_scanout_BYTES);
    data_cache_hit_writeback(ACCU_SCRATCH(beam_counter_scanout), ACCU_beam_counter_scanout_BYTES);
    accu_install_code(ACCU_SCRATCH(blend_scanout_code), accu_blend_scanout_launch, BLEND_LAUNCH_CODE_BYTES);
    for (unsigned v = 0; v < BLEND_SCAN_VISITS; ++v)
        for (unsigned i = 0; i < per_visit; ++i) {
            const unsigned index = v ? per_visit - i - 1 : i;
            struct blend_scan_trial *const run = &blend_scan.trials[v][index / 2][index % 2];
            run->sequence = v * per_visit + i + 1;
            run->horizontal = index % 2 ? BLEND_SCAN_H : 0;
            run->bulk.arm = index / 2;
            const bool complete = blend_scan_measure(run);
            blend_scan.failed |= run->bulk.failed;
            if (!complete)
                goto done;
            ++blend_scan.completed;
        }
    blend_scan_score();
done:
    accu_probe_capture(RDP_BLEND_FIFO_ID, &blend_scan, sizeof blend_scan);
    accu_exact_scored(result, blend_scan.failed, BLEND_SCAN_TIME_BAD | (BLEND_SCAN_TIME_BAD << 1));
}
