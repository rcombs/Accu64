#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_fetch_resume_layout.h"
#include "rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum { HOT, DRAM, IMEM, PATHS };
enum { NEXT, GAP, DELAY, SLOTS };
enum {
    ID = 4018, MAGIC = 0x46525431, /* FRT1 */
    TAPS = 2, EFFECTS = 2, PHASES = 6, ORDERS = 2,
    MATRIX = SLOTS * TAPS * EFFECTS, OTHER_ROW = MATRIX, CELLS = PATHS * MATRIX + 1,
    ROWS = ORDERS * PHASES * CELLS,
    RI_BANK = 0x10000, RI_ENABLED = 0x20000, CLOCK_MASK = 0xffffff,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_BANK = 4, BAD_BODY = 8, BAD_CLOCK = 16, BAD_MATCH = 32, BAD_TIMING = 64,
    GUARD = 0x91cd306f,
};

struct reference {
    uint32_t open[3], close[3], value;
};

struct sample {
    struct reference ref[2];
    uint32_t open[3], close[3], edge[2], ri[2], prime_lo, prime_hi, prime_value;
    uint32_t count, clock, marker, done, pointer;
};

struct row {
    uint32_t order, phase, path, arm, flags, clocks;
    struct sample sample;
};

struct packet {
    uint32_t magic, version, profile, expected, count, flags, stride, origin;
    uint32_t pc[PATHS], caller, call, resume, primers[2], shadow, sp, status, vi, elapsed;
    struct row row[ROWS];
};

#define LIVE (*(struct sample *)ACCU_SCRATCH(dcr_work))
#define PACKET (*(struct packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(FRT_CODE == ACCU_SCRATCH_BASE + ACCU_dcr_code_OFFSET && FRT_IMAGE_BYTES <= ACCU_dcr_code_BYTES &&
               sizeof LIVE <= ACCU_dcr_work_BYTES && offsetof(struct sample, open) == FRT_OPEN &&
               offsetof(struct sample, prime_lo) == FRT_PRIME && offsetof(struct sample, count) == FRT_COUNT &&
               offsetof(struct sample, pointer) == FRT_POINTER && sizeof LIVE == FRT_SAMPLE_BYTES &&
               offsetof(struct packet, row) == 84 && sizeof(struct row) == 152 &&
               sizeof PACKET <= ACCU_probe_packet_BYTES, "FRT1 fixed code, sampler and packet");
_Static_assert(FRT_CODE + FRT_BODY_OFFSET + FRT_BODY_WORDS * 4 == (FRT_PRIMER & ~0x20000000u) &&
               FRT_OTHER - FRT_PRIMER == 2048 && (FRT_OTHER >> 20) == (FRT_PRIMER >> 20) &&
               (FRT_OTHER & 0x1fffffffu) + 8 < (ACCU_SCRATCH_BASE + ACCU_dcr_work_OFFSET) - 0x80000000u,
               "FRT1 clean same-row and next-row primers");

extern const uint32_t frt_image[], frt_image_end[], frt_body[], frt_call[], frt_resume[];
extern const uint32_t frt_count[], frt_clock[], frt_zero[];
static volatile const uint32_t *const ri = (void *)0xa4700010u;
static volatile const uint32_t *const vi = (void *)0xa4400000u;

static unsigned half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static bool triplet(const uint32_t stamp[3], unsigned span)
{
    return half(stamp) <= 1 && stamp[2] - stamp[0] == span;
}

static int clocks(const uint32_t a[3], unsigned first, const uint32_t b[3], unsigned last)
{
    return 2 * (int)(b[last] - a[first]) + (int)half(b) - (int)half(a);
}

static unsigned phase_at(const uint32_t open[3], uint32_t origin)
{
    return (2 * ((open[2] - origin) % 3) + half(open)) % PHASES;
}

static int ticks(uint32_t before, uint32_t after)
{
    return (after - before) & CLOCK_MASK;
}

static bool tap(unsigned arm)
{
    return arm != OTHER_ROW && (arm / EFFECTS) % TAPS;
}

static bool read_clock(unsigned arm)
{
    return arm & 1u;
}

static unsigned slot(unsigned arm)
{
    return arm == OTHER_ROW ? NEXT : arm / (TAPS * EFFECTS);
}

static int latch(const struct sample *s)
{
    return 3 * ticks(s->ref[0].value, s->clock) - 2 * clocks(s->ref[0].open, 2, s->open, 2);
}

static unsigned check(struct row *r, const struct packet *p)
{
    const struct sample *const s = &r->sample;
    if (!s->done || (s->ri[0] & (RI_BANK | RI_ENABLED)) != (RI_BANK | RI_ENABLED) ||
        s->ri[0] != s->ri[1] || s->edge[1] - s->edge[0] > 96 ||
        s->prime_lo - s->edge[1] < FRT_SETTLE || s->prime_hi - s->edge[1] >= FRT_LAUNCH ||
        s->open[2] - s->edge[1] < FRT_LAUNCH || s->open[2] - s->edge[1] > FRT_LAUNCH + 64 ||
        s->ref[1].close[2] - s->edge[0] > 1024)
        return BAD_BANK;

    if (!triplet(s->open, 4) || !triplet(s->close, 3) || phase_at(s->open, p->origin) != r->phase)
        return BAD_PHASE;
    for (unsigned i = 0; i < 2; ++i)
        if (!triplet(s->ref[i].open, 4) || !triplet(s->ref[i].close, 3) ||
            phase_at(s->ref[i].open, p->origin))
            return BAD_PHASE;
    r->clocks = clocks(s->open, 2, s->close, 0);
    const int reference = 3 * ticks(s->ref[0].value, s->ref[1].value) -
                          2 * clocks(s->ref[0].open, 2, s->ref[1].open, 2);
    if (r->clocks > 512 || reference < -6 || reference > 6 ||
        s->ref[0].value > CLOCK_MASK || s->ref[1].value > CLOCK_MASK)
        return BAD_CLOCK;

    if (s->prime_value != FRT_PRIME_WORD || s->marker != FRT_MARK ||
        (tap(r->arm) ? s->count - s->open[2] > s->close[0] - s->open[2] : s->count != 0) ||
        (!read_clock(r->arm) && s->clock != 0))
        return BAD_BODY;
    if (read_clock(r->arm) &&
        (s->clock > CLOCK_MASK || latch(s) < -64 || latch(s) > 2 * (int)r->clocks + 2))
        return BAD_CLOCK;
    return 0;
}

static void seed_primer(uintptr_t address)
{
    volatile uint32_t *const word = (void *)address;
    data_cache_hit_writeback_invalidate(CachedAddr(word), 8);
    word[0] = FRT_PRIME_WORD;
    word[1] = GUARD;
}

static void measure(struct row *r, const struct packet *p)
{
    static const uint8_t ops[] = {1, 2, FRT_BODY_WORDS - 1};
    uint32_t body[FRT_BODY_WORDS];
    memcpy(body, frt_body, sizeof body);
    if (tap(r->arm))
        body[0] = *frt_count;
    body[1] = 0;
    body[ops[slot(r->arm)]] = read_clock(r->arm) ? *frt_clock : *frt_zero;

    /* Stage the same images on every path. The same row also has
       the identical cold word used to prime the uncached body. */
    accu_install_code((void *)(uintptr_t)p->pc[HOT], body, sizeof body);
    volatile uint32_t *const imem = (void *)FRT_IMEM;
    for (unsigned i = 0; i < FRT_BODY_WORDS; ++i)
        imem[i] = body[i];
    LIVE = (struct sample){.pointer = r->arm == OTHER_ROW ? FRT_OTHER : FRT_PRIMER};
    dma_barrier();
    ((void (*)(struct sample *, uintptr_t, uint32_t, unsigned))FRT_CODE)(
        &LIVE, p->pc[r->path], p->origin, r->phase);

    r->sample = LIVE;
    r->flags = check(r, p);
    const uintptr_t pc = p->pc[r->path == HOT ? DRAM : r->path];
    const volatile uint32_t *const backing = (void *)pc;
    for (unsigned i = 0; i < FRT_BODY_WORDS; ++i)
        if (backing[i] != body[i])
            r->flags |= BAD_BODY;
    if (*(volatile const uint32_t *)(FRT_PRIMER + 4) != GUARD ||
        *(volatile const uint32_t *)(FRT_OTHER + 4) != GUARD)
        r->flags |= BAD_BODY;
    if (dpc[DPC_STATUS] != p->status || dpc[DPC_CURRENT] != p->shadow ||
        (*sp_status & 13) != SP_STATUS_HALTED || (*mi_interrupt & MI_DP))
        r->flags |= BAD_SETUP;
}

static bool matched_bank(const struct packet *p)
{
    for (unsigned phase = 0; phase < PHASES; ++phase) {
        uint32_t latest = 0, earliest = UINT32_MAX;
        for (unsigned i = 0; i < p->count; ++i) {
            const struct row *const r = &p->row[i];
            if (r->phase != phase)
                continue;
            const struct sample *const s = &r->sample;
            const uint32_t low = s->open[2] - s->edge[1], high = s->open[2] - s->edge[0];
            if (low > latest)
                latest = low;
            if (high < earliest)
                earliest = high;
        }
        if (latest > earliest)
            return false;
    }
    return true;
}

static void exact_time(struct accu_result *result, struct row *r, int observed, int expected)
{
    accu_timing_check(result, observed, expected, expected);
    if (observed != expected)
        r->flags |= BAD_TIMING;
}

static void score(struct accu_result *result, struct packet *p)
{
    /* CPU clocks for the ALU sham and the isolated read at each slot.
       Both prefix variants share the same resolved durations. The
       JR delay slot resumes a warm I-cache line after the read. */
    static const uint16_t sham[PATHS][3] = {{11, 11, 11}, {267, 269, 268}, {242, 241, 243}};
    static const uint8_t next_row[3] = {9, 6, 9};
    static const uint8_t hot_read[3][SLOTS] = {{22, 21, 22}, {21, 21, 21}, {21, 22, 21}};
    static const uint8_t dram_read[SLOTS] = {24, 24, 21};
    static const uint8_t imem_read[SLOTS] = {21, 21, 22};

    /* CLOCK and Count projections in the common unit of half CPU
       clocks. The raw Count tap remains quantized, so keep all six
       phase entries instead of averaging complementary Count halves. */
    static const uint16_t hot_latch[3][SLOTS] = {{6, 6, 18}, {4, 7, 16}, {5, 8, 17}};
    static const uint16_t dram_latch[3] = {198, 202, 200};
    static const uint16_t dram_spacing[SLOTS] = {0, 66, 330};
    static const uint16_t imem_latch[3] = {177, 175, 179};
    static const uint16_t imem_spacing[SLOTS] = {0, 60, 303};
    static const uint8_t tap_expected[PATHS][PHASES] = {
        {4, 6, 4, 6, 4, 6}, {196, 202, 200, 198, 200, 198}, {176, 174, 180, 178, 176, 178},
    };

    for (unsigned i = 0; i < p->count; ++i) {
        struct row *const r = &p->row[i];
        const unsigned residue = r->phase % 3;
        const unsigned issue = slot(r->arm);
        const unsigned path = r->path;
        const bool hot = path == HOT, dram = path == DRAM;
        const int read = hot ? hot_read[residue][issue] : dram ? dram_read[issue] : imem_read[issue];
        const int clocks_expected = sham[path][residue] +
                                    (read_clock(r->arm) ? read : 0) +
                                    (r->arm == OTHER_ROW ? next_row[residue] : 0);
        exact_time(result, r, 2 * r->clocks, 2 * clocks_expected);

        const struct sample *const s = &r->sample;
        if (tap(r->arm)) {
            const int projection = 4 * (int)(s->count - s->open[2]) - 2 * (int)half(s->open);
            exact_time(result, r, projection, tap_expected[path][r->phase]);
        }
        if (read_clock(r->arm)) {
            const int expected = hot ? hot_latch[residue][issue] :
                                 dram ? dram_latch[residue] + dram_spacing[issue] :
                                        imem_latch[residue] + imem_spacing[issue];
            exact_time(result, r, latch(s), expected);
        }
        p->flags |= r->flags;
    }
}

static void fetch_resume(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    struct packet *const p = &PACKET;
    const uint32_t start = TICKS_READ();
    memset(p, 0, offsetof(struct packet, row));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->expected = ROWS;
    p->stride = sizeof *p->row;
    p->pc[HOT] = FRT_CODE + FRT_BODY_OFFSET;
    p->pc[DRAM] = p->pc[HOT] | 0x20000000u;
    p->pc[IMEM] = FRT_IMEM;
    p->caller = FRT_CODE;
    p->call = FRT_CODE + 4 * (frt_call - frt_image);
    p->resume = FRT_CODE + 4 * (frt_resume - frt_image);
    p->primers[0] = FRT_PRIMER;
    p->primers[1] = FRT_OTHER;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->shadow = dpc[DPC_CURRENT];
    p->sp = *sp_status;
    p->status = dpc[DPC_STATUS];
    p->vi = vi[0];
    if (p->vi || !(ri[0] & RI_ENABLED) || (p->sp & 13) != SP_STATUS_HALTED) {
        p->flags = BAD_SETUP;
        goto finish;
    }

    accu_install_code((void *)FRT_CODE, frt_image, (frt_image_end - frt_image) * sizeof *frt_image);
    seed_primer(FRT_PRIMER);
    seed_primer(FRT_OTHER);
    for (unsigned order = 0; order < ORDERS; ++order) {
        const bool reverse = (order != 0) != (p->profile == 2);
        for (unsigned i = 0; i < PHASES * CELLS; ++i) {
            const unsigned cell = reverse ? PHASES * CELLS - 1 - i : i;
            const unsigned local = cell % CELLS;
            struct row *const r = &p->row[p->count++];
            *r = (struct row){.order = order, .phase = cell / CELLS,
                              .path = local == CELLS - 1 ? DRAM : local / MATRIX,
                              .arm = local == CELLS - 1 ? OTHER_ROW : local % MATRIX};
            measure(r, p);
            p->flags |= r->flags;
        }
    }
    if (accu_refresh_devices_busy() || vi[0])
        p->flags |= BAD_SETUP;

finish:
    p->elapsed = TICKS_READ() - start;
    if (!p->flags && p->count != p->expected)
        p->flags = BAD_SETUP;
    if (!p->flags && !matched_bank(p))
        p->flags = BAD_MATCH;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p);
    accu_probe_capture(ID, p, offsetof(struct packet, row) + p->count * sizeof *p->row);
}

static const struct accu_parameter_range ranges[] = {{1, 2, 1, "Fetch resume with reciprocal starting order"}};
static const struct accu_parameters parameters = {.ranges = ranges, .range_count = 1};
const struct accu_test_meta accu_meta_4018 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdp_fetch_resume_tests) = {
    ACCU_ON_DEMAND(ID, "rdp.fetch-resume-register-turn (half CPU clocks)", fetch_resume,
                   .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4018),
    {0},
};
