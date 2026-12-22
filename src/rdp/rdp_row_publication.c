#define ACCU64_TEXTURED_Z_MODE
#include "rdp_second_yield_textured.inc"
#include "memory/memory_map.h"

enum {
    ROW_MAGIC = 0x52575031, /* RWP1 */
    ROW_PREFIX_GROUPS = HALF_GROUPS, ROW_BYTES = ROW_PREFIX_GROUPS * GROUP_WORDS * 4,
    ROW_PREFIX = 0, ROW_SINGLE_SECOND, ROW_SINGLE_THIRD, ROW_STREAMS = 3,
    ROW_CONTROL = 0, ROW_FORWARD, ROW_REVERSE, ROW_OBSERVERS,
    ROW_ARMS = ROW_STREAMS * 2 * ROW_OBSERVERS, ROW_TRIALS = VISITS * ROW_ARMS,
    ROW_TAPS = 3, ROW_ISSUE = 640, ROW_STEP = 256,
    ROW_KEEP = 64, ROW_SAMPLES = 1536, ROW_LIVE_BASE = 0x500000,
    ROW_PIPE_BUSY = 0x20, ROW_COLOR = 0xb801, ROW_MODE = 0x00442478,
    ROW_DATA = 4, ROW_ORDER = 8, ROW_DP = 16, ROW_TRACE = 32, ROW_MATCHED_WRITE = 64,
};

struct row_state {
    struct bracket count;
    uint32_t current, status, mi;
};

struct row_read {
    uint32_t open, depth_end, color_end, depth, color;
};

struct row_snapshot {
    struct row_state before, after;
    struct row_read tap[ROW_TAPS];
};

struct row_trial {
    uint32_t visit, stream, visible, observer, failed, observed, kept;
    uint32_t epoch, previous_line, new_line, color, depth, origin, origin_after, h_start, h_after;
    struct bracket beam, issue, raw_irq, terminal, ack;
    uint32_t final_start, final_end, final_current, final_status, final_mi, sp_after, mi_after_ack;
    uint32_t list_hash, texture_hash, color_hash, depth_hash, guard_errors;
    uint32_t final_color[ROW_TAPS], final_depth[ROW_TAPS];
    struct row_snapshot samples[ROW_KEEP];
};

struct row_publication_packet {
    uint32_t magic, version, completed, failed, stride, total;
    uint32_t start, end, mode, scan, cmd_end[ROW_TAPS], rows[ROW_TAPS], x;
    struct row_trial trials[ROW_TRIALS];
};

#define row_packet (*(struct row_publication_packet *)ACCU_SCRATCH(probe_packet))
#define row_live ((struct row_snapshot *)(uintptr_t)(0x80000000u | ROW_LIVE_BASE))
_Static_assert(sizeof(struct row_snapshot) == 100 && offsetof(struct row_trial, samples) == 176 &&
               offsetof(struct row_publication_packet, trials) == 68, "Row publication packet layout");
_Static_assert(sizeof(row_packet) <= ACCU_probe_packet_BYTES, "Row trace fits mailbox");
_Static_assert(ARENA_BASE + sizeof arena <= ROW_LIVE_BASE &&
               ROW_LIVE_BASE + sizeof(*row_live) * ROW_SAMPLES <= 0x57f000,
               "Live samples placed between original arena and tile");

static const unsigned tap_rows[ROW_TAPS] = {10, 22, 59};

static void row_lists(unsigned stream)
{
    draw_lobe(UPPER, false, 0, ROW_PREFIX_GROUPS, true);
    if (stream != ROW_PREFIX)
        for (unsigned i = 0; i < ROW_PREFIX_GROUPS; ++i)
            if (i != stream)
                memset(UPPER + i * GROUP_WORDS, 0, GROUP_WORDS * sizeof(*UPPER));
    /* Keep the first offer's extent. Its final padded qword becomes an
       independent completion witness with no lower range or RSP offers. */
    UPPER[ROW_BYTES / 4 - 2] = 0xe9000000;
    data_cache_hit_writeback(UPPER, ROW_BYTES);
    fence();
}

static inline struct row_state row_state(uint32_t epoch)
{
    struct row_state snap;
    snap.count.lo = TICKS_READ() - epoch;
    snap.current = dp[CURRENT];
    snap.status = dp[STATUS];
    snap.mi = *mi;
    snap.count.hi = TICKS_READ() - epoch;
    return snap;
}

static inline void read_row(struct row_read *r, uint32_t epoch, volatile const uint16_t *z,
                            volatile const uint16_t *c)
{
    uint32_t a, b, e, depth, color;
    __asm__ volatile(
        ".set push\n.set noreorder\n"
        "mfc0 %[a],$9\n lhu %[depth],0(%[z])\n"
        "mfc0 %[b],$9\n lhu %[color],0(%[c])\n mfc0 %[e],$9\n"
        ".set pop"
        : [a] "=&r"(a), [b] "=&r"(b), [e] "=&r"(e), [depth] "=&r"(depth), [color] "=&r"(color)
        : [z] "r"(z), [c] "r"(c) : "memory");
    *r = (struct row_read){a - epoch, b - epoch, e - epoch, depth, color};
}

static __attribute__((noipa)) void row_capture(struct row_trial *r)
{
    volatile const uint16_t *const z = surface(r->depth) + GUARDS + 40;
    volatile const uint16_t *const c = surface(r->color) + GUARDS + 40;
    const uint32_t epoch = r->epoch;
    uint32_t due = ROW_ISSUE;
    while (TICKS_READ() - epoch < due) {}
    r->issue.lo = TICKS_READ() - epoch;
    dp[START] = row_packet.start;
    dp[END] = row_packet.end;
    fence();
    r->issue.hi = TICKS_READ() - epoch;
    for (unsigned i = 0; i < ROW_SAMPLES; ++i) {
        while (TICKS_READ() - epoch < due) {}
        struct row_snapshot *const s = &row_live[i];
        s->before = row_state(epoch);
        for (unsigned step = 0; step < ROW_TAPS; ++step) {
            const unsigned tap = r->observer == ROW_REVERSE ? ROW_TAPS - 1 - step : step;
            const unsigned offset = tap_rows[tap] * WIDTH;
            if (r->observer == ROW_CONTROL)
                s->tap[tap] = (struct row_read){0};
            else
                read_row(&s->tap[tap], epoch, z + offset, c + offset);
        }
        s->after = row_state(epoch);
        r->observed = i + 1;
        if (s->after.mi & MI_DP)
            break;
        due += ROW_STEP;
    }
}

static inline unsigned row_thresholds(const struct row_snapshot *s)
{
    const uint32_t start = row_packet.start;
    const uint32_t current = s->after.current;
    unsigned flags = 0;
    for (unsigned i = 0; i < ROW_TAPS; ++i)
        if (current >= row_packet.cmd_end[i])
            flags |= 1u << i;
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t cut = start + (i ? 800 : 640);
        if (s->before.current == cut && current == cut && !((s->before.mi | s->after.mi) & MI_DP))
            flags |= 8u << i;
    }
    return flags;
}

static __attribute__((noipa)) void row_retain(struct row_trial *r)
{
    unsigned saved = ROW_SAMPLES, cuts = 0, depth_writes = 0, color_writes = 0;
    const unsigned expected_cuts = r->stream ? 1u << (r->stream - 1) : 3;
    uint32_t head_new = 0, tail_old = 0;
    unsigned previous_cuts = 0;
    const unsigned final_depth = r->stream ? 0x3900u - r->stream * 0x100u : 0x3200;
    const unsigned expect_first = r->stream ? final_depth : 0x3800;
    for (unsigned i = 0; i < r->observed; ++i) {
        const struct row_snapshot *const s = &row_live[i];
        const struct row_snapshot *const prev = i ? s - 1 : s;
        const uint32_t now_cuts = row_thresholds(s);
        bool change = i == 0 || i + 1 == r->observed || (now_cuts & ~cuts) ||
                      ((previous_cuts & ~now_cuts) & 24) ||
                      ((s->before.status ^ prev->before.status) & ROW_PIPE_BUSY) ||
                      (prev->after.current != row_packet.end && s->after.current == row_packet.end);
        cuts |= now_cuts;
        previous_cuts = now_cuts;
        if (!r->terminal.hi && s->after.current == row_packet.end)
            r->terminal = (struct bracket){i ? prev->after.count.lo : r->issue.lo, s->after.count.hi};
        if (s->after.mi & MI_DP)
            r->raw_irq = (struct bracket){s->before.mi & MI_DP && i ? prev->after.count.lo : s->before.count.lo,
                                         s->before.mi & MI_DP ? s->before.count.hi : s->after.count.hi};

        if (s->before.current > s->after.current || s->after.current > row_packet.end ||
            (i && s->before.current < prev->after.current) ||
            s->before.count.hi > s->after.count.lo)
            r->failed |= ROW_ORDER;
        for (unsigned tap = 0; r->observer && tap < ROW_TAPS; ++tap) {
            const struct row_read *const a = &s->tap[tap];
            const struct row_read *const b = &prev->tap[tap];
            change |= a->depth != b->depth || a->color != b->color;
            const unsigned depth = a->depth;
            if (depth != Z_CLEAR && (r->stream ? depth != final_depth
                    : depth < final_depth || depth > 0x3900 || (depth & 0xff)))
                r->failed |= ROW_DATA;
            if ((a->color != ROW_COLOR && a->color != BG) || depth > b->depth ||
                a->open < s->before.count.hi || a->open > a->depth_end ||
                a->depth_end > a->color_end || a->color_end > s->after.count.lo)
                r->failed |= ROW_DATA;
        }
        if (r->observer && (s->before.status & s->after.status & ROW_PIPE_BUSY)) {
            for (unsigned k = 0; k < 2; ++k) {
                if (!(now_cuts & (8u << k)))
                    continue;
                const unsigned depth = 0x3800 - 0x100 * k;
                if (s->tap[0].depth == depth && s->tap[1].depth > depth && s->tap[2].depth > depth)
                    depth_writes |= 1u << k;
                if (s->tap[0].color == ROW_COLOR && s->tap[1].color == BG && s->tap[2].color == BG)
                    color_writes |= 1u << k;
            }
        }
        if (r->observer && !((s->before.mi | s->after.mi) & MI_DP)) {
            if (!head_new && s->tap[0].depth <= expect_first)
                head_new = s->tap[0].depth_end;
            if (s->tap[2].depth > expect_first)
                tail_old = s->tap[2].open;
        }
        if (change) {
            const bool preceding = i && saved != i - 1;
            if (r->kept + preceding >= ROW_KEEP) {
                r->failed |= ROW_TRACE;
                break;
            }
            if (preceding)
                r->samples[r->kept++] = *prev;
            r->samples[r->kept++] = *s;
            saved = i;
        }
    }
    if (((cuts >> 3) & expected_cuts) != expected_cuts)
        r->failed |= ROW_TRACE;
    if (r->observer && ((depth_writes & expected_cuts) != expected_cuts ||
        (r->stream && (color_writes & expected_cuts) != expected_cuts)))
        r->failed |= ROW_MATCHED_WRITE;
    /* Isolated triangles make both the old and the newly written Z
       unambiguous. Prove the early read preceded a still-old late read. */
    if (r->observer && r->stream && (!head_new || tail_old <= head_new))
        r->failed |= ROW_ORDER;
}

static bool row_trial(struct row_trial *r)
{
    struct trial fixture = {.arm = z_mode_arm(2 + (r->visible ? 4 : 0))};
    select_surfaces(&fixture);
    row_lists(r->stream);
    if (!video(&fixture) || !prime(&fixture, ROW_MODE) || !align(&fixture)) {
        r->failed = BAD_SETUP;
        return false;
    }
    r->epoch = fixture.epoch;
    r->beam = fixture.beam;
    r->previous_line = fixture.previous_line;
    r->new_line = fixture.new_line;
    r->color = fixture.color;
    r->depth = fixture.depth;
    r->origin = fixture.origin_before;
    r->h_start = fixture.h_start;
    row_capture(r);
    r->origin_after = vi[1];
    r->h_after = vi[9];
    r->final_start = dp[START];
    r->final_end = dp[END];
    r->final_current = dp[CURRENT];
    r->final_status = dp[STATUS];
    r->final_mi = *mi;
    r->sp_after = *sp;
    r->ack.lo = TICKS_READ() - r->epoch;
    *mi_mode = 0x800;
    fence();
    r->mi_after_ack = *mi;
    r->ack.hi = TICKS_READ() - r->epoch;
    row_retain(r);
    if (!r->raw_irq.hi || !r->terminal.hi || r->final_start != row_packet.start ||
        r->final_current != row_packet.end || r->final_end != row_packet.end ||
        (r->final_status & (BUSY | FREEZE | ROW_PIPE_BUSY)) || !(r->final_mi & MI_DP) ||
        (r->mi_after_ack & MI_DP) || (r->sp_after & 0xf) != 1 || (r->final_mi & MI_SP))
        r->failed |= ROW_DP;
    if (r->origin != r->origin_after || r->origin != row_packet.scan ||
        r->h_start != r->h_after || r->issue.lo < ROW_ISSUE || r->issue.hi > ROW_ISSUE + 128)
        r->failed |= BAD_SETUP;

    const volatile uint16_t *const z = surface(r->depth), *const c = surface(r->color);
    r->color_hash = hash((volatile const uint32_t *)c, sizeof arena.color / 4);
    r->depth_hash = hash((volatile const uint32_t *)z, sizeof arena.depth / 4);
    r->list_hash = hash(UncachedAddr(UPPER), ROW_BYTES / 4);
    r->texture_hash = hash(UncachedAddr(texels), sizeof texels / sizeof(uint32_t));
    for (unsigned i = 0; i < GUARDS; ++i) {
        unsigned tail = GUARDS + WIDTH * HEIGHT + i;
        r->guard_errors += (c[i] != GUARD) + (z[i] != GUARD) + (c[tail] != GUARD) + (z[tail] != GUARD);
    }
    const unsigned final_depth = r->stream ? 0x3900u - r->stream * 0x100u : 0x3200;
    for (unsigned i = 0; i < ROW_TAPS; ++i) {
        const unsigned word = GUARDS + tap_rows[i] * WIDTH + 40;
        r->final_color[i] = c[word];
        r->final_depth[i] = z[word];
        if (r->final_color[i] != ROW_COLOR || r->final_depth[i] != final_depth)
            r->failed |= ROW_DATA;
    }
    if (r->guard_errors || r->texture_hash != 0xef692c3du)
        r->failed |= ROW_DATA;
    return r->raw_irq.hi && !(*mi & MI_DP);
}

static void row_compare(void)
{
    for (unsigned i = 0; i < row_packet.completed; ++i) {
        struct row_trial *const row = &row_packet.trials[i];
        const struct row_trial *const base = &row_packet.trials[row->stream * 2 * ROW_OBSERVERS +
                                                                   row->visible * ROW_OBSERVERS];
        if (row->list_hash != base->list_hash || row->color_hash != base->color_hash ||
            row->depth_hash != base->depth_hash || row->texture_hash != base->texture_hash)
            row->failed |= ROW_DATA;
        row_packet.failed |= row->failed;
    }
}

static void row_publication(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TARGETED : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_probe_clear_buffers(&arena, sizeof arena);
    memset(&row_packet, 0, sizeof row_packet);
    row_packet.magic = ROW_MAGIC;
    row_packet.version = 1;
    row_packet.stride = sizeof row_packet.trials[0];
    row_packet.total = ROW_TRIALS;
    row_packet.start = bus(UPPER);
    row_packet.end = row_packet.start + ROW_BYTES;
    row_packet.mode = ROW_MODE;
    row_packet.scan = report.scan = bus(arena.scan);
    row_packet.x = 40;
    for (unsigned i = 0; i < ROW_TAPS; ++i) {
        row_packet.rows[i] = tap_rows[i];
        row_packet.cmd_end[i] = row_packet.start + i * GROUP_WORDS * 4 + 184;
    }
    disable_interrupts();
    if ((*sp & 0xf) != 1 || dp[STATUS] & (BUSY | FREEZE) || ((*pi | *si) & 3) ||
        ai[1] || (ai[3] & 0xc0000000))
        row_packet.failed = BAD_SETUP;
    else {
        prepare();
        for (unsigned i = 0; i < ROW_TRIALS; ++i) {
            struct row_trial *const row = &row_packet.trials[i];
            unsigned arm = i < ROW_ARMS ? i : ROW_TRIALS - 1 - i;
            row->visit = i / ROW_ARMS;
            row->stream = arm / (2 * ROW_OBSERVERS);
            row->visible = (arm / ROW_OBSERVERS) & 1;
            row->observer = arm % ROW_OBSERVERS;
            const bool drained = row_trial(row);
            ++row_packet.completed;
            row_packet.failed |= row->failed;
            if (!drained)
                break;
        }
        if (row_packet.completed == ROW_TRIALS)
            row_compare();
    }
    enable_interrupts();
    data_cache_hit_writeback(&row_packet, sizeof row_packet);
    accu_probe_capture(PROBE_ID, &row_packet, sizeof row_packet);
    accu_exact(result, row_packet.failed, 0);
}

void accu_rdp_second_yield_run_textured(struct accu_result *);

void accu_rdp_second_yield_textured_profile(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_RDP_ROW_PUBLICATION)
        row_publication(result);
    else
        accu_rdp_second_yield_run_textured(result);
}
