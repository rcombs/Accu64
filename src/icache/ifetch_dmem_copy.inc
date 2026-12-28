#include "ifetch_dmem_copy_layout.h"

/* Boot-shaped CPU loops, after the standard loader has vacated DMEM. */
enum {
    DCC_MAGIC = 0x44434331, /* DCC1 */
    DCC_FORWARD = 0x84, DCC_REVERSE = 0x88,
    DCC_FIRST_MAGIC = 0x44434332, /* DCC2 */
    DCC_FIRST_FORWARD = 0x8c, DCC_FIRST_REVERSE = 0x90,
    DCC_ODD_MAGIC = 0x44434333, /* DCC3 */
    DCC_ODD_FORWARD = 0x94, DCC_ODD_REVERSE = 0x98,
    DCC_TOTAL = 4095, DCC_PERIOD = ((DCC_TOTAL + 1) * 963 + 500) / 1000,
    DCC_WINDOWS = 2, DCC_LOCAL = 5 * 4,
    DCC_GUARD = 0x731cc453,
    DCC_SETUP = 1, DCC_DATA = 2, DCC_BANK = 4, DCC_TIMELINE = 8, DCC_IDLE = 16, DCC_SLOPE = 32,
};
enum { DCC_ALU, DCC_LOAD, DCC_STORE, DCC_COPY, DCC_LOCAL_WALK, DCC_CART_WALK, DCC_WALK_ALU, DCC_CART_INDEPENDENT };

static const uint16_t dcc_local_counts[] = {1, 2, 4, 8, 10};
static const uint8_t dcc_first_arms[] = {DCC_WALK_ALU, DCC_LOCAL_WALK, DCC_CART_INDEPENDENT, DCC_CART_WALK};
static const uint8_t dcc_first_counts[] = {1, 2, 4};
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
    DCC_FIRST_ARMS = sizeof dcc_first_arms / sizeof dcc_first_arms[0],
    DCC_FIRST_COUNTS = sizeof dcc_first_counts / sizeof dcc_first_counts[0],
    DCC_FIRST_CELLS = DCC_FIRST_ARMS * DCC_FIRST_COUNTS,
    DCC_FIRST_PHASE_CELLS = DCC_FIRST_CELLS * SCR_PHASES,
    DCC_FIRST_TAPS = 3, DCC_FIRST_LATS = 2, DCC_LAT_STEP = 2,
    DCC_FIRST_LAT_CELLS = DCC_FIRST_PHASE_CELLS * DCC_FIRST_TAPS,
    DCC_FIRST_VISITS = DCC_FIRST_LAT_CELLS * DCC_FIRST_LATS,
    DCC_ODD_TAPS = 2, DCC_ODD_LATS = 4,
    DCC_ODD_VISITS = DCC_FIRST_PHASE_CELLS * DCC_ODD_TAPS * DCC_ODD_LATS,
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
    struct dcc_row rows[DCC_ODD_VISITS];
};
#define DCC_PACKET (*(struct dcc_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(DCC_SOURCE + 4 * DCC_CHUNK + 4 <= SCR_DMEM &&
               SCR_DMEM + DCC_CONFIG_OFF + 12 <= DCC_DEST - 4 &&
               DCC_DEST + 4 * DCC_CHUNK + 4 <= 0xa4001000u &&
               sizeof DCC_PACKET <= ACCU_probe_packet_BYTES &&
               DCC_FIRST_VISITS <= DCC_ODD_VISITS && DCC_VISITS <= DCC_ODD_VISITS &&
               sizeof(struct dcc_row) == 180 && offsetof(struct dcc_packet, rows) == 156,
               "DCC1 code, source, destination and wire layout");

extern const uint32_t dcc_four[], dcc_five[], dcc_lw[], dcc_sw[], dcc_shams[], dcc_taps[], dcc_cart_words[];
extern const uint32_t dcc_five_lw[], dcc_independent_sw[];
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

static bool dcc_cart_arm(unsigned arm)
{
    return arm == DCC_CART_WALK || arm == DCC_CART_INDEPENDENT;
}

static uint32_t dcc_value(const struct dcc_packet *p, const struct dcc_row *r, unsigned index)
{
    if (dcc_cart_arm(r->arm))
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

static void dcc_measure(struct dcc_packet *p, struct dcc_row *r, unsigned lead)
{
    const bool five = r->arm >= DCC_LOCAL_WALK;
    const bool writes = r->arm >= DCC_STORE && r->arm != DCC_WALK_ALU;
    uint32_t image[DCC_BODY_BYTES / 4];
    memcpy(image, five ? dcc_five : dcc_four, sizeof image);
    if (r->arm == DCC_ALU || r->arm == DCC_STORE)
        image[dcc_lw - dcc_four] = dcc_shams[0];
    if (r->arm == DCC_ALU || r->arm == DCC_LOAD)
        image[dcc_sw - dcc_four] = dcc_shams[1];
    if (five) {
        const size_t load = dcc_five_lw - dcc_five;
        /* Swap the MFC0 and an earlier NOP without moving either data
           instruction, the backedge, or the terminal and SYNC taps. */
        if (lead) {
            image[load - 1 - lead] = image[load - 1];
            image[load - 1] = 0;
        }
        if (r->arm == DCC_CART_INDEPENDENT)
            image[load + 1] = *dcc_independent_sw;
        if (r->arm == DCC_WALK_ALU) {
            image[load] = dcc_shams[0];
            image[load + 1] = dcc_shams[1];
        }
    }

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
        uint32_t expected = DCC_GUARD ^ i;
        if (writes && i < r->count)
            expected = r->arm == DCC_CART_INDEPENDENT ? 0 : dcc_value(p, r, i);
        if (dcc_dest[i] != expected || dcc_source[i] != scs_word(i + 1))
            r->flags |= DCC_DATA;
    }
    for (unsigned i = 0; i < DCC_BODY_BYTES / 4; ++i)
        if (dcc_code[i] != image[i])
            r->flags |= DCC_DATA;
}

static unsigned dcc_order(const struct dcc_packet *p, unsigned index)
{
    const bool reverse = p->profile == DCC_REVERSE || p->profile == DCC_FIRST_REVERSE || p->profile == DCC_ODD_REVERSE;
    return reverse ? p->expected - 1 - index : index;
}

static bool dcc_before_turn(const struct dcc_row *r)
{
    return r->close[2] < r->bank[3].lo + r->period[0] / STROBE_Q - 1;
}

static void dcc_grade_slope(struct dcc_packet *p, const struct dcc_row *baseline,
                            struct dcc_row *r, unsigned per_trip)
{
    uint32_t a, b;
    if (!dcc_before_turn(baseline) || !dcc_before_turn(r) ||
        !dcc_elapsed(baseline, &a) || !dcc_elapsed(r, &b) ||
        b != a + per_trip * (r->count - baseline->count)) {
        r->flags |= DCC_SLOPE;
        p->flags |= DCC_SLOPE;
    }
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
            const struct dcc_row *const reference = &p->rows[dcc_order(p, first)];
            for (unsigned n = 0; n < sizeof dcc_local_counts / sizeof dcc_local_counts[0]; ++n) {
                struct dcc_row *const r = &p->rows[dcc_order(p, first + 4 * n)];
                dcc_grade_slope(p, reference, r, slope[arm]);
            }
        }

        /* Original matched LAT 0x40 console prefixes qualify all five
           adjacent steps, including the first PI command and the seam. */
        const struct dcc_row *previous = NULL;
        for (unsigned cell = DCC_LOCAL; cell < DCC_CELLS; ++cell) {
            struct dcc_row *const r = &p->rows[dcc_order(p, phase * DCC_CELLS + cell)];
            if (r->arm != DCC_CART_WALK || r->count > 8)
                continue;
            if (previous && previous->source == r->source)
                dcc_grade_slope(p, previous, r, 366);
            previous = r;
        }
    }
}

struct dcc_supply {
    unsigned lead, latency;
};

static struct dcc_supply dcc_supply_at(const struct dcc_packet *p, unsigned index)
{
    const bool odds = p->magic == DCC_ODD_MAGIC;
    const unsigned taps = odds ? DCC_ODD_TAPS : DCC_FIRST_TAPS;
    const unsigned slot = index / DCC_FIRST_PHASE_CELLS;
    return (struct dcc_supply){
        .lead = slot % taps,
        .latency = scs_dom1[0] + (odds ? 1 : DCC_LAT_STEP) * (slot / taps),
    };
}

static void dcc_first_visit(struct dcc_packet *p, struct dcc_row *r, unsigned index)
{
    const unsigned cell = index % DCC_FIRST_CELLS;
    const unsigned arm = dcc_first_arms[cell % DCC_FIRST_ARMS];
    const struct dcc_supply timing = dcc_supply_at(p, index);
    *r = (struct dcc_row){
        .arm = arm, .count = dcc_first_counts[cell / DCC_FIRST_ARMS],
        .phase = index / DCC_FIRST_CELLS % SCR_PHASES, .age = SCR_AGE,
        .source = dcc_cart_arm(arm) ? p->cart.cart : DCC_SOURCE,
    };
    /* Change only LAT in the ordinary PI tuple (N64 Programming Manual §27.1). */
    if (scs_pi[0] != timing.latency) {
        scs_pi[0] = timing.latency;
        __asm__ volatile("sync" ::: "memory");
        if (scs_pi[0] != timing.latency) {
            r->flags = DCC_SETUP;
            return;
        }
    }
    dcc_measure(p, r, timing.lead);
    if (!r->flags && !dcc_before_turn(r))
        r->flags |= DCC_BANK;
}

static void dcc_grade_first(struct dcc_packet *p)
{
    /* Reciprocal calibration resolves the startup and every increment
       at both LATs. Fixed addresses give the same enclosing clocks for
       all three taps. Only the inner Count stamp advances by 15 Count
       for each preceding 30-clock uncached SP instruction fetch. */
    static const unsigned bias[] = {0, 2, 1};
    static const unsigned entry[] = {310, 311, 310, 310, 311, 311};
    for (unsigned index = 0; index < p->expected; ++index) {
        struct dcc_row *const r = &p->rows[dcc_order(p, index)];
        const struct dcc_supply timing = dcc_supply_at(p, index);
        unsigned per_trip = r->arm == DCC_WALK_ALU ? 150 : 180;
        if (dcc_cart_arm(r->arm)) {
            const unsigned pairs = (timing.latency - scs_dom1[0]) / DCC_LAT_STEP;
            /* The odd step costs three CPU clocks with a dependent SW,
               including on the first trip and at the adjacent tap. */
            const bool dependent_odd = (timing.latency & 1) && r->arm == DCC_CART_WALK;
            per_trip = 366 + 3 * (pairs + dependent_odd);
        }
        const unsigned enclosing = 713 + bias[r->phase % 3] + per_trip * r->count;
        uint32_t elapsed;
        if (!dcc_elapsed(r, &elapsed) || elapsed != enclosing ||
            r->entry - r->open[2] != entry[r->phase] - 15 * timing.lead ||
            r->drain - r->terminal != 30) {
            r->flags |= DCC_SLOPE;
            p->flags |= DCC_SLOPE;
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
    const bool odds = profile == DCC_ODD_FORWARD || profile == DCC_ODD_REVERSE;
    const bool first = odds || profile == DCC_FIRST_FORWARD || profile == DCC_FIRST_REVERSE;
    p->magic = odds ? DCC_ODD_MAGIC : first ? DCC_FIRST_MAGIC : DCC_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = odds ? DCC_ODD_VISITS : first ? DCC_FIRST_VISITS : DCC_VISITS;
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
    for (unsigned step = 0; step < p->expected; ++step) {
        const unsigned index = dcc_order(p, step);
        struct dcc_row *const r = &p->rows[p->complete++];
        if (first) {
            dcc_first_visit(p, r, index);
            p->flags |= r->flags;
            continue;
        }
        const unsigned cell = index % DCC_CELLS, aperture = index / (DCC_CELLS * SCR_PHASES);
        const struct dcc_arm arm = cell < DCC_LOCAL
            ? (struct dcc_arm){dcc_local_counts[cell / 4], 0, cell % 4} : dcc_walk[cell - DCC_LOCAL];
        *r = (struct dcc_row){
            .arm = arm.arm, .count = arm.count, .phase = index / DCC_CELLS % SCR_PHASES,
            .age = aperture ? DCC_PERIOD - 500 : SCR_AGE,
            .source = arm.arm == DCC_CART_WALK ? p->cart.cart + 4 * arm.cart_offset : DCC_SOURCE,
        };
        dcc_measure(p, r, 0);
        p->flags |= r->flags;
    }
    if (!p->flags) {
        if (first)
            dcc_grade_first(p);
        else
            dcc_grade_quiet(p);
    }
}
