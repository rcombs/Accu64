#include "vi_off_store_cadence_layout.h"
#include "report.h"
#include "test_policy.h"

#define ARRAY_COUNT(array) (sizeof(array) / sizeof *(array))

enum {
    VSC_MAGIC = 0x56534331, /* VSC1 */
    VSC_FULL = 1, VSC_COMPACT = 2,
    VSC_BAD_CACHE = 32, VSC_BAD_PAYLOAD = 64, VSC_BAD_TIMING = 128,
    VSC_ALIAS_SEED = 0x6bd75309, VSC_DATA_SEED = 0xc4a79b15, VSC_GUARD = 0xbe149437,
};

static const uint16_t vsc_full_lengths[] = {
    23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43,
    49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59,
    78, 79, 80, 81, 82, 83, 84, 85, 86, 87,
    101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115,
    512, 1024, 2048,
};
static const uint16_t vsc_compact_lengths[] __attribute__((section(".rodata.vsc_compact_lengths"))) = {
    32, 512, 1024, 2048,
};
static const uint16_t vsc_leads[] __attribute__((section(".rodata.vsc_leads"))) = {128, 1024};

struct vsc_trace {
    struct edge fall, rise;
    uint32_t previous_ri, gate, open, issued, sync, post_ri, post_hi;
    uint32_t witness, first_victim, next_victim, first_tag, last_tag, pre_errors, anchored;
};
struct vsc_row {
    uint32_t visit, lines, lead, dirty, flags, data_errors, alias_errors, guard_errors;
    struct vsc_trace trace;
};
struct vsc_packet {
    uint32_t magic, version, parameter, flags, count, expected, stride, elapsed;
    uint32_t code, issue, data, alias, boot_stamp, boot_vertical, boot_horizontal, boot_leap;
    uint32_t initial_ri, final_ri, busy_before, busy_after;
    uint32_t saved[RFH_VI_WORDS], before[RFH_VI_WORDS], after[RFH_VI_WORDS], restored[RFH_VI_WORDS];
    struct vsc_row rows[VISITS * ARRAY_COUNT(vsc_full_lengths) * ARRAY_COUNT(vsc_leads) * 2];
};

extern const uint32_t accu_vsc_runner[], accu_vsc_runner_end[];
typedef void vsc_runner(struct vsc_trace *, unsigned, unsigned, bool);

#define VSC_PACKET (*(struct vsc_packet *)(void *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct vsc_trace) == VSC_TRACE_BYTES && offsetof(struct vsc_trace, gate) == VSC_GATE &&
               offsetof(struct vsc_trace, witness) == VSC_WITNESS &&
               offsetof(struct vsc_trace, anchored) == VSC_ANCHORED &&
               sizeof(struct vsc_row) == 112 && offsetof(struct vsc_packet, rows) == 208 &&
               sizeof VSC_PACKET <= ACCU_probe_packet_BYTES, "VSC1 sampler and packet layout");
_Static_assert(VSC_RUNNER == ACCU_SCRATCH_BASE + ACCU_refresh_field_code_OFFSET &&
               VSC_CODE_BYTES == ACCU_refresh_field_code_BYTES &&
               VSC_ALIAS + VSC_DCACHE == VSC_DATA && !(VSC_DATA % VSC_DCACHE) &&
               VSC_RUNNER + VSC_CODE_BYTES < VSC_ALIAS - 16 &&
               VSC_DATA + VSC_LINES * 16 + 16 < ACCU_SCRATCH_BASE + ACCU_probe_packet_OFFSET &&
               (VSC_ALIAS >> 20) == ((VSC_DATA + VSC_LINES * 16 - 1) >> 20),
               "VSC1 code, congruent data and distinct capture storage");

static bool vsc_video(const uint32_t words[RFH_VI_WORDS], uint32_t startup_leap)
{
    return !words[CONTROL] && !words[V_TOTAL] && words[H_TOTAL] == RFH_HORIZONTAL &&
           words[LEAP] == startup_leap && !words[H_START] &&
           words[V_START] == 0x03ff0000 && words[INTR] == 1023 && !words[VI_REGS];
}

static void vsc_restore(void)
{
    for (unsigned i = 1; i < VI_REGS; ++i)
        if (refresh_read(regs[i]) != VSC_PACKET.saved[i])
            refresh_write(regs[i], VSC_PACKET.saved[i]);
}

static void vsc_capture(struct accu_result *result)
{
    struct vsc_packet *const p = &VSC_PACKET;
    p->elapsed = refresh_count() - p->elapsed;
    rfh_vi(p->restored);
    for (unsigned i = 0; i < VI_REGS; ++i)
        if (p->restored[i] != p->saved[i])
            p->flags |= BAD_RESTORE;
    p->busy_after = accu_refresh_devices_busy();
    p->final_ri = refresh_read(RI_REFRESH);

    if (p->busy_after != p->busy_before || !rfh_ri(p->final_ri, p->initial_ri))
        p->flags |= BAD_RESTORE;
    if (p->flags && result->kind != ACCU_FAULT)
        accu_exact(result, p->flags, 0);
    if (accu_has_timing(result) && accu_outside(result))
        p->flags |= VSC_BAD_TIMING;
    accu_probe_capture(RFH_ID, p, offsetof(struct vsc_packet, rows) + p->count * sizeof(struct vsc_row));
}

static void vsc_arm(struct vsc_row *r)
{
    volatile uint32_t *const alias = UncachedAddr((void *)VSC_ALIAS);
    volatile uint32_t *const guard = UncachedAddr((void *)(VSC_ALIAS - 16));
    volatile uint32_t *const data = UncachedAddr((void *)VSC_DATA);
    const unsigned words = r->lines * 4;
    for (unsigned i = 0; i < VSC_DCACHE / 4; ++i)
        alias[i] = VSC_ALIAS_SEED ^ (VSC_ALIAS + 4 * i);
    for (unsigned i = 0; i < words; ++i)
        data[i] = VSC_DATA_SEED ^ (VSC_DATA + 4 * i);

    for (unsigned i = 0; i < 4; ++i) {
        guard[i] = VSC_GUARD + i;
        data[words + i] = ~VSC_GUARD - i;
    }

    ((vsc_runner *)ACCU_SCRATCH(refresh_field_code))(UncachedAddr(&r->trace), r->lines, r->lead, r->dirty);
    const struct vsc_trace *const s = &r->trace;

    /* Distinguish initial invalid tags, dirtied aliases before launch,
       and the first and last resident destination tags after the stream. */
    const unsigned first_resident = (r->lines - 1) / VSC_INDICES * VSC_DCACHE;
    if (s->pre_errors || !rfh_tag(s->first_tag, VSC_DATA + first_resident, 0x0fffffc0, 0xc0) ||
        !rfh_tag(s->last_tag, VSC_DATA + (r->lines - 1) * 16, 0x0fffffc0, 0xc0))
        r->flags |= VSC_BAD_CACHE;

    const uint32_t before_seed = r->dirty ? VSC_VICTIM : VSC_ALIAS_SEED;
    const bool all_replaced = r->lines >= VSC_INDICES;
    const unsigned next = all_replaced ? VSC_DCACHE - 16 : r->lines * 16;
    if (s->first_victim != (before_seed ^ VSC_ALIAS) ||
        s->next_victim != ((all_replaced ? before_seed : VSC_ALIAS_SEED) ^ (VSC_ALIAS + next)))
        r->flags |= VSC_BAD_PAYLOAD;
    for (unsigned i = 0; i < VSC_DCACHE / 4; ++i)
        r->alias_errors += alias[i] != (before_seed ^ (VSC_ALIAS + 4 * i));
    for (unsigned i = 0; i < words; ++i) {
        const uint32_t expected = i & 1 ? VSC_PAIR_ODD : VSC_PAIR_EVEN + (i / 2) * VSC_PAIR_STEP;
        r->data_errors += data[i] != expected;
    }

    for (unsigned i = 0; i < 4; ++i) {
        r->guard_errors += guard[i] != VSC_GUARD + i;
        r->guard_errors += data[words + i] != ~VSC_GUARD - i;
    }
    if (r->alias_errors || r->data_errors || r->guard_errors)
        r->flags |= VSC_BAD_PAYLOAD;

    if (!s->anchored)
        r->flags |= BAD_PROGRESS;
    else if ((s->rise.ri ^ s->fall.ri) != BANK || s->previous_ri != s->fall.ri ||
             !(s->rise.ri & BANK) || !rfh_ri(s->rise.ri, VSC_PACKET.initial_ri) ||
             !rfh_ri(s->post_ri, VSC_PACKET.initial_ri) ||
             s->rise.count.hi - s->rise.count.lo > 80 || s->fall.count.hi - s->fall.count.lo > 80 ||
             s->rise.count.hi - s->fall.count.hi < 1870 || s->rise.count.hi - s->fall.count.hi > 2070 ||
             s->gate != s->rise.count.hi + r->lead || s->open - s->gate > 12)
        r->flags |= BAD_TRACE;

    if (s->issued - s->open > 150000 || s->sync - s->issued > 8 ||
        s->post_hi - s->sync > 64 || s->witness - s->post_hi > 1024)
        r->flags |= BAD_TRACE;
}

/* Place the stores relative to refresh before the first field. Starting normal
 * scanout here would introduce another source of bus traffic. */
static int32_t vsc_issue(const struct vsc_row *r)
{
    return (int32_t)(r->trace.issued - r->trace.open);
}

static void vsc_score(struct accu_result *result, const struct vsc_packet *p,
                      const uint16_t *lengths, unsigned length_count)
{
    /* Allow for placement of a refresh wait within the launch bracket
       and at either interval endpoint. Keep the edge-free 32-line
       comparison and the forced late dirty wait in separate bands. */
    static const int32_t priority[2][4][2] = {
        {{790, 806}, {12820, 12960}, {31120, 31340}, {67770, 68075}},
        {{1117, 1127}, {18255, 18430}, {36610, 36795}, {73315, 73520}},
    };
    static const int32_t contrast[4][2] = {
        {309, 339}, {5310, 5580}, {5350, 5680}, {5300, 5680},
    };
    static const struct {
        uint16_t first, last, lead;
        int16_t low, high;
    } windows[] = {
        {23, 31, 128, -5, 12}, {50, 55, 128, 18, 59}, {104, 112, 128, 18, 59},
        {23, 31, 1024, 12, 56}, {78, 87, 1024, 14, 62},
    };

    const unsigned per_visit = length_count * ARRAY_COUNT(vsc_leads) * 2;
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        int32_t times[ARRAY_COUNT(vsc_leads)][2][ARRAY_COUNT(vsc_compact_lengths)] = {0};
        for (unsigned length = 0; length < length_count; ++length) {
            const unsigned n = lengths[length];
            for (unsigned lead = 0; lead < ARRAY_COUNT(vsc_leads); ++lead)
                for (unsigned dirty = 0; dirty < 2; ++dirty) {
                    const unsigned cell = (length * ARRAY_COUNT(vsc_leads) + lead) * 2 + dirty;
                    const struct vsc_row *const r = &p->rows[visit ? 2 * per_visit - 1 - cell : cell];
                    const int32_t issue = vsc_issue(r);
                    accu_timing_check(result, r->trace.sync - r->trace.issued, 1, 1);
                    if (n == 32) {
                        const int32_t bank = !(lead && dirty);
                        accu_timing_check(result, !!(r->trace.post_ri & BANK), bank, bank);
                    }
                    for (unsigned i = 0; i < ARRAY_COUNT(vsc_compact_lengths); ++i)
                        if (n == vsc_compact_lengths[i]) {
                            times[lead][dirty][i] = issue;
                            if (dirty && lead && !i)
                                accu_timing_check(result, issue, 1131, 1174);
                            else
                                accu_timing_check(result, issue, priority[dirty][i][0], priority[dirty][i][1]);
                        }
                    if (n < VSC_INDICES && n != 32) {
                        /* The intervening prefix steps may straddle a
                           refresh boundary. Judge the larger windows
                           below and keep each individual step raw. */
                        const int32_t baseline = (dirty ? 35 : 25) * (int32_t)n;
                        accu_timing_check(result, issue - baseline, -24, 160);
                    }
                }
        }
        accu_timing_check(result, times[1][0][0] - times[0][0][0], -3, 3);
        accu_timing_check(result, times[1][1][0] - times[0][1][0], 12, 52);
        for (unsigned lead = 0; lead < ARRAY_COUNT(vsc_leads); ++lead) {
            for (unsigned i = 0; i < ARRAY_COUNT(vsc_compact_lengths); ++i) {
                const int32_t delta = times[lead][1][i] - times[lead][0][i];
                if (lead && !i)
                    accu_timing_check(result, delta, 325, 385);
                else
                    accu_timing_check(result, delta, contrast[i][0], contrast[i][1]);
            }
            for (unsigned dirty = 0; dirty < 2; ++dirty) {
                accu_timing_check(result, times[lead][dirty][2] - times[lead][dirty][1], 18240, 18470);
                accu_timing_check(result, times[lead][dirty][3] - times[lead][dirty][2], 36555, 36830);
            }
            /* After 512 lines both arms evict their own dirty stores.
               The initial-state offset must not grow with the stream. */
            const int32_t first_offset = times[lead][1][1] - times[lead][0][1];
            const int32_t last_offset = times[lead][1][3] - times[lead][0][3];
            accu_timing_check(result, last_offset - first_offset, -150, 150);
        }
        if (p->parameter == VSC_FULL)
            for (unsigned w = 0; w < ARRAY_COUNT(windows); ++w) {
                int32_t first = 0, last = 0;
                for (unsigned i = 0; i < per_visit; ++i) {
                    const struct vsc_row *const r = &p->rows[visit * per_visit + i];
                    if (!r->dirty || r->lead != windows[w].lead)
                        continue;
                    if (r->lines == windows[w].first)
                        first = vsc_issue(r);
                    if (r->lines == windows[w].last)
                        last = vsc_issue(r);
                }
                const int32_t base = 35 * (windows[w].last - windows[w].first);
                accu_timing_check(result, last - first - base, windows[w].low, windows[w].high);
            }
    }
}

static void __attribute__((section(".text.accu64.after_scopes.final.5a.vi_off_store")))
vsc_run(struct accu_result *result, uint32_t parameter)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const uint16_t *const lengths = parameter == VSC_COMPACT ? vsc_compact_lengths : vsc_full_lengths;

    const unsigned length_count = parameter == VSC_COMPACT ? ARRAY_COUNT(vsc_compact_lengths) : ARRAY_COUNT(vsc_full_lengths);
    const unsigned per_visit = length_count * ARRAY_COUNT(vsc_leads) * 2;
    const volatile uint32_t *const boot = UncachedAddr(accu_boot_entry_words);
    struct vsc_packet *const p = &VSC_PACKET;
    *p = (struct vsc_packet){
        .magic = VSC_MAGIC, .version = 2, .parameter = parameter,
        .expected = VISITS * per_visit, .stride = sizeof(struct vsc_row), .elapsed = refresh_count(),
        .code = VSC_RUNNER, .issue = VSC_RUNNER + VSC_ISSUE_OFF + 4, .data = VSC_DATA, .alias = VSC_ALIAS,
        .boot_stamp = boot[ACCU_BOOT_ENTRY_WORDS], .boot_vertical = boot[boot_word_vi_v_sync],
        .boot_horizontal = boot[boot_word_vi_h_sync], .boot_leap = boot[boot_word_vi_leap],
        .initial_ri = refresh_read(RI_REFRESH), .busy_before = accu_refresh_devices_busy(),
    };
    rfh_vi(p->saved);
    accu_after_cleanup(vsc_capture);

    const unsigned bytes = 4 * (accu_vsc_runner_end - accu_vsc_runner);
    if (p->boot_stamp != ACCU_BOOT_ENTRY_STAMP || p->boot_vertical || p->boot_horizontal != RFH_HORIZONTAL ||
        p->saved[CONTROL] || p->saved[V_TOTAL] || p->saved[H_TOTAL] != p->boot_horizontal ||
        p->saved[LEAP] != p->boot_leap || p->busy_before || !(p->initial_ri & ENABLE) ||
        bytes > VSC_CODE_BYTES) {
        p->flags = BAD_ENTRY;
        accu_exact(result, p->flags, 0);
        return;
    }

    accu_on_cleanup(vsc_restore);
    refresh_write(regs[H_START], 0);
    refresh_write(regs[V_START], 0x03ff0000);
    refresh_write(regs[INTR], 1023);
    rfh_vi(p->before);
    if (!vsc_video(p->before, p->boot_leap)) {
        p->flags = BAD_CONFIG;
        accu_exact(result, p->flags, 0);
        return;
    }

    accu_install_code(ACCU_SCRATCH(refresh_field_code), accu_vsc_runner, bytes);
    data_cache_hit_writeback_invalidate((void *)(VSC_ALIAS - 16),
                                       VSC_DCACHE + VSC_LINES * 16 + 32);
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned slot = 0; slot < per_visit; ++slot) {
            const unsigned cell = visit ? per_visit - 1 - slot : slot;
            struct vsc_row *const r = &p->rows[p->count++];
            *r = (struct vsc_row){.visit = visit, .lines = lengths[cell / (ARRAY_COUNT(vsc_leads) * 2)],
                                  .lead = vsc_leads[cell / 2 % ARRAY_COUNT(vsc_leads)], .dirty = cell % 2};
            vsc_arm(r);
            p->flags |= r->flags;
        }

    rfh_vi(p->after);
    if (!vsc_video(p->after, p->boot_leap))
        p->flags |= BAD_CONFIG;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        vsc_score(result, p, lengths, length_count);
}

#include "vi_off_victim_banks.inc"
#include "rdram/ri_dirty_restart.inc"
#include "rdram/ri_dirty_single.inc"
#include "rdram/ri_dirty_history.inc"
#include "rdram/ri_dirty_full.inc"
#include "rdram/ri_clean_refill.inc"

static void refresh_field_test(struct accu_result *result)
{
    const unsigned parameter = accu_test_argument();
    if ((parameter >= DSR_FORWARD && parameter <= DSR_STREAM_REVERSE) ||
        parameter == DSR_CLOCK_FORWARD || parameter == DSR_CLOCK_REVERSE)
        accu_ri_dirty_restart(result, parameter);
    else if (parameter == DSW_FORWARD || parameter == DSW_REVERSE)
        dsw_run(result, parameter);
    else if (parameter == DSH_FORWARD || parameter == DSH_REVERSE)
        dsh_run(result, parameter);
    else if (parameter == DFS_FORWARD || parameter == DFS_REVERSE || dfs_crossover(parameter))
        dfs_run(result, parameter);
    else if (parameter == CFR_FORWARD || parameter == CFR_REVERSE)
        cfr_run(result, parameter);
    else if (parameter == VSB_FORWARD || parameter == VSB_REVERSE)
        vsb_run(result, parameter);
    else if (parameter)
        vsc_run(result, parameter);
    else
        refresh_field_service(result);
}

static const struct accu_parameter_range vsc_parameters[] = {
    {VSC_FULL, VSC_FULL, 1, "Cold store cadence and short prefixes"},
    {VSC_COMPACT, VSC_COMPACT, 1, "Cold store cadence priority lengths"},
    {VSB_FORWARD, VSB_REVERSE, 1, "Cold store victim bank sweep"},
    {DSR_FORWARD, DSR_GRID_REVERSE, 1, "Cold store restart"},
    {DSR_STREAM_FORWARD, DSR_STREAM_REVERSE, 1, "Cold store dirty transition"},
    {DSW_FORWARD, DSW_REVERSE, 1, "Cold single dirty write window"},
    {DSR_CLOCK_FORWARD, DSR_CLOCK_REVERSE, 1, "Cold dirty stream with independent BANK clock"},
    {DSH_FORWARD, DSH_REVERSE, 1, "Cold clean stream across two refresh opportunities"},
    {DFS_FORWARD, DFS_REVERSE, 1, "Cold full store stream"},
    {CFR_FORWARD, CFR_REVERSE, 1, "Pre-field clean load refill cadence"},
    {DFS_CROSS_FULL_FORWARD, DFS_CROSS_FULL_REVERSE, 1, "Full store stream refresh crossover"},
    {DFS_CROSS_CUT_FORWARD, DFS_CROSS_CUT_REVERSE, 1, "Store prefix refresh crossover"},
    {DFS_CROSS_FOCUS_FORWARD, DFS_CROSS_FOCUS_REVERSE, 1, "Repeated store prefix refresh crossover"},
    {DFS_CROSS_EDGE_FORWARD, DFS_CROSS_EDGE_REVERSE, 1, "Store prefix cuts between the second and sixth refreshes"},
};
static const struct accu_parameters vsc_schema = {
    .ranges = vsc_parameters, .range_count = ARRAY_COUNT(vsc_parameters),
};
const struct accu_test_meta accu_rfh_meta = {.parameters = &vsc_schema};

#undef ARRAY_COUNT
