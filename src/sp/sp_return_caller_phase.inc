#include "sp_product_store_return_layout.h"

enum {
    PCP_ID = 4147, PCP_MAGIC = 0x50435031, PCP_PREFIX_SEED = 0x3958be74,
};
enum { PCP_STRAIGHT = 3, PCP_PATHS = 4, PCP_COMPACT_LENGTHS = 2 };
static const unsigned pcp_forms[] = {
    PSR_RETURN_REG | PSR_NO_HI | PSR_NO_LO,
    PSR_RETURN_REG | PSR_NO_HI,
    PSR_RETURN_REG,
};
enum { PCP_FORMS = sizeof pcp_forms / sizeof *pcp_forms };

struct pcp_row {
    struct psr_row leaf;
    uint32_t path, store, word, guard;
};

extern const uint32_t pcp_caller[], pcp_caller_end[], pcp_prefix_store[], pcp_branches[];
extern const uint32_t psr_gate[], pcp_gate[];
static uint32_t pcp_original[2];

_Static_assert(sizeof(struct psr_packet) + PCP_PATHS * 2 * PCP_FORMS * PSR_LOAD_LENGTHS *
               PHASES * sizeof(struct pcp_row) <= ACCU_probe_packet_BYTES &&
               PSR_DATA + PCP_WORD_OFFSET + 4 < IMEM + 4096, "PCP1 packet and prefix backing words");

static void pcp_install(unsigned form, unsigned path, bool store)
{
    uint32_t image[PSR_WORDS];
    psr_prepare_image(image, form);
    memcpy(image, pcp_caller, (pcp_caller_end - pcp_caller) * sizeof *image);
    image[0] = pcp_branches[path];
    if (store)
        image[1] = *pcp_prefix_store;
    psr_install_image(image);
}

static void pcp_capture(struct accu_result *result)
{
    struct psr_packet *const p = psr_report;
    const unsigned slot = PCP_WORD_OFFSET / 4;
    p->restored = psr_restored() && psr_data[slot] == pcp_original[0] &&
        psr_data[slot + 1] == pcp_original[1];
    if (!p->restored)
        p->flags |= BAD_DEVICE;
    if (p->count != p->expected)
        p->flags |= BAD_PHASE;
    accu_probe_capture(PCP_ID, p, sizeof *p + p->count * sizeof(struct pcp_row));
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void pcp_visit(const struct psr_packet *p, struct pcp_row *r)
{
    const unsigned slot = PCP_WORD_OFFSET / 4;
    /* psr_visit seeds and verifies the guard immediately before slot. */
    psr_data[slot] = PCP_PREFIX_SEED;
    psr_data[slot + 1] = GUARD;
    psr_visit(p, &r->leaf, PCP_GATE_AGE, PCP_LINK);
    r->word = psr_data[slot];
    r->guard = psr_data[slot + 1];
}

static void pcp_grade(struct psr_packet *p)
{
    struct pcp_row *const rows = (void *)p->rows;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct pcp_row *const r = &rows[i];
        struct psr_row *const leaf = &rows[i].leaf;
        if (r->word != (r->store ? PSR_HI : PCP_PREFIX_SEED) || r->guard != GUARD)
            leaf->flags |= BAD_DATA;
        /* PSR1 /1e store-free register return is 840 clocks per call.
           The new caller adds 3/4/5 fetches at 30 clocks each. The
           equal-length straight path adds five. Prefix and leaf stores
           each add nine clocks on both reciprocal console runs. */
        const unsigned extra = r->path == PCP_STRAIGHT ? 5 : 3 + r->path;
        const unsigned stores = r->store + !(leaf->form & PSR_NO_HI) + !(leaf->form & PSR_NO_LO);
        const unsigned expected = 65 - leaf->phase % 3 + leaf->calls * (840 + 30 * extra + 9 * stores);
        if (!leaf->flags && leaf->clocks != expected)
            leaf->flags |= BAD_TIMING;
        p->flags |= leaf->flags;
    }
}

static void pcp_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t status = sp[4], mask = mi[1];
    if (!accu_probe_claim_sp_video(result))
        return;
    psr_save(status, mask);
    const unsigned slot = PCP_WORD_OFFSET / 4;
    pcp_original[0] = psr_data[slot];
    pcp_original[1] = psr_data[slot + 1];

    const unsigned profile = accu_test_argument();
    const unsigned lengths = profile ? PSR_LOAD_LENGTHS : PCP_COMPACT_LENGTHS;
    const unsigned group = lengths * PHASES;
    const unsigned visits = PCP_PATHS * 2 * PCP_FORMS * group;
    struct psr_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct pcp_row *const rows = (void *)p->rows;
    accu_probe_clear_buffers(p, sizeof *p + visits * sizeof *rows);
    p->magic = PCP_MAGIC;
    p->stride = sizeof *rows;
    p->expected = visits;
    psr_report = p;
    accu_after_cleanup(pcp_capture);
    psr_begin(p, profile, true);
    if (!p->flags) {
        /* Keep the original runner footprint. Open earlier in the same
           guarded BANK window to fit the four longer calls. */
        uint32_t runner[SCT_RUNNER_BYTES / 4];
        memcpy(runner, psr_runner, sizeof runner);
        runner[psr_gate - psr_runner] = *pcp_gate;
        accu_install_code((void *)PSR_RUNNER, runner, sizeof runner);
        for (unsigned i = 0; i < visits; ++i) {
            const unsigned k = profile == ACCU_RECIPROCAL_REVERSE ? visits - 1 - i : i;
            const unsigned cell = k / group;
            const unsigned form = pcp_forms[cell % PCP_FORMS];
            const bool store = (cell / PCP_FORMS) & 1;
            const unsigned path = cell / (2 * PCP_FORMS);
            const unsigned length = k / PHASES % lengths;
            if (i % group == 0)
                pcp_install(form, path, store);
            struct pcp_row *const r = &rows[p->count++];
            r->leaf.form = form;
            r->leaf.calls = profile ? psr_load_lengths[length] : length ? 4 : 1;
            r->leaf.phase = k % PHASES;
            r->path = path;
            r->store = store;
            pcp_visit(p, r);
        }
        pcp_grade(p);
    }
    psr_finish(p);
}

static const struct accu_parameter_range pcp_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1,
     "IMEM branch-slot store and leaf crossover in forward or reverse order"},
};
static const struct accu_parameters pcp_parameters = {
    .ranges = pcp_ranges, .range_count = sizeof pcp_ranges / sizeof *pcp_ranges,
};
const struct accu_test_meta accu_meta_4147 = {.parameters = &pcp_parameters};
