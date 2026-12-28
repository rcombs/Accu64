#include "cart_vi_store_layout.h"

enum { CVS_FORWARD = 4, CVS_REVERSE = 5, CVS_MAGIC = 0x43565331 }; /* CVS1 */
enum { CWM_FORWARD = 6, CWM_REVERSE = 7, CWM_MAGIC = 0x43574d31 }; /* CWM1 */
enum { CVS_SHAM, CVS_LOAD, CVS_INDEPENDENT, CVS_DEPENDENT, CVS_ARMS };
enum { CVS_CART, CVS_CACHED, CVS_ROUTES, CVS_PAIRS = 4 };
enum { CVS_REGS = 6, CVS_MIXED = CVS_REGS, CVS_WORDS = CVS_PAIRS + 2 * CPW_GUARDS };
enum { CVS_EMPTY = 0x03ff0000 };
enum { CVS_VARIANTS = 2 * CVS_ARMS, CVS_CELLS = (2 * CVS_REGS + 1) * CVS_ARMS,
       CVS_ROWS = CVS_ROUTES * CVS_CELLS * CPW_PHASES };

struct cvs_work {
    uint32_t entry, origin, phase, addr[CVS_PAIRS], expected[CVS_PAIRS];
    uint32_t stamps[6], taps[2], edge[2], ri[2], after, reads[CVS_PAIRS];
};
struct cvs_case { unsigned route, reg, pairs, phase, variant, writes; bool dmem; };
struct cvs_row {
    uint32_t cell, flags, clocks, beam[2], mi[2], pi[2], sp[2], settled[CVS_WORDS];
    struct cvs_work w;
};
struct cvs_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t rom, bias, origin, qualified, vi_live[5];
    struct accu_cart_identity identity;
    uint32_t timing[3][8];
    uint32_t saved_imem[CVS_WORDS], domain_set;
    struct cvs_row rows[CVS_ROWS];
    uint32_t saved_dmem[CVS_WORDS];
};

#define CVS_LIVE (*(struct cvs_work *)ACCU_SCRATCH(cop1_zero_live))
#define CVS_PACKET (*(struct cvs_packet *)ACCU_SCRATCH(probe_packet))
_Static_assert(sizeof CVS_LIVE == CVS_WORK_BYTES && CVS_WORK_BYTES <= ACCU_cop1_zero_live_BYTES &&
               offsetof(struct cvs_work, addr) == CVS_ADDRS && offsetof(struct cvs_work, expected) == CVS_VALUES &&
               offsetof(struct cvs_work, stamps) == CVS_OPEN && offsetof(struct cvs_work, taps) == CVS_TAPS &&
               offsetof(struct cvs_work, edge) == CVS_EDGE && offsetof(struct cvs_work, reads) == CVS_READS &&
               sizeof(struct cvs_row) == 188 && offsetof(struct cvs_packet, rows) == 216 &&
               sizeof CVS_PACKET <= ACCU_probe_packet_BYTES, "CVS1 work and capture layout");
_Static_assert(CVS_STRIDE % CDS_PAGE == 0 && CVS_COPY % 32 == 16 &&
               CPW_COPY_OFF + CVS_COPY <= ACCU_cop1_zero_code_BYTES, "CVS1 body and copy layout");

extern const uint32_t cvs_runner[], cvs_runner_end[], cvs_blocks[], cvs_blocks_end[];
extern const uint32_t cvs_mask_blocks[], cvs_mask_blocks_end[];
/* Same slot order as the four BCD1 VI reads. WIDTH and PI_STATUS are controls. */
static const uint32_t cvs_regs[CVS_REGS] = {
    0xa4400000, 0xa4400018, 0xa440001c, 0xa4400020, 0xa4400008, 0xa4600010,
};
static const uint32_t cvs_video[CVS_REGS - 1] = {0, 525, NTSC_H, 0x0c150c15, 320};

static const uint8_t cwm_masks[][2] = {
#define CVS_MASKS(loads, stores) {loads, stores},
#include "cart_vi_store_masks.inc"
#undef CVS_MASKS
};
enum { CWM_VARIANTS = sizeof cwm_masks / sizeof *cwm_masks, CWM_SIBLINGS = 3,
       CWM_CELLS = CWM_VARIANTS + 2 * CWM_SIBLINGS, CWM_ROWS = CVS_ROUTES * CWM_CELLS * CPW_PHASES };
_Static_assert((unsigned)CWM_ROWS <= CVS_ROWS, "Store-mask capture fits existing packet");

static struct cvs_case cvs_describe(unsigned cell, bool masks)
{
    if (masks) {
        const unsigned shape = cell / CPW_PHASES % CWM_CELLS;
        const unsigned sibling = shape >= CWM_VARIANTS ? 1 + (shape - CWM_VARIANTS) / CWM_SIBLINGS : 0;
        const unsigned sibling_variants[] = {0, 1, 6}; /* No SW, first SW, all four SW. */
        const unsigned variant = sibling ? sibling_variants[(shape - CWM_VARIANTS) % CWM_SIBLINGS] : shape;
        return (struct cvs_case){
            .route = cell / (CPW_PHASES * CWM_CELLS), .phase = cell % CPW_PHASES,
            .reg = sibling == 2 ? CVS_REGS - 1 : 0,
            .variant = variant, .writes = cwm_masks[variant][1], .dmem = sibling == 1,
        };
    }
    const unsigned shape = cell / (CPW_PHASES * CVS_ARMS) % (2 * CVS_REGS + 1);
    const unsigned arm = cell / CPW_PHASES % CVS_ARMS;
    const bool long_run = (shape & 1) || shape / 2 == CVS_MIXED;
    return (struct cvs_case){
        .route = cell / (CPW_PHASES * CVS_CELLS), .reg = shape / 2,
        .pairs = long_run ? CVS_PAIRS : 1, .phase = cell % CPW_PHASES,
        .variant = arm + CVS_ARMS * long_run, .writes = arm >= CVS_INDEPENDENT ? (long_run ? 0xf : 1) : 0,
    };
}

static bool cvs_cart(uint32_t *rom, uint32_t *bias, const uint32_t *blocks, unsigned words, unsigned variants)
{
    const unsigned span = 4 * words;
    const unsigned phys = accu_overlay_rom_span(blocks, span);
    if (!phys || (phys & 15) || span != variants * CVS_STRIDE)
        return false;

    /* The overlay's packed ROM position can move. Odd-16 copies give one
       page-zero entry per body, preserving every measured PI fetch offset. */
    *bias = 0;
    while (*bias < CVS_STRIDE && ((phys + *bias) & (CDS_PAGE - 1)))
        *bias += CVS_COPY;
    if (*bias >= CVS_STRIDE)
        return false;
    *rom = phys + *bias;
    for (unsigned variant = 0; variant < variants; ++variant) {
        const unsigned offset = variant * CVS_STRIDE;
        const volatile uint32_t *cart = (void *)(uintptr_t)(*rom + offset + 0xa0000000u);
        for (unsigned i = 0; i < CVS_COPY / 4; ++i)
            if (cart[i] != blocks[(*bias + offset) / 4 + i])
                return false;
    }
    return true;
}

static unsigned cvs_inspect_state(struct cvs_row *r, unsigned origin, unsigned phase, unsigned writes)
{
    const struct cvs_work *const w = &r->w;
    const uint32_t *const s = w->stamps;
    const unsigned half = s[1] - s[0] - 1, age = s[2] - w->edge[1];
    if (!accu_count_phase_cycles(s, &r->clocks) || 2 * ((s[2] - origin) % 3) + half != phase ||
        w->edge[1] - w->edge[0] > 128 || age < CDS_AGE || age > CDS_AGE + 128 ||
        (w->ri[0] & 0x30000) != 0x30000 || w->ri[0] != w->ri[1] ||
        w->after - w->edge[0] >= CDS_QUIET_LIMIT || w->after - s[5] > 128)
        return MPT_BAD_RI;
    if (w->taps[0] - s[2] > 512 || w->taps[1] - w->taps[0] > 2048 || s[3] - w->taps[1] > 512)
        return BAD_SAMPLE;
    if (r->mi[0] != r->mi[1] || r->pi[0] != r->pi[1] || (r->pi[0] & 15) ||
        r->sp[0] != r->sp[1] || (r->sp[0] & 13) != 1)
        return BAD_IRQ;

    for (unsigned i = 0; i < CVS_WORDS; ++i) {
        const bool written = i >= CPW_GUARDS && i < CPW_GUARDS + CVS_PAIRS &&
                             (writes & (1u << (i - CPW_GUARDS)));
        const uint32_t expect = written ? w->expected[i - CPW_GUARDS] : cpw_seed(i);
        if (r->settled[i] != expect)
            return BAD_SAMPLE;
    }
    return 0;
}

static unsigned cvs_inspect(struct cvs_row *r, unsigned origin, unsigned phase, unsigned writes)
{
    const unsigned state = cvs_inspect_state(r, origin, phase, writes);
    if (state)
        return state;
    for (unsigned i = 0; i < CVS_PAIRS; ++i)
        if (r->w.reads[i] != r->w.expected[i])
            return BAD_SAMPLE;
    return 0;
}

static void cvs_seed(struct cvs_row *r, volatile uint32_t *target)
{
    volatile uint32_t *const sink = target - CPW_GUARDS;
    const volatile uint32_t *const status = (void *)0xa4040010;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        sink[i] = cpw_seed(i);
    r->beam[0] = vi[4];
    r->mi[0] = *pending;
    r->pi[0] = *PI_STATUS;
    r->sp[0] = *status;
}

static void cvs_measure(struct cvs_row *r, volatile uint32_t *target)
{
    const volatile uint32_t *const sink = target - CPW_GUARDS;
    const volatile uint32_t *const status = (void *)0xa4040010;
    ((void (*)(struct cvs_work *, volatile uint32_t *))CPW_CODE)(&CVS_LIVE, target);

    r->w = CVS_LIVE;
    r->beam[1] = vi[4];
    r->mi[1] = *pending;
    r->pi[1] = *PI_STATUS;
    r->sp[1] = *status;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        r->settled[i] = sink[i];
}

static void cvs_visit(const struct cvs_packet *p, struct cvs_row *r, struct cvs_case c, unsigned entry)
{
    volatile uint32_t *const target = cpw_sink(!c.dmem);
    cvs_seed(r, target);
    CVS_LIVE = (struct cvs_work){.entry = entry, .origin = p->origin, .phase = c.phase};
    for (unsigned i = 0; i < CVS_PAIRS; ++i) {
        const unsigned reg = c.reg == CVS_MIXED ? i : c.reg;
        CVS_LIVE.addr[i] = cvs_regs[reg];
        CVS_LIVE.expected[i] = reg == CVS_REGS - 1 ? r->pi[0] : p->vi_live[reg];
    }
    cvs_measure(r, target);
    r->flags = cvs_inspect(r, p->origin, c.phase, c.writes);
}

static const struct cvs_row *cvs_row(const struct cvs_packet *p, unsigned cell)
{
    const bool reverse = p->profile == CVS_REVERSE || p->profile == CWM_REVERSE;
    return &p->rows[reverse ? p->expected - 1 - cell : cell];
}

static bool cvs_aperture(const struct cvs_row *rows, int stride, unsigned arms)
{
    uint32_t lo = 0, hi = UINT32_MAX;
    const uint32_t ri = rows->w.ri[0];
    for (unsigned arm = 0; arm < arms; ++arm) {
        const struct cvs_work *w = &rows[(int)arm * stride].w;
        const uint32_t lower = w->stamps[2] - w->edge[1], upper = w->stamps[2] - w->edge[0];
        if (w->ri[0] != ri)
            return false;
        if (lower > lo)
            lo = lower;
        if (upper < hi)
            hi = upper;
    }
    return lo <= hi;
}

static bool cvs_reverse(const struct cvs_packet *p)
{
    return p->profile == CVS_REVERSE || p->profile == CWM_REVERSE;
}

static void cvs_score(struct accu_result *result, const struct cvs_packet *p, unsigned first)
{
    const struct cvs_case c = cvs_describe(first, false);
    const bool cart = c.route == CVS_CART, long_run = c.pairs == CVS_PAIRS;
    if (cart && !p->qualified)
        return;

    /* Surround the four slots with the same Count and return instructions.
       The cached sham is 15 clocks. The 12 cartridge words contribute
       the same 216-clock fetch cadence as CDS1 and the measured entry phase.
       VR4300 UM §§4.2–4.3 cover the branch and load delay behavior. */
    static const int8_t phase_bias[] = {0, -1, 1};
    static const uint16_t cart_entry[] = {323, 323, 324, 324, 323, 324};
    static const uint8_t cached[][2][3] = {
        {{22, 21, 21}, {88, 87, 86}},
        {{0, 0, 0}, {13, 13, 15}},
        {{1, 1, 1}, {6, 6, 5}},
    };
    const unsigned phase = c.phase % 3;
    const int sham = cart ? 2594 + phase_bias[phase] : 15;
    const unsigned entry = cart ? cart_entry[c.phase] : 1 + (c.phase & 1);
    const int deltas[] = {
        cart ? 21 * c.pairs : cached[0][long_run][phase],
        cart ? (long_run ? 22 : 3) : cached[1][long_run][phase],
        cart ? 0 : cached[2][long_run][phase],
    };
    int predicted = sham, previous = 0;
    for (unsigned arm = 0; arm < CVS_ARMS; ++arm) {
        const struct cvs_row *const r = cvs_row(p, first + arm * CPW_PHASES);
        const unsigned half = r->w.stamps[4] - r->w.stamps[3] - 1;
        if (arm) {
            predicted += deltas[arm - 1];
            accu_timing_check(result, (int)r->clocks - previous, deltas[arm - 1], deltas[arm - 1]);
        }
        accu_timing_check(result, r->clocks, predicted, predicted);
        accu_timing_check(result, r->w.taps[0] - r->w.stamps[2], entry, entry);
        accu_timing_check(result, r->w.stamps[3] - r->w.taps[1], 2 - half, 2 - half);
        previous = r->clocks;
    }
}

static void cvs_restore(void)
{
    if (CVS_PACKET.domain_set) {
        for (unsigned i = 0; i < 4; ++i)
            cds_domain[i] = CVS_PACKET.timing[0][i];
        __asm__ volatile("sync" ::: "memory");
    }
    accu_probe_restore_rdp_sp_video();
}

static void cwm_score(struct accu_result *result, const struct cvs_packet *p)
{
    if (!p->qualified)
        return;

    /* CVS1 already qualified the page-aligned cart sham, four LWs and
       four LW/SW pairs. Check those control endpoints and the unchanged
       entry/return scaffold. Publish the new mask costs without fitting
       the score to the new observations. */
    static const int8_t phase_bias[] = {0, -1, 1};
    static const uint16_t cart_entry[] = {323, 323, 324, 324, 323, 324};
    for (unsigned cell = 0; cell < CWM_CELLS * CPW_PHASES; ++cell) {
        const struct cvs_case c = cvs_describe(cell, true);
        const struct cvs_row *const r = cvs_row(p, cell);
        const struct cvs_work *const w = &r->w;
        const unsigned half = w->stamps[4] - w->stamps[3] - 1;
        const unsigned entry = cart_entry[c.phase];
        accu_timing_check(result, w->taps[0] - w->stamps[2], entry, entry);
        accu_timing_check(result, w->stamps[3] - w->taps[1], 2 - half, 2 - half);
        if (c.dmem || c.reg)
            continue;
        const unsigned loads = cwm_masks[c.variant][0];
        const int sham = 2594 + phase_bias[c.phase % 3];
        if (!c.writes && (loads == 0 || loads == 0xf)) {
            const int expected = sham + (loads ? 84 : 0);
            accu_timing_check(result, r->clocks, expected, expected);
        } else if (c.writes == 0xf && loads == 0xf) {
            const struct cvs_row *const read = cvs_row(p, c.phase);
            accu_timing_check(result, (int)r->clocks - (int)read->clocks, 22, 22);
        }
    }
}

static void cvs_capture(struct accu_result *result)
{
    struct cvs_packet *const p = &CVS_PACKET;
    const bool masks = p->magic == CWM_MAGIC;
    cpw_pi_timing(p->timing[2]);
    const volatile uint32_t *const sink = cpw_sink(true) - CPW_GUARDS;
    const volatile uint32_t *const dmem = cpw_sink(false) - CPW_GUARDS;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        if (sink[i] != p->saved_imem[i] || (masks && dmem[i] != p->saved_dmem[i]))
            p->flags |= BAD_RESTORE;
    if (memcmp(p->timing[0], p->timing[2], sizeof p->timing[0]))
        p->flags |= BAD_RESTORE;
    if (p->complete != p->expected)
        p->flags |= BAD_SETUP;
    const unsigned arms = masks ? CWM_CELLS : CVS_ARMS;
    if (!p->flags)
        for (unsigned group = 0; group < p->expected; group += arms * CPW_PHASES)
            for (unsigned phase = 0; phase < CPW_PHASES; ++phase)
                if (!cvs_aperture(cvs_row(p, group + phase),
                                  cvs_reverse(p) ? -CPW_PHASES : CPW_PHASES, arms))
                    p->flags |= BAD_FIT;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags && masks)
            cwm_score(result, p);
        if (!p->flags && !masks)
            for (unsigned group = 0; group < CVS_ROWS; group += CVS_ARMS * CPW_PHASES)
                for (unsigned phase = 0; phase < CPW_PHASES; ++phase)
                    cvs_score(result, p, group + phase);
    }
    accu_probe_capture(CPW_ID, p, offsetof(struct cvs_packet, rows) + p->complete * sizeof *p->rows);
}

/* Keep the fixed-position cached runner and physical PI page separate from
   test table and menu layout. The old #2471 dispatches keep their own paths. */
static void cvs_run(struct accu_result *result, unsigned profile)
{
    struct cvs_packet *const p = &CVS_PACKET;
    const bool masks = profile == CWM_FORWARD || profile == CWM_REVERSE;
    const uint32_t *const blocks = masks ? cvs_mask_blocks : cvs_blocks;
    const uint32_t *const blocks_end = masks ? cvs_mask_blocks_end : cvs_blocks_end;
    memset(p, 0, offsetof(struct cvs_packet, rows));
    p->magic = masks ? CWM_MAGIC : CVS_MAGIC;
    p->version = 1;
    p->profile = profile;
    p->expected = masks ? CWM_ROWS : CVS_ROWS;
    p->stride = sizeof *p->rows;
    p->identity = *accu_boot_cart_identity();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    const volatile uint32_t *const sink = cpw_sink(true) - CPW_GUARDS;
    const volatile uint32_t *const dmem = cpw_sink(false) - CPW_GUARDS;
    for (unsigned i = 0; i < CVS_WORDS; ++i)
        p->saved_imem[i] = sink[i];
    if (masks)
        for (unsigned i = 0; i < CVS_WORDS; ++i)
            p->saved_dmem[i] = dmem[i];
    cpw_pi_timing(p->timing[0]);
    accu_on_cleanup(cvs_restore);
    accu_after_cleanup(cvs_capture);
    if (!quiet() || (*PI_STATUS & 15) || !accu_probe_quiet_ntsc_video() ||
        !quiet() || !(*vrc_refresh & VRC_REFRESH_ENABLE)) {
        p->flags = BAD_SETUP;
        return;
    }
    vi[2] = cvs_video[4];
    p->domain_set = true;
    for (unsigned i = 0; i < 4; ++i)
        cds_domain[i] = cds_dom1[i];
    __asm__ volatile("sync" ::: "memory");
    cpw_pi_timing(p->timing[1]);
    for (unsigned i = 0; i < CVS_REGS - 1; ++i)
        p->vi_live[i] = *(volatile uint32_t *)(uintptr_t)cvs_regs[i];
    const unsigned bytes = 4 * (cvs_runner_end - cvs_runner);
    if (bytes > CPW_COPY_OFF || memcmp(p->vi_live, cvs_video, sizeof cvs_video) || vi[9] || vi[10] != CVS_EMPTY ||
        memcmp(p->timing[1], cds_dom1, sizeof cds_dom1) ||
        !cvs_cart(&p->rom, &p->bias, blocks, blocks_end - blocks, masks ? CWM_VARIANTS : CVS_VARIANTS) ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->qualified = p->identity.signature == 0x53437632u && p->identity.firmware_version == 0x00020014u &&
                   p->identity.firmware_revision == 2;
    accu_install_code((void *)CPW_CODE, cvs_runner, bytes);

    const bool reverse = cvs_reverse(p);
    const unsigned cached = CPW_CODE + CPW_COPY_OFF;
    for (unsigned i = 0; i < p->expected; i += CPW_PHASES) {
        const unsigned k = reverse ? p->expected - 1 - i : i;
        const struct cvs_case c = cvs_describe(k, masks);
        const unsigned offset = c.variant * CVS_STRIDE;
        accu_install_code((void *)cached, blocks + (p->bias + offset) / 4, CVS_COPY);
        const unsigned entry = c.route == CVS_CART ? p->rom + offset + 0xa0000000u : cached;
        for (unsigned j = 0; j < CPW_PHASES; ++j) {
            struct cvs_row *const r = &p->rows[p->complete++];
            *r = (struct cvs_row){.cell = reverse ? k - j : k + j};
            cvs_visit(p, r, cvs_describe(r->cell, masks), entry);
            p->flags |= r->flags;
        }
    }
    if (!quiet() || vi[0] || vi[9] || vi[10] != CVS_EMPTY)
        p->flags |= BAD_SETUP;
}
