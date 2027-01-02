#include "sp_prebranch_window_layout.h"
#include "rdp/rdp_test.h"

enum { PBW_LINE, PBW_UNTAKEN, PBW_SUCCESSOR, PBW_SKIP1, PBW_SKIP2, PBW_FAR, PBW_ROUTES };
enum {
    PBW_ID = 4151, PBW_MAGIC = 0x50425731, PBW_CODE = IMEM + SNL_CODE_OFFSET,
    PBW_WORDS = PBW_IMAGE_BYTES / 4,
    PBW_VISITS = 2 * 2 * PBW_ROUTES * STT_BANKS * 2 * PHASES,
};
struct pbw_case { unsigned groups, cut, route, bank, store, phase; };
struct pbw_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, clocks, flags, closing_phase;
    uint32_t data[STT_BANKS][3];
};
struct pbw_packet {
    uint32_t magic, version, profile, count, expected, flags, origin, elapsed, runner, caller, restored;
    struct snl_state before, after;
    uint32_t horizontal[2];
    struct pbw_row rows[PBW_VISITS];
};
struct pbw_saved {
    struct snl_state state;
    uint32_t code[PBW_WORDS + 2], mask, video[14], dma[2];
    struct stt_bank banks[STT_BANKS];
};

extern const uint32_t pbw_image[], pbw_routes[], pbw_store[], pbw_leg[], pbw_return[];
static struct pbw_saved pbw_saved;
static volatile uint32_t *const pbw_code = (void *)PBW_CODE;
#define PBW_PACKET (*(struct pbw_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct pbw_row, lo) == STP_OBS_LO && offsetof(struct pbw_row, end) == STP_OBS_END &&
               sizeof(struct pbw_row) == 92 && offsetof(struct pbw_packet, rows) == 108 &&
               sizeof PBW_PACKET <= ACCU_probe_packet_BYTES &&
               SNL_CODE_OFFSET + PBW_IMAGE_BYTES < SCT_CHAIN_OFFSET - 4,
               "PBW1 runner witnesses and disjoint guarded instruction and data ranges");

static struct pbw_case pbw_describe(unsigned cell)
{
    return (struct pbw_case){
        .groups = 1 + cell / (2 * PBW_ROUTES * STT_BANKS * 2 * PHASES),
        .cut = cell / (PBW_ROUTES * STT_BANKS * 2 * PHASES) % 2,
        .route = cell / (STT_BANKS * 2 * PHASES) % PBW_ROUTES,
        .bank = cell / (2 * PHASES) % STT_BANKS, .store = cell / PHASES % 2, .phase = cell % PHASES,
    };
}

static unsigned pbw_target(unsigned route)
{
    static const uint8_t target[] = {
        PBW_NEAR_SLOT, PBW_NEAR_SLOT, PBW_NEAR_SLOT, PBW_NEAR_SLOT + 4, PBW_NEAR_SLOT + 8, PBW_FAR_SLOT,
    };
    return target[route];
}

static void pbw_install(struct pbw_case c, uint32_t image[PBW_WORDS])
{
    memcpy(image, pbw_image, PBW_IMAGE_BYTES);
    for (unsigned n = 0; n < c.groups; ++n) {
        uint32_t *const group = image + (PBW_GROUP_OFFSET + n * PBW_GROUP_BYTES) / 4;
        const unsigned target = pbw_target(c.route);
        if (c.store)
            group[PBW_STORE_SLOT / 4] = *pbw_store;
        group[PBW_BRANCH_SLOT / 4] = pbw_routes[c.route];
        /* All targets execute the same slots before the common suffix.
           VR4300 UM §4.2 describes the ordinary branch delay slot. */
        uint32_t *const leg = group + target / 4;
        leg[0] = pbw_leg[0] | target / 4;
        leg[1] = pbw_leg[1] | (PBW_JOIN_SLOT - target - 8) / 4;
        leg[2] = pbw_leg[2];
        if (n + 1 == c.groups)
            memcpy(group + PBW_JOIN_SLOT / 4 + 1 + c.cut, pbw_return, 2 * sizeof *group);
    }
    pbw_code[-1] = GUARD;
    pbw_code[PBW_WORDS] = ~GUARD;
    for (unsigned i = 0; i < PBW_WORDS; ++i)
        pbw_code[i] = image[i];
    dma_barrier();
}

static uint32_t pbw_signature(struct pbw_case c)
{
    uint32_t value = 0;
    for (unsigned n = 0; n < c.groups; ++n)
        value = ((value ^ PBW_DELAY_TAG ^ (PBW_TARGET_TAG | pbw_target(c.route) / 4)) << 1) ^ PBW_SUFFIX_TAG;
    return value;
}

static void pbw_visit(struct pbw_packet *p, unsigned cell)
{
    const struct pbw_case c = pbw_describe(cell);
    struct pbw_row *const r = &p->rows[p->count++];
    r->cell = cell;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        volatile struct stt_bank *const m = stt_bank(bank);
        m->before = m->after = GUARD;
        for (unsigned i = 0; i < STT_WORDS; ++i)
            m->words[i] = stt_initial[bank][i];
    }
    dma_barrier();
    /* The common sampler warms its cached runner before observing BANK.
       The window touches only registers, IMEM fetch and the optional SW. */
    const struct snl_plan plan = {
        .target = PBW_CODE, .data = (uintptr_t)stt_bank(c.bank)->words, .seed = SNF_STORE_WORD,
        .origin = p->origin, .phase = c.phase, .sample = &r->sample,
    };
    stp_call(&plan, p->runner);
    r->flags = snl_check_phase(&plan, &r->clocks);
    const uint32_t *const stamp = r->sample.stamp;
    r->closing_phase = accu_count_phase_elapsed(stamp[3], p->origin, stamp[4] - stamp[3] - 1);
    if (r->closing_phase != (c.phase + r->clocks) % PHASES ||
        r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT || r->ri != (p->before.ri | RI_BANK))
        r->flags |= BAD_PHASE;
    if (r->sample.value != pbw_signature(c) || r->lo || r->hi)
        r->flags |= BAD_RESULT;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const volatile struct stt_bank *const m = stt_bank(bank);
        r->data[bank][0] = m->before;
        r->data[bank][1] = m->words[0];
        r->data[bank][2] = m->after;
        const uint32_t word = c.store && bank == c.bank ? SNF_STORE_WORD : stt_initial[bank][0];
        if (r->data[bank][0] != GUARD || r->data[bank][1] != word || r->data[bank][2] != GUARD)
            r->flags |= BAD_DATA;
        for (unsigned i = 1; i < STT_WORDS; ++i)
            if (m->words[i] != stt_initial[bank][i])
                r->flags |= BAD_DATA;
    }
    p->flags |= r->flags;
}

static int pbw_expected(struct pbw_case c)
{
    /* The matched console paths execute 22 IMEM words at the early
       cut and add one fetch at the later cut. A second group adds
       15 fetches. The SW cost recurs per group in both banks. */
    const int store = c.store ? (c.bank ? 9 : 3) : 0;
    return 665 - (int)(c.phase % 3) + 30 * (int)c.cut + 450 * ((int)c.groups - 1) +
           (int)c.groups * store;
}

static void pbw_grade(struct accu_result *result, const struct pbw_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i) {
            const struct pbw_row *const r = &p->rows[i];
            const int expected = pbw_expected(pbw_describe(r->cell));
            accu_timing_check(result, r->clocks, expected, expected);
        }
}

static void pbw_capture(struct accu_result *result)
{
    struct pbw_packet *const p = &PBW_PACKET;
    const struct snl_state a = snl_state(), b = pbw_saved.state;
    p->restored = a.status == b.status && a.pc == b.pc && a.full == b.full && a.busy == b.busy &&
        a.interrupt == b.interrupt && !((a.ri ^ b.ri) & ~RI_BANK) && mi[1] == pbw_saved.mask &&
        sp[0] == pbw_saved.dma[0] && sp[1] == pbw_saved.dma[1];
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            p->restored &= vi[i] == pbw_saved.video[i];
    for (unsigned i = 0; i < PBW_WORDS + 2; ++i)
        p->restored &= pbw_code[(int)i - 1] == pbw_saved.code[i];
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const struct stt_bank m = *stt_bank(bank);
        p->restored &= !memcmp(&m, &pbw_saved.banks[bank], sizeof m);
    }
    if (!p->restored)
        p->flags |= BAD_DEVICE;
    if (p->count != p->expected)
        p->flags |= BAD_PHASE;
    accu_probe_capture(PBW_ID, p, offsetof(struct pbw_packet, rows) + p->count * sizeof *p->rows);
    if (result->kind != ACCU_FAULT)
        pbw_grade(result, p);
}

static void pbw_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const struct snl_state state = snl_state();
    const uint32_t mask = mi[1];
    if (!accu_probe_claim_sp_video(result))
        return;
    pbw_saved.state = state;
    pbw_saved.mask = mask;
    pbw_saved.dma[0] = sp[0];
    pbw_saved.dma[1] = sp[1];
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            pbw_saved.video[i] = vi[i];
    for (unsigned i = 0; i < PBW_WORDS + 2; ++i)
        pbw_saved.code[i] = pbw_code[(int)i - 1];
    for (unsigned bank = 0; bank < STT_BANKS; ++bank)
        pbw_saved.banks[bank] = *stt_bank(bank);

    struct pbw_packet *const p = &PBW_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = PBW_MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->expected = PBW_VISITS;
    p->runner = (uintptr_t)accu_scratch + SCT_CODE_OFFSET;
    p->caller = PBW_CODE;
    p->elapsed = TICKS_READ();
    accu_after_cleanup(pbw_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    p->horizontal[0] = vi[7];
    p->horizontal[1] = vi[8];
    if (!quiet(p->before) || (p->before.ri & ~RI_BANK) != 0x007e3634 ||
        p->horizontal[0] != 3093 || p->horizontal[1] != 0x0c150c15 || vi[9] || vi[10] != 0x03ff0000)
        p->flags |= BAD_DEVICE;
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (!p->flags) {
        accu_install_code((void *)(uintptr_t)p->runner, sp_cpu_clock, SCT_RUNNER_BYTES);
        uint32_t image[PBW_WORDS];
        for (unsigned i = 0; i < PBW_VISITS; ++i) {
            const unsigned cell = p->profile == ACCU_RECIPROCAL_REVERSE ? PBW_VISITS - 1 - i : i;
            if (i % PHASES == 0)
                pbw_install(pbw_describe(cell), image);
            pbw_visit(p, cell);
            if (i % PHASES == PHASES - 1) {
                if (pbw_code[-1] != GUARD || pbw_code[PBW_WORDS] != ~GUARD)
                    p->flags |= BAD_IMAGE;
                for (unsigned word = 0; word < PBW_WORDS; ++word)
                    if (pbw_code[word] != image[word])
                        p->flags |= BAD_IMAGE;
            }
        }
    }
    p->after = snl_state();
    if (!quiet(p->after) || p->before.status != p->after.status || p->before.pc != p->after.pc ||
        ((p->before.ri ^ p->after.ri) & ~RI_BANK) || vi[7] != p->horizontal[0] || vi[8] != p->horizontal[1] ||
        vi[9] || vi[10] != 0x03ff0000)
        p->flags |= BAD_DEVICE;
    p->elapsed = TICKS_READ() - p->elapsed;
}

static const struct accu_parameter_range pbw_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "Pre-branch SW and IMEM target in reciprocal orders"},
};
static const struct accu_parameters pbw_parameters = {
    .ranges = pbw_ranges, .range_count = sizeof pbw_ranges / sizeof *pbw_ranges,
};
const struct accu_test_meta accu_meta_4151 = {.parameters = &pbw_parameters};
