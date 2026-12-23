/* Included by wrapping_dma_bandwidth.c after the matched DMA fixture. */
#define WRP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.109.wrapping_prefix")))
#define WRP_REGISTERS(X) \
    X(vi) X(status) X(dram_before) X(mem) X(rd) X(wr) X(full) X(busy) \
    X(dram_after) X(status_after) X(dpc) X(current) X(mi)

#define WRP_DECLARE(name) extern uint32_t wrp_##name##_issue[], wrp_##name##_return[];
WRP_REGISTERS(WRP_DECLARE)
#undef WRP_DECLARE
extern uint32_t wrp_unmodified_return[];

#define WRP_INDEX(name) WRP_##name##_ISSUE, WRP_##name##_RETURN,
enum { WRP_REGISTERS(WRP_INDEX) WRP_FULL, WRP_CUTS };
#undef WRP_INDEX

#define WRP_ADDRESS(name) wrp_##name##_issue, wrp_##name##_return,
static uint32_t *const wrp_cuts[WRP_CUTS] = {WRP_REGISTERS(WRP_ADDRESS) wrp_unmodified_return};
#undef WRP_ADDRESS
#undef WRP_REGISTERS

enum {
    WRP_PROFILE = 1, WRP_MAGIC = 0x57525031, /* WRP1 */
    WRP_SHIFT = 96, WRP_BEAM = 194, WRP_IMAGE_WORDS = 12, WRP_MI_SP = 1, WRP_THUNK_OFFSET = 0x800,
    WRP_PACKET_BYTES = 128,
};
/* The arm numbering is also the wire order. */
enum { WRP_NOMINAL, WRP_SHIFTED, WRP_RESIDENT, WRP_ARMS };
enum {
    WRP_DIM_SOURCE = WRP_ARMS * WRP_CUTS, WRP_DIM_VISIT = MATCH_SOURCES * WRP_DIM_SOURCE,
    WRP_ROWS = MAX_REPEATS * WRP_DIM_VISIT,
};

extern const uint32_t wrp_cut_image[], wrp_cut_observe[], wrp_cut_replay[], wrp_cut_resume[], wrp_cut_stamp[];

struct wrp_row {
    uint32_t visit, source, arm, cut, flags, origin, release_lo, release_hi;
    uint32_t target, pc, wrong, payload_first, payload_last, ack;
    struct max_edge before, prefix, later, final;
};

struct wrp_packet {
    uint32_t magic, version, stride, complete, expected, flags, cpu, rows, width, skip;
    uint32_t control, horizontal, dp_end;
    uint32_t cut_pc[WRP_CUTS];
    struct wrp_row rows_data[WRP_ROWS];
};

_Static_assert(offsetof(struct max_edge, lo) == 0 && offsetof(struct max_edge, hi) == 4 &&
               offsetof(struct max_edge, status) == 8 && offsetof(struct max_edge, status_after) == 12 &&
               offsetof(struct max_edge, busy) == 16 && offsetof(struct max_edge, full) == 20 &&
               offsetof(struct max_edge, mem) == 24 && offsetof(struct max_edge, dram_before) == 28 &&
               offsetof(struct max_edge, dram_after) == 32 && offsetof(struct max_edge, rd) == 36 &&
               offsetof(struct max_edge, wr) == 40 && offsetof(struct max_edge, vi) == 44 &&
               offsetof(struct max_edge, dpc) == 48 && offsetof(struct max_edge, current) == 52 &&
               offsetof(struct max_edge, mi) == 56 && offsetof(struct max_edge, first) == 60 &&
               offsetof(struct max_edge, last) == 64 && sizeof(struct max_edge) == 76 &&
               sizeof(struct wrp_row) == 360 && sizeof(struct wrp_packet) <= ACCU_wrapping_prefix_packet_BYTES &&
               (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_wrapping_prefix_packet_OFFSET +
               ACCU_wrapping_prefix_packet_BYTES <= MATCH_LOW_SOURCE &&
               WRP_THUNK_OFFSET + WRP_IMAGE_WORDS * 4 <= ACCU_paced_wrap_code_BYTES,
               "Original sampler and prefix packet layouts");
ACCU_SCRATCH_BEFORE(paced_wrap_code, paced_scanout);
ACCU_SCRATCH_BEFORE(paced_wrap_code, paced_pixels);
ACCU_SCRATCH_BEFORE(paced_wrap_code, paced_commands);
ACCU_SCRATCH_BEFORE(paced_pixels, wrapping_prefix_packet);
ACCU_SCRATCH_BEFORE(paced_commands, wrapping_prefix_packet);
ACCU_SCRATCH_BEFORE(wrapping_prefix_packet, trace_work);

static uint32_t *wrp_patched;
static uint32_t wrp_saved[2];

static inline uint32_t wrp_jump(uintptr_t pc)
{
    return 0x08000000u | ((pc >> 2) & 0x03ffffffu);
}

static WRP_CODE void wrp_restore_cut(void)
{
    if (wrp_patched) {
        accu_install_code(wrp_patched, wrp_saved, sizeof wrp_saved);
        wrp_patched = NULL;
    }
}

static inline void wrp_first_target(uint32_t target)
{
    /* The copied memory overlay is writable RDRAM. The trial reads its
       original table through a volatile access even in the shifted arm. */
    asm volatile("sw %1,0(%0)" :: "r"(max_targets), "r"(target) : "memory");
}

static WRP_CODE void wrp_restore(void)
{
    wrp_restore_cut();
    wrp_first_target(MAX_FIRST_TARGET);
    max_restore();
}

static WRP_CODE void wrp_cut(unsigned cut)
{
    if (cut == WRP_FULL)
        return; /* The final endpoint runs the original sampler in full. */

    uint32_t *const thunk = (void *)(ACCU_SCRATCH(paced_wrap_code) + WRP_THUNK_OFFSET);
    uint32_t image[WRP_IMAGE_WORDS];
    uint32_t *const pc = wrp_cuts[cut];
    const unsigned replay = wrp_cut_replay - wrp_cut_image;
    const unsigned resume = wrp_cut_resume - wrp_cut_image;
    const unsigned observe = wrp_cut_observe - wrp_cut_image;
    wrp_saved[0] = pc[0];
    wrp_saved[1] = pc[1];
    memcpy(image, wrp_cut_image, sizeof image);
    if (cut & 1)
        image[observe] = wrp_saved[0];
    image[replay] = wrp_saved[0];
    image[replay + 1] = wrp_saved[1];
    image[resume] = wrp_jump((uintptr_t)(pc + 2));
    accu_install_code(thunk, image, sizeof image);

    /* A return cut stamps before its result store can miss in D-cache.
       The thunk retains the loaded word after the jump delay slot. */
    const uint32_t jump[] = {wrp_jump((uintptr_t)thunk), *wrp_cut_stamp};
    wrp_patched = pc;
    accu_install_code(pc, jump, sizeof jump);
}

static WRP_CODE unsigned wrp_verify(struct max_trial *t, const struct dmem_bw_geometry *g,
                                   unsigned target, unsigned cut)
{
    const struct max_edge *const e = &t->points[0];
    struct max_edge *const later = &t->points[1];
    unsigned flags = t->failed;

    /* Short prefixes lack the second STATUS read needed by max_progress.
       Check their available witnesses and require a coherent later cursor. */
    if (cut < WRP_status_after_RETURN)
        flags &= ~MAX_PROGRESS;
    if (!max_progress(later, g) || later->first <= 0 || later->dram_after >= BANK_SPLIT ||
        (cut >= WRP_status_after_RETURN && later->first <= e->last))
        flags |= MAX_PROGRESS;
    if (!max_phase(t, e, target) || !max_phase(t, later, max_targets[1]) ||
        e->hi <= e->lo || (cut >= WRP_vi_RETURN && (e->vi & 0x3feu) != WRP_BEAM))
        flags |= MAX_PHASE_CONTRAST;
    if ((cut >= WRP_status_RETURN && (e->status & MAX_DMA_FLAGS) != SP_STATUS_DMA_BUSY) ||
        (cut >= WRP_dram_before_RETURN && position(g, e->dram_before) < 0) ||
        (cut >= WRP_mem_RETURN && e->mem >= g->width) ||
        (cut >= WRP_full_RETURN && e->full) ||
        (cut >= WRP_busy_RETURN && e->busy != 1) ||
        (cut >= WRP_dram_after_RETURN &&
         (position(g, e->dram_after) < position(g, e->dram_before) || e->dram_after >= BANK_SPLIT)) ||
        (cut >= WRP_dpc_RETURN && (e->dpc & DPC_BUSY)) ||
        (cut >= WRP_current_RETURN && e->current != t->before.current) ||
        (cut >= WRP_mi_RETURN && (e->mi & (MI_DP | WRP_MI_SP))) ||
        (later->dpc & DPC_BUSY) || later->current != t->before.current ||
        (later->mi & (MI_DP | WRP_MI_SP)))
        flags |= MATCH_WINDOW;
    return flags;
}

static WRP_CODE bool wrp_visit(struct wrp_row *r, const struct dmem_bw_video *v, struct max_trial *t,
                               const uint32_t *cpu, const struct dmem_bw_geometry *g)
{
    const volatile uint32_t *const tail =
        (const void *)(uintptr_t)(0xa0000000u | (g->source + g->span - g->width));
    uint32_t expected[MATCH_ROW_BYTES / sizeof(uint32_t)];
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i)
        expected[i] = tail[i];
    /* Default consumes each trace slot once. Clear the reused slot
       without preloading its lines ahead of the original observer. */
    data_cache_hit_writeback_invalidate(t, sizeof *t);
    memset(UncachedAddr(t), 0, sizeof *t);

    r->target = MAX_FIRST_TARGET + (r->arm == WRP_SHIFTED ? WRP_SHIFT : 0);
    wrp_first_target(r->target);
    wrp_cut(r->cut);
    /* The ABI reserves k0 and k1. IE stays masked in max_claim. The tail
       can identify the first checkpoint without touching live memory. */
    asm volatile("move $26,%0" :: "r"(&t->points[0]) : "memory");
    const bool drained = max_trial(t, v, g, cpu, r->arm == WRP_RESIDENT ? 0 : MAX_CPU,
                                   MATCH_POINTS, expected);
    asm volatile("move $26,$zero" ::: "memory");
    wrp_restore_cut();

    r->flags = drained && !(t->failed & MAX_SETUP) ?
               wrp_verify(t, g, r->target, r->cut) : t->failed | MAX_TERMINAL;
    for (unsigned i = 0; i < sizeof expected / sizeof *expected; ++i)
        if (tail[i] != expected[i])
            r->flags |= MATCH_SOURCE_DATA;
    r->origin = t->origin;
    r->release_lo = t->release_lo;
    r->release_hi = t->release_hi;
    r->pc = t->pc;
    r->wrong = t->wrong;
    r->payload_first = t->first;
    r->payload_last = t->last;
    r->ack = t->ack;
    r->before = t->before;
    r->prefix = t->points[0];
    r->later = t->points[1];
    r->final = t->final;
    return drained && !(t->failed & MAX_SETUP);
}

static WRP_CODE void wrp_capture(struct accu_result *result)
{
    (void)result;
    const struct wrp_packet *const p = (const void *)ACCU_SCRATCH(wrapping_prefix_packet);
    accu_probe_capture(DMEM_BW_MATCH_ID, p, offsetof(struct wrp_packet, rows_data) +
                       p->complete * sizeof p->rows_data[0]);
}

static inline __attribute__((always_inline)) const struct max_edge *
wrp_point(const struct wrp_packet *p, unsigned visit, unsigned source, unsigned arm, unsigned cut)
{
    const unsigned slot = source * WRP_DIM_SOURCE + arm * WRP_CUTS + cut;
    return &p->rows_data[visit * WRP_DIM_VISIT + (visit ? WRP_DIM_VISIT - 1 - slot : slot)].prefix;
}

static WRP_CODE void wrp_score(const struct wrp_packet *p)
{
    /* The lower-source prefixes and both full spans survived the
       controlled cold-slot captures and warm replay. The upper-source
       short cuts varied across overlapping release brackets. */
    static const struct {
        unsigned cut;
        uint16_t lo, hi;
    } cold[] = {
        {WRP_vi_RETURN,          42, 51},
        {WRP_status_RETURN,      85, 98},
        {WRP_dram_before_RETURN, 128, 145},
        {WRP_current_RETURN,     283, 308},
    };
    for (unsigned visit = 0; visit < MAX_REPEATS; ++visit)
        for (unsigned source = 0; source < MATCH_SOURCES; ++source) {
            const struct max_edge *const nominal = wrp_point(p, visit, source, WRP_NOMINAL, WRP_FULL);
            const struct max_edge *const shifted = wrp_point(p, visit, source, WRP_SHIFTED, WRP_FULL);
            const struct max_edge *const resident = wrp_point(p, visit, source, WRP_RESIDENT, WRP_FULL);
            /* The +96 control advances at least one 128-byte packet at
               the same beam. The cached loop returns at least twice as
               many words as either uncached interval. */
            accu_timing_at_least(shifted->first - nominal->first, WRP_PACKET_BYTES);
            accu_timing_at_least(resident->loads, 2 * nominal->loads);
            accu_timing_at_least(resident->loads, 2 * shifted->loads);
            accu_timing_in_range(nominal->hi - nominal->lo, source ? 436 : 332, source ? 469 : 358);
            if (!source)
                for (unsigned i = 0; i < sizeof cold / sizeof *cold; ++i) {
                    const struct max_edge *const e = wrp_point(p, visit, source, WRP_NOMINAL, cold[i].cut);
                    accu_timing_in_range(e->hi - e->lo, cold[i].lo, cold[i].hi);
                }
        }
}

static WRP_CODE void wrp_scope(struct accu_result *result, const struct dmem_bw_video *v, const uint32_t *cpu)
{
    struct wrp_packet *const p = (void *)ACCU_SCRATCH(wrapping_prefix_packet);
    memset(p, 0, offsetof(struct wrp_packet, rows_data));
    p->magic = WRP_MAGIC;
    p->version = 2;
    p->stride = sizeof(struct wrp_row);
    p->expected = WRP_ROWS;
    p->cpu = PhysicalAddr(cpu);
    p->rows = match_rows[0];
    p->width = MATCH_ROW_BYTES;
    p->skip = 4088;
    p->control = bw_vi[0];
    p->horizontal = bw_vi[9];
    p->dp_end = v->end;
    for (unsigned i = 0; i < WRP_CUTS; ++i)
        p->cut_pc[i] = (uintptr_t)wrp_cuts[i];
    accu_on_cleanup(wrp_restore);
    accu_after_cleanup(wrp_capture);

    bool saved = false;
    for (unsigned visit = 0; visit < MAX_REPEATS; ++visit)
        for (unsigned s = 0; s < MATCH_SOURCES; ++s) {
            const unsigned source = s ^ visit;
            struct dmem_bw_geometry *const g = &match_trace->g[source * MATCH_LENGTHS];
            if (!accu_dmem_bw_match_stage(g, match_sources[source], match_rows[0], !saved)) {
                p->flags |= MAX_SETUP;
                goto finish;
            }
            saved = true;
            struct max_trial *const t = &match_trace->trial[visit][source * MATCH_LENGTHS * BANK_CPUS];
            for (unsigned i = 0; i < WRP_DIM_SOURCE; ++i) {
                const unsigned slot = visit ? WRP_DIM_SOURCE - 1 - i : i;
                struct wrp_row *const r = &p->rows_data[p->complete];
                r->visit = visit;
                r->source = g->source;
                r->arm = slot / WRP_CUTS;
                r->cut = slot % WRP_CUTS;
                const bool completed = wrp_visit(r, v, t, cpu, g);
                ++p->complete;
                p->flags |= r->flags;
                if (!completed)
                    goto finish;
            }
        }

finish:
    accu_exact(result, p->flags, 0);
    if (!p->flags && p->complete == p->expected)
        wrp_score(p);
}

#include "sp_register_cadence.inc"

static const struct accu_parameter_range wrp_ranges[] = {
    {WRP_PROFILE, WRP_PROFILE, 1, "First-checkpoint register issue and return prefixes"},
    {WRH_FORWARD, WRH_REVERSE, 1, "Hot SP and MI reads with active and parked DMA"},
};
static const struct accu_parameters wrp_parameters = {
    .ranges = wrp_ranges, .range_count = sizeof wrp_ranges / sizeof *wrp_ranges,
};
const struct accu_test_meta accu_meta_1037 = {.parameters = &wrp_parameters};
#undef WRP_CODE
