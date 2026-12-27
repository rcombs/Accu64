#define ACCU64_TEXTURED_Z_MODE
#include "rdp_second_yield_textured.inc"
#include "cpu/count_phase.h"
#include "memory/memory_map.h"
#include "rdp_read_width_layout.h"

enum {
    WIDTH_MAGIC = 0x52574c32, /* RWL2 */
    READ_SHAM = 0, READ_LHU, READ_LW, READ_BODIES,
    READ_ARMS = READ_BODIES * 2 * 2 * 4, READ_VISITS = 2 * READ_ARMS,
    READ_LIST_BYTES = HALF_GROUPS * GROUP_WORDS * sizeof(uint32_t),
    READ_MODE = 0x00442478, READ_TARGET = (22 * WIDTH + 8) * sizeof(uint16_t),
    READ_PATTERN = 0x8d36f0a7,
    READ_V_EMPTY = 0x03ff0000, READ_V_VISIBLE = 0x002501ff,
    READ_BANK = 0x10000, READ_REFRESH = 0x20000,
    READ_SETUP = 1, READ_WINDOW = 2, READ_DATA = 4, READ_DRAIN = 8,
    READ_TIMING = 16, READ_STATE = 32, READ_PHASE = 64, READ_PAIR = 128, READ_EFFECT = 256,
    READ_PIPE_BUSY = 0x20, READ_CURSOR = 0x280,
};
static const unsigned deadlines[] = {1152, 1156, 1408, 1412};

struct read_stamp { uint32_t open, close, value, phase[3]; };
struct read_state { uint32_t open, current, status, mi, close; };
struct read_trial {
    uint32_t pass, op, draw, visible, deadline, errors;
    uint32_t epoch, previous_line, edge_line, scan, h_start;
    struct bracket beam, issue;
    struct read_state before, after;
    uint32_t sample_line[2];
    struct read_stamp timed;
    uint32_t final_start, final_end, final_current, final_status, dp_mi, ack_mi, sp;
    struct bracket irq, ack;
    uint32_t backing, guard, color, depth;
    struct bracket bank_edge, prime;
    uint32_t bank_at_edge, bank_before, bank_after, prime_word, phase, v_start;
    uint32_t close_taps[2];
    struct bracket prior_bank;
};
struct read_report {
    uint32_t magic, version, completed, count, errors, stride;
    uint32_t start, end, target, pattern, mode;
    uint32_t gate_pc, pc[READ_BODIES], list_hash, count_origin;
    struct read_trial trials[READ_VISITS];
};
#define read_packet (*(struct read_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct read_trial) == RWL_REPORT_BYTES && offsetof(struct read_report, trials) == 68 &&
               sizeof(read_packet) <= ACCU_probe_packet_BYTES, "Read-width packet layout");
_Static_assert(offsetof(struct read_trial, epoch) == RWL_EPOCH && offsetof(struct read_trial, beam) == RWL_BEAM &&
               offsetof(struct read_trial, issue) == RWL_ISSUE && offsetof(struct read_trial, before) == RWL_BEFORE &&
               offsetof(struct read_trial, after) == RWL_AFTER && offsetof(struct read_trial, timed) == RWL_TIMED &&
               offsetof(struct read_trial, bank_edge) == RWL_BANK_EDGE && offsetof(struct read_trial, phase) == RWL_PHASE &&
               offsetof(struct read_trial, close_taps) == RWL_CLOSE_TAPS &&
               offsetof(struct read_trial, prior_bank) == RWL_PRIOR_BANK,
               "Read-width assembly output layout");

typedef void (*read_body)(const volatile uint32_t *, struct read_stamp *);
struct read_run {
    const volatile uint32_t *target;
    read_body body;
    uint32_t origin, start, end, due;
};
_Static_assert(offsetof(struct read_run, end) == RWL_RUN_END && offsetof(struct read_run, due) == RWL_RUN_DUE,
               "Read-width assembly input layout");
bool accu_rdp_entry_phase(uint32_t *origin);
void accu_rdp_read_width_sham(const volatile uint32_t *, struct read_stamp *);
void accu_rdp_read_width_lhu(const volatile uint32_t *, struct read_stamp *);
void accu_rdp_read_width_lw(const volatile uint32_t *, struct read_stamp *);
bool accu_rdp_read_width_run(struct read_trial *, const struct read_run *);
static const read_body bodies[] = {
    accu_rdp_read_width_sham, accu_rdp_read_width_lhu, accu_rdp_read_width_lw,
};
static volatile const uint32_t *const read_ri_refresh = (void *)0xa4700010u;

static void read_prepare_list(void)
{
    /* Keep RWP1's isolated second draw at the original command address. */
    memset(UPPER, 0, READ_LIST_BYTES);
    draw_lobe(UPPER, false, 1, 2, true);
    UPPER[READ_LIST_BYTES / sizeof(*UPPER) - 2] = 0xe9000000;
    data_cache_hit_writeback(UPPER, READ_LIST_BYTES);
    fence();
}

static void read_finish(struct read_trial *r)
{
    if (r->draw) {
        uint32_t last_low = r->after.open;
        if (r->after.mi & MI_DP)
            last_low = r->before.mi & MI_DP ? r->issue.lo : r->before.open;
        const uint32_t timeout = TICKS_READ();
        do {
            const uint32_t lo = TICKS_READ();
            if (*mi & MI_DP) {
                r->irq = (struct bracket){last_low, TICKS_READ()};
                break;
            }
            last_low = lo;
        } while (TICKS_READ() - timeout < LIMIT);
    }
    r->final_start = dp[START];
    r->final_end = dp[END];
    r->final_current = dp[CURRENT];
    r->final_status = dp[STATUS];
    r->dp_mi = *mi;
    r->sp = *sp;
    r->ack.lo = TICKS_READ();
    *mi_mode = 0x800;
    fence();
    r->ack_mi = *mi;
    r->ack.hi = TICKS_READ();

    if ((r->sp & 0xf) != 1 || (r->dp_mi & MI_SP) || (r->ack_mi & MI_DP) ||
        (r->final_status & (BUSY | FREEZE | READ_PIPE_BUSY)) ||
        (r->draw && (!(r->dp_mi & MI_DP) || r->final_current != read_packet.end ||
                     r->final_end != read_packet.end || r->final_start != read_packet.start)) ||
        (!r->draw && (r->dp_mi & MI_DP)))
        r->errors |= READ_DRAIN;
}

static __attribute__((noipa)) void read_capture(struct read_trial *r)
{
    struct trial fixture = {.arm = z_mode_arm(2 + (r->visible ? 4 : 0))};
    select_surfaces(&fixture);
    if (!wait_line(522)) {
        r->errors |= READ_SETUP;
        return;
    }
    vi[10] = r->visible ? READ_V_VISIBLE : READ_V_EMPTY;
    fence();
    if (!video(&fixture) || !prime(&fixture, READ_MODE)) {
        r->errors |= READ_SETUP;
        return;
    }
    volatile uint32_t *const target = (void *)(uintptr_t)(0xa0000000u | (fixture.depth + READ_TARGET));
    *target = READ_PATTERN;
    fence();
    r->scan = fixture.origin_before;
    r->h_start = fixture.h_start;
    r->v_start = vi[10];
    const struct read_run run = {target, bodies[r->op], read_packet.count_origin,
                                 read_packet.start, r->draw ? read_packet.end : 0,
                                 r->deadline - RWL_SUBMIT};
    if (!accu_rdp_read_width_run(r, &run)) {
        r->errors |= READ_SETUP;
        return;
    }
    read_finish(r);
    if (!(r->errors & READ_DRAIN))
        r->bank_after = *read_ri_refresh;

    r->backing = *target;
    r->guard = surface(fixture.depth)[0];
    const unsigned pixel = GUARDS + 22 * WIDTH + 40;
    r->color = surface(fixture.color)[pixel];
    r->depth = surface(fixture.depth)[pixel];
    const uint32_t raw = r->op == READ_SHAM ? (uintptr_t)target :
                         r->op == READ_LHU ? READ_PATTERN >> 16 : READ_PATTERN;
    if (r->timed.value != (raw ^ 0x1357) || r->prime_word != READ_PATTERN ||
        r->backing != READ_PATTERN || r->guard != GUARD ||
        r->color != (r->draw ? 0xb801 : BG) || r->depth != (r->draw ? 0x3800 : Z_CLEAR))
        r->errors |= READ_DATA;

    const uint32_t *const taps = r->timed.phase;
    const uint32_t half = taps[1] - taps[0] - 1u;
    const uint32_t close_half = r->close_taps[0] - r->timed.close - 1u;
    const unsigned phase = 2u * ((taps[2] - read_packet.count_origin) % 3u) + half;
    const uint32_t start_age = r->timed.open - r->epoch;
    /* NTSC 3094-dot lines take about 2979 Count. Leave room for VI/CPU
       drift and delayed observation of bank service. The read and END
       offer must fall in one interior aperture of the projected line. */
    enum { PERIOD = 2980, PERIOD_MARGIN = 20, FIRST_SAFE = 224, LAST_SAFE = 2304 };
    const uint32_t bank_span = r->bank_edge.hi - r->bank_edge.lo;
    const uint32_t prior_span = r->prior_bank.hi - r->prior_bank.lo;
    const uint32_t period_lo = r->bank_edge.lo - r->prior_bank.hi;
    const uint32_t period_hi = r->bank_edge.hi - r->prior_bank.lo;
    const uint32_t lines = (period_hi + PERIOD / 2) / PERIOD;
    const uint32_t offset = r->issue.lo - r->bank_edge.hi;
    const uint32_t elapsed = r->timed.close - r->bank_edge.lo;
    const uint32_t opportunities = offset / PERIOD;
    const bool period_bad = prior_span &&
                            (prior_span > 100 || !lines || lines > 2 ||
                             period_lo > lines * (PERIOD + PERIOD_MARGIN) ||
                             period_hi < lines * (PERIOD - PERIOD_MARGIN));
    if (!bank_span || bank_span > 100 || period_bad || opportunities > 3 ||
        offset < opportunities * (PERIOD + PERIOD_MARGIN) + FIRST_SAFE ||
        elapsed > opportunities * (PERIOD - PERIOD_MARGIN) + LAST_SAFE)
        r->errors |= READ_PHASE;
    if (r->scan != report.scan || r->h_start != vi[9] || r->scan != vi[1] ||
        r->v_start != (r->visible ? READ_V_VISIBLE : READ_V_EMPTY) ||
        vi[6] != 525 || vi[7] != 3093 || vi[8] != 0x0c150c15 ||
        (r->sample_line[0] & 0x3fe) != LINE || (r->sample_line[1] & 0x3fe) != LINE ||
        start_age < r->deadline - 16 || start_age > r->deadline + 2 ||
        (r->bank_before & READ_REFRESH) == 0 || (r->bank_after & READ_REFRESH) == 0 ||
        ((r->bank_before ^ r->bank_at_edge) & ~READ_BANK) || ((r->bank_before ^ r->bank_after) & ~READ_BANK) ||
        half > 1 || taps[2] - taps[0] != 4 || phase != r->phase ||
        r->timed.open - taps[2] != (3 + half) / 2 ||
        close_half > 1 || r->close_taps[1] - r->timed.close != 3 ||
        r->before.close - r->epoch > r->timed.open - r->epoch ||
        r->after.open - r->epoch < r->timed.close - r->epoch)
        r->errors |= READ_WINDOW;
}

static int read_clocks(const struct read_stamp *s, const uint32_t close[2])
{
    const int open_half = (s->phase[1] - s->phase[0] - 1u) ^ 1u;
    const int close_half = close[0] - s->close - 1u;
    return 2 * (int32_t)(s->close - s->open) + close_half - open_half;
}

static bool read_match(const struct read_trial *a, const struct read_trial *b)
{
    const unsigned setup = READ_SETUP | READ_WINDOW | READ_PHASE | READ_DRAIN | READ_DATA;
    const uint32_t a_age = a->timed.open - a->issue.lo;
    const uint32_t b_age = b->timed.open - b->issue.lo;
    const uint32_t a_lo = a->timed.open - a->beam.hi, a_hi = a->timed.open - a->beam.lo;
    const uint32_t b_lo = b->timed.open - b->beam.hi, b_hi = b->timed.open - b->beam.lo;
    return !((a->errors | b->errors) & setup) && a->phase == b->phase && a->v_start == b->v_start &&
           a_age <= b_age + 4 && b_age <= a_age + 4 && a_lo <= b_hi && b_lo <= a_hi;
}

static const struct read_trial *read_peer(const struct read_trial *row, unsigned arm, unsigned peer)
{
    return row + (row->pass ? (int)arm - (int)peer : (int)peer - (int)arm);
}

static __attribute__((noipa)) void read_grade(void)
{
    /* In the empty display window the primed idle read follows its six
       measured CPU/RCP phases. Raster arbitration extends this return.
       The live-display envelope admits the additional VI bus service. */
    static const unsigned idle_clocks[] = {36, 35, 36, 36, 35, 36};
    for (unsigned i = 0; i < read_packet.completed; ++i) {
        struct read_trial *const r = &read_packet.trials[i];
        if (r->errors & (READ_SETUP | READ_DRAIN))
            continue;
        const uint32_t dp_status = r->draw ? r->before.status & r->after.status :
                                           r->before.status | r->after.status;
        const bool painting = (dp_status & READ_PIPE_BUSY) != 0;

        if (((r->before.mi | r->after.mi) & MI_DP) || painting != (bool)r->draw ||
            (r->draw && (r->before.current != read_packet.start + READ_CURSOR ||
                         r->after.current != r->before.current)))
            r->errors |= READ_STATE;

        if (!(r->errors & READ_WINDOW)) {
            const int clocks = read_clocks(&r->timed, r->close_taps);
            const int minimum = r->op == READ_SHAM ? 3 : r->draw ? 44 : idle_clocks[r->phase];
            const int maximum = r->op == READ_SHAM ? 3 : r->draw ? (r->visible ? 86 : 54) :
                                             (r->visible ? 64 : idle_clocks[r->phase]);
            if (!accu_timing_in_range(clocks, minimum, maximum))
                r->errors |= READ_TIMING;

            if (r->op != READ_SHAM && read_packet.completed == READ_VISITS) {
                const unsigned arm = r->pass ? READ_VISITS - 1 - i : i;
                const struct read_trial *sham = read_peer(r, arm, arm - r->op);
                if (!read_match(r, sham))
                    r->errors |= READ_PAIR;
                if (r->draw) {
                    const unsigned idle_arm = arm - 2 * READ_BODIES;
                    const struct read_trial *idle = read_peer(r, arm, idle_arm);
                    const struct read_trial *idle_sham = read_peer(r, arm, idle_arm - r->op);
                    if (!read_match(r, idle) || !read_match(idle, idle_sham) || (r->errors & READ_PAIR)) {
                        r->errors |= READ_PAIR;
                    } else {
                        const int live = clocks - read_clocks(&sham->timed, sham->close_taps);
                        const int parked = read_clocks(&idle->timed, idle->close_taps) -
                                           read_clocks(&idle_sham->timed, idle_sham->close_taps);
                        if (!accu_timing_in_range(live - parked, r->visible ? 4 : 6, r->visible ? 44 : 20))
                            r->errors |= READ_EFFECT;
                    }
                }
            }
        }
        read_packet.errors |= r->errors;
    }
}

/* At the same deadline, substitute a halfword load or a word load for the sham
 * operation. Both read the depth surface while the draw can still be active. */
static void read_width(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000u) {
        accu_skip(result, get_tv_type() != TV_NTSC ? ACCU_SKIP_TARGETED : ACCU_SKIP_EXPANSION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_probe_clear_buffers(&arena, sizeof arena);

    memset(&read_packet, 0, sizeof read_packet);
    read_packet.magic = WIDTH_MAGIC;
    read_packet.version = 2;
    read_packet.count = READ_VISITS;
    read_packet.stride = sizeof(struct read_trial);
    read_packet.start = bus(UPPER);
    read_packet.end = read_packet.start + READ_LIST_BYTES;
    read_packet.pattern = READ_PATTERN;
    read_packet.mode = READ_MODE;
    read_packet.gate_pc = (uintptr_t)accu_rdp_read_width_run;

    for (unsigned i = 0; i < READ_BODIES; ++i)
        read_packet.pc[i] = (uintptr_t)bodies[i];
    struct trial setup = {.arm = z_mode_arm(2)};
    select_surfaces(&setup);
    read_packet.target = setup.depth + READ_TARGET;
    report.scan = bus(arena.scan);

    disable_interrupts();
    if ((*sp & 0xf) != 1 || dp[STATUS] & (BUSY | FREEZE) || ((*pi | *si) & 3) ||
        ai[1] || (ai[3] & 0xc0000000) || !accu_probe_quiet_ntsc_video() ||
        !accu_rdp_entry_phase(&read_packet.count_origin))
        read_packet.errors = READ_SETUP;
    else {
        prepare();
        read_prepare_list();
        read_packet.list_hash = hash(UncachedAddr(UPPER), READ_LIST_BYTES / sizeof(*UPPER));
        for (unsigned i = 0; i < READ_VISITS; ++i) {
            struct read_trial *const r = &read_packet.trials[i];
            const unsigned arm = i < READ_ARMS ? i : READ_VISITS - 1 - i;
            r->pass = i / READ_ARMS;
            r->op = arm % READ_BODIES;
            r->visible = (arm / READ_BODIES) & 1;
            r->draw = (arm / (2 * READ_BODIES)) & 1;
            r->deadline = deadlines[arm / (4 * READ_BODIES)];
            r->phase = (2 * (arm / (4 * READ_BODIES)) + r->pass) % 6;
            read_capture(r);
            ++read_packet.completed;
            read_packet.errors |= r->errors;
            if (r->errors & (READ_SETUP | READ_DRAIN))
                break;
        }
    }
    read_grade();
    enable_interrupts();

    data_cache_hit_writeback(&read_packet, sizeof read_packet);
    accu_probe_capture(PROBE_ID, &read_packet, sizeof read_packet);
    accu_exact_scored(result, read_packet.errors, READ_TIMING | READ_EFFECT);
}

void accu_rdp_second_yield_textured_profile(struct accu_result *);

void accu_rdp_second_yield_textured_scopes(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_RDP_READ_WIDTH)
        read_width(result);
    else
        accu_rdp_second_yield_textured_profile(result);
}
