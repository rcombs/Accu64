#include "cache_row_age.h"
#include "probe_devices.h"
#include "scratch_code.h"

#define ROW_LATE(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.3.cache_row_age." #name)))
#define ROW_DATA __attribute__((section(".rodata.accu64.after_scopes.final.3.cache_row_age")))

enum {
    ROW_MAGIC = 0x52415031, ROW_REFS = 2, ROW_GAPS = 6, ROW_CASES = 7,
    ROW_LEAD = 768, ROW_BASE_LINE = FIRST_LINE, ROW_TAG_MASK = 0xffffff80,
    ROW_TAG_VALID = 0x80, ROW_XOR = 0x5e37, ROW_BAD_PAIR = 64,
    ROW_VICTIM = 0x180, ROW_FETCH = 0x2180, ROW_SAME = 0x2300, ROW_OTHER = 0x4300, ROW_OLD = 0x300,
};
enum { PRE_UNCACHED, PRE_CLEAN, PRE_DIRTY };
enum { UNCACHED_SAME, UNCACHED_OTHER, CLEAN_SAME, CLEAN_OTHER, DIRTY_SAME, DIRTY_OTHER, DIRTY_OLD };
enum { LINE_VICTIM, LINE_FETCH, LINE_SAME, LINE_OTHER, LINE_OLD, ROW_LINES };

static const uint32_t row_offsets[ROW_LINES] ROW_DATA = {ROW_VICTIM, ROW_FETCH, ROW_SAME, ROW_OTHER, ROW_OLD};
static const uint32_t row_gaps[ROW_GAPS] ROW_DATA = {24, 64, 90, 105, 160, 192};
static const struct row_case {
    uint8_t predecessor, line;
} row_cases[ROW_CASES] ROW_DATA = {
    [UNCACHED_SAME] = {PRE_UNCACHED, LINE_SAME}, [UNCACHED_OTHER] = {PRE_UNCACHED, LINE_OTHER},
    [CLEAN_SAME] = {PRE_CLEAN, LINE_SAME}, [CLEAN_OTHER] = {PRE_CLEAN, LINE_OTHER},
    [DIRTY_SAME] = {PRE_DIRTY, LINE_SAME}, [DIRTY_OTHER] = {PRE_DIRTY, LINE_OTHER},
    [DIRTY_OLD] = {PRE_DIRTY, LINE_OLD},
};

struct row_window {
    uint32_t predecessor, demand, trigger, spacing, pre_tag, demand_tag;
    uint32_t pre_open, pre_close, demand_open, demand_close, pre_value, demand_value;
    uint32_t pre_tag_after, demand_tag_after, pre_adjacent, demand_adjacent, pre_closing, demand_closing;
};
struct row_trial {
    struct row_window timed;
    struct edge beam;
    struct sound before, after;
    struct bracket gate, vi_stop;
    uint32_t vi_control;
    uint32_t ri_before, ri_during, ri_leave, ri_after, backing_before, backing_after;
    uint32_t devices_before[DEVICES], devices_after[DEVICES];
    uint32_t sequence, flags;
};
struct row_report {
    uint32_t magic, version, ready, failed, completed, arena, code, stack, vi[VI_REGS], ri_initial, ri_final;
    struct row_trial trials[VISITS][ROW_REFS][ROW_GAPS][ROW_CASES];
};
#define row_packet (*(struct row_report *)ACCU_SCRATCH(probe_packet))
#define row_live (*(struct row_window *)ACCU_SCRATCH(row_age_stack))
#define row_arena ACCU_SCRATCH_ARRAY(cache_probe_arena, uint32_t)

_Static_assert(sizeof(struct row_window) == ROW_WINDOW_SIZE &&
               offsetof(struct row_window, pre_open) == ROW_PRE_OPEN &&
               offsetof(struct row_window, demand_closing) == ROW_DEMAND_CLOSING &&
               sizeof row_live <= ACCU_row_age_stack_BYTES && sizeof row_packet <= ACCU_probe_packet_BYTES &&
               sizeof(struct row_trial) <= ACCU_row_age_trial_BYTES,
               "RAP1 wire and scratch bounds");
_Static_assert(sizeof(struct row_trial) == 228 && offsetof(struct row_report, trials) == 96,
               "RAP1 wire size");
_Static_assert(ROW_FETCH / 2048 == ROW_SAME / 2048 && ROW_VICTIM / 2048 == ROW_OLD / 2048 &&
               ROW_OTHER / 2048 != ROW_FETCH / 2048 && ROW_OTHER / 2048 != ROW_VICTIM / 2048 &&
               (ROW_VICTIM & 0x1fff) == (ROW_FETCH & 0x1fff) &&
               (ROW_SAME & 0x1fff) == (ROW_OTHER & 0x1fff) && (ROW_SAME & 0x1fff) == ROW_OLD &&
               (ACCU_row_age_stack_OFFSET & 0x1fff) > ROW_OLD,
               "Reciprocal pages and disjoint stack indices");

extern const uint32_t accu_cache_row_age_work[], accu_cache_row_age_work_end[];

static inline uint32_t *row_line(unsigned line)
{
    return row_arena + row_offsets[line] / sizeof(uint32_t);
}

ROW_LATE(setup) static uint32_t row_prepare(bool dirty)
{
    uint32_t *const victim = row_line(LINE_VICTIM);
    uint32_t *const demand = row_line(LINE_SAME);
    __asm__ volatile("cache 0x01,0(%0); cache 0x01,0(%1); sync" :: "r"(victim), "r"(demand) : "memory");
    for (unsigned l = 0; l < ROW_LINES; ++l) {
        volatile uint32_t *const ram = UncachedAddr(row_line(l));
        for (unsigned i = 0; i < 4; ++i)
            ram[i] = payload((uintptr_t)row_line(l), i);
    }
    sync_bus();
    if (dirty)
        ((volatile uint32_t *)victim)[2] = OLD_WORD;
    return ((volatile const uint32_t *)UncachedAddr(victim))[2];
}

ROW_LATE(data) static unsigned row_data(const struct row_trial *r, bool uncached, bool dirty)
{
    const struct row_window *const t = &r->timed;
    unsigned errors = t->pre_value != (payload(t->predecessor, 0) ^ ROW_XOR) ||
                      t->demand_value != (payload(t->demand, 0) ^ ROW_XOR);
    /* The physical Index Load Tag result has both state bits set after
       an ordinary refill. Dirty backing is checked independently. */
    errors += dirty ? (t->pre_tag & ROW_TAG_MASK) != valid_tag((uintptr_t)row_line(LINE_VICTIM))
                    : !!(t->pre_tag & ROW_TAG_VALID);
    errors += uncached ? !!(t->pre_tag_after & ROW_TAG_VALID) :
                         (t->pre_tag_after & ROW_TAG_MASK) != valid_tag(t->predecessor);
    errors += !!(t->demand_tag & ROW_TAG_VALID) ||
              (t->demand_tag_after & ROW_TAG_MASK) != valid_tag(t->demand);
    errors += r->backing_before != payload((uintptr_t)row_line(LINE_VICTIM), 2);
    errors += r->backing_after != (dirty ? OLD_WORD : r->backing_before);
    for (unsigned l = 0; l < ROW_LINES; ++l) {
        volatile const uint32_t *const ram = UncachedAddr(row_line(l));
        for (unsigned i = 0; i < 4; ++i)
            errors += ram[i] != (l == LINE_VICTIM && i == 2 && dirty ? OLD_WORD : payload((uintptr_t)row_line(l), i));
    }
    return errors ? BAD_DATA : 0;
}

ROW_LATE(trial) static unsigned row_trial(struct row_trial *r, unsigned kind, unsigned gap, bool pause,
                                          size_t length)
{
    const bool dirty = row_cases[kind].predecessor == PRE_DIRTY;
    const bool uncached = row_cases[kind].predecessor == PRE_UNCACHED;
    uint32_t *const primary = row_line(LINE_FETCH);
    /* Run one empty field to align the NTSC beam, then stop VI before
       the scored requests. A stopped VI is allowed to hold CURRENT at 0. */
    vi[0] = VI_MODE;
    sync_bus();
    r->backing_before = row_prepare(dirty);
    row_live.predecessor = (uintptr_t)(uncached ? UncachedAddr(primary) : primary);
    row_live.demand = (uintptr_t)row_line(row_cases[kind].line);
    row_live.spacing = gap;
    r->before = sample();
    devices(r->devices_before);
    if (!quiet(r->devices_before) || !store_audio_matches(&r->before, false) || (r->before.mi & 0x37))
        return BAD_DEVICE;
    if (!wait_line(522) || !beam_first_anchor(&r->beam, ROW_BASE_LINE))
        return BAD_VIDEO;
    r->vi_stop.lo = TICKS_READ();
    vi[0] = 0;
    sync_bus();
    r->vi_stop.hi = TICKS_READ();
    r->vi_control = vi[0];
    if (r->vi_control)
        return BAD_VIDEO;
    row_live.trigger = r->beam.count.hi + ROW_LEAD;
    for (size_t offset = 0; offset < length; offset += 32)
        __asm__ volatile("cache 0x14,0(%0)" :: "r"(code_area + offset) : "memory");
    const uint32_t before = refresh_read(RI_REFRESH);
    if (!(before & RI_ENABLE))
        return BAD_REFRESH;
    r->gate.lo = TICKS_READ();
    if (pause) {
        guard->armed = before;
        refresh_write(RI_REFRESH, before & ~RI_ENABLE);
    }
    wait_gate(TICKS_READ(), TICKS_FROM_US(2));
    const uint32_t during = refresh_read(RI_REFRESH);
    const bool acquired = !!(during & RI_ENABLE) == !pause;
    if (acquired)
        ((void (*)(struct row_window *))(uintptr_t)code_area)(&row_live);

    const uint32_t leave = refresh_read(RI_REFRESH);
    restore_gate();
    const uint32_t restored = TICKS_READ();
    r->gate.hi = restored;
    r->ri_before = before;
    r->ri_during = during;
    r->ri_leave = leave;
    r->ri_after = refresh_read(RI_REFRESH);
    r->after = sample();
    devices(r->devices_after);
    if (pause)
        wait_gate(restored, TICKS_FROM_MS(45));
    if (!acquired || restored - r->gate.lo >= TICKS_FROM_US(125) ||
        ((before ^ during) & ~(RI_ENABLE | RI_BANK)) || ((during ^ leave) & ~RI_BANK) ||
        ((before ^ r->ri_after) & ~RI_BANK))
        return BAD_REFRESH;

    r->timed = row_live;
    /* Backing is deliberately read after both Count brackets and
       restoration. This is an ordered data guard, not a writeback clock. */
    sync_bus();
    r->backing_after = ((volatile const uint32_t *)UncachedAddr(row_line(LINE_VICTIM)))[2];
    unsigned failed = row_data(r, uncached, dirty);
    if (!quiet(r->devices_after) || !store_audio_matches(&r->after, false) || (r->after.mi & 0x37))
        failed |= BAD_DEVICE;
    const struct row_window *const t = &r->timed;
    const int32_t age_error = (int32_t)(t->demand_open - t->pre_close - gap);
    if ((!accu_timing_at_most(r->beam.count.hi - r->beam.count.lo, (160) - 1) ||
         !accu_timing_at_most(r->vi_stop.hi - r->vi_stop.lo, (160) - 1) ||
         !accu_timing_at_most(t->pre_open - r->vi_stop.hi, (ROW_LEAD + 16) - 1) ||
         !accu_timing_at_most(t->pre_open - t->trigger, (16) - 1) ||
         !accu_timing_at_most(t->pre_close - t->pre_open, (256) - 1) ||
         !accu_timing_at_most(t->demand_close - t->demand_open, (256) - 1) || !accu_timing_at_least(age_error, -2) ||
         !accu_timing_at_most(age_error, 4) || !accu_timing_at_most(t->pre_open - t->pre_adjacent, 1) ||
         !accu_timing_at_most(t->pre_closing - t->pre_close, 1) ||
         !accu_timing_at_most(t->demand_open - t->demand_adjacent, 1) ||
         !accu_timing_at_most(t->demand_closing - t->demand_close, 1)))
        failed |= BAD_TIMING;
    return failed;
}

static bool row_overlap(const struct row_trial *a, const struct row_trial *b, uint32_t x, uint32_t y)
{
    return x - a->beam.count.hi <= y - b->beam.count.lo &&
           y - b->beam.count.hi <= x - a->beam.count.lo;
}

ROW_LATE(score) static int32_t row_discriminator(void)
{
    /* Score the endpoints. Keep the intermediate ages and enabled
       refresh as independently reportable signed observations. */
    static const uint8_t faster[] ROW_DATA = {UNCACHED_SAME, CLEAN_SAME, DIRTY_OLD, DIRTY_OLD};
    static const uint8_t slower[] ROW_DATA = {UNCACHED_OTHER, CLEAN_OTHER, DIRTY_SAME, DIRTY_OTHER};
    int32_t minimum = INT32_MAX;
    for (unsigned end = 0; end < 2; ++end) {
        const unsigned gap = end ? ROW_GAPS - 1 : 0;
        for (unsigned comparison = 0; comparison < sizeof faster; ++comparison) {
            bool matched = false;
            for (unsigned visit = 0; visit < VISITS; ++visit) {
                const struct row_trial *const a = &row_packet.trials[visit][0][gap][faster[comparison]];
                const struct row_trial *const b = &row_packet.trials[visit][0][gap][slower[comparison]];
                const struct row_window *const x = &a->timed, *const y = &b->timed;
                const int32_t age_delta = (int32_t)((x->demand_open - x->pre_close) -
                                                   (y->demand_open - y->pre_close));
                if (age_delta < -2 || age_delta > 2 || !row_overlap(a, b, x->pre_open, y->pre_open) ||
                    !row_overlap(a, b, x->demand_open, y->demand_open))
                    continue;
                matched = true;
                const int32_t difference = (int32_t)((y->demand_close - y->demand_open) -
                                                      (x->demand_close - x->demand_open));
                if (difference < minimum)
                    minimum = difference;
            }
            if (!matched)
                return INT32_MIN;
        }
    }
    return minimum;
}

ROW_LATE(scope) static void row_age_scope(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() <= ACCU_BASE_RAM_BYTES) {
        accu_skip(result, 1);
        return;
    }
    if (!accu_cache_probe_claim(result))
        return;
    memset(&row_packet, 0, sizeof row_packet);
    row_packet.magic = ROW_MAGIC;
    row_packet.version = 1;
    row_packet.arena = PhysicalAddr(row_arena);
    row_packet.code = (uintptr_t)code_area;
    row_packet.stack = (uintptr_t)&row_live;
    row_packet.ri_initial = refresh_read(RI_REFRESH);
    if (!(row_packet.ri_initial & RI_ENABLE)) {
        row_packet.failed = BAD_REFRESH;
        goto export;
    }
    guard->armed = 0;
    guard->previous = register_exception_handler(gate_fault);
    accu_after_cleanup(release_gate);
    const size_t bytes = (accu_cache_row_age_work_end - accu_cache_row_age_work) * sizeof(uint32_t);
    if (bytes > sizeof code_area || !drain_audio() || !accu_probe_quiet_ntsc_video()) {
        row_packet.failed = BAD_VIDEO;
        goto export;
    }
    vi[1] = PhysicalAddr(scan_buffer);
    vi[2] = 320;
    vi[3] = 1023;
    vi[11] = 0x000e0204;
    vi[12] = 512;
    vi[13] = 1024;
    ai[AI_CONTROL] = 0;
    ai[AI_STATUS] = 0;
    sync_bus();
    for (unsigned i = 0; i < VI_REGS; ++i)
        row_packet.vi[i] = vi[i];
    if (row_packet.vi[0] || row_packet.vi[9] || row_packet.vi[10] != V_EMPTY) {
        row_packet.failed = BAD_VIDEO;
        goto export;
    }
    accu_install_code(code_area, accu_cache_row_age_work, bytes);
    for (unsigned visit = 0; visit < VISITS; ++visit) {
        for (unsigned step = 0; step < ROW_REFS * ROW_GAPS * ROW_CASES; ++step) {
            const unsigned arm = visit ? ROW_REFS * ROW_GAPS * ROW_CASES - 1 - step : step;
            const unsigned kind = arm % ROW_CASES, gap = arm / ROW_CASES % ROW_GAPS;
            const unsigned active = arm / (ROW_CASES * ROW_GAPS);
            struct row_trial *const r = (void *)ACCU_SCRATCH(row_age_trial);
            memset(r, 0, sizeof *r);
            r->flags = row_trial(r, kind, row_gaps[gap], !active, bytes);
            r->sequence = ++row_packet.completed;
            row_packet.trials[visit][active][gap][kind] = *r;
            row_packet.failed |= r->flags;
            if (r->flags & (BAD_REFRESH | BAD_VIDEO))
                goto export;
        }
    }
export:
    row_packet.ri_final = refresh_read(RI_REFRESH);
    if ((row_packet.ri_initial ^ row_packet.ri_final) & ~RI_BANK)
        row_packet.failed |= BAD_REFRESH;
    const int32_t contrast = (row_packet.failed & ~(uint32_t)BAD_TIMING) ? INT32_MIN : row_discriminator();
    if (!(row_packet.failed & ~(uint32_t)BAD_TIMING) && contrast == INT32_MIN)
        row_packet.failed |= ROW_BAD_PAIR;
    row_packet.ready = 1;
    data_cache_hit_writeback(&row_packet, sizeof row_packet);
    accu_probe_capture(CACHE_VICTIM_SHORT, &row_packet, sizeof row_packet);
    accu_exact_scored(result, row_packet.failed, BAD_TIMING);
    if (!(row_packet.failed & ~(uint32_t)BAD_TIMING))
        accu_timing_check(result, contrast, 2, INT32_MAX);
}
