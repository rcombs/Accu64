#include "cpu/count_phase.h"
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
#include <string.h>

enum { HOT, IMEM, DRAM, PATHS };
enum { VERSION, INTR, CLOCK, PORTS };
enum { REGULAR, DELAY, CLOCK_REGULAR, CLOCK_DELAY, ADJACENT, DEPENDENT, LOAD_CASES };
enum {
    ID = 4037, MAGIC = 0x4d494f31, /* MIO1 */
    PHASES = 6, ORDERS = 2, PER_PORT = 4, PUBLICATION = PORTS * PER_PORT,
    ARMS = PUBLICATION + 4, ROWS = ORDERS * PHASES * PATHS * ARMS,
    COMPACT_PATHS = 2, COMPACT_ARMS = PER_PORT,
    RI_BANK = 0x10000, RI_ON = 0x20000, CLOCK_MASK = 0xffffff,
    MI_VERSION_WORD = 0x02020102, GUARD = 0x91cd306f,
    BAD_SETUP = 1, BAD_PHASE = 2, BAD_BANK = 4, BAD_BODY = 8, BAD_DATA = 16,
    BAD_CLOCK = 32, BAD_MATCH = 64, BAD_TIMING = 128,
};

struct row {
    uint32_t order, phase, path, arm, flags, clocks;
    int32_t projection;
    uint32_t intr;
    struct frt_sample sample;
};

struct report {
    uint32_t magic, version, profile, expected, complete, flags, stride, origin;
    uint32_t body[PATHS], call, resume, sp, dp, cursor, intr, mask, vi[4], elapsed;
    struct row rows[ROWS];
};

#define LIVE (*(struct frt_sample *)ACCU_SCRATCH(dcr_work))
#define REPORT (*(struct report *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof LIVE == FRT_SAMPLE_BYTES && sizeof REPORT <= ACCU_probe_packet_BYTES &&
               offsetof(struct report, rows) == 92 && sizeof(struct row) == 160,
               "MIO1 uses the fixed FRT1 caller and a bounded trace");
_Static_assert((FRT_CODE + FRT_BODY_OFFSET) % 32 == 0 && FRT_IMEM % 32 == 0 &&
               FRT_BODY_WORDS == 8 && FRT_CODE + FRT_BODY_OFFSET + 32 == (FRT_PRIMER & ~0x20000000u),
               "Fixed single-line body with same-row uncached primer");

extern const uint32_t mio_body[FRT_BODY_WORDS], mio_port[PORTS][2], mio_use[2];
static volatile uint32_t *const vi = (void *)0xa4400000u;
static volatile const uint32_t *const mi = (void *)0xa4300000u;

static unsigned half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static unsigned phase_at(const uint32_t stamp[3], uint32_t origin)
{
    return (2 * ((stamp[2] - origin) % 3) + half(stamp)) % PHASES;
}

static bool read_cycles(const uint32_t open[3], const uint32_t close[3], uint32_t *clocks)
{
    const uint32_t stamps[6] = {open[0], open[1], open[2], close[0], close[1], close[2]};
    return accu_count_phase_cycles(stamps, clocks);
}

static int clock_projection(const struct frt_reference *reference, const uint32_t open[3], uint32_t clock)
{
    const int cpu = 2 * (int)(open[2] - reference->open[2]) +
                    (int)half(open) - (int)half(reference->open);
    return 3 * (int)((clock - reference->value) & CLOCK_MASK) - 2 * cpu;
}

static unsigned check_sample(struct row *r, const struct report *p, unsigned port, bool load, bool dependent)
{
    const struct frt_sample *const s = &r->sample;
    if (!s->done || (s->ri[0] & (RI_BANK | RI_ON)) != (RI_BANK | RI_ON) || s->ri[0] != s->ri[1] ||
        s->edge[1] - s->edge[0] > 96 || s->prime_lo - s->edge[1] < FRT_SETTLE ||
        s->prime_hi - s->edge[1] >= FRT_LAUNCH || s->open[2] - s->edge[1] < FRT_LAUNCH ||
        s->open[2] - s->edge[1] > FRT_LAUNCH + 64 || s->ref[1].close[2] - s->edge[0] > 1024)
        return BAD_BANK;
    if (!read_cycles(s->open, s->close, &r->clocks) || r->clocks > 512 ||
        phase_at(s->open, p->origin) != r->phase)
        return BAD_PHASE;
    for (unsigned i = 0; i < 2; ++i) {
        const struct frt_reference *const ref = &s->ref[i];
        uint32_t clocks;
        if (!read_cycles(ref->open, ref->close, &clocks) || phase_at(ref->open, p->origin) ||
            ref->value > CLOCK_MASK)
            return BAD_CLOCK;
    }
    const int drift = clock_projection(&s->ref[0], s->ref[1].open, s->ref[1].value);
    if (drift < -6 || drift > 6)
        return BAD_CLOCK;
    if (s->prime_value != FRT_PRIME_WORD || s->count)
        return BAD_BODY;

    const uint32_t expected = !load ? 0 : port == VERSION ? MI_VERSION_WORD : p->intr;
    if (s->marker != (FRT_MARK ^ (dependent ? expected : 0)))
        return BAD_DATA;
    if (load && port == CLOCK) {
        r->projection = clock_projection(&s->ref[0], s->open, s->clock);
        if (s->clock > CLOCK_MASK || r->projection < -64 || r->projection > 2 * (int)r->clocks + 2)
            return BAD_CLOCK;
    } else if (s->clock != expected) {
        return BAD_DATA;
    }
    return 0;
}

static void measure(struct row *r, const struct report *p)
{
    const bool load = r->arm & 1;
    const bool publication = r->arm >= PUBLICATION;
    const bool dependent = publication && (r->arm & 2);
    const unsigned port = publication ? VERSION : r->arm / PER_PORT;
    const unsigned slot = publication ? 4 : r->arm & 2 ? 7 : 5;
    uint32_t body[FRT_BODY_WORDS];
    memcpy(body, mio_body, sizeof body);
    body[1] = mio_port[port][0];
    body[slot] = load ? mio_port[port][1] : mio_body[3];
    if (publication)
        body[5] = mio_use[dependent];

    /* Always install identical words in both backing stores. FRT1
       warms the full caller, hot body and live ledger after all C
       accesses. The prime is the last external access before JALR.
       Count is half PClock (VR4300 UM §6.3.3). The odd-spaced taps
       resolve both halves. JR's delay slot precedes its cached
       target (instruction description, Chapter 16). */
    accu_install_code((void *)(uintptr_t)p->body[HOT], body, sizeof body);
    volatile uint32_t *const imem = (void *)FRT_IMEM;
    for (unsigned i = 0; i < FRT_BODY_WORDS; ++i)
        imem[i] = body[i];
    LIVE = (struct frt_sample){.pointer = FRT_PRIMER};
    dma_barrier();
    frt_run(&LIVE, p->body[r->path], p->origin, r->phase);

    r->sample = LIVE;
    r->intr = mi[2];
    r->flags = check_sample(r, p, port, load, dependent);
    const volatile uint32_t *const dram = (void *)(uintptr_t)p->body[DRAM];
    for (unsigned i = 0; i < FRT_BODY_WORDS; ++i)
        if (imem[i] != body[i] || dram[i] != body[i])
            r->flags |= BAD_BODY;
    if (*(volatile const uint32_t *)(FRT_PRIMER + 4) != GUARD)
        r->flags |= BAD_BODY;
    if (r->intr != p->intr || mi[3] != p->mask || dpc[DPC_STATUS] != p->dp ||
        dpc[DPC_CURRENT] != p->cursor || *sp_status != p->sp)
        r->flags |= BAD_SETUP;
}

static bool matched_bank(const struct report *p)
{
    uint32_t low[PHASES] = {0};
    uint32_t high[PHASES] = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct row *const r = &p->rows[i];
        const struct frt_sample *const s = &r->sample;
        const uint32_t lo = s->open[2] - s->edge[1], hi = s->open[2] - s->edge[0];
        if (lo > low[r->phase])
            low[r->phase] = lo;
        if (hi < high[r->phase])
            high[r->phase] = hi;
    }
    for (unsigned phase = 0; phase < PHASES; ++phase)
        if (low[phase] > high[phase])
            return false;
    return true;
}

static void exact_time(struct accu_result *result, struct row *r, int actual, int expected)
{
    accu_timing_check(result, actual, expected, expected);
    if (actual != expected)
        r->flags |= BAD_TIMING;
}

static void score(struct accu_result *result, struct report *p)
{
    /* CPU clocks indexed by the actual opening modulo three. Both
       Count halves qualified the same duration at each RCP residue.
       MI_VERSION and the stable MI_INTR return have the same costs. */
    static const uint16_t sham[PATHS][3] = {{11, 11, 11}, {242, 241, 243}, {267, 269, 268}};
    static const uint8_t added[PATHS][LOAD_CASES][3] = {
        [HOT] = {{10, 11, 11}, {11, 10, 11}, {21, 21, 22}, {22, 21, 21}, {11, 10, 11}, {12, 11, 12}},
        [IMEM] = {{10, 10, 10}, {11, 11, 11}, {21, 21, 21}, {22, 22, 22}, {9, 9, 9}, {12, 12, 12}},
        [DRAM] = {{12, 12, 12}, {10, 10, 10}, {23, 23, 23}, {21, 21, 21}, {12, 12, 12}, {12, 12, 12}},
    };
    static const uint16_t projected[PATHS][2][3] = {
        [HOT] = {{12, 13, 14}, {18, 16, 17}},
        [IMEM] = {{417, 415, 419}, {480, 478, 482}},
        [DRAM] = {{462, 466, 464}, {528, 532, 530}},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        struct row *const r = &p->rows[i];
        const unsigned residue = r->phase % 3;
        const bool load = r->arm & 1;
        const unsigned site = (r->arm & 2) != 0;
        const unsigned kind = r->arm >= PUBLICATION ? ADJACENT + site :
                              r->arm / PER_PORT == CLOCK ? CLOCK_REGULAR + site : REGULAR + site;
        const int added_clocks = load ? added[r->path][kind][residue] : 0;
        exact_time(result, r, 2 * (int)r->clocks, 2 * (sham[r->path][residue] + added_clocks));
        if (load) {
            const bool reverse = (r->order != 0) != (p->profile == 2);
            const struct row *const control = reverse ? r + 1 : r - 1;
            exact_time(result, r, 2 * ((int)r->clocks - (int)control->clocks), 2 * added_clocks);
            if (kind == CLOCK_REGULAR || kind == CLOCK_DELAY)
                exact_time(result, r, r->projection, projected[r->path][site][residue]);
        }
        p->flags |= r->flags;
    }
}

static void mi_overlap(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t start = TICKS_READ();
    struct report *const p = &REPORT;
    memset(p, 0, offsetof(struct report, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    const bool compact = p->profile == 0 || p->profile == 3;
    const unsigned paths = compact ? COMPACT_PATHS : PATHS;
    const unsigned arms = compact ? COMPACT_ARMS : ARMS;
    const unsigned cells = PHASES * paths * arms;
    p->expected = ORDERS * cells;
    p->stride = sizeof *p->rows;
    p->body[HOT] = FRT_CODE + FRT_BODY_OFFSET;
    p->body[IMEM] = FRT_IMEM;
    p->body[DRAM] = p->body[HOT] | 0x20000000u;
    p->call = FRT_CODE + 4 * (frt_call - frt_image);
    p->resume = FRT_CODE + 4 * (frt_resume - frt_image);

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    vi[4] = 0;
    dma_barrier();
    p->sp = *sp_status;
    p->dp = dpc[DPC_STATUS];
    p->cursor = dpc[DPC_CURRENT];
    p->intr = mi[2];
    p->mask = mi[3];
    p->vi[0] = vi[0];
    p->vi[1] = vi[4];
    p->vi[2] = vi[9];
    p->vi[3] = vi[10];
    if (p->vi[0] || p->intr || mi[1] != MI_VERSION_WORD || (p->sp & 13) != SP_STATUS_HALTED) {
        p->flags = BAD_SETUP;
        goto finish;
    }

    accu_install_code((void *)FRT_CODE, frt_image, (frt_image_end - frt_image) * sizeof *frt_image);
    volatile uint32_t *const prime = (void *)FRT_PRIMER;
    data_cache_hit_writeback_invalidate(CachedAddr(prime), 8);
    prime[0] = FRT_PRIME_WORD;
    prime[1] = GUARD;
    for (unsigned order = 0; order < ORDERS; ++order) {
        const bool reverse = (order != 0) != (p->profile == 2);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = reverse ? cells - 1 - i : i;
            struct row *const r = &p->rows[p->complete++];
            *r = (struct row){.order = order, .phase = cell / (paths * arms),
                              .path = cell / arms % paths, .arm = cell % arms};
            measure(r, p);
            p->flags |= r->flags;
        }
    }
    if (accu_refresh_devices_busy() || vi[0] || vi[9] != p->vi[2] || vi[10] != p->vi[3] ||
        mi[2] != p->intr || mi[3] != p->mask || mi[1] != MI_VERSION_WORD)
        p->flags |= BAD_SETUP;

finish:
    if (!p->flags && p->complete != p->expected)
        p->flags |= BAD_SETUP;
    if (!p->flags && !matched_bank(p))
        p->flags |= BAD_MATCH;
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        score(result, p);
    accu_probe_capture(ID, p, offsetof(struct report, rows) + p->complete * sizeof *p->rows);
}

ACCU_TEST_TABLE(accu_rdp_mi_overlap_tests) = {
    {ID, "mi.register-opcode-overlap (half CPU clocks)", mi_overlap,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
