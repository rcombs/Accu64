#define ACCU64_TEXTURED_Z_MODE
#include "rdp_second_yield_textured.inc"
#include "memory/memory_map.h"

enum {
    WIDTH_MAGIC = 0x52574c31, /* RWL1 */
    READ_SHAM = 0, READ_LHU, READ_LW, READ_BODIES,
    READ_ARMS = READ_BODIES * 2 * 2 * 4, READ_VISITS = 2 * READ_ARMS,
    READ_LIST_BYTES = HALF_GROUPS * GROUP_WORDS * sizeof(uint32_t),
    READ_MODE = 0x00442478, READ_TARGET = (22 * WIDTH + 8) * sizeof(uint16_t),
    READ_PATTERN = 0x8d36f0a7, READ_SUBMIT = 384,
    READ_SETUP = 1, READ_WINDOW = 2, READ_DATA = 4, READ_DRAIN = 8,
    READ_TIMING = 16, READ_STATE = 32, READ_PIPE_BUSY = 0x20,
};
static const unsigned deadlines[] = {1152, 1156, 1408, 1412};

struct read_stamp { uint32_t open, close, value; };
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
};
struct read_report {
    uint32_t magic, version, completed, count, errors, stride;
    uint32_t start, end, target, pattern, mode;
    uint32_t gate_pc, pc[READ_BODIES], list_hash;
    struct read_trial trials[READ_VISITS];
};
#define read_packet (*(struct read_report *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof(struct read_trial) == 180 && offsetof(struct read_report, trials) == 64 &&
               sizeof(read_packet) <= ACCU_probe_packet_BYTES, "Read-width packet layout");

typedef void (*read_body)(const volatile uint32_t *, struct read_stamp *);
void accu_rdp_read_width_sham(const volatile uint32_t *, struct read_stamp *);
void accu_rdp_read_width_lhu(const volatile uint32_t *, struct read_stamp *);
void accu_rdp_read_width_lw(const volatile uint32_t *, struct read_stamp *);
void accu_rdp_read_width_at(read_body, const volatile uint32_t *, struct read_stamp *, uint32_t);
static const read_body bodies[] = {
    accu_rdp_read_width_sham, accu_rdp_read_width_lhu, accu_rdp_read_width_lw,
};

static struct read_state read_state(void)
{
    struct read_state s;
    s.open = TICKS_READ();
    s.current = dp[CURRENT];
    s.status = dp[STATUS];
    s.mi = *mi;
    s.close = TICKS_READ();
    return s;
}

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
    if (!video(&fixture) || !prime(&fixture, READ_MODE)) {
        r->errors |= READ_SETUP;
        return;
    }
    volatile uint32_t *const target = (void *)(uintptr_t)(0xa0000000u | (fixture.depth + READ_TARGET));
    *target = READ_PATTERN;
    fence();
    /* Warm the launch gate itself before the first visit's beam edge.
       This dummy takes the register-only body and does not read target RAM. */
    struct read_stamp warm;
    accu_rdp_read_width_at(bodies[READ_SHAM], target, &warm, TICKS_READ());
    if (!align(&fixture)) {
        r->errors |= READ_SETUP;
        return;
    }
    r->epoch = fixture.epoch;
    r->beam = fixture.beam;
    r->previous_line = fixture.previous_line;
    r->edge_line = fixture.new_line;
    r->scan = fixture.origin_before;
    r->h_start = fixture.h_start;

    while (TICKS_READ() - r->epoch < READ_SUBMIT) {}
    r->issue.lo = TICKS_READ();
    if (r->draw) {
        dp[START] = read_packet.start;
        dp[END] = read_packet.end;
    }
    fence();
    r->issue.hi = TICKS_READ();

    while (TICKS_READ() - r->epoch < r->deadline - 320) {}
    r->sample_line[0] = vi[4];
    r->before = read_state();
    accu_rdp_read_width_at(bodies[r->op], target, &r->timed, r->epoch + r->deadline);
    r->after = read_state();
    r->sample_line[1] = vi[4];
    read_finish(r);

    r->backing = *target;
    r->guard = surface(fixture.depth)[0];
    const unsigned pixel = GUARDS + 22 * WIDTH + 40;
    r->color = surface(fixture.color)[pixel];
    r->depth = surface(fixture.depth)[pixel];
    const uint32_t raw = r->op == READ_SHAM ? (uintptr_t)target :
                         r->op == READ_LHU ? READ_PATTERN >> 16 : READ_PATTERN;
    if (r->timed.value != (raw ^ 0x1357) || r->backing != READ_PATTERN || r->guard != GUARD ||
        r->color != (r->draw ? 0xb801 : BG) || r->depth != (r->draw ? 0x3800 : Z_CLEAR))
        r->errors |= READ_DATA;

    if (r->scan != report.scan || r->h_start != vi[9] || r->scan != vi[1] ||
        (r->sample_line[0] & 0x3fe) != LINE || (r->sample_line[1] & 0x3fe) != LINE ||
        r->timed.open - r->epoch < r->deadline || r->timed.open - r->epoch > r->deadline + 24 ||
        r->before.close - r->epoch > r->timed.open - r->epoch ||
        r->after.open - r->epoch < r->timed.close - r->epoch)
        r->errors |= READ_WINDOW;
}

static __attribute__((noipa)) void read_grade(void)
{
    for (unsigned i = 0; i < read_packet.completed; ++i) {
        struct read_trial *const r = &read_packet.trials[i];
        if (r->errors & (READ_SETUP | READ_DRAIN))
            continue;
        const uint32_t dp_status = r->draw ? r->before.status & r->after.status :
                                           r->before.status | r->after.status;
        const bool painting = (dp_status & READ_PIPE_BUSY) != 0;

        if (((r->before.mi | r->after.mi) & MI_DP) || painting != (bool)r->draw)
            r->errors |= READ_STATE;

        const uint32_t span = r->timed.close - r->timed.open;
        /* Resolve an actual read return separately from raster and scanout
           effects. Individual apertures retain their narrower signed bands. */
        if ((r->op == READ_SHAM ? !accu_timing_in_range(span, 1, 2) : !accu_timing_at_least(span, 16)))
            r->errors |= READ_TIMING;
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
    read_packet.version = 1;
    read_packet.count = READ_VISITS;
    read_packet.stride = sizeof(struct read_trial);
    read_packet.start = bus(UPPER);
    read_packet.end = read_packet.start + READ_LIST_BYTES;
    read_packet.pattern = READ_PATTERN;
    read_packet.mode = READ_MODE;
    read_packet.gate_pc = (uintptr_t)accu_rdp_read_width_at;

    for (unsigned i = 0; i < READ_BODIES; ++i)
        read_packet.pc[i] = (uintptr_t)bodies[i];
    struct trial setup = {.arm = z_mode_arm(2)};
    select_surfaces(&setup);
    read_packet.target = setup.depth + READ_TARGET;
    report.scan = bus(arena.scan);

    disable_interrupts();
    if ((*sp & 0xf) != 1 || dp[STATUS] & (BUSY | FREEZE) || ((*pi | *si) & 3) ||
        ai[1] || (ai[3] & 0xc0000000))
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
    accu_exact_scored(result, read_packet.errors, READ_TIMING);
}

void accu_rdp_second_yield_textured_profile(struct accu_result *);

void accu_rdp_second_yield_textured_scopes(struct accu_result *result)
{
    if (accu_test_argument() == ACCU_RDP_READ_WIDTH)
        read_width(result);
    else
        accu_rdp_second_yield_textured_profile(result);
}
