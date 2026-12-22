#include "probe_capture.h"
#include "rdp_texture_rows_layout.h"
#include "scratch_code.h"

#define PROBE_ID ACCU_RDP_VI_UPLOAD_CUTS
#define ACCU64_RDP_RETAINED
#define ACCU64_RDP_TEXTURE_ROWS 24
struct accu_result;
static void test(struct accu_result *) __attribute__((unused));
#include "rdp_vi_fetch.inc"

#define ROW_CODE_ATTR __attribute__((noipa, section(".text.accu64.after_scopes.final.3.rdp_texture_rows")))

enum {
    ROW_MAGIC = 0x54524831, /* TRH1 */
    ROW_ARMS = 8, ROW_VISITS = 4, ROW_TRIALS = ROW_ARMS * ROW_VISITS,
    ROW_PREFIX_GROUPS = ACCU64_RDP_TEXTURE_ROWS, ROW_SHORT = 2, ROW_LONG = 18,
    ROW_PAGE = 0x800, ROW_PHASE = 0x3c8, ROW_SOURCE = 0x1ac000,
    ROW_SOURCE_WORDS = 32, ROW_SOURCES = 4, ROW_LINE = 192,
    ROW_EMPTY_V = 0x03ff0000, ROW_REPORT_OFFSET = 0x20000,
    ROW_BAD_SOURCE = 1 << 10, ROW_BAD_BYTES = 1 << 11,
};

struct row_timing {
    uint32_t start, epoch, ends[4];
    struct bracket offers[4];
    struct snapshot before_suffix;
    struct bracket prefix, fetched, irq;
    uint32_t current, raw;
};
struct row_trial {
    uint32_t visit, rotated, long_suffix, visible, failed;
    uint32_t epoch, edge_lo, beam_before, beam, h_start, v_start, vi_control;
    struct row_timing timing;
    uint32_t final_start, final_end, final_current, final_status, raw_mi, ack;
    uint32_t command_hash, canonical_hash, suffix_hash, changes, source_errors;
    uint32_t color_hash, depth_hash, guard_errors, pixels[4], depths[4];
};
struct row_header {
    uint32_t magic, stride, trials, complete, failed;
    uint32_t base, color, depth, scan, code, prefix_groups, suffix_count[2], source[ROW_SOURCES];
};
struct row_packet {
    struct row_header h;
    struct row_trial rows[ROW_TRIALS];
};
#define row_live (*(struct row_timing *)ACCU_SCRATCH(texture_rows_live))
#define row_report (*(struct row_packet *)(ACCU_SCRATCH(probe_packet) + ROW_REPORT_OFFSET))

_Static_assert(ROW_CODE_BYTES == ACCU_texture_rows_code_BYTES &&
               sizeof(struct row_timing) == ROW_TIMING_BYTES &&
               offsetof(struct row_timing, epoch) == ROW_EPOCH &&
               offsetof(struct row_timing, ends) == ROW_ENDS &&
               offsetof(struct row_timing, offers) == ROW_OFFERS &&
               offsetof(struct row_timing, before_suffix) == ROW_CUT &&
               offsetof(struct row_timing, prefix) == ROW_PREFIX_EDGE &&
               offsetof(struct row_timing, fetched) == ROW_FETCH_EDGE &&
               offsetof(struct row_timing, irq) == ROW_IRQ_EDGE &&
               offsetof(struct row_timing, current) == ROW_LAST_CURSOR &&
               offsetof(struct row_timing, raw) == ROW_IRQ_RAW &&
               ROW_TIMING_BYTES <= ACCU_texture_rows_live_BYTES,
               "Texture row sampler layout");
_Static_assert(sizeof(struct row_trial) == 252 && offsetof(struct row_packet, rows) == 68,
               "Texture row RAW layout");
_Static_assert(GROUPS == ROW_PREFIX_GROUPS + ROW_LONG &&
               ROW_PHASE + (ROW_SOURCE_WORDS + 1) * sizeof(uint32_t) < ROW_PAGE &&
               (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_texture_rows_live_OFFSET +
               ACCU_texture_rows_live_BYTES < ROW_SOURCE &&
               ROW_SOURCE + ROW_SOURCES * ROW_PAGE <= ARENA_PHYSICAL &&
               ROW_REPORT_OFFSET + sizeof(struct row_packet) <= ACCU_probe_packet_BYTES,
               "Texture row phase, timing and report storage");

extern const uint32_t accu_rdp_texture_rows_code[], accu_rdp_texture_rows_end[];

static uint32_t row_source_address(unsigned row)
{
    return ROW_SOURCE + row * ROW_PAGE + ROW_PHASE;
}

static volatile uint32_t *row_source(unsigned row)
{
    return (void *)(uintptr_t)(0xa0000000u | row_source_address(row));
}

ROW_CODE_ATTR static void row_seed_sources(void)
{
    for (unsigned row = 0; row < ROW_SOURCES; ++row) {
        volatile uint32_t *const data = row_source(row);
        data[-1] = GUARD;
        data[ROW_SOURCE_WORDS] = GUARD;
        for (unsigned i = 0; i < ROW_SOURCE_WORDS; ++i)
            data[i] = colors[row == ROW_SOURCES - 1];
    }
    sync_bus();
}

ROW_CODE_ATTR static void row_prepare_list(struct row_trial *r)
{
    const unsigned groups = ROW_PREFIX_GROUPS + (r->long_suffix ? ROW_LONG : ROW_SHORT);
    uint32_t *const short_end = arena.list + (ends[ROW_PREFIX_GROUPS + ROW_SHORT] - report.base) / 4;
    short_end[0] = r->long_suffix ? 0xe7000000 : 0xe9000000;
    short_end[1] = 0;
    for (unsigned g = 0; g < GROUPS; ++g) {
        const unsigned source = g >= ROW_PREFIX_GROUPS ? ROW_SOURCES - 1 :
                                r->rotated ? (g + 1) % 3 : 0;
        /* Second qword in the group is SetTextureImage. Only its address
           word changes between histories. The last prefix uses row zero. */
        arena.list[(ends[g] - report.base) / 4 + 3] = row_source_address(source);
    }
    const uint32_t final = ends[groups] + 8;
    const unsigned words = (final - report.base) / 4;
    data_cache_hit_writeback(arena.list, words * 4);
    sync_bus();
    const volatile uint32_t *const list = UncachedAddr(arena.list);
    const unsigned prefix_words = (ends[ROW_PREFIX_GROUPS] - report.base) / 4;
    r->command_hash = hash_words(list, words);
    r->suffix_hash = hash_words(list + prefix_words, words - prefix_words);
    r->canonical_hash = 2166136261u;
    unsigned next_source = (ends[0] - report.base) / 4 + 3;
    unsigned g = 0;
    for (unsigned i = 0; i < words; ++i) {
        uint32_t word = list[i];
        if (i == next_source && g < ROW_PREFIX_GROUPS) {
            const uint32_t expected = row_source_address(r->rotated ? (g + 1) % 3 : 0);
            if (word != expected || list[i - 1] != 0xfd10001f)
                r->failed |= ROW_BAD_BYTES;
            r->changes += word != row_source_address(0);
            word = row_source_address(0);
            ++g;
            next_source = (ends[g] - report.base) / 4 + 3;
        }
        r->canonical_hash = (r->canonical_hash ^ word) * 16777619u;
    }
    if (g != ROW_PREFIX_GROUPS || r->changes != (r->rotated ? 16u : 0u))
        r->failed |= ROW_BAD_BYTES;
    row_live = (struct row_timing){.start = report.base,
        .ends = {ends[0], ends[ROW_PREFIX_GROUPS / 2], ends[ROW_PREFIX_GROUPS], final}};
}

ROW_CODE_ATTR static bool row_video(bool visible)
{
    if (!(vi[0] & 3)) {
        vi[0] = CONTROL;
        sync_bus();
    }
    if (!wait_line(522))
        return false;
    vi[9] = visible ? VISIBLE_H : 0;
    vi[10] = visible ? VISIBLE_V : ROW_EMPTY_V;
    sync_bus();
    return wait_line(0) && wait_line(522);
}

ROW_CODE_ATTR static bool row_finish(struct row_trial *r, struct trial *scratch)
{
    const struct row_timing *const t = &r->timing;
    r->final_start = dp[START];
    r->final_end = dp[END];
    r->final_current = dp[CURRENT];
    r->final_status = dp[STATUS];
    r->raw_mi = *mi;
    ack_dp();
    r->ack = *mi;

    const uint32_t final = t->ends[3];
    if (!t->prefix.hi || !t->fetched.hi || !t->irq.hi || t->current != final ||
        t->prefix.lo > t->prefix.hi || t->prefix.hi > t->fetched.hi ||
        t->fetched.lo > t->fetched.hi || t->irq.lo > t->irq.hi ||
        !(t->raw & MI_DP) || !(r->raw_mi & MI_DP) || (r->ack & (MI_DP | 1)) ||
        r->final_start != report.base || r->final_end != final || r->final_current != final ||
        (r->final_status & (DPC_BUSY | FREEZE))) {
        r->failed |= BAD_DP;
        return false;
    }
    if (t->before_suffix.end != t->ends[2] ||
        t->before_suffix.current < report.base || t->before_suffix.current > t->ends[2] ||
        (t->before_suffix.status & FREEZE) || (t->before_suffix.mi & (MI_DP | 1)))
        r->failed |= BAD_RANGE;
    const uint32_t gates[] = {ROW_FIRST, ROW_BURST, ROW_PREFIX, ROW_SUFFIX};
    for (unsigned i = 0; i < 4; ++i)
        if (t->offers[i].lo < gates[i] || t->offers[i].hi < t->offers[i].lo ||
            t->offers[i].hi - gates[i] > ROW_STEP)
            r->failed |= BAD_SCHEDULE;
    if (t->before_suffix.count.lo < ROW_SUFFIX - ROW_STEP ||
        t->before_suffix.count.hi > t->offers[3].lo)
        r->failed |= BAD_SCHEDULE;

    for (unsigned row = 0; row < ROW_SOURCES; ++row) {
        volatile const uint32_t *const data = row_source(row);
        r->source_errors += data[-1] != GUARD || data[ROW_SOURCE_WORDS] != GUARD;
        for (unsigned i = 0; i < ROW_SOURCE_WORDS; ++i)
            r->source_errors += data[i] != colors[row == ROW_SOURCES - 1];
    }
    if (r->source_errors)
        r->failed |= ROW_BAD_SOURCE;
    scratch->failed = scratch->guard_errors = 0;
    verify_frame(scratch, CLEAR_DEPTH);
    r->failed |= scratch->failed;
    r->color_hash = scratch->color_hash;
    r->depth_hash = scratch->depth_hash;
    r->guard_errors = scratch->guard_errors;
    memcpy(r->pixels, scratch->pixels, sizeof r->pixels);
    memcpy(r->depths, scratch->depths, sizeof r->depths);
    device_state(scratch->after);
    if (!quiet(scratch->after))
        r->failed |= BAD_DEVICE;
    return true;
}

ROW_CODE_ATTR static bool row_run(struct row_trial *r, struct trial *scratch)
{
    row_prepare_list(r);
    device_state(scratch->before);
    if (!quiet(scratch->before) || !row_video(r->visible) || !prime(CLEAR_DEPTH) ||
        !align_launch(scratch, ROW_LINE)) {
        r->failed |= BAD_PRIME | BAD_BEAM | BAD_DEVICE;
        return false;
    }
    row_live.epoch = r->epoch = scratch->epoch;
    r->edge_lo = scratch->edge_lo;
    r->beam_before = scratch->previous_line;
    r->beam = scratch->launch_line;
    if (!r->visible) {
        vi[0] = 0;
        sync_bus();
    }
    r->h_start = vi[9];
    r->v_start = vi[10];
    r->vi_control = vi[0];
    if (r->h_start != (r->visible ? VISIBLE_H : 0) ||
        r->v_start != (r->visible ? VISIBLE_V : ROW_EMPTY_V) ||
        r->vi_control != (r->visible ? CONTROL : 0))
        r->failed |= BAD_BEAM;
    ((void (*)(struct row_timing *))ACCU_SCRATCH(texture_rows_code))(&row_live);
    r->timing = row_live;
    return row_finish(r, scratch);
}

ROW_CODE_ATTR void accu_rdp_texture_rows(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    memset(&row_report, 0, sizeof row_report);
    row_report.h = (struct row_header){
        .magic = ROW_MAGIC, .stride = sizeof(struct row_trial), .trials = ROW_TRIALS,
        .base = bus(arena.list), .color = bus(arena.color + GUARD_COUNT),
        .depth = bus(arena.depth + GUARD_COUNT), .scan = bus(arena.scan),
        .code = (uintptr_t)ACCU_SCRATCH(texture_rows_code),
        .prefix_groups = ROW_PREFIX_GROUPS, .suffix_count = {ROW_SHORT, ROW_LONG},
    };
    for (unsigned i = 0; i < ROW_SOURCES; ++i)
        row_report.h.source[i] = row_source_address(i);
    report.base = row_report.h.base;
    report.color = row_report.h.color;
    report.depth = row_report.h.depth;
    const size_t bytes = (accu_rdp_texture_rows_end - accu_rdp_texture_rows_code) * sizeof(uint32_t);
    if (bytes > ROW_CODE_BYTES) {
        row_report.h.failed = BAD_REGION;
        goto done;
    }
    accu_install_code(ACCU_SCRATCH(texture_rows_code), accu_rdp_texture_rows_code, bytes);
    accu_probe_clear_buffers(&arena, sizeof arena);
    prepare();
    row_seed_sources();

    struct trial scratch = {0};
    const struct row_trial *refs[2] = {0};
    disable_interrupts();
    if (!drain_empty_ai() || !configure_video()) {
        row_report.h.failed = BAD_DEVICE | BAD_BEAM;
    } else {
        dp[STATUS] = 0x15;
        ack_dp();
        for (unsigned i = 0; i < ROW_TRIALS; ++i) {
            struct row_trial *const r = &row_report.rows[i];
            r->visit = i / ROW_ARMS;
            const unsigned arm = (r->visit & 1) ? ROW_ARMS - 1 - i % ROW_ARMS : i % ROW_ARMS;
            r->rotated = arm & 1;
            r->long_suffix = (arm >> 1) & 1;
            r->visible = arm >> 2;
            const bool complete = row_run(r, &scratch);
            if (complete) {
                const struct row_trial *const reference = refs[r->long_suffix];
                if (!reference)
                    refs[r->long_suffix] = r;
                else if (reference->canonical_hash != r->canonical_hash ||
                         reference->suffix_hash != r->suffix_hash ||
                         reference->color_hash != r->color_hash ||
                         reference->depth_hash != r->depth_hash)
                    r->failed |= ROW_BAD_BYTES | BAD_SURFACE;
            }
            row_report.h.failed |= r->failed;
            ++row_report.h.complete;
            if (!complete)
                break;
        }
    }
    enable_interrupts();
done:
    data_cache_hit_writeback(&row_report, sizeof row_report);
    accu_probe_capture(PROBE_ID, &row_report, sizeof row_report);
    accu_exact(result, row_report.h.failed, 0);
}
