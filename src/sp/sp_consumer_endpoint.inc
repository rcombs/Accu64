#include "sp_consumer_endpoint_layout.h"
#include "rdp/rdp_test.h"

enum { CEP_SPACED, CEP_FIRST, CEP_MIDDLE, CEP_LAST, CEP_ALL, CEP_PATTERNS };
enum {
    CEP_ID = 4152, CEP_MAGIC = 0x43455031, CEP_CODE = IMEM + SNL_CODE_OFFSET,
    CEP_WORDS = CEP_IMAGE_BYTES / 4,
    CEP_VISITS = 2 * STT_BANKS * 2 * CEP_PATTERNS * PHASES,
};
struct cep_case { unsigned cut, bank, store, mask, phase; };
struct cep_row {
    struct snl_observation sample;
    uint32_t lo, hi, ri, end, cell, clocks, flags, closing_phase;
    uint32_t data[STT_BANKS][STT_WORDS + 2];
};
struct cep_packet {
    uint32_t magic, version, profile, count, expected, flags, origin, elapsed, runner, caller, restored;
    struct snl_state before, after;
    uint32_t horizontal[2];
    struct cep_row rows[CEP_VISITS];
};
struct cep_saved {
    struct snl_state state;
    uint32_t code[CEP_WORDS + 2], mask, video[14], dma[2];
    struct stt_bank banks[STT_BANKS];
};

extern const uint32_t cep_image[], cep_stores[], cep_end[];
static struct cep_saved cep_saved;
static volatile uint32_t *const cep_code = (void *)CEP_CODE;
#define CEP_PACKET (*(struct cep_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(offsetof(struct cep_row, lo) == STP_OBS_LO && offsetof(struct cep_row, end) == STP_OBS_END &&
               sizeof(struct cep_row) == 124 && offsetof(struct cep_packet, rows) == 108 &&
               sizeof CEP_PACKET <= ACCU_probe_packet_BYTES &&
               SNL_CODE_OFFSET + CEP_IMAGE_BYTES < SCT_CHAIN_OFFSET - 4,
               "CEP1 runner witnesses and disjoint guarded instruction and data ranges");

static struct cep_case cep_describe(unsigned cell)
{
    static const uint8_t masks[] = {0, 1, 2, 4, 7};
    return (struct cep_case){
        .cut = cell / (STT_BANKS * 2 * CEP_PATTERNS * PHASES),
        .bank = cell / (2 * CEP_PATTERNS * PHASES) % STT_BANKS,
        .store = cell / (CEP_PATTERNS * PHASES) % 2,
        .mask = masks[cell / PHASES % CEP_PATTERNS], .phase = cell % PHASES,
    };
}

static void cep_install(struct cep_case c, uint32_t image[CEP_WORDS])
{
    memcpy(image, cep_image, CEP_IMAGE_BYTES);
    for (unsigned n = 0; n < CEP_GROUPS; ++n) {
        uint32_t *const group = image + (CEP_GROUP_OFFSET + n * CEP_GROUP_BYTES) / 4;
        if (c.store)
            group[c.bank ? 0 : 1] = cep_stores[n];
        /* Move the independent shift across the XOR to select the
           immediate load use. Both operations keep their inputs.
           VR4300 UM §4.3 describes the load-delay slot. */
        if (c.mask & (1u << n)) {
            const uint32_t shift = group[3];
            group[3] = group[4];
            group[4] = shift;
        }
    }
    /* Skip the leading slot when it belongs at the trailing cut.
       The three group PCs and the three drain/return opcodes stay fixed. */
    memcpy(image + CEP_TAIL / 4 + c.cut, cep_end, 3 * sizeof *image);
    cep_code[-1] = GUARD;
    cep_code[CEP_WORDS] = ~GUARD;
    for (unsigned i = 0; i < CEP_WORDS; ++i)
        cep_code[i] = image[i];
    dma_barrier();
}

static uint32_t cep_word(struct cep_case c, unsigned bank, unsigned n)
{
    return c.store && c.bank == bank && n < CEP_GROUPS ? SNF_STORE_WORD : stt_initial[bank][n];
}

static uint32_t cep_signature(struct cep_case c)
{
    uint32_t value = SNF_STORE_WORD;
    for (unsigned n = 0; n < CEP_GROUPS; ++n)
        value = (value << 1) ^ cep_word(c, c.bank, n) ^ SNF_STORE_WORD;
    return value;
}

static void cep_visit(struct cep_packet *p, unsigned cell)
{
    const struct cep_case c = cep_describe(cell);
    struct cep_row *const r = &p->rows[p->count++];
    r->cell = cell;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        volatile struct stt_bank *const m = stt_bank(bank);
        m->before = m->after = GUARD;
        for (unsigned i = 0; i < STT_WORDS; ++i)
            m->words[i] = stt_initial[bank][i];
    }
    dma_barrier();
    /* The common sampler warms its cached runner before observing BANK.
       The window touches only registers, IMEM fetch and SP data words. */
    const struct snl_plan plan = {
        .target = CEP_CODE + c.cut * 4, .data = (uintptr_t)stt_bank(c.bank)->words, .seed = SNF_STORE_WORD,
        .origin = p->origin, .phase = c.phase, .sample = &r->sample,
    };
    stp_call(&plan, p->runner);
    r->flags = snl_check_phase(&plan, &r->clocks);
    const uint32_t *const stamp = r->sample.stamp;
    r->closing_phase = accu_count_phase_elapsed(stamp[3], p->origin, stamp[4] - stamp[3] - 1);
    if (r->closing_phase != (c.phase + r->clocks) % PHASES ||
        r->end - r->sample.edge[0] >= STP_REFRESH_LIMIT || r->ri != (p->before.ri | RI_BANK))
        r->flags |= BAD_PHASE;
    if (r->sample.value != cep_signature(c) || r->hi != cep_word(c, c.bank, 0) ||
        r->lo != cep_word(c, c.bank, 1))
        r->flags |= BAD_RESULT;
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const volatile struct stt_bank *const m = stt_bank(bank);
        r->data[bank][0] = m->before;
        r->data[bank][STT_WORDS + 1] = m->after;
        if (r->data[bank][0] != GUARD || r->data[bank][STT_WORDS + 1] != GUARD)
            r->flags |= BAD_DATA;
        for (unsigned i = 0; i < STT_WORDS; ++i) {
            r->data[bank][i + 1] = m->words[i];
            if (r->data[bank][i + 1] != cep_word(c, bank, i))
                r->flags |= BAD_DATA;
        }
    }
    p->flags |= r->flags;
}

static int cep_expected(struct cep_case c)
{
    /* Both pad positions execute 35 instructions and each of the
       three LWs adds 27 clocks. Both consumer positions have the same
       cost on the console. The optional SW adds six clocks per DMEM
       group or nine per IMEM group with its extra slot before LW. */
    return 1136 - (int)(c.phase % 3) + (c.store ? (c.bank ? 27 : 18) : 0);
}

static void cep_grade(struct accu_result *result, const struct cep_packet *p)
{
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        for (unsigned i = 0; i < p->count; ++i) {
            const struct cep_row *const r = &p->rows[i];
            const int expected = cep_expected(cep_describe(r->cell));
            accu_timing_check(result, r->clocks, expected, expected);
        }
}

static void cep_capture(struct accu_result *result)
{
    struct cep_packet *const p = &CEP_PACKET;
    const struct snl_state a = snl_state(), b = cep_saved.state;
    p->restored = a.status == b.status && a.pc == b.pc && a.full == b.full && a.busy == b.busy &&
        a.interrupt == b.interrupt && !((a.ri ^ b.ri) & ~RI_BANK) && mi[1] == cep_saved.mask &&
        sp[0] == cep_saved.dma[0] && sp[1] == cep_saved.dma[1];
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            p->restored &= vi[i] == cep_saved.video[i];
    for (unsigned i = 0; i < CEP_WORDS + 2; ++i)
        p->restored &= cep_code[(int)i - 1] == cep_saved.code[i];
    for (unsigned bank = 0; bank < STT_BANKS; ++bank) {
        const struct stt_bank m = *stt_bank(bank);
        p->restored &= !memcmp(&m, &cep_saved.banks[bank], sizeof m);
    }
    if (!p->restored)
        p->flags |= BAD_DEVICE;
    if (p->count != p->expected)
        p->flags |= BAD_PHASE;
    accu_probe_capture(CEP_ID, p, offsetof(struct cep_packet, rows) + p->count * sizeof *p->rows);
    if (result->kind != ACCU_FAULT)
        cep_grade(result, p);
}

static void cep_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const struct snl_state state = snl_state();
    const uint32_t mask = mi[1];
    if (!accu_probe_claim_sp_video(result))
        return;
    cep_saved.state = state;
    cep_saved.mask = mask;
    cep_saved.dma[0] = sp[0];
    cep_saved.dma[1] = sp[1];
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            cep_saved.video[i] = vi[i];
    for (unsigned i = 0; i < CEP_WORDS + 2; ++i)
        cep_saved.code[i] = cep_code[(int)i - 1];
    for (unsigned bank = 0; bank < STT_BANKS; ++bank)
        cep_saved.banks[bank] = *stt_bank(bank);

    struct cep_packet *const p = &CEP_PACKET;
    accu_probe_clear_buffers(p, sizeof *p);
    p->magic = CEP_MAGIC;
    p->version = 1;
    p->profile = accu_test_argument();
    p->expected = CEP_VISITS;
    p->runner = (uintptr_t)accu_scratch + SCT_CODE_OFFSET;
    p->caller = CEP_CODE;
    p->elapsed = TICKS_READ();
    accu_after_cleanup(cep_capture);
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
        uint32_t image[CEP_WORDS];
        for (unsigned i = 0; i < CEP_VISITS; ++i) {
            const unsigned cell = p->profile == ACCU_RECIPROCAL_REVERSE ? CEP_VISITS - 1 - i : i;
            if (i % PHASES == 0)
                cep_install(cep_describe(cell), image);
            cep_visit(p, cell);
            if (i % PHASES == PHASES - 1) {
                if (cep_code[-1] != GUARD || cep_code[CEP_WORDS] != ~GUARD)
                    p->flags |= BAD_IMAGE;
                for (unsigned word = 0; word < CEP_WORDS; ++word)
                    if (cep_code[word] != image[word])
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

static const struct accu_parameter_range cep_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "Three close IMEM load-consumer slots and two closing cuts"},
};
static const struct accu_parameters cep_parameters = {
    .ranges = cep_ranges, .range_count = sizeof cep_ranges / sizeof *cep_ranges,
};
const struct accu_test_meta accu_meta_4152 = {.parameters = &cep_parameters};
