#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_empty_successor_layout.h"
#include "rdp_test.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <string.h>

enum { ID = 2483, MAGIC = 0x45505331 }; /* EPS1 */
enum { FETCH, PIPE, IDLE };
enum { CURSOR, STATUS, END, IRQ, PIXEL, PROBES };
enum { FULL = 1, VISITS = 2, PIPE_BUSY = 0x20 };
enum { EARLY_APERTURE = 512, READY_APERTURE = 128 };
enum { BAD_SETUP = 1, BAD_GATE = 2, BAD_APERTURE = 4, BAD_ACCEPT = 8, BAD_IRQ = 16,
       BAD_SURFACE = 32, BAD_COMMAND = 64, BAD_SAMPLE = 128 };
enum {
    BASE = ACCU_SCRATCH_BASE & 0x1fffffff,
    COMMANDS = BASE + 0x8000, COMMAND_BYTES = 0x8000,
    LOWER = COMMANDS, PRIME = COMMANDS + 0x800, SECOND_LOW = COMMANDS + 0x1000,
    OLD = COMMANDS + 0x2000, HIGHER = COMMANDS + 0x5000, SECOND_HIGH = COMMANDS + 0x6000,
    PREFIX_WORDS = 10, NOP_WORDS = 960 * 2, DRAW_WORDS = 2,
    OLD_END = OLD + 4 * (PREFIX_WORDS + NOP_WORDS + DRAW_WORDS),
    COLOR = COMMANDS + COMMAND_BYTES + 64,
    WIDTH = 128, HEIGHT = 96, STRIDE = WIDTH / 2, PIXELS = STRIDE * HEIGHT,
    X0 = 4, X1 = 124, Y0 = 2, SPLIT_Y = 28, Y1 = 94,
    MARKER = COLOR + 4 * ((Y1 - 1) * STRIDE + X1 / 2 - 1),
    FIRST_FETCH = 128, BG = 0x29a529a5, FG = 0x07c107c1, GUARD = 0x17a93e6b,
};

static const struct treatment { uint32_t stage, start, bytes; } treatments[] = {
    {FETCH, LOWER, 0}, {FETCH, HIGHER, 0}, {FETCH, LOWER, 8},
    {PIPE, LOWER, 0}, {PIPE, HIGHER, 0}, {PIPE, LOWER, 8},
    {IDLE, LOWER, 0}, {IDLE, HIGHER, 0},
};
static const uint32_t ages[] = {0, 32, 128, 512, 1536, 3072};
static const struct selection { uint8_t treatment, probe; } compact[] = {
    {0, CURSOR}, {1, STATUS}, {2, CURSOR}, {3, CURSOR}, {3, PIXEL}, {6, CURSOR},
};
enum { TREATMENTS = sizeof treatments / sizeof *treatments, AGES = sizeof ages / sizeof *ages,
       COMPACT = sizeof compact / sizeof *compact, FULL_ARMS = TREATMENTS * PROBES * AGES,
       ROWS = VISITS * FULL_ARMS };

struct read { uint32_t lo, value, hi; };
struct offer { uint32_t start_lo, end_lo, end_hi; };
struct accept { uint32_t negative, previous, lo, hi; };
struct work {
    uint32_t old_start, old_end, gate_target, next_start, next_end, second_start, probe, age;
    uint32_t old_offer[2];
    struct read gate, gate_status;
    struct offer offer;
    struct read tap;
    struct accept accept;
    struct offer second_offer;
    struct accept second_accept;
    struct read accept_pixel;
};
struct row {
    uint32_t visit, treatment, probe, flags;
    struct work work;
    uint32_t current, status, end, raw_at_accept;
    struct read draw_done;
    uint32_t raw_before_sync;
    uint32_t sync_offer[2], sync_seen, raw_sync, settled_current, settled_status, raw_ack, raw_after_ack;
    uint32_t surface_hash, command_hash;
};
struct packet {
    uint32_t magic, stride, profile, count, expected, flags;
    uint32_t code, live, old, old_end, lower, higher, second_low, second_high, color, marker;
    uint32_t vi_control, vi_h, vi_v, sp_before, sp_after;
    struct row row[ROWS];
};

#define LIVE (*(struct work *)ACCU_SCRATCH(rdp_fullsync_live))
#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
extern const uint32_t accu_empty_successor_sampler[EPS_CODE_BYTES / 4];

_Static_assert(sizeof(struct work) == EPS_WORK_BYTES && sizeof LIVE <= ACCU_rdp_fullsync_live_BYTES &&
               offsetof(struct work, old_offer) == EPS_OLD_OFFER && offsetof(struct work, gate) == EPS_GATE &&
               offsetof(struct work, gate_status) == EPS_GATE_STATUS && offsetof(struct work, offer) == EPS_OFFER &&
               offsetof(struct work, tap) == EPS_TAP && offsetof(struct work, accept) == EPS_ACCEPT &&
               offsetof(struct work, second_offer) == EPS_SECOND_OFFER &&
               offsetof(struct work, second_accept) == EPS_SECOND_ACCEPT &&
               offsetof(struct work, accept_pixel) == EPS_ACCEPT_PIXEL, "EPS1 sampler layout");
_Static_assert(sizeof REPORT <= ACCU_probe_packet_BYTES && EPS_CODE_BYTES == ACCU_texture_rows_code_BYTES &&
               ACCU_rdp_fullsync_live_OFFSET + sizeof LIVE <= COMMANDS - BASE &&
               OLD_END + 8 < HIGHER && SECOND_HIGH + 8 < COMMANDS + COMMAND_BYTES &&
               COLOR + PIXELS * 4 + 64 < BASE + ACCU_PROBE_PACKET_OFFSET,
               "EPS1 command, surface and packet reservations");

static volatile const uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const pi = (void *)0xa4600010u;
static volatile const uint32_t *const si = (void *)0xa4800018u;

static uint32_t *ram(uint32_t address)
{
    return (void *)(uintptr_t)(0x80000000u | address);
}

static void put(uint32_t *at, uint32_t hi, uint32_t lo)
{
    at[0] = hi;
    at[1] = lo;
}

static uint32_t xy(unsigned x, unsigned y)
{
    return (x * 4 << 12) | (y * 4);
}

static void fill(uint32_t *at, unsigned top, unsigned last)
{
    put(at, 0xf6000000u | xy(X1 - 1, last), xy(X0, top));
}

static void prepare(void)
{
    uint32_t *const old = ram(OLD);
    memset(ram(COMMANDS), 0, COMMAND_BYTES);
    put(old, 0xed000000u, xy(WIDTH, HEIGHT));
    put(old + 2, 0xef300000u, 0); /* RGBA16 fill cycle, no blending or depth. */
    put(old + 4, 0xff100000u | (WIDTH - 1), COLOR);
    put(old + 6, 0xf7000000u, FG);
    fill(old + 8, Y0, SPLIT_Y - 1);
    fill(ram(OLD_END) - 2, SPLIT_Y, Y1 - 1);
    const uint32_t syncs[] = {PRIME, OLD_END, LOWER, LOWER + 8, HIGHER, HIGHER + 8, SECOND_LOW, SECOND_HIGH};
    for (unsigned i = 0; i < sizeof syncs / sizeof *syncs; ++i)
        put(ram(syncs[i]), 0xe9000000u, 0);
    data_cache_hit_writeback_invalidate(ram(COMMANDS), COMMAND_BYTES);
}

static void seed_surface(void)
{
    uint32_t *const color = ram(COLOR);
    uint32_t *const guard = ram(COLOR - 64);
    for (unsigned i = 0; i < PIXELS; ++i)
        color[i] = BG;
    for (unsigned i = 0; i < 16; ++i) {
        guard[i] = GUARD ^ i;
        color[PIXELS + i] = GUARD - i;
    }

    data_cache_hit_writeback_invalidate(guard, PIXELS * 4 + 128);
}

static bool settle(uint32_t end)
{
    const uint32_t start = TICKS_READ();
    do {
        if (dpc[DPC_CURRENT] == end && !(dpc[DPC_STATUS] & (DPC_BUSY | PIPE_BUSY | 7)))
            return true;
    } while (TICKS_READ() - start < EPS_WAIT_LIMIT);
    return false;
}

static bool prime(uint32_t start, uint32_t end)
{
    dpc[DPC_START] = start;
    dma_barrier();
    dpc[DPC_END] = end;
    dma_barrier();
    const bool done = accu_rdp_wait_dp() && settle(end);
    *mi_mode = 0x800;
    dma_barrier();
    return done && !(*mi_interrupt & MI_DP);
}

static uint32_t command_hash(void)
{
    const uint32_t *const data = UncachedAddr(ram(COMMANDS));
    uint32_t hash = 2166136261u;
    for (unsigned i = 0; i < COMMAND_BYTES / 4; ++i)
        hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static void verify_surface(struct row *r)
{
    uint32_t *const color = ram(COLOR);
    uint32_t *const guard = ram(COLOR - 64);
    data_cache_hit_invalidate(guard, PIXELS * 4 + 128);
    uint32_t hash = 2166136261u;
    unsigned errors = 0;
    for (unsigned y = 0; y < HEIGHT; ++y)
        for (unsigned x = 0; x < STRIDE; ++x) {
            const uint32_t value = color[y * STRIDE + x];
            const bool inside = y - Y0 < Y1 - Y0 && x - X0 / 2 < (X1 - X0) / 2;
            hash = (hash ^ value) * 16777619u;
            errors += value != (inside ? FG : BG);
        }

    for (unsigned i = 0; i < 16; ++i)
        errors += guard[i] != (GUARD ^ i) || color[PIXELS + i] != GUARD - i;
    if (errors)
        r->flags |= BAD_SURFACE;
    r->surface_hash = hash;
}

static struct read wait_draw(void)
{
    const volatile uint32_t *const tail = UncachedAddr(ram(MARKER));
    const uint32_t start = TICKS_READ();
    uint32_t last = start;
    struct read r;
    do {
        r.lo = last;
        last = TICKS_READ();
        r.value = *tail;
        r.hi = TICKS_READ();

        if (r.value == FG)
            break;
    } while (r.hi - start < EPS_WAIT_LIMIT);
    return r;
}

static uint32_t check_aperture(const struct row *r)
{
    const struct work *const w = &r->work;
    const struct treatment *const arm = &treatments[r->treatment];
    const unsigned stage = arm->stage;
    const uint32_t saved_status = w->gate_status.value;
    uint32_t flags = 0;
    if (saved_status & (7 | START_VALID | END_VALID) ||
        (stage == FETCH ? w->gate.value < OLD + FIRST_FETCH || w->gate.value >= OLD_END :
                         w->gate.value != w->old_end))
        flags |= BAD_GATE;

    if ((stage == PIPE && (!(saved_status & PIPE_BUSY) || (saved_status & DMA_BUSY))) ||
        (stage == IDLE && (saved_status & (DPC_BUSY | PIPE_BUSY))))
        flags |= BAD_GATE;
    if (w->offer.end_hi - w->offer.start_lo > 48 || w->offer.start_lo - w->gate.hi > 48 ||
        w->tap.lo - w->offer.end_hi < w->age || w->tap.lo - w->offer.end_hi > w->age + 16 ||
        w->tap.hi - w->tap.lo > 128)
        flags |= BAD_APERTURE;
    const uint32_t value = w->tap.value;
    bool valid;

    switch (r->probe) {
    case CURSOR:
        valid = !(value & 7) && (value == w->next_start || value == w->next_end ||
                                (value >= OLD && value <= w->old_end));
        if (stage == FETCH && w->age <= EARLY_APERTURE)
            valid &= value >= w->gate.value && value < OLD_END;
        if (stage != FETCH && !arm->bytes)
            valid &= value == w->next_end;
        if (value == w->next_end)
            valid &= !w->accept.previous;
        break;
    case STATUS:
        valid = !(value & 7);

        if (stage == FETCH && w->age <= EARLY_APERTURE)
            valid &= (value & (START_VALID | END_VALID)) == (START_VALID | END_VALID);
        if (stage != FETCH && !arm->bytes)
            valid &= !(value & (START_VALID | END_VALID | DMA_BUSY));
        break;
    case END:
        valid = value == w->next_end;
        break;
    case IRQ:
        valid = !(value & MI_DP);
        break;
    default: /* Independent pixel visitor. */
        valid = (value == BG || value == FG) && (w->accept_pixel.value == BG || w->accept_pixel.value == FG);
        if (stage == IDLE)
            valid &= value == FG && w->accept_pixel.value == FG;
        else if (!w->age)
            valid &= value == BG && w->accept_pixel.value == BG;
        break;
    }
    return flags | (valid ? 0 : BAD_SAMPLE);
}

/* The successor contributes no commands of its own. Watch how offering it affects
 * the cursor while the previous draw is still outstanding. */
static void score_row(const struct row *r)
{
    const struct work *const w = &r->work;
    if (r->probe != CURSOR || w->age)
        return;

    const unsigned stage = treatments[r->treatment].stage;
    const bool visible = w->tap.value == w->next_end;
    const uint32_t first = visible ? w->tap.hi : w->accept.hi;
    const uint32_t last = visible ? w->offer.end_lo :
                          w->accept.previous ? w->accept.negative : w->tap.lo;
    /* The fetch gate has most of the fixed NOP gap ahead. An eligible
       pointer handoff uses the much shorter ready aperture, with room
       for CPU MMIO observation. Narrow service bands stay observational. */
    accu_timing_overlaps((int32_t)(last - w->offer.end_hi), (int32_t)(first - w->offer.end_lo),
                         stage == FETCH ? EARLY_APERTURE : 0, stage == FETCH ? EPS_WAIT_LIMIT : READY_APERTURE);
    if (w->second_start)
        accu_timing_overlaps((int32_t)(w->second_accept.negative - w->second_offer.end_hi),
                             (int32_t)(w->second_accept.hi - w->second_offer.end_lo), 0, READY_APERTURE);
}

static bool run_trial(struct row *r, unsigned age)
{
    const struct treatment *const t = &treatments[r->treatment];
    const uintptr_t probes[] = {0xa4100008u, 0xa410000cu, 0xa4100004u, 0xa4300008u, 0xa0000000u | MARKER};
    const uint32_t next = t->start + t->bytes;
    const uint32_t alternate = t->start == LOWER ? SECOND_HIGH : SECOND_LOW;
    const uint32_t second = !t->bytes && r->probe == CURSOR && !age ? alternate : 0;
    const uint32_t last = second ? second : next;
    const uint32_t old_end = OLD_END + (t->stage == IDLE ? 8 : 0);
    put(ram(LOWER), t->bytes ? 0 : 0xe9000000u, 0);

    data_cache_hit_writeback_invalidate(ram(LOWER), 16);
    const uint32_t expected_command = command_hash();
    seed_surface();
    if (!prime(PRIME, PRIME + 8) || (t->stage == IDLE && !prime(OLD, old_end))) {
        r->flags = BAD_SETUP;
        return false;
    }
    LIVE = (struct work){.old_start = t->stage == IDLE ? 0 : OLD, .old_end = old_end,
        .gate_target = t->stage == FETCH ? OLD + FIRST_FETCH : old_end, .next_start = t->start,
        .next_end = next, .second_start = second, .probe = probes[r->probe], .age = age};
    int (*const run)(struct work *) = (void *)ACCU_SCRATCH(texture_rows_code);

    const int failed = run(&LIVE);
    r->work = LIVE;
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->end = dpc[DPC_END];
    r->raw_at_accept = *mi_interrupt;
    if (failed || r->current != last || r->end != last || (r->status & (START_VALID | END_VALID | DMA_BUSY)) ||
        (r->raw_at_accept & MI_DP)) {
        r->flags = BAD_ACCEPT;
        return false;
    }
    r->flags = check_aperture(r);
    /* Both fills use the same state, in increasing row order. After the
       last word is visible, verify the old picture before exposing FullSync. */
    r->draw_done = wait_draw();
    if (r->draw_done.value != FG)
        r->flags |= BAD_SURFACE;
    verify_surface(r);
    r->raw_before_sync = *mi_interrupt;
    if (r->raw_before_sync & MI_DP) {
        r->flags |= BAD_IRQ;
        return false;
    }

    /* Nintendo Programming Manual §12.2.2. Extend the established empty
       range (or drained NOP) by the single FullSync redirection sentinel. */
    r->sync_offer[0] = TICKS_READ();
    dpc[DPC_END] = last + 8;
    dma_barrier();
    r->sync_offer[1] = TICKS_READ();
    const bool got_sync = accu_rdp_wait_dp();
    r->sync_seen = TICKS_READ();
    r->raw_sync = *mi_interrupt;
    const bool settled = settle(last + 8);
    r->settled_current = dpc[DPC_CURRENT];
    r->settled_status = dpc[DPC_STATUS];
    *mi_mode = 0x800;
    dma_barrier();
    r->raw_ack = *mi_interrupt;
    r->command_hash = command_hash();
    r->raw_after_ack = *mi_interrupt;

    if (!got_sync || !settled || !(r->raw_sync & MI_DP) || ((r->raw_ack | r->raw_after_ack) & MI_DP))
        r->flags |= BAD_IRQ;
    if (r->command_hash != expected_command)
        r->flags |= BAD_COMMAND;
    return got_sync && settled;
}

static void restore(void)
{
    if (dpc[DPC_STATUS] & DPC_BUSY) {
        dpc[DPC_STATUS] = 0x20; /* Flush only a test-owned undrained range. */
        dma_barrier();
        const uint32_t start = TICKS_READ();
        while ((dpc[DPC_STATUS] & DPC_BUSY) && TICKS_READ() - start < EPS_WAIT_LIMIT) {}
    }
    accu_rdp_restore();
    accu_probe_restore_video();
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_video(result))
        return;
    accu_on_cleanup(restore);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    const bool full = accu_test_argument() == FULL;
    struct packet *const p = UncachedAddr(&REPORT);
    const unsigned expected = full ? ROWS : COMPACT;
    data_cache_hit_writeback_invalidate(&REPORT, offsetof(struct packet, row) + expected * sizeof(struct row));
    memset(p, 0, offsetof(struct packet, row));
    p->magic = MAGIC;
    p->stride = sizeof(struct row);
    p->profile = full;
    p->expected = expected;
    p->code = PhysicalAddr(ACCU_SCRATCH(texture_rows_code));
    p->live = PhysicalAddr(&LIVE);
    p->old = OLD;
    p->old_end = OLD_END;
    p->lower = LOWER;
    p->higher = HIGHER;
    p->second_low = SECOND_LOW;
    p->second_high = SECOND_HIGH;
    p->color = COLOR;
    p->marker = MARKER;
    p->sp_before = *sp_status;

    const volatile uint32_t *const ai = (void *)0xa4500000u;
    if ((p->sp_before & 13) != 1 || ai[1] || (ai[3] & 0xc0000000u) || ((*pi | *si) & 3u) ||
        !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
    } else {
        prepare();
        accu_install_code(ACCU_SCRATCH(texture_rows_code), accu_empty_successor_sampler, EPS_CODE_BYTES);
        for (unsigned i = 0; i < expected; ++i) {
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.visit = i / FULL_ARMS};
            unsigned age = 0;
            if (full) {
                const unsigned arm = r->visit ? ROWS - 1 - i : i;
                r->treatment = arm / (PROBES * AGES);
                r->probe = arm / AGES % PROBES;
                age = ages[arm % AGES];
            } else {
                r->treatment = compact[i].treatment;
                r->probe = compact[i].probe;
            }
            const bool completed = run_trial(r, age);
            p->flags |= r->flags;
            if (!completed)
                break;
        }
    }
    p->vi_control = vi[0];
    p->vi_h = vi[9];
    p->vi_v = vi[10];
    p->sp_after = *sp_status;

    if (p->vi_control & 3u || (p->sp_after & 13) != 1 || p->count != p->expected)
        p->flags |= BAD_SETUP;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i)
            score_row(&p->row[i]);
    dma_barrier();
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof(struct row));
}

static const struct accu_parameter_range ranges[] = {{FULL, FULL, 1, "Full reciprocal observer sweep"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_2483 = {.parameters = &parameters};
ACCU_TEST_TABLE(accu_empty_successor_tests) = {
    {ID, "rdp.empty-successor-during-draw (Count)", test,
     .flags = ACCU_TEST_QUIET | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_2483},
    {0},
};
