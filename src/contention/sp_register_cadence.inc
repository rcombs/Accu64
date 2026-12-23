#include "sp_register_cadence_layout.h"
#include "probe_devices.h"

/* Same #1037 DMA and closed beam, with SP activity crossed against
   identical register traffic at fixed instruction addresses. */
#define WRH_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.110.sp_register_cadence")))
#define WRH_SCRATCH ACCU_SCRATCH(paced_wrap_code)

enum { WRH_DRAM, WRH_LOCAL, WRH_READ_LEN, WRH_WRITE_LEN, WRH_MI, WRH_PORTS };
enum {
    WRH_FORWARD = 2, WRH_REVERSE = 3, WRH_MAGIC = 0x57524831, /* WRH1 */
    WRH_PHASES = 2, WRH_STATES = 2, WRH_MARKS = 4,
    WRH_SOURCE_CELLS = WRH_PORTS * WRH_PHASES * WRH_STATES,
    WRH_VISIT_CELLS = MATCH_SOURCES * WRH_SOURCE_CELLS,
    WRH_ROWS = MAX_REPEATS * WRH_VISIT_CELLS,
};

static const uintptr_t wrh_ports[] = {0xa4040004, 0xa4040000, 0xa4040008, 0xa404000c, 0xa4300008};

struct wrh_window {
    uint32_t release[2], edge[2], beam, pre_open, open, close[WRH_MARKS], data[WRH_READS], beam_close, pre_release;
};
struct wrh_row {
    uint32_t visit, source, port, phase, live, flags, ri_before, ri_after;
    struct wrh_window window;
    struct max_edge after, final;
    uint32_t pc, wrong, first, last;
};
struct wrh_packet {
    uint32_t magic, version, stride, profile, complete, expected, flags, clock_origin;
    uint32_t control, horizontal, dp_end, rows, width, skip, release_pc, load_pc;
    struct wrh_row row[WRH_ROWS];
};
_Static_assert(WRH_IMAGE_BYTES <= ACCU_paced_wrap_code_BYTES &&
               sizeof(struct wrh_packet) <= ACCU_wrapping_prefix_packet_BYTES &&
               sizeof(struct wrh_window) == WRH_WINDOW_BYTES &&
               offsetof(struct wrh_window, release) == WRH_RELEASE &&
               offsetof(struct wrh_window, edge) == WRH_EDGE &&
               offsetof(struct wrh_window, beam) == WRH_BEAM &&
               offsetof(struct wrh_window, pre_open) == WRH_PRE_OPEN &&
               offsetof(struct wrh_window, open) == WRH_OPEN &&
               offsetof(struct wrh_window, close) == WRH_CLOSE &&
               offsetof(struct wrh_window, data) == WRH_DATA &&
               offsetof(struct wrh_window, beam_close) == WRH_CLOSE_BEAM &&
               offsetof(struct wrh_window, pre_release) == WRH_PRE_RELEASE &&
               sizeof(struct wrh_row) == 300 && offsetof(struct wrh_packet, row) == 64,
               "Warm register sampler and wire layout");

extern const uint32_t wrh_image[], wrh_release[], wrh_load[];
typedef bool wrh_runner(struct wrh_window *, uintptr_t, uint32_t, unsigned);

static WRH_CODE bool wrh_trial(struct wrh_row *r, const struct dmem_bw_video *v,
                              const struct dmem_bw_geometry *g, uint32_t origin)
{
    volatile const uint32_t *const refresh = (const void *)0xa4700010u;
    const volatile uint32_t *const tail =
        (const void *)(uintptr_t)(0xa0000000u | (g->source + g->span - g->width));
    uint32_t expected[MATCH_ROW_BYTES / sizeof(uint32_t)];
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i)
        expected[i] = tail[i];

    accu_dmem_bw_reset();
    accu_dmem_bw_dp_reset();
    struct max_trial dp = {0};
    if (!wait_line(0))
        goto setup;
    bw_vi[9] = 0;
    dma_barrier();
    if (!wait_line(32) || !max_submit(&dp, v, TICKS_READ(), false))
        goto setup;
    if (bw_vi[9] || (*sp_status & 0xfu) != SP_STATUS_HALTED ||
        (dpc[DPC_STATUS] & DPC_BUSY) || dpc[DPC_CURRENT] != v->end ||
        (*mi_interrupt & (MI_DP | WRP_MI_SP)))
        goto setup;
    r->ri_before = *refresh;

    struct wrh_window *const w = &r->window;
    if (!((wrh_runner *)WRH_SCRATCH)(w, wrh_ports[r->port], origin, r->phase | (r->live << 8)))
        goto setup;
    max_edge(&r->after, w->release[0]);

    const uint32_t pre_delta = w->open - w->pre_open;
    if (pre_delta < 1 || pre_delta > 2 ||
        2 * ((w->pre_open - origin) % 3u) + pre_delta - 1 != r->phase ||
        w->release[0] - w->pre_release != 2 || (w->release[0] - origin) % 3u ||
        w->release[0] - w->edge[1] > 80 || w->release[1] - w->release[0] > 64 ||
        w->edge[1] - w->edge[0] > 128 || (w->beam & 0x3feu) != WRP_BEAM ||
        (w->beam_close & 0x3feu) != WRP_BEAM ||
        w->pre_open - w->release[0] != WRH_PRE_AGE ||
        w->close[WRH_MARKS - 1] - w->open > 768)
        r->flags |= MAX_PHASE_CONTRAST;
    for (unsigned i = 0; i < WRH_MARKS; ++i)
        if (w->close[i] - w->open <= (i ? w->close[i - 1] - w->open : 0))
            r->flags |= MAX_PHASE_CONTRAST;

    if (r->live) {
        if (!max_progress(&r->after, g) || r->after.first <= 0 || r->after.dram_after >= BANK_SPLIT)
            r->flags |= MAX_PROGRESS;
    } else if ((r->after.status & 0xfu) != SP_STATUS_HALTED || r->after.full || r->after.busy) {
        r->flags |= MAX_ACTIVITY;
    }
    if (r->after.current != v->end || (r->after.dpc & DPC_BUSY) || (r->after.mi & (MI_DP | WRP_MI_SP)))
        r->flags |= MAX_ACTIVITY;

    const uint32_t parked[] = {r->after.dram_before, r->after.mem, r->after.rd, r->after.wr};
    int32_t previous = 0;
    for (unsigned i = 0; i < WRH_READS; ++i) {
        const unsigned port = r->port;
        const uint32_t word = w->data[i];
        if (port == WRH_MI) {
            if (word & (MI_DP | WRP_MI_SP))
                r->flags |= MAX_ACTIVITY;
        } else if (!r->live) {
            if (word != parked[r->port])
                r->flags |= MAX_ACTIVITY;
        } else if (port == WRH_DRAM) {
            const int32_t pos = position(g, word);
            if (pos < previous || pos > r->after.last)
                r->flags |= MAX_PROGRESS;
            previous = pos;
        } else if (port == WRH_LOCAL && word >= g->width) {
            r->flags |= MAX_PROGRESS;
        }
    }

    /* Release the parked arm only after the train and its witness.
       Both arms run the same RSP program through the terminal guards. */
    if (!r->live)
        accu_dmem_bw_start();
    const uint32_t wait = TICKS_READ();
    while ((*sp_status & 0xfu) != 3 && TICKS_READ() - wait < TICKS_FROM_MS(20)) {}
    max_edge(&r->final, w->release[0]);
    r->pc = *(volatile uint32_t *)0xa4080000;
    const struct max_edge *const end = &r->final;
    if ((end->status & 0xfu) != 3 || end->busy || end->full || (end->mi & WRP_MI_SP)) {
        r->flags |= MAX_TERMINAL;
        return false;
    }
    if (r->pc != g->terminal_pc || end->mem || end->dram_before != g->source + g->span ||
        end->dram_after != end->dram_before || end->rd != 0xff800ff8u || end->wr != end->rd)
        r->flags |= MAX_TERMINAL;
    r->ri_after = *refresh;
    if (!(r->ri_before & 0x20000u) || ((r->ri_before ^ r->ri_after) & ~0x10000u))
        r->flags |= MAX_ACTIVITY;
    r->wrong = accu_dmem_bw_payload(g->rows, expected, &r->first, &r->last);
    if (r->wrong)
        r->flags |= MAX_PAYLOAD;
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i)
        if (tail[i] != expected[i])
            r->flags |= MATCH_SOURCE_DATA;
    if ((end->dpc & DPC_BUSY) || end->current != v->end || (end->mi & MI_DP) ||
        !accu_dmem_bw_dp_payload() || bw_vi[9])
        r->flags |= MAX_DP_DATA;
    return true;

setup:
    r->flags |= MAX_SETUP;
    return false;
}

static WRH_CODE void wrh_capture(struct accu_result *result)
{
    (void)result;
    const struct wrh_packet *const p = (const void *)ACCU_SCRATCH(wrapping_prefix_packet);
    accu_probe_capture(DMEM_BW_MATCH_ID, p, offsetof(struct wrh_packet, row) + p->complete * sizeof p->row[0]);
}

static WRH_CODE void wrh_clock_restore(void)
{
    accu_probe_restore_video();
    max_restore();
}

static bool wrh_match(const struct wrh_window *a, const struct wrh_window *b, bool beam)
{
    const uint32_t *const x = beam ? a->edge : a->release;
    const uint32_t *const y = beam ? b->edge : b->release;
    return a->open - x[1] <= b->open - y[0] && b->open - y[1] <= a->open - x[0];
}

static WRH_CODE void wrh_score(struct wrh_packet *p)
{
    /* Phase 1 is the earlier Count half at the load opening. The
       parked spans expose response and load-use cadence on their own. */
    static const int16_t parked_sp[] = {13, 50, 99, 147};
    static const int16_t parked_mi[] = {8, 29, 57, 84};
    static const int16_t added_sp[MATCH_SOURCES][WRH_MARKS][2] = {
        {{-1, 4}, {-1, 8}, {1, 17}, {8, 27}},
        {{-1, 4}, {-1, 8}, {0, 15}, {3, 24}},
    };

    for (unsigned i = 0; i < p->complete; i += WRH_STATES) {
        const unsigned live = p->row[i].live;
        const struct wrh_row *const parked = &p->row[i + live];
        const struct wrh_window *const a = &parked->window, *const b = &p->row[i + (1 - live)].window;
        const bool mi = parked->port == WRH_MI;
        const unsigned source = parked->source == BANK_LOW_SP;
        const bool matched = wrh_match(a, b, false) && wrh_match(a, b, true);
        if (!matched)
            p->flags |= MAX_PHASE_CONTRAST;
        for (unsigned mark = 0; mark < WRH_MARKS; ++mark) {
            const int32_t control = (mi ? parked_mi[mark] : parked_sp[mark]) - parked->phase;
            const int32_t quiet = a->close[mark] - a->open;
            const int32_t active = b->close[mark] - b->open;
            accu_timing_in_range(quiet, control - 1, control + 1);
            /* No subtraction is admitted without a common release and
               beam aperture. MI is its own active-minus-parked control. */
            if (matched)
                accu_timing_in_range(active - quiet, mi ? -1 : added_sp[source][mark][0],
                                     mi ? 1 : added_sp[source][mark][1]);
        }
    }
}

static WRH_CODE void wrh_scope(struct accu_result *result, const struct dmem_bw_video *v, unsigned profile)
{
    struct wrh_packet *const p = (void *)ACCU_SCRATCH(wrapping_prefix_packet);
    *p = (struct wrh_packet){
        .magic = WRH_MAGIC, .version = 3, .stride = sizeof p->row[0], .profile = profile,
        .expected = WRH_ROWS, .dp_end = v->end, .rows = match_rows[0], .width = MATCH_ROW_BYTES, .skip = 4088,
        .release_pc = (uintptr_t)WRH_SCRATCH + 4 * (wrh_release - wrh_image),
        .load_pc = (uintptr_t)WRH_SCRATCH + 4 * (wrh_load - wrh_image),
    };
    accu_after_cleanup(wrh_capture);
    accu_probe_save_video();
    accu_on_cleanup(wrh_clock_restore);
    const bool clock_ok = accu_probe_quiet_ntsc_video() && accu_rdp_entry_phase(&p->clock_origin);
    accu_probe_restore_video();
    accu_on_cleanup(max_restore);
    if (!clock_ok || !setup_vi(v, false, false) || !wait_line(2) || !wait_line(0)) {
        p->flags |= MAX_SETUP;
        goto finish;
    }
    p->control = bw_vi[0];
    p->horizontal = bw_vi[9];
    accu_install_code(WRH_SCRATCH, wrh_image, WRH_IMAGE_BYTES);
    bool saved = false;
    for (unsigned pass = 0; pass < MAX_REPEATS; ++pass) {
        const unsigned visit = pass ^ (profile == WRH_REVERSE);
        for (unsigned s = 0; s < MATCH_SOURCES; ++s) {
            struct dmem_bw_geometry geometry;
            if (!accu_dmem_bw_match_stage(&geometry, match_sources[s ^ visit], match_rows[0], !saved)) {
                p->flags |= MAX_SETUP;
                goto finish;
            }
            saved = true;
            for (unsigned i = 0; i < WRH_SOURCE_CELLS; ++i) {
                const unsigned cell = visit ? WRH_SOURCE_CELLS - 1 - i : i;
                struct wrh_row *const r = &p->row[p->complete++];
                r->visit = visit;
                r->source = geometry.source;
                r->port = cell / (WRH_PHASES * WRH_STATES);
                r->phase = cell / WRH_STATES % WRH_PHASES;
                r->live = cell % WRH_STATES;
                const bool drained = wrh_trial(r, v, &geometry, p->clock_origin);
                p->flags |= r->flags;
                if (!drained)
                    goto finish;
            }
        }
    }

finish:
    if (p->complete != p->expected)
        p->flags |= MAX_SETUP;
    if (!p->flags)
        wrh_score(p);
    accu_exact(result, p->flags, 0);
}

static void matched_bandwidth(struct accu_result *);

static WRH_CODE void wrh_dispatch(struct accu_result *result)
{
    const unsigned profile = accu_test_selected_argument;
    if (profile < WRH_FORWARD) {
        matched_bandwidth(result);
        return;
    }
    accu_timing_relative();
    if (match_trace)
        match_trace->trials = 0;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (get_memory_size() < 8 * 1024 * 1024 || *bw_ai || (bw_ai[2] & 0x80000000u)) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!max_claim(result))
        return;
    struct dmem_bw_video video;
    accu_dmem_bw_video(&video, true, true);
    wrh_scope(result, &video, profile);
}

#undef WRH_SCRATCH
#undef WRH_CODE
