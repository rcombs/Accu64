#include "refresh.h"

enum {
    PPR_SCOPE = 2, PPR_MAGIC = 0x50505231, /* PPR1 */
    PPR_LEAD = 2048, PPR_DELAYS = 4, PPR_BAD_WINDOW = 64, PPR_BAD_DOMAIN = 128, PPR_BAD_TIMING = 256,
};
static const struct ppr_arm {
    uint16_t bytes, last_clear;
    uint8_t pgs, prime;
} ppr_arms[] = {
    {128,  1191, 7, 0}, {128,  1191, 6, 0}, {128,  1191, 5, 0},
    {512,  4562, 7, 0}, {1024, 9117, 7, 0},
    {2048, 18226, 7, 0}, {2048, 18469, 6, 0}, {2048, 18955, 5, 0}, {2048, 18230, 7, 1},
    {4096, 36450, 7, 0}, {4096, 36936, 6, 0}, {4096, 37908, 5, 0}, {4096, 36454, 7, 1},
};
enum { PPR_ARMS = LEN(ppr_arms), PPR_CELLS = PPR_DELAYS * PPR_ARMS, PPR_ROWS = PBD_VISITS * PPR_CELLS };

struct ppr_live {
    struct pbd_clock clock;
    uint32_t origin, target;
};
struct ppr_row {
    struct pbd_row base;
    uint32_t pgs, delay, opened_pgs, terminal_pgs, restored_pgs;
    struct accu_refresh_edge edge;
    uint32_t paused_ri;
};
struct ppr_packet {
    struct pbd_header header;
    uint32_t origin, lead;
    struct ppr_row rows[PPR_ROWS];
};
#define PPR_LIVE (*(struct ppr_live *)(ACCU_SCRATCH(isolated_fill_live) + 0x100))
#define PPR_PACKET (*(struct ppr_packet *)ACCU_SCRATCH(probe_packet))
#define PPR_OFFSET(symbol) (PBD_CODE_BYTES / 4 + ((symbol) - ppr_prepare))

extern const uint32_t ppr_gate[], ppr_gate_end[], ppr_prepare[], ppr_return_prime[], ppr_prime_resume[];
extern const uint32_t ppr_poll_start[], ppr_choose_delay[], ppr_return_poll[], ppr_end[];
extern const uint32_t pbd_launch_phase[], pbp_after_offer[];

_Static_assert(offsetof(struct ppr_live, origin) == PPR_ORIGIN &&
               offsetof(struct ppr_live, target) == PPR_TARGET && sizeof PPR_LIVE <= PBD_STACK_TOP - 80 &&
               sizeof(struct ppr_row) == 220 && offsetof(struct ppr_packet, rows) == 132 &&
               sizeof PPR_PACKET <= ACCU_probe_packet_BYTES &&
               PPR_CODE_BYTES <= ACCU_cache_pressure_code_BYTES && !(PPR_CODE_BYTES & 31),
               "PPR1 live timing, image and packet placement");

static void ppr_branch(uint32_t *image, unsigned from, unsigned to)
{
    image[from] = 0x10000000u | ((to - from - 1) & 0xffffu);
}

static void ppr_install(unsigned delay)
{
    uint32_t image[PPR_CODE_BYTES / 4];
    memcpy(image, pbd_runner, PBD_CODE_BYTES);
    memcpy(image + PBD_CODE_BYTES / 4, ppr_prepare, (ppr_end - ppr_prepare) * 4);
    memcpy(image + (pbd_launch_phase - pbd_runner), ppr_gate, (ppr_gate_end - ppr_gate) * 4);
    image[pcs_warm_end - pbd_runner] = (*pcs_warm_end & 0xffff0000u) | PPR_CODE_BYTES;
    ppr_branch(image, pcs_before_prime - pbd_runner, PPR_OFFSET(ppr_prepare));
    image[pcs_before_prime + 1 - pbd_runner] = 0;
    ppr_branch(image, PPR_OFFSET(ppr_return_prime), ppr_prime_resume - pbd_runner);
    ppr_branch(image, pbp_after_offer - pbd_runner, PPR_OFFSET(ppr_poll_start));
    image[pbp_after_offer + 1 - pbd_runner] = 0;
    ppr_branch(image, PPR_OFFSET(ppr_choose_delay), PPR_OFFSET(ppr_return_poll) - 2 * delay);
    ppr_branch(image, PPR_OFFSET(ppr_return_poll), pbd_poll - pbd_runner);
    accu_install_code(CODE, image, sizeof image);
}

static void ppr_capture(struct accu_result *result)
{
    (void)result;
    struct ppr_packet *const p = &PPR_PACKET;
    p->header.elapsed = TICKS_READ() - p->header.elapsed;
    accu_probe_capture(PCS_ID, p, offsetof(struct ppr_packet, rows) + p->header.complete * sizeof(struct ppr_row));
}

static bool ppr_visit(struct accu_result *result, struct ppr_packet *p, unsigned visit, unsigned cell)
{
    const struct ppr_arm *const arm = &ppr_arms[cell % PPR_ARMS];
    struct ppr_row *const r = &p->rows[p->header.complete++];
    *r = (struct ppr_row){.base = {.visit = visit, .bytes = arm->bytes, .prime = arm->prime},
                         .pgs = arm->pgs, .delay = cell / PPR_ARMS};
    const uint32_t source = p->header.source;
    if (!pbd_prepare(&p->header, &r->base, source, 0))
        return false;

    pi[DOM1_PGS] = r->pgs;
    r->opened_pgs = pi[DOM1_PGS];
    bool ran = false;
    if (r->opened_pgs != r->pgs) {
        r->base.flags |= PPR_BAD_DOMAIN;
    } else if (!accu_refresh_rising_window(result, false, &r->edge)) {
        r->base.flags |= PPR_BAD_WINDOW;
    } else {
        PPR_LIVE.origin = p->origin;
        PPR_LIVE.target = r->edge.upper + p->lead;
        ((void (*)(struct pbd_clock *, void *))CODE)(&PBD_LIVE, CODE);
        r->paused_ri = *ri;
        const bool resumed = accu_refresh_resume(result);
        ran = pbd_finish(&p->header, &r->base, source, 0, p->origin, true);
        const struct pbd_clock *const c = &r->base.time;
        const uint32_t opening = c->phase[2] - r->edge.upper;
        if (!resumed || r->edge.upper - r->edge.lower > 128 || opening - p->lead > 128 ||
            (r->paused_ri & (RI_ENABLE | RI_BANK)) != RI_BANK || c->ri_before != r->paused_ri)
            r->base.flags |= PPR_BAD_WINDOW;
    }

    if (!(pi[REG_STATUS] & (PI_DMA_BUSY | IO_BUSY))) {
        r->terminal_pgs = pi[DOM1_PGS];
        pi[DOM1_PGS] = p->header.domain[2];
        r->restored_pgs = pi[DOM1_PGS];
    }
    if (r->terminal_pgs != r->pgs || r->restored_pgs != p->header.domain[2] ||
        pi[DOM1_LAT] != p->header.domain[0] || pi[DOM1_PWD] != p->header.domain[1] ||
        pi[DOM1_RLS] != p->header.domain[3])
        r->base.flags |= PPR_BAD_DOMAIN;
    p->header.flags |= r->base.flags;
    return ran;
}

static void ppr_score(struct accu_result *result, struct ppr_packet *p)
{
    for (unsigned base = 0; base < PPR_ROWS; base += PPR_ARMS) {
        uint32_t lo = 0, hi = UINT32_MAX;
        const uint32_t ri_word = p->rows[base].paused_ri;
        for (unsigned i = 0; i < PPR_ARMS; ++i) {
            struct ppr_row *const r = &p->rows[base + i];
            const struct pbd_clock *const c = &r->base.time;
            const uint32_t open = c->phase[2];
            const uint32_t age_lo = open - r->edge.upper, age_hi = open - r->edge.lower;
            if (age_lo > lo)
                lo = age_lo;
            if (age_hi < hi)
                hi = age_hi;
            if (r->paused_ri != ri_word)
                r->base.flags |= PPR_BAD_WINDOW;

            const unsigned arm = r->base.visit ? PPR_ARMS - 1 - i : i;
            const unsigned last = ppr_arms[arm].last_clear;
            /* The poll repeats every four Count. The four delays move its
               last-clear read through residues 3, 0, 1 and 2. */
            const uint32_t clear = last - ((last + 1 - r->delay) & 3);
            const uint32_t measured[] = {c->raw.lo - open, c->raw.hi - open, c->issue_hi - open};
            const uint32_t expected[] = {clear, clear + 5, 1};
            for (unsigned j = 0; j < LEN(measured); ++j) {
                accu_timing_check(result, measured[j], expected[j], expected[j]);
                if (measured[j] != expected[j])
                    r->base.flags |= PPR_BAD_TIMING;
            }
            p->header.flags |= r->base.flags;
        }
        if (lo > hi)
            p->header.flags |= PPR_BAD_WINDOW;
    }
    if (p->header.flags & ~PPR_BAD_TIMING)
        accu_exact(result, p->header.flags & ~PPR_BAD_TIMING, 0);
}

static void ppr_test(struct accu_result *result)
{
    struct ppr_packet *const p = &PPR_PACKET;
    const bool ready = pbd_setup(&p->header, TICKS_READ(), true, PPR_MAGIC, 1, sizeof(struct ppr_row), PPR_ROWS, 0);
    p->header.full = PPR_SCOPE;
    p->lead = PPR_LEAD;
    p->origin = 0;
    accu_after_cleanup(ppr_capture);
    if (!ready || !accu_rdp_entry_phase(&p->origin) || !accu_refresh_begin(result)) {
        p->header.flags |= BAD_SETUP;
        goto done;
    }

    uint32_t *const alternate = (void *)(uintptr_t)PBD_OTHER;
    *alternate = SENTINEL_WORD;
    data_cache_hit_writeback_invalidate(alternate, 16);
    for (unsigned visit = 0; visit < PBD_VISITS; ++visit)
        for (unsigned group = 0; group < PPR_DELAYS; ++group) {
            const unsigned delay = visit ? PPR_DELAYS - 1 - group : group;
            ppr_install(delay);
            for (unsigned i = 0; i < PPR_ARMS; ++i) {
                const unsigned arm = visit ? PPR_ARMS - 1 - i : i;
                if (!ppr_visit(result, p, visit, delay * PPR_ARMS + arm))
                    goto done;
            }
        }
    pbd_final_checks(&p->header);
done:
    if (p->header.complete != PPR_ROWS)
        p->header.flags |= BAD_SETUP;
    accu_exact(result, p->header.flags, 0);
    accu_refresh_cleanup(result);
    if (!p->header.flags && result->kind == ACCU_EQUAL)
        ppr_score(result, p);
}
