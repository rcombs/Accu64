#include "resident_word_overlap_layout.h"

enum {
    RWO_ID = 1592, RWO_MAGIC = 0x52574f31,
    RWO_LW_ALU = 0, RWO_LW_SW, RWO_LW_DEP, RWO_LWC1_ALU, RWO_LWC1_SW, RWO_FORMS,
};
enum {
    RWO_SHARED, RWO_DUPLICATE, RWO_TARGET_BASE, RWO_BASES,
    RWO_FIRST_CROSS_4K = 4, RWO_MATCHED_PLACEMENT_OFFSET = 3,
    RWO_GAPS = 2, RWO_PHASES = 2, RWO_WINDOWS = 2, RWO_VISITS = 2,
};
#define RWO_LOAD_A LRS_DEMAND
#define RWO_LOAD_B 0x801bcfc0u
#define RWO_MAX_DELTA 2760u

struct rwo_placement { uint32_t load, delta; };
static const struct rwo_placement rwo_placements[] = {
    {RWO_LOAD_A, 32}, {RWO_LOAD_A, 124}, {RWO_LOAD_A, 148}, {RWO_LOAD_A, RWO_MAX_DELTA},
    {RWO_LOAD_B, 124}, {RWO_LOAD_B, 148}, {RWO_LOAD_B, RWO_MAX_DELTA},
};
enum {
    RWO_PLACEMENTS = sizeof rwo_placements / sizeof *rwo_placements,
    RWO_CELLS = RWO_WINDOWS * RWO_PLACEMENTS * RWO_BASES * RWO_FORMS * RWO_GAPS * RWO_PHASES,
    RWO_ROWS = RWO_VISITS * RWO_CELLS,
};

struct rwo_trace {
    uint32_t stamp[6], ordered, d_pre[2], d_post[2], i_pre[RWO_I_LINES], i_post[RWO_I_LINES];
    uint32_t int_value, cop_value, target, before_wb, alu_value;
};
struct rwo_live { struct rwo_trace trace; uint32_t saved_tag[2]; };
struct rwo_row {
    uint32_t visit, place, base, form, gap, copies, phase, flags, clocks;
    struct rwo_trace sample;
    uint32_t backing[2];
};
struct rwo_packet {
    uint32_t magic, version, stride, count, complete, flags, elapsed;
    uint32_t code, body, close, scratch, vi_control, vi_h, vi_v, before, after;
    struct rwo_placement placements[RWO_PLACEMENTS];
    struct rwo_row rows[RWO_ROWS];
};

#define RWO_LIVE_STATE (*(struct rwo_live *)ACCU_SCRATCH(load_store_live))
#define RWO_REPORT (*(struct rwo_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(RWO_CODE_BYTES <= ACCU_load_store_code_BYTES && RWO_LIVE_BYTES <= ACCU_load_store_live_BYTES &&
               RWO_LOAD_A >= DATA_BASE && RWO_LOAD_A < RWO_LOAD_B &&
               RWO_LOAD_B + RWO_MAX_DELTA + 16 <= DATA_END &&
               (RWO_LOAD_B & D_INDEX) + RWO_MAX_DELTA + 16 <= (LRS_LIVE & D_INDEX) &&
               (RWO_LOAD_A & 31) == 0 && (RWO_LOAD_B & 31) == 0 &&
               RWO_FIRST_I_LINE + 32 * RWO_I_LINES >= RWO_CLOSE_OFF + 32 &&
               offsetof(struct rwo_trace, d_pre) == RWO_DPRE &&
               offsetof(struct rwo_trace, i_pre) == RWO_IPRE &&
               offsetof(struct rwo_trace, i_post) == RWO_IPOST &&
               offsetof(struct rwo_trace, int_value) == RWO_INT_VALUE &&
               offsetof(struct rwo_trace, target) == RWO_TARGET &&
               offsetof(struct rwo_trace, alu_value) == RWO_ALU_VALUE &&
               offsetof(struct rwo_live, saved_tag) == RWO_SAVED_TAG &&
               sizeof RWO_LIVE_STATE == RWO_LIVE_BYTES &&
               sizeof(struct rwo_row) == 148 && offsetof(struct rwo_packet, rows) == 120 &&
               sizeof RWO_REPORT + 64 <= ACCU_probe_packet_BYTES, "RWO1 fixed code, operands and report");

extern const uint32_t rwo_image[], rwo_end[];

static unsigned rwo_index(const struct rwo_row *r, unsigned place, unsigned base, unsigned form)
{
    const unsigned window = r->copies != 1;
    const unsigned cell = (((window * RWO_PLACEMENTS + place) * RWO_BASES + base) *
                            RWO_FORMS + form) * RWO_GAPS + r->gap;
    const unsigned ordinal = cell * RWO_PHASES + r->phase;
    return r->visit * RWO_CELLS + (r->visit ? RWO_CELLS - 1 - ordinal : ordinal);
}

static void rwo_select(struct rwo_row *r, unsigned visit, unsigned cell)
{
    r->visit = visit;
    r->phase = cell % RWO_PHASES;
    cell /= RWO_PHASES;
    r->gap = cell % RWO_GAPS;
    cell /= RWO_GAPS;
    r->form = cell % RWO_FORMS;
    cell /= RWO_FORMS;
    r->base = cell % RWO_BASES;
    cell /= RWO_BASES;
    r->place = cell % RWO_PLACEMENTS;
    r->copies = cell / RWO_PLACEMENTS ? RWO_COPIES : 1;
    r->flags = r->clocks = 0;
}

static bool rwo_alu(unsigned form)
{
    return form == RWO_LW_ALU || form == RWO_LWC1_ALU;
}

static void rwo_install_slots(const struct rwo_row *r, unsigned delta)
{
    const uint32_t lead = r->form >= RWO_LWC1_ALU ? 0xc4840000u : 0x8c880000u; /* LWC1 f4 or LW t0. */
    const unsigned rs = r->base == RWO_SHARED ? 4 : 6;
    const unsigned rt = r->form == RWO_LW_DEP ? 8 : 2;
    const unsigned displacement = r->base == RWO_TARGET_BASE ? 0 : delta;
    const uint32_t use = rwo_alu(r->form) ? 0x00405025u : 0xac000000u | (rs << 21) | (rt << 16) | displacement;
    volatile uint32_t *const target = UncachedAddr((void *)(LRS_CODE + RWO_BODY_OFF));
    for (unsigned i = 0; i < RWO_COPIES; ++i) {
        const bool pair = i < r->copies;
        target[RWO_PAIR_SLOTS * i] = pair ? lead : 0;
        target[RWO_PAIR_SLOTS * i + 1] = pair && !r->gap ? use : 0;
        target[RWO_PAIR_SLOTS * i + 2] = pair && r->gap ? use : 0;
        target[RWO_PAIR_SLOTS * i + 3] = 0;
    }
    __asm__ volatile("sync" ::: "memory");
    inst_cache_hit_invalidate((void *)(LRS_CODE + RWO_BODY_OFF), RWO_SLOTS * 4);
}

static uint32_t rwo_word(unsigned line, unsigned word, unsigned active)
{
    if (word == active)
        return line ? RWO_OLD_WORD : RWO_LOAD_WORD;
    return (line ? 0xba87f113u : 0x721cdf80u) ^ (0x01010101u * word);
}

static void rwo_prepare(uint32_t load, uint32_t target)
{
    const uint32_t addresses[] = {load, target};
    for (unsigned line = 0; line < 2; ++line) {
        const uint32_t address = addresses[line];
        void *const cache_line = (void *)(uintptr_t)(address & ~15u);
        data_cache_hit_writeback_invalidate(cache_line, 16);
        volatile uint32_t *const words = UncachedAddr(cache_line);
        for (unsigned word = 0; word < 4; ++word)
            words[word] = rwo_word(line, word, (address & 15u) / 4);
    }
    __asm__ volatile("sync" ::: "memory");
}

/* Inspect RAM independently of the cached view. A resident dirty word and its
 * backing address can legitimately contain different values. */
static unsigned rwo_check_backing(struct rwo_row *r, uint32_t load, uint32_t target)
{
    const uint32_t addresses[] = {load, target};
    unsigned flags = 0;
    for (unsigned line = 0; line < 2; ++line) {
        const uint32_t address = addresses[line];
        void *const cache_line = (void *)(uintptr_t)(address & ~15u);
        data_cache_hit_writeback_invalidate(cache_line, 16);
        __asm__ volatile("sync" ::: "memory");

        const volatile uint32_t *const words = UncachedAddr(cache_line);
        const unsigned active = (address & 15u) / 4;
        for (unsigned word = 0; word < 4; ++word) {
            const uint32_t expected = line && word == active && !rwo_alu(r->form) ?
                                      RWO_LOAD_WORD : rwo_word(line, word, active);
            const uint32_t value = words[word];
            if (word == active)
                r->backing[line] = value;
            if (value != expected)
                flags |= BAD_DATA;
        }
    }
    return flags;
}

static unsigned rwo_check(struct rwo_row *r, uint32_t load, uint32_t target)
{
    const struct rwo_trace *const s = &r->sample;
    unsigned flags = 0;
    const bool cop1 = r->form >= RWO_LWC1_ALU;
    if (s->int_value != (cop1 ? RWO_SENTINEL : RWO_LOAD_WORD) ||
        s->cop_value != (cop1 ? RWO_LOAD_WORD : RWO_SENTINEL) ||
        s->alu_value != (rwo_alu(r->form) ? RWO_LOAD_WORD : RWO_SENTINEL) ||
        s->target != target || s->before_wb != RWO_OLD_WORD)
        flags |= BAD_DATA;

    for (unsigned i = 0; i < RWO_I_LINES; ++i) {
        const uintptr_t address = LRS_CODE + RWO_FIRST_I_LINE + 32 * i;
        if (!tag_is(s->i_pre[i], address, 0x80) || !tag_is(s->i_post[i], address, 0x80))
            flags |= BAD_TAG;
    }
    const uint32_t addresses[] = {load, target};
    for (unsigned i = 0; i < 2; ++i)
        if (!tag_is(s->d_pre[i], addresses[i], 0xc0) || !tag_is(s->d_post[i], addresses[i], 0xc0))
            flags |= BAD_TAG;

    const uint32_t half = s->stamp[1] - s->stamp[0] - 1;
    if (!accu_count_phase_cycles(s->stamp, &r->clocks) ||
        (2 * (s->stamp[2] % 3) + half) % 6 != r->phase ||
        s->ordered - s->stamp[5] > 64)
        flags |= BAD_CLOCK;
    return flags | rwo_check_backing(r, load, target);
}

static void rwo_score(struct accu_result *result)
{
    /* VR4300 §3.2.1, §4.4/figures 4-9 and 4-10, and §4.6.5/7 predict
       no interlock for independent hits here. An immediate integer
       store-data dependency costs one clock per pair. A runway NOP
       after each SW excludes the SW-to-next-LW cache interlock. */
    for (unsigned i = 0; i < RWO_ROWS; ++i) {
        const struct rwo_row *const r = &RWO_REPORT.rows[i];
        const int32_t extra = r->form == RWO_LW_DEP && !r->gap ? r->copies : 0;
        const int32_t expected = RWO_BASE_CLOCKS + extra;
        accu_timing_check(result, r->clocks, expected, expected);
        if (!rwo_alu(r->form)) {
            const unsigned form = r->form == RWO_LWC1_SW ? RWO_LWC1_ALU : RWO_LW_ALU;
            const struct rwo_row *const alu = &RWO_REPORT.rows[rwo_index(r, r->place, r->base, form)];
            accu_timing_check(result, (int32_t)r->clocks - (int32_t)alu->clocks, extra, extra);
            const struct rwo_row *const shared = &RWO_REPORT.rows[rwo_index(r, r->place, RWO_SHARED, r->form)];
            if (r->base != RWO_SHARED)
                accu_timing_check(result, (int32_t)r->clocks - (int32_t)shared->clocks, 0, 0);
            if (r->place >= RWO_FIRST_CROSS_4K) {
                const unsigned anchor = r->place - RWO_MATCHED_PLACEMENT_OFFSET;
                const struct rwo_row *const placed = &RWO_REPORT.rows[rwo_index(r, anchor, r->base, r->form)];
                accu_timing_check(result, (int32_t)r->clocks - (int32_t)placed->clocks, 0, 0);
            }
        }
    }
}

static void rwo_capture(struct accu_result *result)
{
    (void)result;
    RWO_REPORT.elapsed = TICKS_READ() - RWO_REPORT.elapsed;
    accu_probe_capture(RWO_ID, &RWO_REPORT, offsetof(struct rwo_packet, rows) +
                       RWO_REPORT.complete * sizeof(struct rwo_row));
}

static void rwo_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&RWO_REPORT, 0, offsetof(struct rwo_packet, rows));
    RWO_REPORT.magic = RWO_MAGIC;
    RWO_REPORT.version = 1;
    RWO_REPORT.stride = sizeof(struct rwo_row);
    RWO_REPORT.count = RWO_ROWS;
    RWO_REPORT.elapsed = start;
    RWO_REPORT.code = LRS_CODE;
    RWO_REPORT.body = LRS_CODE + RWO_BODY_OFF;
    RWO_REPORT.close = LRS_CODE + RWO_CLOSE_OFF;
    RWO_REPORT.scratch = LRS_LIVE;

    memcpy(RWO_REPORT.placements, rwo_placements, sizeof rwo_placements);
    C0_WRITE_STATUS((C0_STATUS() | 0x24000000u) & ~1u);
    accu_probe_save_video();
    accu_on_cleanup(accu_probe_restore_video);
    accu_after_cleanup(rwo_capture);
    const bool quiet = accu_probe_quiet_ntsc_video();
    RWO_REPORT.vi_control = vi[0];
    RWO_REPORT.vi_h = vi[9];
    RWO_REPORT.vi_v = vi[10];
    RWO_REPORT.before = accu_refresh_devices_busy();

    if (!quiet || RWO_REPORT.vi_control || RWO_REPORT.vi_h || RWO_REPORT.vi_v != 0x03ff0000 ||
        RWO_REPORT.before || 4 * (rwo_end - rwo_image) != RWO_CODE_BYTES) {
        RWO_REPORT.flags = BAD_SETUP;
    } else {
        accu_install_code((void *)LRS_CODE, rwo_image, RWO_CODE_BYTES);
        unsigned previous = RWO_CELLS;
        for (unsigned visit = 0; visit < RWO_VISITS; ++visit)
            for (unsigned i = 0; i < RWO_CELLS; ++i) {
                const unsigned cell = visit ? RWO_CELLS - 1 - i : i;
                struct rwo_row *const r = &RWO_REPORT.rows[RWO_REPORT.complete++];
                rwo_select(r, visit, cell);
                const struct rwo_placement p = rwo_placements[r->place];
                const uint32_t target = p.load + p.delta;
                if (previous != cell / RWO_PHASES) {
                    rwo_install_slots(r, p.delta);
                    previous = cell / RWO_PHASES;
                }
                const uint32_t base = r->base == RWO_TARGET_BASE ? target : p.load;
                rwo_prepare(p.load, target);
                RWO_LIVE_STATE.trace.target = target;
                ((void (*)(uint32_t, struct rwo_live *, uint32_t, unsigned))LRS_CODE)
                    (p.load, &RWO_LIVE_STATE, base, r->phase);
                r->sample = RWO_LIVE_STATE.trace;
                r->flags = rwo_check(r, p.load, target);
                RWO_REPORT.flags |= r->flags;
            }
        RWO_REPORT.after = accu_refresh_devices_busy();

        if (RWO_REPORT.after)
            RWO_REPORT.flags |= BAD_DEVICE;
    }
    accu_exact(result, RWO_REPORT.flags, 0);
    if (!RWO_REPORT.flags)
        rwo_score(result);
}
