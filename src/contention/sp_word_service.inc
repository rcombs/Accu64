#include "probe_capture.h"
#include "sp_word_service_layout.h"
#include "test_policy.h"

/* The first #1036 checkpoint couples CPU service and SP progress.
 * Separate them with an equal uncached lead-in, a fixed-length CPU
 * window, and an independent cursor cut at a common Count age. */
enum {
    SWS_MAGIC = 0x53575331, /* SWS1 */
    SWS_CLOCK = 1 << 11, SWS_RI = 1 << 12, SWS_GUARD = 1 << 13,
    SWS_TIMING = 1 << 14,
    SWS_ARMS = 5, SWS_WORDS = 4, SWS_PHASES = 5,
};
#define SWS_GUARD_VALUE UINT32_C(0x6cf5a3d1)
#define SWS_CODE ACCU_SCRATCH(cache_pressure_code)
#define SWS_PACKET (*(struct sws_packet *)ACCU_SCRATCH(probe_packet))

struct sws_edge { uint32_t lo, hi, dram; };

struct sws_window {
    uint32_t release_lo, release_hi, beam;
    uint32_t lead_loads, lead_checksum, lead_end;
    struct sws_edge before;
    uint32_t open, first, close, data[SWS_WORDS];
    struct sws_edge after, matched;
};

struct sws_row {
    uint32_t phase, bank, loads, cached, lead_cached, completed, flags;
    struct sws_window window;
    uint32_t ri_before, ri_after, dp_status, dp_current, mi, h_start;
    uint32_t pc, status, mem, dram, rd, wr, first, last, bad_words, guards;
    int32_t positions[3];
};

struct sws_packet {
    uint32_t magic, version, profile, count, expected, stride, flags;
    struct dmem_bw_geometry geometry;
    uint32_t cpu[BANK_CPUS], release_pc, load_pc;
    struct sws_row rows[SWS_PHASES * BANK_CPUS * SWS_ARMS];
};

extern const uint32_t accu_sws_image[], accu_sws_more[], accu_sws_release[], accu_sws_load[];
typedef bool sws_runner(struct sws_window *, const void *, const void *, unsigned);

_Static_assert(SWS_IMAGE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof(struct sws_window) == SWS_WINDOW_BYTES &&
               offsetof(struct sws_window, before) == SWS_BEFORE &&
               offsetof(struct sws_window, open) == SWS_OPEN &&
               offsetof(struct sws_window, after) == SWS_AFTER &&
               offsetof(struct sws_window, matched) == SWS_MATCH &&
               sizeof(struct sws_row) == 192 && offsetof(struct sws_packet, rows) == 68 &&
               sizeof SWS_PACKET <= ACCU_probe_packet_BYTES, "SWS1 scratch and wire layout");

static bool sws_trial(struct sws_row *r, const struct dmem_bw_video *v,
                      const struct dmem_bw_geometry *g, const uint32_t *cpu,
                      const uint32_t *image)
{
    volatile const uint32_t *const ri = (void *)0xa4700010u;
    accu_dmem_bw_reset();
    accu_dmem_bw_dp_reset();
    if (!wait_line(0))
        goto setup;
    bw_vi[9] = 0;
    dma_barrier();
    r->h_start = bw_vi[9];
    struct max_trial dp = {0};
    if (!wait_line(32) || !max_submit(&dp, v, TICKS_READ(), false))
        goto setup;
    r->dp_status = dpc[DPC_STATUS];
    r->dp_current = dpc[DPC_CURRENT];
    r->mi = *mi_interrupt;
    r->ri_before = *ri;
    if (r->h_start || (r->dp_status & DPC_BUSY) || r->dp_current != v->end ||
            (r->mi & (MI_DP | 1)) || (*sp_status & 0xf) != SP_STATUS_HALTED)
        r->flags |= MAX_ACTIVITY;
    if (!(r->ri_before & 0x20000))
        r->flags |= SWS_RI;

    /* The fixed image primes its I-cache and the first CPU line
       after all C state writes. It stamps the release, both sides of
       the CPU window, and the independent cursor checkpoint. */
    accu_install_code(SWS_CODE, image, SWS_IMAGE_BYTES);
    const void *const timed = r->cached ? cpu : UncachedAddr(cpu);
    struct sws_window *const w = &r->window;
    if (!((sws_runner *)SWS_CODE)(w, timed, cpu, r->phase | (r->lead_cached ? SWS_CACHED_LEAD : 0)))
        goto setup;
    for (unsigned i = 0; i < SWS_WORDS; ++i) {
        r->completed += w->data[i] != 0;
        if (w->data[i] != (i < r->loads ? read_value : 0))
            r->flags |= MAX_CPU_DATA;
    }
    if (!w->lead_loads || w->lead_checksum != (w->lead_loads & 1 ? read_value : 0))
        r->flags |= MAX_CPU_DATA;

    if ((w->beam & 0x3fe) != PHASE || w->open - w->release_lo - r->phase > 24 ||
            w->release_hi - w->release_lo > 64 || w->matched.lo - w->release_lo - r->phase - SWS_MATCH_AGE > 24 ||
            (int32_t)(w->open - w->before.hi) < 0 || w->close - w->open >= SWS_MATCH_AGE ||
            (int32_t)(w->after.lo - w->close) < 0 || (int32_t)(w->matched.lo - w->after.hi) < 0)
        r->flags |= SWS_CLOCK;
    const struct sws_edge *const witnesses[] = {&w->before, &w->after, &w->matched};
    for (unsigned i = 0; i < sizeof witnesses / sizeof *witnesses; ++i) {
        r->positions[i] = position(g, witnesses[i]->dram);
        if (r->positions[i] < 0 || (i && r->positions[i] < r->positions[i - 1]) ||
                witnesses[i]->hi - witnesses[i]->lo == 0 || witnesses[i]->hi - witnesses[i]->lo > 96)
            r->flags |= MAX_PROGRESS;
    }

    const uint32_t wait = TICKS_READ();
    while ((*sp_status & 0xf) != 3 && TICKS_READ() - wait < TICKS_FROM_MS(20)) {}
    struct max_edge end;
    max_edge(&end, wait);
    r->pc = *(volatile uint32_t *)0xa4080000;
    r->status = end.status;
    r->mem = end.mem;
    r->dram = end.dram_before;
    r->rd = end.rd;
    r->wr = end.wr;
    const bool drained = (end.status & 0xf) == 3 && !end.busy && !end.full && !(end.mi & 1);
    if (!drained || r->pc != g->terminal_pc || end.mem || end.dram_before != g->source + g->span ||
            end.dram_after != end.dram_before || end.rd != 0xff800ff8u || end.wr != end.rd)
        r->flags |= MAX_TERMINAL;
    if (!drained)
        return false;
    /* RI is read again only after SP stops. BANK may change parity. */
    r->ri_after = *ri;
    if ((r->ri_before ^ r->ri_after) & ~0x10000u)
        r->flags |= SWS_RI;
    r->bad_words = accu_dmem_bw_payload(g->rows, NULL, &r->first, &r->last);
    if (r->bad_words)
        r->flags |= MAX_PAYLOAD;
    volatile const uint32_t *const backing = UncachedAddr(cpu);
    r->guards = (backing[-1] != SWS_GUARD_VALUE) |
                (backing[MAX_READ_WORDS] != SWS_GUARD_VALUE) << 1;
    if (r->guards)
        r->flags |= SWS_GUARD;
    if ((end.dpc & DPC_BUSY) || end.current != v->end || (end.mi & MI_DP) ||
            !accu_dmem_bw_dp_payload() || bw_vi[9])
        r->flags |= MAX_DP_DATA;
    return true;

setup:
    r->flags |= MAX_SETUP;
    return false;
}

static unsigned sws_grade_cpu(const struct sws_row *r)
{
    const struct sws_window *const w = &r->window;
    const unsigned first = w->first - w->open;
    const unsigned total = w->close - w->open;
    if (r->cached)
        return first == 2 && total >= 5 && total <= 6 ? 0 : SWS_TIMING;
    if (first < 21 || first > 42)
        return SWS_TIMING;
    if (r->loads == 1)
        return total - first >= 3 && total - first <= 4 ? 0 : SWS_TIMING;

    /* Original-console bands over the full opening sweep. Four
       requests give distinct lower- and upper-buffer service times. */
    const unsigned min = r->bank ? 85 : 110;
    const unsigned max = r->bank ? 124 : 145;
    return total >= min && total <= max ? 0 : SWS_TIMING;
}

static unsigned sws_grade_cursor(const struct sws_row *active, const struct sws_edge *a,
                                 const struct sws_row *control, const struct sws_edge *c,
                                 unsigned index)
{
    const struct sws_window *const aw = &active->window;
    const struct sws_window *const cw = &control->window;
    if (a->lo - aw->release_hi > c->hi - cw->release_lo ||
            c->lo - cw->release_hi > a->hi - aw->release_lo)
        return SWS_CLOCK;

    /* Same phase and timed KSEG0 work. Subtract the cached lead's
       progress so the grade observes the sustained uncached traffic. */
    const int32_t deficit = control->positions[index] - active->positions[index];
    const int32_t min = active->bank ? 7300 : 16500;
    const int32_t max = active->bank ? 9300 : 19200;
    return deficit >= min && deficit <= max ? 0 : SWS_TIMING;
}

static void sws_grade(struct sws_packet *p)
{
    for (unsigned i = 0; i < p->count; ++i) {
        struct sws_row *const r = &p->rows[i];
        if (!r->flags)
            r->flags |= sws_grade_cpu(r);
        p->flags |= r->flags;
    }
    for (unsigned cell = 0; cell < p->count; cell += SWS_ARMS) {
        const unsigned index = p->profile == 2 ? p->count - 1 - cell : cell;
        struct sws_row *const active = &p->rows[index];
        const struct sws_row *const control = active + (p->profile == 2 ? -SWS_ARMS + 1 : SWS_ARMS - 1);
        if ((active->flags | control->flags) & ~SWS_TIMING)
            continue;
        active->flags |= sws_grade_cursor(active, &active->window.before, control, &control->window.before, 0);
        active->flags |= sws_grade_cursor(active, &active->window.matched, control, &control->window.matched, 2);
        p->flags |= active->flags;
    }
}

static void sws_scope(struct accu_result *result, unsigned profile)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() < 8 * 1024 * 1024) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TV_REGION : ACCU_SKIP_EXPANSION);
        return;
    }
    if (*bw_ai || (bw_ai[2] & 0x80000000u)) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!max_claim(result))
        return;
    struct sws_packet *const p = &SWS_PACKET;
    memset(p, 0, sizeof *p);
    p->magic = SWS_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = SWS_PHASES * BANK_CPUS * SWS_ARMS;
    p->stride = sizeof(struct sws_row);
    p->cpu[0] = BANK_LOW_CPU;
    p->cpu[1] = BANK_LOW_CPU + BANK_DEVICE_BYTES;
    p->release_pc = (uintptr_t)SWS_CODE + 4 * (accu_sws_release - accu_sws_image);
    p->load_pc = (uintptr_t)SWS_CODE + 4 * (accu_sws_load - accu_sws_image);
    uint32_t *const source = (void *)(uintptr_t)(0x80000000u | BANK_CROSS_SP);
    if (!accu_dmem_bw_max_reserve(BANK_CROSS_SP, BANK_CROSS_SP) ||
            !accu_dmem_bw_max_stage(&p->geometry, source, true))
        goto setup;

    uint32_t *cpu[BANK_CPUS];
    const unsigned guarded_bytes = (MAX_READ_WORDS + 2) * sizeof(uint32_t);
    const unsigned high_offset = (p->cpu[1] - 4 - BANK_CROSS_SP) % p->geometry.stride;
    if (high_offset < p->geometry.width || high_offset + guarded_bytes > p->geometry.stride)
        goto setup;
    for (unsigned bank = 0; bank < BANK_CPUS; ++bank) {
        uint32_t *const guarded = accu_expansion_workspace(p->cpu[bank] - 4, guarded_bytes);
        if (!guarded)
            goto setup;
        cpu[bank] = guarded + 1;
        guarded[0] = guarded[MAX_READ_WORDS + 1] = SWS_GUARD_VALUE;
        for (unsigned i = 0; i < MAX_READ_WORDS; ++i)
            cpu[bank][i] = read_value;
        data_cache_hit_writeback(guarded, guarded_bytes);
    }

    struct dmem_bw_video v;
    accu_dmem_bw_video(&v, true, true);
    if (!setup_vi(&v, true, false) || !wait_line(2) || !wait_line(0))
        goto setup;
    uint32_t single[SWS_IMAGE_BYTES / 4];
    memcpy(single, accu_sws_image, sizeof single);
    for (unsigned i = 0; i < SWS_WORDS - 1; ++i)
        single[accu_sws_more - accu_sws_image + i] = 0; /* Same PCs, three NOPs. */
    for (unsigned i = 0; i < p->expected; ++i) {
        const unsigned cell = profile == 2 ? p->expected - 1 - i : i;
        struct sws_row *const r = &p->rows[p->count++];
        r->phase = max_targets[0] - 8 + 4 * (cell / (BANK_CPUS * SWS_ARMS));
        r->bank = cell / SWS_ARMS % BANK_CPUS;
        const unsigned arm = cell % SWS_ARMS;
        r->loads = (arm & 2) ? SWS_WORDS : 1;
        r->cached = !(arm & 1);
        r->lead_cached = arm == SWS_ARMS - 1;
        const bool drained = sws_trial(r, &v, &p->geometry, cpu[r->bank],
                                       r->loads == 1 ? single : accu_sws_image);
        p->flags |= r->flags;
        if (!drained)
            goto finished;
    }
    goto finished;
setup:
    p->flags |= MAX_SETUP;
finished:
    if (p->count != p->expected)
        p->flags |= MAX_SETUP;
    else
        sws_grade(p);
    accu_exact_scored(result, p->flags, SWS_TIMING);
    accu_probe_capture(DMEM_BW_BANK_ID, p, offsetof(struct sws_packet, rows) + p->count * sizeof(*p->rows));
}

static void max_bank_scope(struct accu_result *result)
{
    const unsigned profile = accu_test_argument();
    if (!profile) {
        max_bank_bandwidth(result);
        return;
    }
    if (bank_trace)
        bank_trace->trials = 0;
    sws_scope(result, profile);
}

static const struct accu_parameter_range sws_ranges[] = {{1, 2, 1, "First checkpoint CPU word sweep, forward or reverse"}};
static const struct accu_parameters sws_parameters = {.ranges = sws_ranges, .range_count = 1};
const struct accu_test_meta accu_meta_1036 = {.parameters = &sws_parameters};
