#include "cpu/count_phase.h"
#include "fault.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "rdp_clock_epoch.h"
#include "rdp_test.h"
#include "refresh.h"
#include "scratch_code.h"
#include "test_policy.h"

#include <rdk.h>
#include <stddef.h>
#include <string.h>

enum { ALU, DMEM, IMEM, PREFIXES };
enum { PORT_CLOCK, PORT_SI, PORT_PI, PORT_MI, PORTS };
enum {
    ID = 4020, MAGIC = 0x53574531, /* SWE1 */
    FORWARD = 1, REVERSE = 2,
    PHASES = 6, ORDERS = 2, POSITIONS = 4, /* Sham, then positions 1–3. */
    CELLS = PHASES * PREFIXES * PORTS * POSITIONS, ROWS = ORDERS * CELLS,
    BODY = DCE_DMEM + 0x1000, BODY_WORDS = 11, BANK_BYTES = 0x1000,
    RI_ON = 0x20000, RI_BANK = 0x10000, CLOCK_MASK = 0xffffff,
    SEED = 0x4f03168a, GUARD = 0xb22645d7, MI_VERSION_WORD = 0x02020102,
    BAD_SETUP = 1, BAD_TAPS = 2, BAD_BANK = 4, BAD_DATA = 8,
    BAD_CLOCK = 16, BAD_CODE = 32, BAD_TIMING = 64,
};

struct sink {
    uint32_t left, word, right;
};

struct row {
    uint32_t order, phase, prefix, port, position, flags, clocks, word;
    struct sink sinks[2];
    uint32_t sp, dp;
    struct dce_ref reference[2];
    uint32_t open[3], close[3], bank[2], ri[2], marker, done;
};

struct packet {
    uint32_t magic, version, argument, expected, complete, flags, stride, origin;
    uint32_t code, body, destination[2], status[PORTS], terminal[PORTS], sp, dp, vi, elapsed;
    struct row rows[ROWS];
};

#define REPORT (*(struct packet *)ACCU_SCRATCH(probe_packet))
#define LIVE (*(struct dce_sample *)ACCU_SCRATCH(dcr_work))

_Static_assert(sizeof LIVE == DCE_SAMPLE_BYTES && sizeof REPORT <= ACCU_probe_packet_BYTES &&
               offsetof(struct packet, rows) == 96 && sizeof(struct row) == 168,
               "SWE1 caller and packet layout");
_Static_assert(!(BODY & 31) && BODY + BODY_WORDS * 4 < DCE_STORE + BANK_BYTES - 4,
               "Aligned IMEM body and disjoint guarded destination");

extern const uint32_t dce_image[], dce_body[];
extern const uint32_t swe_prefixes[PREFIXES], swe_ports[PORTS][2];

static volatile uint32_t *const body = (void *)BODY;
static volatile struct sink *const sinks[] = {
    (void *)(DCE_STORE - 4), (void *)(DCE_STORE + BANK_BYTES - 4),
};
static volatile const uint32_t *const vi_control = (void *)0xa4400000u;
static volatile const uint32_t *const port[PORTS] = {
    (void *)0xa4100010u, (void *)0xa4800018u, (void *)0xa4600010u, (void *)0xa4300004u,
};

static unsigned half(const uint32_t stamp[3])
{
    return stamp[1] - stamp[0] - 1;
}

static unsigned phase(const uint32_t stamp[3], uint32_t origin)
{
    return 2 * ((stamp[2] - origin) % 3u) + half(stamp);
}

static int between(const uint32_t first[3], const uint32_t last[3], unsigned end)
{
    return 2 * (int)(last[end] - first[2]) + (int)half(last) - (int)half(first);
}

static unsigned clock_delta(uint32_t begin, uint32_t end)
{
    return (end - begin) & CLOCK_MASK;
}

static int projection(const struct row *r)
{
    const struct dce_ref *const ref = &r->reference[0];
    return 3 * (int)clock_delta(ref->value, r->word) - 2 * between(ref->open, r->open, 2);
}

static unsigned check(struct row *r, const struct packet *p)
{
    const struct dce_ref *const before = &r->reference[0], *const after = &r->reference[1];
    if (!r->done || r->bank[1] - r->bank[0] > 96 || r->open[2] - r->bank[1] < DCE_BANK_SETTLE ||
        after->close[2] - r->bank[0] > 2048 || r->open[2] - before->open[2] > 2048 ||
        after->open[2] - r->close[0] > 2048 ||
        (r->ri[0] & (RI_ON | RI_BANK)) != (RI_ON | RI_BANK) || r->ri[0] != r->ri[1])
        return BAD_BANK;
    if (r->marker != DCE_MARK || r->sp != p->sp || r->dp != p->dp)
        return BAD_SETUP;

    const uint32_t stamps[] = {r->open[0], r->open[1], r->open[2], r->close[0], r->close[1], r->close[2]};
    if (!accu_count_phase_cycles(stamps, &r->clocks) || r->clocks > 1024 || phase(r->open, p->origin) != r->phase)
        return BAD_TAPS;
    for (unsigned i = 0; i < 2; ++i) {
        const struct dce_ref *const ref = &r->reference[i];
        const uint32_t taps[] = {ref->open[0], ref->open[1], ref->open[2], ref->close[0], ref->close[1], ref->close[2]};
        uint32_t clocks;
        if (!accu_count_phase_cycles(taps, &clocks) || clocks > 1024 ||
            phase(ref->open, p->origin) || ref->value > CLOCK_MASK)
            return BAD_CLOCK;

        const struct sink *const sampled = &r->sinks[i];
        const uint32_t expected = r->prefix == DMEM + i ? DCE_STORE : SEED;
        if (sampled->left != GUARD || sampled->word != expected || sampled->right != GUARD)
            return BAD_DATA;
    }

    const int drift = 3 * (int)clock_delta(before->value, after->value) - 2 * between(before->open, after->open, 2);
    if (drift < -6 || drift > 6)
        return BAD_CLOCK;
    if (r->position && r->port == PORT_CLOCK) {
        const int sample = projection(r);
        const int ref_window = 2 * between(before->open, before->close, 0);
        if (r->word > CLOCK_MASK || sample < -ref_window - 2 || sample > 2 * (int)r->clocks + 2)
            return BAD_CLOCK;
    } else if (r->position && r->word != p->status[r->port]) {
        return BAD_DATA;
    }
    return 0;
}

static void measure(struct row *r, const struct packet *p)
{
    uint32_t words[BODY_WORDS] = {0};
    words[0] = swe_ports[r->port][0];
    words[1] = swe_prefixes[r->prefix];
    if (r->position)
        words[1 + r->position] = swe_ports[r->port][1];
    /* Keep the SPC1 marker and return PCs, with empty delay slots. */
    words[BODY_WORDS - 3] = dce_body[8];
    words[BODY_WORDS - 2] = dce_body[7];
    for (unsigned i = 0; i < BODY_WORDS; ++i)
        body[i] = words[i];
    for (unsigned i = 0; i < 2; ++i) {
        sinks[i]->left = GUARD;
        sinks[i]->word = SEED;
        sinks[i]->right = GUARD;
    }
    memset(&LIVE, 0, sizeof LIVE);
    dma_barrier();

    /* No C work from the caller's warm/phase setup through the closing
       taps and second CLOCK reference. Only the fixed IMEM body runs. */
    ((void (*)(struct dce_sample *, uintptr_t, uint32_t, unsigned))DCE_CODE)(&LIVE, BODY, p->origin, r->phase);

    r->word = r->position ? LIVE.value[0] : 0;
    r->marker = LIVE.marker;
    r->done = LIVE.done;
    memcpy(r->reference, LIVE.ref, sizeof r->reference);
    memcpy(r->open, LIVE.open, sizeof r->open);
    memcpy(r->close, LIVE.close, sizeof r->close);
    memcpy(r->bank, LIVE.edge, sizeof r->bank);
    memcpy(r->ri, LIVE.ri, sizeof r->ri);
    for (unsigned i = 0; i < 2; ++i)
        r->sinks[i] = (struct sink){sinks[i]->left, sinks[i]->word, sinks[i]->right};
    r->sp = *sp_status;
    r->dp = dpc[DPC_STATUS];
    r->flags = check(r, p);
    for (unsigned i = 0; i < BODY_WORDS; ++i)
        if (body[i] != words[i])
            r->flags |= BAD_CODE;
}

static void exact_time(struct accu_result *result, struct row *r, int actual, int expected)
{
    accu_timing_check(result, actual, expected, expected);
    if (actual != expected)
        r->flags |= BAD_TIMING;
}

static void score(struct accu_result *result, struct packet *p)
{
    /* Both cold orders gave the same absolute sham by CPU/RCP residue.
       MI_VERSION uses a shorter and distinct load-return schedule. */
    static const uint16_t sham_clocks[] = {332, 331, 333};
    static const uint8_t store_clocks[PREFIXES] = {0, 3, 9};
    static const uint8_t load_clocks[PREFIXES][POSITIONS] = {
        {0, 21, 21, 21}, {0, 24, 21, 21}, {0, 18, 21, 21},
    };
    static const uint8_t mi_clocks[PREFIXES][POSITIONS] = {
        {0, 9, 9, 9}, {0, 15, 12, 9}, {0, 9, 9, 9},
    };
    static const uint16_t first_projection[] = {237, 235, 239};
    static const uint8_t clock_shift[PREFIXES][POSITIONS] = {
        {0, 0, 0, 0}, {0, 12, 9, 6}, {0, 12, 18, 18},
    };

    for (unsigned i = 0; i < p->complete; ++i) {
        struct row *const r = &p->rows[i];
        const unsigned prefix = r->prefix, position = r->position, residue = r->phase % 3;
        const bool reverse = (r->order != 0) != (p->argument == REVERSE);
        const int step = reverse ? -1 : 1;
        const uint8_t (*loads)[POSITIONS] = r->port == PORT_MI ? mi_clocks : load_clocks;
        const int add = loads[prefix][position];
        exact_time(result, r, 2 * (int)r->clocks, 2 * (sham_clocks[residue] + store_clocks[prefix] + add));
        if (position) {
            const struct row *const sham = r - step * (int)position;
            const struct row *const alu = r - step * (int)(prefix * PORTS * POSITIONS);
            const int cost = (int)r->clocks - (int)sham->clocks;
            exact_time(result, r, 2 * cost, 2 * add);
            if (prefix != ALU) {
                const struct row *const alu_sham = alu - step * (int)position;
                const int alu_cost = (int)alu->clocks - (int)alu_sham->clocks;
                exact_time(result, r, 2 * (cost - alu_cost), 2 * (add - loads[ALU][position]));
            }
            /* The static port values carry no internal latch timestamp.
               Only CLOCK can grade a projection relative to the reference. */
            if (r->port == PORT_CLOCK) {
                const int observed = projection(r), shift = clock_shift[prefix][position];
                const int baseline = first_projection[residue] + 60 * ((int)position - 1);
                exact_time(result, r, observed, baseline + shift);
                if (prefix != ALU)
                    exact_time(result, r, observed - projection(alu), shift);
            }
        }
        p->flags |= r->flags;
    }
}

static void test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t start = TICKS_READ();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;

    struct packet *const p = &REPORT;
    memset(p, 0, offsetof(struct packet, rows));
    p->magic = MAGIC;
    p->version = 1;
    p->argument = accu_test_argument();
    p->expected = ROWS;
    p->stride = sizeof *p->rows;
    p->code = DCE_CODE;
    p->body = BODY;
    p->destination[0] = DCE_STORE;
    p->destination[1] = DCE_STORE + BANK_BYTES;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video() || !accu_guard_rcp_origin(&p->origin) || accu_refresh_devices_busy()) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    p->sp = *sp_status;
    p->dp = dpc[DPC_STATUS];
    p->vi = *vi_control;
    for (unsigned i = PORT_SI; i < PORTS; ++i)
        p->status[i] = *port[i];
    if (p->vi || (p->sp & 13) != SP_STATUS_HALTED || (p->status[PORT_SI] & 7) ||
        (p->status[PORT_PI] & 3) || p->status[PORT_MI] != MI_VERSION_WORD) {
        p->flags = BAD_SETUP;
        goto finish;
    }
    accu_install_code((void *)DCE_CODE, dce_image, DCE_IMAGE_BYTES);

    for (unsigned order = 0; order < ORDERS; ++order) {
        const bool reverse = (order != 0) != (p->argument == REVERSE);
        for (unsigned i = 0; i < CELLS; ++i) {
            const unsigned cell = reverse ? CELLS - 1 - i : i;
            struct row *const r = &p->rows[p->complete++];
            *r = (struct row){.order = order, .phase = cell / (PREFIXES * PORTS * POSITIONS),
                              .prefix = cell / (PORTS * POSITIONS) % PREFIXES,
                              .port = cell / POSITIONS % PORTS, .position = cell % POSITIONS};
            measure(r, p);
            p->flags |= r->flags;
        }
    }
    for (unsigned i = PORT_SI; i < PORTS; ++i) {
        p->terminal[i] = *port[i];
        if (p->terminal[i] != p->status[i])
            p->flags |= BAD_SETUP;
    }
    if (accu_refresh_devices_busy() || *vi_control)
        p->flags |= BAD_SETUP;

finish:
    p->elapsed = TICKS_READ() - start;
    accu_exact(result, p->flags, 0);
    if (!p->flags && p->complete == p->expected)
        score(result, p);
    accu_probe_capture(ID, p, offsetof(struct packet, rows) + p->complete * sizeof *p->rows);
}

static const struct accu_parameter_range range = {FORWARD, REVERSE, 1, "External-word sweep in reciprocal order"};
static const struct accu_parameters parameters = {.ranges = &range, .range_count = 1};
const struct accu_test_meta accu_meta_4020 = {.parameters = &parameters};

ACCU_TEST_TABLE(accu_rdp_sp_external_word_tests) = {
    {ID, "sp.store-external-word-turn (half CPU clocks)", test,
     .flags = ACCU_TEST_RCP_PHASE_ENTRY | ACCU_TEST_CLEAR_PI, .meta = &accu_meta_4020},
    {0},
};
