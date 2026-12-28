#include "ifetch_dmem_copy_layout.h"

/* Boot-shaped CPU loops, after the standard loader has vacated DMEM. */
enum {
    DCC_MAGIC = 0x44434331, /* DCC1 */
    DCC_FORWARD = 0x84, DCC_REVERSE = 0x88,
    DCC_TOTAL = 4095, DCC_PERIOD = ((DCC_TOTAL + 1) * 963 + 500) / 1000,
    DCC_WINDOWS = 2, DCC_LOCAL = 5 * 4,
    DCC_GUARD = 0x731cc453,
    DCC_SETUP = 1, DCC_DATA = 2, DCC_BANK = 4, DCC_TIMELINE = 8, DCC_IDLE = 16, DCC_SLOPE = 32,
};
enum { DCC_ALU, DCC_LOAD, DCC_STORE, DCC_COPY, DCC_LOCAL_WALK, DCC_CART_WALK };

static const uint16_t dcc_local_counts[] = {1, 2, 4, 8, 10};
/* Cartridge offsets are measured from the first word at page +0x40.
   112 trips reach the seam. The three long visits form the guarded walk. */
static const struct dcc_arm {
    uint16_t count, cart_offset;
    uint8_t arm;
} dcc_walk[] = {
    {4, 0, DCC_LOCAL_WALK}, {8, 0, DCC_LOCAL_WALK}, {112, 0, DCC_LOCAL_WALK},
    {DCC_CHUNK, 0, DCC_LOCAL_WALK},
    {1, 0, DCC_CART_WALK}, {2, 0, DCC_CART_WALK}, {4, 0, DCC_CART_WALK}, {8, 0, DCC_CART_WALK},
    {111, 0, DCC_CART_WALK}, {112, 0, DCC_CART_WALK}, {113, 0, DCC_CART_WALK}, {114, 0, DCC_CART_WALK},
    {2, 110, DCC_CART_WALK}, {4, 110, DCC_CART_WALK}, {8, 110, DCC_CART_WALK},
    {DCC_CHUNK, 0, DCC_CART_WALK}, {DCC_CHUNK, DCC_CHUNK, DCC_CART_WALK},
    {DCC_CHUNK, 2 * DCC_CHUNK, DCC_CART_WALK},
};
enum {
    DCC_CELLS = DCC_LOCAL + sizeof dcc_walk / sizeof dcc_walk[0],
    DCC_VISITS = DCC_WINDOWS * SCR_PHASES * DCC_CELLS,
    DCC_ROM_WORDS = SCS_PI_PAGE / 4 + DCC_FIRST_OFFSET / 4 + DCC_WALK_WORDS,
};

struct dcc_row {
    uint32_t arm, count, source, phase, age, flags;
    uint32_t open[3], close[3], entry, terminal, drain, value, expected;
    uint32_t sp[2], pi[2], mi[2], ri[2], cause[2];
    struct strobe_edge bank[5];
    int32_t period[2];
    uint32_t ordinal;
};
struct dcc_packet {
    uint32_t magic, version, profile, flags, complete, expected, stride;
    uint32_t pc, source, dest, origin, horizontal, leap, vi, h_start, v_start, ri;
    uint32_t first, old_count, new_count, compare[2], pi_page;
    struct scs_cart_timing cart;
    struct dcc_row rows[DCC_VISITS];
};
#define DCC_PACKET (*(struct dcc_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(DCC_SOURCE + 4 * DCC_CHUNK + 4 <= SCR_DMEM &&
               SCR_DMEM + DCC_CONFIG_OFF + 12 <= DCC_DEST - 4 &&
               DCC_DEST + 4 * DCC_CHUNK + 4 <= 0xa4001000u &&
               sizeof DCC_PACKET <= ACCU_probe_packet_BYTES &&
               sizeof(struct dcc_row) == 180 && offsetof(struct dcc_packet, rows) == 156,
               "DCC1 code, source, destination and wire layout");

extern const uint32_t dcc_four[], dcc_five[], dcc_lw[], dcc_sw[], dcc_shams[], dcc_taps[], dcc_cart_words[];
static volatile uint32_t *const dcc_source = (void *)DCC_SOURCE;
static volatile uint32_t *const dcc_dest = (void *)DCC_DEST;
static volatile uint32_t *const dcc_code = (void *)SCR_DMEM;

static bool dcc_cart_setup(struct scs_cart_timing *p)
{
    const uint32_t base = accu_overlay_rom_span(dcc_cart_words, 4 * DCC_ROM_WORDS);
    if (!base || (base & 3) || (*PI_STATUS & 15))
        return false;
    const uint32_t first = ((base + SCS_PI_PAGE - 1) & ~(SCS_PI_PAGE - 1)) + DCC_FIRST_OFFSET;
    p->cart = first | 0xa0000000u;
    p->first = (first - base) / 4;
    p->page = SCS_PI_PAGE;
    /* SCS1/BCW1 Domain 1 timing. N64 Programming Manual §27.1. */
    for (unsigned i = 0; i < 4; ++i) {
        p->saved[i] = scs_pi[i];
        scs_pi[i] = scs_dom1[i];
    }
    p->set = 1;
    __asm__ volatile("sync" ::: "memory");
    for (unsigned i = 0; i < 4; ++i) {
        p->live[i] = scs_pi[i];
        if (p->live[i] != scs_dom1[i])
            return false;
    }
    const volatile uint32_t *const words = (void *)(uintptr_t)p->cart;
    for (unsigned i = 0; i < DCC_WALK_WORDS; ++i)
        if (words[i] != DCC_ROM_FIRST + (p->first + i) * DCC_ROM_STEP)
            return false;
    return !(*PI_STATUS & 15);
}

static uint32_t dcc_value(const struct dcc_packet *p, const struct dcc_row *r, unsigned index)
{
    if (r->arm == DCC_CART_WALK)
        return DCC_ROM_FIRST + (p->cart.first + (r->source - p->cart.cart) / 4 + index) * DCC_ROM_STEP;
    if (r->arm == DCC_LOAD || r->arm == DCC_COPY || r->arm == DCC_LOCAL_WALK)
        return scs_word(index + 1);
    return SCR_TAG;
}

static bool dcc_bank_fit(struct dcc_row *r, uint32_t ri)
{
    unsigned slots[5] = {0};
    for (unsigned i = 1; i < 5; ++i) {
        const unsigned gap = (r->bank[i].hi - r->bank[i - 1].hi + DCC_PERIOD / 2) / DCC_PERIOD;
        if (!gap || gap > (i < 4 ? 6 : 64))
            return false;
        slots[i] = slots[i - 1] + gap;
    }
    r->period[0] = (DCC_PERIOD - 16) * STROBE_Q;
    r->period[1] = (DCC_PERIOD + 16) * STROBE_Q;
    if (!strobe_fit(r->bank, slots, 4, ri, &r->period[0], &r->period[1]))
        return false;
    r->ordinal = slots[4] - slots[3];
    int32_t lo = r->period[0], hi = r->period[1];
    return strobe_fit(r->bank, slots, 5, ri, &lo, &hi);
}

static bool dcc_elapsed(const struct dcc_row *r, uint32_t *elapsed)
{
    const uint32_t taps[] = {r->open[0], r->open[1], r->open[2], r->close[0], r->close[1], r->close[2]};
    return accu_count_phase_cycles(taps, elapsed);
}

static void dcc_measure(struct dcc_packet *p, struct dcc_row *r)
{
    const bool five = r->arm >= DCC_LOCAL_WALK;
    const bool writes = r->arm >= DCC_STORE;
    uint32_t image[DCC_BODY_BYTES / 4];
    memcpy(image, five ? dcc_five : dcc_four, sizeof image);
    if (r->arm == DCC_ALU || r->arm == DCC_STORE)
        image[dcc_lw - dcc_four] = dcc_shams[0];
    if (r->arm == DCC_ALU || r->arm == DCC_LOAD)
        image[dcc_sw - dcc_four] = dcc_shams[1];

    for (unsigned i = 0; i < DCC_BODY_BYTES / 4; ++i)
        dcc_code[i] = image[i];
    volatile uint32_t *const config = dcc_code + DCC_CONFIG_OFF / 4;
    config[0] = r->source;
    config[1] = DCC_DEST;
    config[2] = (five ? DCC_DEST : DCC_SOURCE) + 4 * (r->count - 1);
    for (int i = -1; i <= DCC_CHUNK; ++i) {
        dcc_source[i] = scs_word(i + 1);
        dcc_dest[i] = DCC_GUARD ^ (uint32_t)i;
    }
    local_patch(0, r->age);
    SCR_LIVE.sample.done = 0;
    __asm__ volatile("sync" ::: "memory");
    r->sp[0] = *cbi_sp_status;
    r->pi[0] = *PI_STATUS;
    r->mi[0] = refresh_read(0xa4300008u);
    r->cause[0] = C0_CAUSE();
    if (!cbi_halted(r->sp[0]) || (r->pi[0] & 15) || accu_refresh_devices_busy()) {
        r->flags = DCC_IDLE;
        return;
    }
    if (!strobe_edge(&r->bank[0], true) || !strobe_edge(&r->bank[1], false) || !strobe_edge(&r->bank[2], false)) {
        r->flags = DCC_BANK;
        return;
    }
    scs_launch(SCR_DMEM, p->origin, r->phase);
    const bool held = strobe_edge(&r->bank[4], false);
    const struct scr_sample *const s = &SCR_LIVE.sample;
    memcpy(r->open, s->open, sizeof r->open);
    memcpy(r->close, s->close, sizeof r->close);
    r->entry = s->late;
    r->terminal = s->gpr;
    r->drain = s->seed;
    r->value = s->early;
    r->expected = dcc_value(p, r, r->count - 1);
    r->sp[1] = *cbi_sp_status;
    r->pi[1] = *PI_STATUS;
    r->mi[1] = refresh_read(0xa4300008u);
    r->cause[1] = C0_CAUSE();
    r->ri[0] = s->ri[0];
    r->ri[1] = s->ri[1];
    r->bank[3] = (struct strobe_edge){s->edge[0], s->edge[1], s->ri[0]};
    if (r->sp[0] != r->sp[1] || r->pi[0] != r->pi[1] || s->vi || accu_refresh_devices_busy() ||
        ((r->mi[0] ^ r->mi[1]) & ~8u) || ((r->cause[0] ^ r->cause[1]) & ~0x400u) ||
        ((r->ri[1] ^ p->ri) & ~RI_BANK))
        r->flags |= DCC_IDLE;
    if (!held || !dcc_bank_fit(r, p->ri))
        r->flags |= DCC_BANK;

    uint32_t elapsed;
    const uint32_t age = r->open[2] - r->bank[3].hi;
    if (!s->done || s->marker != SCR_DMEM || s->prime != SCR_PRIME_WORD ||
        !dcc_elapsed(r, &elapsed) || age - r->age > 63 ||
        2 * ((r->open[2] - p->origin) % 3) + (r->open[1] - r->open[0] - 1) != r->phase ||
        !(r->open[2] < r->entry && r->entry < r->terminal && r->terminal < r->drain && r->drain < r->close[0]))
        r->flags |= DCC_TIMELINE;
    if (r->value != r->expected || dcc_dest[-1] != (DCC_GUARD ^ UINT32_MAX) || dcc_source[-1] != scs_word(0))
        r->flags |= DCC_DATA;
    for (unsigned i = 0; i <= DCC_CHUNK; ++i) {
        const uint32_t expected = writes && i < r->count ? dcc_value(p, r, i) : DCC_GUARD ^ i;
        if (dcc_dest[i] != expected || dcc_source[i] != scs_word(i + 1))
            r->flags |= DCC_DATA;
    }
    for (unsigned i = 0; i < DCC_BODY_BYTES / 4; ++i)
        if (dcc_code[i] != image[i])
            r->flags |= DCC_DATA;
}

static unsigned dcc_order(unsigned index, unsigned profile)
{
    return profile == DCC_REVERSE ? DCC_VISITS - 1 - index : index;
}

static void dcc_grade_quiet(struct dcc_packet *p)
{
    /* The quiet ALU path is four 30-clock uncached SP fetches, as in
       SFI1. The original-console shams add 27 clocks for the dependent
       load and 3 for the store. Compare against the one-trip visit at
       the same DPC phase to remove entry, terminal and SYNC overhead. */
    static const unsigned slope[] = {120, 147, 123, 150};
    for (unsigned phase = 0; phase < SCR_PHASES; ++phase) {
        for (unsigned arm = 0; arm < 4; ++arm) {
            const unsigned first = phase * DCC_CELLS + arm;
            uint32_t reference = 0;
            dcc_elapsed(&p->rows[dcc_order(first, p->profile)], &reference);
            for (unsigned n = 0; n < sizeof dcc_local_counts / sizeof dcc_local_counts[0]; ++n) {
                struct dcc_row *const r = &p->rows[dcc_order(first + 4 * n, p->profile)];
                const uint32_t next = r->bank[3].lo + r->period[0] / STROBE_Q - 1;
                uint32_t elapsed;
                if (!(r->close[2] < next) || !dcc_elapsed(r, &elapsed) ||
                    elapsed != reference + slope[arm] * (r->count - 1)) {
                    r->flags |= DCC_SLOPE;
                    p->flags |= DCC_SLOPE;
                }
            }
        }
    }
}

static void dcc_restore(void)
{
    scs_restore_pi(&DCC_PACKET.cart);
    accu_probe_restore_rdp_sp_video();
}

static void dcc_capture(struct accu_result *result)
{
    struct dcc_packet *const p = &DCC_PACKET;
    p->compare[1] = C0_COMPARE();
    if (p->compare[0] != p->compare[1] || !scs_check_pi_restore(&p->cart))
        p->flags |= DCC_SETUP;
    if (result->kind != ACCU_FAULT)
        accu_exact(result, p->flags | (p->complete == p->expected ? 0 : DCC_SETUP), 0);
    accu_probe_capture(PROBE_ID, p, offsetof(struct dcc_packet, rows) + p->complete * sizeof p->rows[0]);
}

static void dcc_run(struct accu_result *result, unsigned profile)
{
    struct accu_scope_selection selection;
    if (!accu_scope_read_selection(&selection) || selection.version != ACCU_SCOPE_CONFIG_VERSION ||
        selection.id != PROBE_ID || selection.parameter != profile || sys_reset_type() != RESET_COLD) {
        accu_skip(result, ACCU_SKIP_BOOT_FIXTURE);
        return;
    }
    struct dcc_packet *const p = &DCC_PACKET;
    memset(p, 0, offsetof(struct dcc_packet, rows));
    p->magic = DCC_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = DCC_VISITS;
    p->stride = sizeof p->rows[0];
    p->pc = SCR_DMEM;
    p->source = DCC_SOURCE;
    p->dest = DCC_DEST;
    p->pi_page = SCS_PI_PAGE;
    p->compare[0] = C0_COMPARE();
    const volatile struct accu_ipl3_count *const boot = (void *)ACCU_IPL3_COUNT_ADDRESS;
    p->first = boot->first;
    p->old_count = boot->before_reset;
    p->new_count = boot->after_reset;
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    accu_on_cleanup(dcc_restore);
    accu_after_cleanup(dcc_capture);
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (boot->magic != ACCU_IPL3_COUNT_MAGIC || !accu_probe_quiet_ntsc_video() ||
        !dcc_cart_setup(&p->cart) || !accu_rdp_entry_phase(&p->origin)) {
        p->flags = DCC_SETUP;
        return;
    }
    struct refresh_vi_horizontal saved;
    refresh_vi_match_ntsc(&saved, DCC_TOTAL);
    const uint32_t settle = TICKS_READ();
    while (TICKS_READ() - settle < TICKS_FROM_US(400)) {}
    p->horizontal = refresh_read(0xa440001cu);
    p->leap = refresh_read(0xa4400020u);
    p->vi = refresh_read(0xa4400000u);
    p->h_start = refresh_read(0xa4400024u);
    p->v_start = refresh_read(0xa4400028u);
    p->ri = refresh_read(0xa4700010u);
    if (p->horizontal != DCC_TOTAL || p->leap != (DCC_TOTAL << 16 | DCC_TOTAL) || p->vi ||
        p->h_start || p->v_start != 0x03ff0000u || !(p->ri & RI_ENABLE)) {
        p->flags = DCC_SETUP;
        return;
    }
    accu_install_code((void *)SCR_RUNNER, scr_runner, SCR_RUN_BYTES);
    const uintptr_t taps = SCR_RUNNER + 4 * (scr_ledger_capture - scr_runner);
    accu_install_code((void *)taps, dcc_taps, 8);
    refresh_write(SCR_PRIME | 0x20000000u, SCR_PRIME_WORD);
    for (unsigned step = 0; step < DCC_VISITS; ++step) {
        const unsigned index = dcc_order(step, profile);
        const unsigned cell = index % DCC_CELLS, aperture = index / (DCC_CELLS * SCR_PHASES);
        const struct dcc_arm arm = cell < DCC_LOCAL
            ? (struct dcc_arm){dcc_local_counts[cell / 4], 0, cell % 4} : dcc_walk[cell - DCC_LOCAL];
        struct dcc_row *const r = &p->rows[p->complete++];
        *r = (struct dcc_row){
            .arm = arm.arm, .count = arm.count, .phase = index / DCC_CELLS % SCR_PHASES,
            .age = aperture ? DCC_PERIOD - 500 : SCR_AGE,
            .source = arm.arm == DCC_CART_WALK ? p->cart.cart + 4 * arm.cart_offset : DCC_SOURCE,
        };
        dcc_measure(p, r);
        p->flags |= r->flags;
    }
    if (!p->flags)
        dcc_grade_quiet(p);
}
