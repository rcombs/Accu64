#include "sp_product_store_return_layout.h"

/* CPU-fetched IMEM caller and leaf with a halted RSP. Keep the caller,
   leaf and payload addresses fixed while changing only the named slots. */
enum {
    PSR_FORWARD = 0x1a, PSR_REVERSE, PSR_PREFIX_FORWARD, PSR_PREFIX_REVERSE,
    PSR_LOAD_FORWARD, PSR_LOAD_REVERSE,
    PSR_MAGIC = 0x50535231,
    PSR_ALU = 1, PSR_HI_PRE = 2, PSR_LO_PRE = 4, PSR_SHAM = 8,
    PSR_JUMP = 16, PSR_GAP = 32, PSR_RELOAD1 = 64, PSR_RELOAD2 = 128,
    PSR_EARLY = 256, PSR_DELAY = 512, PSR_NO_HI = 1024, PSR_NO_LO = 2048,
    PSR_RETURN_REG = 4096, PSR_RETURN_LATE = 8192,
    PSR_COMPACT_FORMS = 4,
    PSR_WORDS = PSR_IMAGE_BYTES / 4,
    PSR_BANK_LIMIT = 2400, PSR_OPEN_SLACK = 80, PSR_EDGE_MAX = 128,
    PSR_REFRESH = 0x007e3634,
};
static const unsigned psr_forms[] = {
    0, PSR_HI_PRE | PSR_LO_PRE, PSR_ALU, PSR_ALU | PSR_HI_PRE | PSR_LO_PRE,
    PSR_HI_PRE, PSR_LO_PRE, PSR_ALU | PSR_SHAM,
    PSR_JUMP, PSR_JUMP | PSR_HI_PRE | PSR_LO_PRE,
    PSR_GAP, PSR_RELOAD1, PSR_RELOAD2, PSR_EARLY, PSR_DELAY,
};
static const unsigned psr_prefix_forms[] = {
    0, PSR_ALU | PSR_SHAM, PSR_GAP, PSR_DELAY,
    PSR_NO_LO, PSR_NO_HI, PSR_NO_HI | PSR_NO_LO,
};
#define PSR_LOAD_FORMS(mode) (mode), (mode) | PSR_NO_HI, (mode) | PSR_DELAY, (mode) | PSR_NO_HI | PSR_NO_LO
static const unsigned psr_load_forms[] = {
    PSR_LOAD_FORMS(0), PSR_LOAD_FORMS(PSR_RETURN_REG), PSR_LOAD_FORMS(PSR_RETURN_LATE),
};
#undef PSR_LOAD_FORMS
static const unsigned psr_load_lengths[] = {1, 2, 4};
enum {
    PSR_FORMS = sizeof psr_forms / sizeof *psr_forms,
    PSR_PREFIX_FORMS = sizeof psr_prefix_forms / sizeof *psr_prefix_forms,
    PSR_PREFIXES = 4,
    PSR_LOAD_CASES = sizeof psr_load_forms / sizeof *psr_load_forms,
    PSR_LOAD_LENGTHS = sizeof psr_load_lengths / sizeof *psr_load_lengths,
    PSR_ROWS = PSR_LOAD_CASES * PSR_LOAD_LENGTHS * PHASES,
};
_Static_assert(PSR_PREFIX_FORMS * PSR_PREFIXES * PHASES <= PSR_ROWS &&
    PSR_FORMS * 2 * PHASES <= PSR_ROWS, "PSR1 packet capacity");

struct psr_timing {
    uint32_t stamp[6], lo, hi, product_hi, product_lo, link, returned, mismatch, done;
};
struct psr_live {
    uint64_t save[9];
    uint32_t origin, phase, ri_open, calls;
    struct psr_timing timing;
    uint32_t bank[2], ri_close, ri_stamp;
};
struct psr_row {
    uint32_t form, calls, phase, flags, clocks;
    uint32_t bank[2];
    uint32_t ri_open, ri_close, ri_stamp;
    struct psr_timing timing;
    uint32_t data[4], fence[2];
};
struct psr_saved {
    struct snl_state state;
    uint32_t mask, vi[14], dma[2], image[PSR_WORDS + 2], data[4];
};
struct psr_packet {
    uint32_t magic, version, profile, stride, expected, count, flags, origin, elapsed,
             runner, caller, leaf, output, h_sync, leap, restored;
    struct snl_state before, after;
    struct psr_row rows[];
};

#define PSR_STATE (*(struct psr_live *)(accu_scratch + PSR_LIVE_OFFSET))
extern const uint32_t psr_runner[], psr_image[], psr_leaf[], psr_reload[], psr_reload1[], psr_reload2[];
extern const uint32_t psr_alu[], psr_hi_pre[], psr_lo_pre[], psr_no_store[], psr_jump[], psr_gap[];
extern const uint32_t psr_early[], psr_delay[], psr_independent[];
extern const uint32_t psr_return_reg[], psr_return_late[];
_Static_assert(sizeof PSR_STATE == PSR_LIVE_BYTES &&
    offsetof(struct psr_live, timing) == PSR_OPEN && offsetof(struct psr_live, timing.done) == PSR_DONE &&
    offsetof(struct psr_live, bank) == PSR_BANK && offsetof(struct psr_live, ri_stamp) == PSR_RI_STAMP &&
    PSR_LIVE_OFFSET + PSR_LIVE_BYTES <= CACHED_TARGET_OFFSET &&
    PSR_TARGET + PSR_IMAGE_BYTES < PSR_DATA - 4 && PSR_DATA + 8 < IMEM + 4096 &&
    offsetof(struct psr_packet, rows) == 120 && sizeof(struct psr_row) == 120 &&
    sizeof(struct psr_packet) + PSR_ROWS * sizeof(struct psr_row) +
        sizeof(struct snl_packet) + sizeof(struct spd_packet) +
        sizeof(struct spu_packet) <= ACCU_probe_packet_BYTES, "PSR1 fixed live, code and report placement");

static volatile uint32_t *const psr_code = (void *)PSR_TARGET;
static volatile uint32_t *const psr_data = (void *)PSR_DATA;
static struct psr_saved psr_original;
static struct psr_packet *psr_report;

static void psr_save(uint32_t status, uint32_t mask)
{
    psr_original.state = snl_state();
    psr_original.state.status = status;
    psr_original.mask = mask;
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            psr_original.vi[i] = vi[i];
    psr_original.dma[0] = sp[0];
    psr_original.dma[1] = sp[1];
    for (unsigned i = 0; i < PSR_WORDS + 2; ++i)
        psr_original.image[i] = psr_code[(int)i - 1];
    for (unsigned i = 0; i < 4; ++i)
        psr_original.data[i] = psr_data[(int)i - 1];
}

static bool psr_same_sp(struct snl_state a, struct snl_state b)
{
    return a.status == b.status && a.pc == b.pc && a.full == b.full && a.busy == b.busy &&
           a.interrupt == b.interrupt && !((a.ri ^ b.ri) & ~RI_BANK);
}

static bool psr_restored(void)
{
    /* Run after the shared SP and VI cleanup, against the entry snapshot. */
    const struct snl_state state = snl_state();
    bool restored = psr_same_sp(state, psr_original.state) &&
        mi[1] == psr_original.mask && sp[0] == psr_original.dma[0] && sp[1] == psr_original.dma[1];
    for (unsigned i = 0; i < 14; ++i)
        if (i != 4)
            restored &= vi[i] == psr_original.vi[i];
    for (unsigned i = 0; i < PSR_WORDS + 2; ++i)
        restored &= psr_code[(int)i - 1] == psr_original.image[i];
    for (unsigned i = 0; i < 4; ++i)
        restored &= psr_data[(int)i - 1] == psr_original.data[i];
    return restored;
}

static void psr_capture(struct accu_result *result)
{
    struct psr_packet *const p = psr_report;
    const bool restored = psr_restored();
    p->restored = restored;
    if (!restored)
        p->flags |= BAD_DEVICE;
    if (p->count != p->expected)
        p->flags |= BAD_PHASE;

    size_t bytes = offsetof(struct psr_packet, rows) + p->count * sizeof *p->rows;
    const void *packet = p;
    unsigned flags = p->flags;
    if (!p->profile) {
        PACKET.flags |= flags;
        flags = PACKET.flags;
        packet = &PACKET;
        bytes += (uintptr_t)p - (uintptr_t)&PACKET;
        PACKET.elapsed = TICKS_READ() - PACKET.elapsed;
    }
    accu_probe_capture(ID, packet, bytes);
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, flags, BAD_TIMING);
}

static void psr_prepare_image(uint32_t image[PSR_WORDS], unsigned form)
{
    memcpy(image, psr_image, PSR_IMAGE_BYTES);
    uint32_t *const leaf = image + PSR_LEAF_OFFSET / 4;
    if (form & PSR_ALU)
        memcpy(leaf, psr_alu, 4 * sizeof *leaf);
    if (form & PSR_HI_PRE)
        leaf[2] = *psr_hi_pre;
    if (form & PSR_LO_PRE)
        leaf[4] = *psr_lo_pre;
    if (form & PSR_SHAM)
        leaf[2] = leaf[4] = *psr_no_store;
    if (form & PSR_NO_HI)
        leaf[2] = *psr_independent;
    if (form & PSR_NO_LO)
        leaf[4] = *psr_independent;
    if (form & PSR_JUMP)
        leaf[5] = *psr_jump;
    if (form & PSR_GAP)
        memcpy(leaf + 4, psr_gap, 4 * sizeof *leaf);
    if (form & (PSR_EARLY | PSR_DELAY))
        memcpy(leaf, form & PSR_DELAY ? psr_delay : psr_early, 8 * sizeof *leaf);
    if (form & (PSR_RELOAD1 | PSR_RELOAD2))
        memcpy(image + (psr_reload - psr_image), form & PSR_RELOAD1 ? psr_reload1 : psr_reload2,
               6 * sizeof *image);
    if (form & PSR_RETURN_REG)
        memcpy(image + (psr_reload - psr_image), psr_return_reg, 2 * sizeof *image);
    if (form & PSR_RETURN_LATE)
        memcpy(image + (psr_reload - psr_image), psr_return_late, 6 * sizeof *image);
}

static void psr_install_image(const uint32_t image[PSR_WORDS])
{
    psr_code[-1] = GUARD;
    psr_code[PSR_WORDS] = GUARD;
    for (unsigned i = 0; i < PSR_WORDS; ++i)
        psr_code[i] = image[i];
    dma_barrier();
}

static void psr_install(unsigned form)
{
    uint32_t image[PSR_WORDS];
    psr_prepare_image(image, form);
    psr_install_image(image);
}

static void psr_visit(const struct psr_packet *p, struct psr_row *r, unsigned age, uint32_t link)
{
    psr_data[-1] = GUARD;
    psr_data[0] = r->form & (PSR_SHAM | PSR_NO_HI) ? PSR_HI : 0x2cbfa162;
    psr_data[1] = r->form & (PSR_SHAM | PSR_NO_LO) ? PSR_LO : 0x843c94f0;
    psr_data[2] = ~GUARD;
    dma_barrier();
    PSR_STATE.origin = p->origin;
    PSR_STATE.phase = r->phase;
    PSR_STATE.calls = r->calls;
    PSR_STATE.timing.done = 0;

    /* The warmed runner brackets BANK and lets the traffic settle
       before opening. It checks the RI word again after closing. */
    ((void (*)(struct psr_live *))(uintptr_t)PSR_RUNNER)(&PSR_STATE);
    r->bank[0] = PSR_STATE.bank[0];
    r->bank[1] = PSR_STATE.bank[1];
    if (!PSR_STATE.timing.done) {
        r->flags = BAD_PHASE;
        return;
    }
    r->ri_open = PSR_STATE.ri_open;
    r->ri_close = PSR_STATE.ri_close;
    r->ri_stamp = PSR_STATE.ri_stamp;

    r->timing = PSR_STATE.timing;
    const uint32_t *const stamp = r->timing.stamp;
    const unsigned half = stamp[1] - stamp[0] - 1;
    if (!accu_count_phase_cycles(stamp, &r->clocks) ||
        2 * ((stamp[2] - p->origin) % 3) + half != r->phase)
        r->flags |= BAD_PHASE;
    if (r->bank[1] - r->bank[0] > PSR_EDGE_MAX ||
        stamp[2] - (r->bank[1] + age) > PSR_OPEN_SLACK ||
        r->ri_stamp - r->bank[0] >= PSR_BANK_LIMIT ||
        r->ri_open != (PSR_REFRESH | RI_BANK) || r->ri_open != r->ri_close)
        r->flags |= BAD_DEVICE;

    for (unsigned i = 0; i < 4; ++i)
        r->data[i] = psr_data[(int)i - 1];
    r->fence[0] = psr_code[-1];
    r->fence[1] = psr_code[PSR_WORDS];
    if (r->data[0] != GUARD || r->data[1] != PSR_HI || r->data[2] != PSR_LO ||
        r->data[3] != ~GUARD || r->fence[0] != GUARD || r->fence[1] != GUARD)
        r->flags |= BAD_DATA;
    if (r->timing.mismatch || r->timing.product_hi != PSR_HI || r->timing.product_lo != PSR_LO ||
        r->timing.lo != PSR_LO || r->timing.hi != PSR_HI || r->timing.link != link ||
        r->timing.returned != r->calls)
        r->flags |= BAD_RESULT;
}

static void psr_grade(struct psr_packet *p)
{
    /* Exact CPU clocks, projected onto the original guarded DPC phase.
       Independent one- through four-call visits show nine clocks per
       store at both slots, including the first call. The extra
       instruction before JR adds one 30-clock IMEM fetch per call.
       Replacing both reloads preserves the nine-clock store increment
       and removes 54 clocks per call. The two-slot shift preserves
       the original enclosed cost for all four store treatments. */
    for (unsigned i = 0; i < p->count; ++i) {
        struct psr_row *const r = &p->rows[i];
        const unsigned omitted = !!(r->form & PSR_NO_HI) + !!(r->form & PSR_NO_LO);
        const unsigned per_call = r->form & PSR_SHAM ? 894 : r->form & PSR_GAP ? 942 : 912 - 9 * omitted;
        const unsigned reload_saving = r->form & PSR_RETURN_REG ? 54 : 0;
        if (!r->flags && r->clocks != 65 - r->phase % 3 + r->calls * (per_call - reload_saving))
            r->flags |= BAD_TIMING;
        p->flags |= r->flags;
    }
}

static void psr_begin(struct psr_packet *p, unsigned profile, bool settle_video)
{
    p->version = 1;
    p->profile = profile;
    p->elapsed = TICKS_READ();
    p->runner = PSR_RUNNER;
    p->caller = PSR_TARGET;
    p->leaf = PSR_TARGET + PSR_LEAF_OFFSET;
    p->output = PSR_DATA;

    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (!accu_guard_rcp_origin(&p->origin))
        p->flags |= BAD_PHASE;
    if (settle_video && !accu_probe_quiet_ntsc_video())
        p->flags |= BAD_DEVICE;
    p->before = snl_state();
    p->h_sync = vi[7];
    p->leap = vi[8];
    if (!quiet(p->before) || p->before.video || (p->before.ri & ~RI_BANK) != PSR_REFRESH ||
        p->h_sync != REFRESH_NTSC_TOTAL || p->leap != 0x0c150c15 || vi[9] || vi[10] != 0x03ff0000)
        p->flags |= BAD_DEVICE;
}

static void psr_finish(struct psr_packet *p)
{
    p->after = snl_state();
    if (!quiet(p->after) || !psr_same_sp(p->before, p->after) || p->after.video ||
        vi[7] != p->h_sync || vi[8] != p->leap || vi[9] || vi[10] != 0x03ff0000)
        p->flags |= BAD_DEVICE;
    p->elapsed = TICKS_READ() - p->elapsed;
}

static void psr_run(struct psr_packet *p, unsigned profile)
{
    const bool compact = !profile;
    const bool prefix = profile >= PSR_PREFIX_FORWARD;
    const bool load = profile >= PSR_LOAD_FORWARD;
    const bool reverse = profile == PSR_REVERSE || profile == PSR_PREFIX_REVERSE || profile == PSR_LOAD_REVERSE;
    const unsigned *const form_list = load ? psr_load_forms : prefix ? psr_prefix_forms : psr_forms;
    const unsigned forms = load ? PSR_LOAD_CASES : prefix ? PSR_PREFIX_FORMS : compact ? PSR_COMPACT_FORMS : PSR_FORMS;
    const unsigned lengths = load ? PSR_LOAD_LENGTHS : prefix ? PSR_PREFIXES : compact ? 1 : 2;
    accu_probe_clear_buffers(p, offsetof(struct psr_packet, rows) +
                            forms * lengths * PHASES * sizeof *p->rows);
    p->magic = PSR_MAGIC;
    p->stride = sizeof *p->rows;
    p->expected = forms * lengths * PHASES;
    psr_report = p;
    accu_after_cleanup(psr_capture);
    psr_begin(p, profile, !compact);
    if (!p->flags) {
        accu_install_code((void *)PSR_RUNNER, psr_runner, SCT_RUNNER_BYTES);
        for (unsigned i = 0; i < p->expected; ++i) {
            const unsigned k = reverse ? p->expected - 1 - i : i;
            const unsigned form = form_list[k / (lengths * PHASES)];
            const unsigned length = k / PHASES % lengths;
            if (i % (lengths * PHASES) == 0)
                psr_install(form);
            struct psr_row *const r = &p->rows[p->count++];
            r->form = form;
            r->calls = load ? psr_load_lengths[length] : prefix ? length + 1 : length ? 4 : 1;
            r->phase = k % PHASES;
            psr_visit(p, r, PSR_GATE_AGE, PSR_LINK);
        }
        psr_grade(p);
    }
    psr_finish(p);
}
