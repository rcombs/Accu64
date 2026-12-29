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
    RETURN_ID = 4053, RETURN_MAGIC = 0x4d495231, /* MIR1 */
    PHASES = 6, ORDERS = 2, PER_PORT = 4, PUBLICATION = PORTS * PER_PORT,
    ARMS = PUBLICATION + 4, ROWS = ORDERS * PHASES * PATHS * ARMS,
    COMPACT_PATHS = 2, COMPACT_ARMS = PER_PORT,
    GAPS = 3, ROUTES = 2, PORT_CASES = GAPS * ROUTES,
    CONSUMERS = PORTS * PORT_CASES, NEXT_CASES = CONSUMERS + ROUTES,
    RETURN_ARMS = 2 * (NEXT_CASES + 2), RETURN_COMPACT_ARMS = 2 * (PORT_CASES + ROUTES + 2),
    PREFIX_WORDS = 4, SUFFIX_WORDS = 4, LOCAL_WORDS = 16 + SUFFIX_WORDS,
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
_Static_assert(RETURN_ARMS <= PATHS * ARMS &&
               MIR_HOT_SUFFIX >= (FRT_PRIMER & ~0x20000000u) + 8 &&
               MIR_HOT_SUFFIX + 4 * SUFFIX_WORDS <= FRT_CODE + FRT_IMAGE_BYTES &&
               MIR_LOCAL_SUFFIX == FRT_IMEM + 4 * (LOCAL_WORDS - SUFFIX_WORDS),
               "MIR1 fits the existing packet and caller without replacing the primer");

/* Unsized assembly labels keep overlay words out of GP-relative small data. */
extern const uint32_t mio_body[FRT_BODY_WORDS], mio_port[PORTS][2], mio_use[];
extern const uint32_t mir_prefix[PREFIX_WORDS], mir_redirect[], mir_return[];
extern const uint32_t mir_hot[], mir_local[], mir_next[];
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

static unsigned return_port(unsigned variant)
{
    return variant < CONSUMERS ? variant / PORT_CASES : VERSION;
}

static void measure_return(struct row *r, const struct report *p)
{
    /* Cross the six redirect paths with three ports. The last four
       pairs isolate an adjacent consumer and a JR to the fallthrough. */
    const unsigned variant = r->arm / 2;
    const bool load = r->arm & 1;
    const bool dependent = variant >= CONSUMERS && variant < NEXT_CASES;
    const bool inline_tail = variant >= NEXT_CASES;
    const bool hot = dependent ? variant == CONSUMERS : !inline_tail && variant % PORT_CASES < GAPS;
    const unsigned gap = dependent ? GAPS - 1 : variant % GAPS;
    const unsigned port = return_port(variant);
    const uint32_t *const address = inline_tail ? mir_next : hot ? mir_hot : mir_local;
    uint32_t body[LOCAL_WORDS] = {0};
    uint32_t suffix[SUFFIX_WORDS] = {0};
    memcpy(body, mir_prefix, sizeof mir_prefix);
    body[0] = address[0];
    body[1] = mio_port[port][0];
    body[3] = address[1];
    body[4] = load ? mio_port[port][1] : mio_body[3];

    /* Keep the executed word count constant. Move two independent XORs
       between the pre-redirect slots and the suffix. JR's delay slot
       also holds an independent XOR (VR4300 UM, p. 438). */
    if (inline_tail) {
        body[5] = variant == NEXT_CASES ? 0 : *mir_redirect;
        body[6] = body[7] = body[8] = mio_use[0];
        memcpy(body + 9, mir_return, 2 * sizeof *mir_return);
    } else {
        for (unsigned i = 0; i < gap; ++i)
            body[5 + i] = mio_use[dependent && i == 0];
        body[5 + gap] = *mir_redirect;
        body[6 + gap] = mio_use[0];
        const unsigned trailing = GAPS - 1 - gap;
        for (unsigned i = 0; i < trailing; ++i)
            suffix[i] = mio_use[0];
        memcpy(suffix + trailing, mir_return, 2 * sizeof *mir_return);
        memcpy(body + LOCAL_WORDS - SUFFIX_WORDS, suffix, sizeof suffix);
    }

    /* All installation precedes the original FRT1 warm, BANK gate and
       final RDRAM prime. Its 1 KiB I-cache warm covers the hot suffix. */
    accu_install_code((void *)MIR_HOT_SUFFIX, suffix, sizeof suffix);
    volatile uint32_t *const imem = (void *)FRT_IMEM;
    for (unsigned i = 0; i < LOCAL_WORDS; ++i)
        imem[i] = body[i];
    LIVE = (struct frt_sample){.pointer = FRT_PRIMER};
    dma_barrier();
    frt_run(&LIVE, FRT_IMEM, p->origin, r->phase);

    r->sample = LIVE;
    r->intr = mi[2];
    r->flags = check_sample(r, p, port, load, dependent);
    for (unsigned i = 0; i < LOCAL_WORDS; ++i)
        if (imem[i] != body[i])
            r->flags |= BAD_BODY;
    const volatile uint32_t *const installed = UncachedAddr((void *)MIR_HOT_SUFFIX);
    for (unsigned i = 0; i < SUFFIX_WORDS; ++i)
        if (installed[i] != suffix[i])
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

static void score_return(struct accu_result *result, struct report *p)
{
    /* The opening residues select the absolute sham and CLOCK latch.
       The matched durations repeat on both Count halves. Layout changes
       the number of uncached IMEM fetches before the hot destination. */
    static const uint16_t sham[4][3] = {
        {216, 215, 217}, {245, 244, 246}, {274, 273, 275}, {332, 331, 333},
    };
    static const uint16_t projection[3] = {357, 355, 359};
    for (unsigned i = 0; i < p->complete; ++i) {
        struct row *const r = &p->rows[i];
        const unsigned variant = r->arm / 2;
        const unsigned residue = r->phase % 3;
        const bool load = r->arm & 1;
        const bool clock = return_port(variant) == CLOCK;
        const bool dependent = variant >= CONSUMERS && variant < NEXT_CASES;
        const unsigned route = variant < CONSUMERS ? variant % PORT_CASES :
                               variant == CONSUMERS ? GAPS - 1 : GAPS;
        const unsigned setup = route < GAPS ? route : GAPS;
        const int added = clock ? 21 : dependent ? 12 : route == 0 ? 10 : 9;
        exact_time(result, r, 2 * (int)r->clocks, 2 * (sham[setup][residue] + (load ? added : 0)));
        if (load) {
            const bool reverse = (r->order != 0) != (p->profile == ACCU_RECIPROCAL_REVERSE);
            const struct row *const control = reverse ? r + 1 : r - 1;
            exact_time(result, r, 2 * ((int)r->clocks - (int)control->clocks), 2 * added);
            if (clock)
                exact_time(result, r, r->projection, projection[residue]);
        }
        p->flags |= r->flags;
    }
}

static void run_overlap(struct accu_result *result, bool returning)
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
    p->magic = returning ? RETURN_MAGIC : MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    const bool compact = p->profile == ACCU_RECIPROCAL_COMPACT || (!returning && p->profile == 0);
    const unsigned paths = returning ? 1 : compact ? COMPACT_PATHS : PATHS;
    const unsigned arms = returning ? (compact ? RETURN_COMPACT_ARMS : RETURN_ARMS) :
                                     (compact ? COMPACT_ARMS : ARMS);
    const unsigned cells = PHASES * paths * arms;
    p->expected = ORDERS * cells;
    p->stride = sizeof *p->rows;
    p->body[HOT] = returning ? MIR_HOT_SUFFIX : FRT_CODE + FRT_BODY_OFFSET;
    p->body[IMEM] = FRT_IMEM;
    p->body[DRAM] = returning ? MIR_LOCAL_SUFFIX : p->body[HOT] | 0x20000000u;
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
            if (returning) {
                r->path = IMEM;
                if (compact && r->arm >= 2 * PORT_CASES)
                    r->arm += 2 * (CONSUMERS - PORT_CASES);
                measure_return(r, p);
            } else {
                measure(r, p);
            }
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
    if (!p->flags) {
        if (returning)
            score_return(result, p);
        else
            score(result, p);
    }
    accu_probe_capture(returning ? RETURN_ID : ID, p, offsetof(struct report, rows) + p->complete * sizeof *p->rows);
}

static void mi_overlap(struct accu_result *result)
{
    run_overlap(result, false);
}

static void mi_return(struct accu_result *result)
{
    run_overlap(result, true);
}

ACCU_TEST_TABLE(accu_rdp_mi_overlap_tests) = {
    {ID, "mi.register-opcode-overlap (half CPU clocks)", mi_overlap,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {RETURN_ID, "mi.return-edge-separation (half CPU clocks)", mi_return,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_reciprocal_scope},
    {0},
};
