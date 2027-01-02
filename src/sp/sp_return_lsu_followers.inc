#include "sp_return_lsu_followers_layout.h"

enum {
    LSF_PAIR, LSF_FIRST, LSF_SECOND, LSF_REGS,
    LSF_XOR, LSF_DEP_XOR, LSF_LW, LSF_SW_SHAM, LSF_SW,
    LSF_OTHER_XOR, LSF_OTHER_DEP_XOR, LSF_OTHER_LW, LSF_OTHER_SW_SHAM, LSF_OTHER_SW,
    LSF_CASES,
};
enum {
    LSF_ID = 4148, LSF_MAGIC = 0x4c534631, LSF_SEED = 0x227cad67,
    LSF_GROUP = 2 * PHASES,
    LSF_VISITS = 2 * LSF_CASES * LSF_GROUP,
};
static const uint8_t lsf_reload_clocks[LSF_CASES] = {
    [LSF_PAIR] = 54,
    [LSF_FIRST] = 27,
    [LSF_SECOND] = 27,
    [LSF_REGS] = 0,
    [LSF_XOR] = 27,
    [LSF_DEP_XOR] = 27,
    [LSF_LW] = 54,
    [LSF_SW_SHAM] = 27,
    [LSF_SW] = 36,
    [LSF_OTHER_XOR] = 27,
    [LSF_OTHER_DEP_XOR] = 27,
    [LSF_OTHER_LW] = 54,
    [LSF_OTHER_SW_SHAM] = 27,
    [LSF_OTHER_SW] = 36,
};

struct lsf_row {
    struct psr_row leaf;
    uint32_t reload, other_second, other_first, writeback, guard;
};

extern const uint32_t lsf_reloads[];
static uint32_t lsf_original[4];

_Static_assert(sizeof(struct psr_packet) + LSF_VISITS * sizeof(struct lsf_row) <= ACCU_probe_packet_BYTES &&
               LSF_WRITEBACK == LSF_OTHER_SECOND + 8 && PSR_DATA + LSF_WRITEBACK + 4 < IMEM + 4096,
               "LSF1 packet and guarded IMEM words");

static bool lsf_sw(unsigned reload)
{
    return reload == LSF_SW || reload == LSF_OTHER_SW;
}

static void lsf_install(unsigned reload, bool stores)
{
    uint32_t image[PSR_WORDS];
    psr_prepare_image(image, PSR_DELAY);
    if (!stores) {
        /* Preserve both store PCs and the JR delay slot. */
        uint32_t *const leaf = image + PSR_LEAF_OFFSET / 4;
        leaf[3] = leaf[6] = *psr_independent;
    }
    memcpy(image + (psr_reload - psr_image), lsf_reloads + reload * LSF_RELOAD_WORDS,
           LSF_RELOAD_WORDS * sizeof *image);
    psr_install_image(image);
}

static void lsf_capture(struct accu_result *result)
{
    struct psr_packet *const p = psr_report;
    p->restored = psr_restored();
    for (unsigned i = 0; i < sizeof lsf_original / sizeof *lsf_original; ++i)
        p->restored &= psr_data[LSF_OTHER_SECOND / 4 + i] == lsf_original[i];
    if (!p->restored)
        p->flags |= BAD_DEVICE;
    if (p->count != p->expected)
        p->flags |= BAD_PHASE;
    accu_probe_capture(LSF_ID, p, sizeof *p + p->count * sizeof(struct lsf_row));
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, BAD_TIMING);
}

static void lsf_visit(const struct psr_packet *p, struct lsf_row *row)
{
    /* Distinct values make a load from the corresponding written leaf
       word fail before the caller restores the common return values. */
    psr_data[LSF_OTHER_SECOND / 4] = PSR_LO;
    psr_data[LSF_OTHER_FIRST / 4] = PSR_HI;
    psr_data[LSF_WRITEBACK / 4] = LSF_SEED;
    psr_data[LSF_WRITEBACK / 4 + 1] = GUARD;
    psr_visit(p, &row->leaf, PSR_GATE_AGE, PSR_LINK);
    row->other_second = psr_data[LSF_OTHER_SECOND / 4];
    row->other_first = psr_data[LSF_OTHER_FIRST / 4];
    row->writeback = psr_data[LSF_WRITEBACK / 4];
    row->guard = psr_data[LSF_WRITEBACK / 4 + 1];
}

static void lsf_grade(struct psr_packet *p)
{
    struct lsf_row *const rows = (void *)p->rows;
    for (unsigned i = 0; i < p->count; ++i) {
        struct lsf_row *const row = &rows[i];
        const uint32_t written = lsf_sw(row->reload) ? PSR_HI : LSF_SEED;
        if (row->other_second != PSR_LO || row->other_first != PSR_HI ||
            row->writeback != written || row->guard != GUARD)
            row->leaf.flags |= BAD_DATA;
        /* The original register-only floor is 840. Each leaf SW adds
           nine clocks. The immediate dependent XOR adds three clocks
           with the leaf stores in either address treatment. */
        const bool stores = row->leaf.form == PSR_DELAY;
        const bool dependent = row->reload == LSF_DEP_XOR || row->reload == LSF_OTHER_DEP_XOR;
        const unsigned per_call = 840 + lsf_reload_clocks[row->reload] + stores * (18 + 3 * dependent);
        const unsigned expected = 65 - row->leaf.phase % 3 + row->leaf.calls * per_call;
        if (!row->leaf.flags && row->leaf.clocks != expected)
            row->leaf.flags |= BAD_TIMING;
        p->flags |= row->leaf.flags;
    }
}

static void lsf_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const uint32_t status = sp[4], mask = mi[1];
    if (!accu_probe_claim_sp_video(result))
        return;
    psr_save(status, mask);
    for (unsigned i = 0; i < sizeof lsf_original / sizeof *lsf_original; ++i)
        lsf_original[i] = psr_data[LSF_OTHER_SECOND / 4 + i];

    const unsigned profile = accu_test_argument();
    struct psr_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    struct lsf_row *const rows = (void *)p->rows;
    accu_probe_clear_buffers(p, sizeof *p + LSF_VISITS * sizeof *rows);
    p->magic = LSF_MAGIC;
    p->stride = sizeof *rows;
    p->expected = LSF_VISITS;
    psr_report = p;
    accu_after_cleanup(lsf_capture);
    psr_begin(p, profile, true);
    if (!p->flags) {
        accu_install_code((void *)PSR_RUNNER, psr_runner, SCT_RUNNER_BYTES);
        for (unsigned i = 0; i < LSF_VISITS; ++i) {
            const unsigned k = profile == ACCU_RECIPROCAL_REVERSE ? LSF_VISITS - 1 - i : i;
            const unsigned reload = k / LSF_GROUP % LSF_CASES;
            const bool stores = k >= LSF_VISITS / 2;
            if (i % LSF_GROUP == 0)
                lsf_install(reload, stores);
            struct lsf_row *const row = &rows[p->count++];
            row->leaf.form = PSR_DELAY | (stores ? 0 : PSR_NO_HI | PSR_NO_LO);
            row->leaf.calls = k / PHASES % 2 ? 4 : 1;
            row->leaf.phase = k % PHASES;
            row->reload = reload;
            lsf_visit(p, row);
        }
        lsf_grade(p);
    }
    psr_finish(p);
}

static const struct accu_parameter_range lsf_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1,
     "IMEM return load and LSU follower in forward or reverse order"},
};
static const struct accu_parameters lsf_parameters = {
    .ranges = lsf_ranges, .range_count = sizeof lsf_ranges / sizeof *lsf_ranges,
};
const struct accu_test_meta accu_meta_4148 = {.parameters = &lsf_parameters};
