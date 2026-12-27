#include "cart_data_store_layout.h"
#include "cpu/semantic.h"

enum { CDS_FORWARD = 2, CDS_REVERSE = 3, CDS_MAGIC = 0x43445331 }; /* CDS1 */
enum { CDS_ALU, CDS_LOAD, CDS_STORE, CDS_BOTH, CDS_DEP, CDS_ARMS };
enum { CDS_MAPPED_WARM, CDS_DIRECT, CDS_MAPPED_COLD, CDS_ROUTES };
enum {
    CDS_SHORT_SHAPES = 2, CDS_UNROLLED_SHAPES = 4, CDS_LOOP = 4,
    CDS_LOOP_ARMS = CDS_BOTH + 1, CDS_CELLS = CDS_UNROLLED_SHAPES * CDS_ARMS + CDS_LOOP_ARMS,
    CDS_VARIANTS = 2 * CDS_ARMS + CDS_LOOP_ARMS,
    CDS_ROWS = CDS_ROUTES * CDS_CELLS * CPW_PHASES, CDS_TLB_INDEX = 31,
};
struct cds_work {
    uint32_t entry, source, origin, phase, stamps[6], taps[3], edge[2], ri[2], after, value, tag;
};
struct cds_case { unsigned route, shape, arm, groups, variant, phase; };
struct cds_row {
    uint32_t cell, flags, physical, clocks, mi[2], pi[2], sp[2];
    struct cds_work w;
    uint32_t sink[3];
};
struct cds_packet {
    uint32_t magic, version, profile, expected, complete, flags, stride;
    uint32_t runner, origin, rom, data, bias, alias, horizontal, qualified, mapped;
    struct accu_cart_identity identity;
    uint32_t timing[3][8];
    struct cds_row rows[CDS_ROWS];
};

#define CDS_PACKET (*(struct cds_packet *)ACCU_SCRATCH(probe_packet))
#define CDS_LIVE (*(struct cds_work *)ACCU_SCRATCH(cop1_zero_live))
_Static_assert(sizeof CDS_PACKET <= ACCU_probe_packet_BYTES && sizeof(struct cds_row) == 132 &&
               offsetof(struct cds_packet, rows) == 180 && sizeof CDS_LIVE == CDS_WORK_BYTES &&
               CDS_WORK_BYTES <= ACCU_cop1_zero_live_BYTES && offsetof(struct cds_work, stamps) == CDS_STAMPS &&
               offsetof(struct cds_work, taps) == CDS_TAPS && offsetof(struct cds_work, ri) == CDS_RI &&
               offsetof(struct cds_work, tag) == CDS_TAG, "CDS1 capture and scratch layout");
_Static_assert(CDS_COPY * CDS_COPIES <= CDS_MAP_PAGE && (CDS_COPY % 32) == 16 &&
               CDS_COPIES * 16 == CDS_PAGE && !(CDS_VIRTUAL & (2 * CDS_MAP_PAGE - 1)),
               "CDS1 cartridge and translated alignment");
extern const uint32_t cds_runner[], cds_runner_end[], cds_blocks[], cds_blocks_end[], cds_words[], cds_words_end[];
static struct semantic_tlb_entry cds_saved_tlb, cds_saved_cp0;
static volatile uint32_t *const cds_domain = (void *)0xa4600014;
static const uint32_t cds_dom1[] = {0x40, 0x12, 7, 3};

static struct semantic_tlb_entry cds_tlb_registers(void)
{
    struct semantic_tlb_entry e;
    __asm__ volatile("dmfc0 %0,$10; mfc0 %1,$2; mfc0 %2,$3; mfc0 %3,$5; mfc0 %4,$0"
                     : "=r"(e.hi), "=r"(e.lo0), "=r"(e.lo1), "=r"(e.mask), "=r"(e.index));
    return e;
}

static bool cds_claim_alias(void)
{
    cds_saved_cp0 = cds_tlb_registers();
    if (C0_WIRED() > CDS_TLB_INDEX)
        return false;
    /* Check for a duplicate VPN even when the other entry is invalid.
       Leave every entry except the reserved index intact. */
    for (unsigned i = 0; i < CDS_TLB_INDEX; ++i) {
        const struct semantic_tlb_entry e = semantic_tlb_read(i);
        const uint64_t mask = ~((uint64_t)e.mask | 0x1fffu);
        if ((e.hi & mask) == (CDS_VIRTUAL & mask)) {
            semantic_tlb_regs(cds_saved_cp0);
            return false;
        }
    }
    cds_saved_tlb = semantic_tlb_read(CDS_TLB_INDEX);
    semantic_tlb_regs(cds_saved_cp0);
    return true;
}

static bool cds_map(unsigned physical)
{
    const uint32_t lo = (physical & ~(CDS_MAP_PAGE - 1u)) >> 6;
    /* VR4300 UM §6.3.8. C=2, valid, read-only and global. The odd page
       stays invalid. KSEG1 uses the same uncached physical bus request. */
    const struct semantic_tlb_entry next = {
        .hi = CDS_VIRTUAL, .lo0 = lo | 0x13, .lo1 = 1, .index = CDS_TLB_INDEX,
    };
    semantic_tlb_write(next);
    const struct semantic_tlb_entry got = semantic_tlb_read(CDS_TLB_INDEX);
    return got.hi == next.hi && got.lo0 == next.lo0 && got.lo1 == next.lo1 && !got.mask;
}

static struct cds_case cds_describe(unsigned cell)
{
    const unsigned route = cell / (CDS_CELLS * CPW_PHASES);
    const unsigned local = cell / CPW_PHASES % CDS_CELLS;
    const unsigned shape = local / CDS_ARMS, arm = local % CDS_ARMS;
    const unsigned variant = shape == CDS_LOOP ? 2 * CDS_ARMS + arm : shape % 2 * CDS_ARMS + arm;
    return (struct cds_case){
        .route = route, .shape = shape, .arm = arm, .groups = shape == CDS_LOOP ? 2 : shape < CDS_SHORT_SHAPES ? 1 : 3,
        .variant = variant, .phase = cell % CPW_PHASES,
    };
}

static bool cds_load(unsigned arm)
{
    return arm == CDS_LOAD || arm >= CDS_BOTH;
}

static bool cds_store(unsigned arm)
{
    return arm >= CDS_STORE;
}

static bool cds_check_cart(struct cds_packet *p)
{
    const unsigned span = 4 * (cds_blocks_end - cds_blocks);
    const unsigned bytes = 4 * (cds_words_end - cds_words);
    const unsigned physical = accu_overlay_rom_span(cds_blocks, span);
    const unsigned data = accu_overlay_rom_span(cds_words, bytes);
    if (!physical || physical & 15 || !data || data & 15 || span != CDS_VARIANTS * CDS_MAP_PAGE)
        return false;
    unsigned bias = 0;
    while (bias < CDS_COPY * CDS_COPIES && ((physical + bias) & (CDS_PAGE - 1)))
        bias += CDS_COPY;
    if (bias == CDS_COPY * CDS_COPIES)
        return false;
    p->rom = physical + bias;
    p->bias = bias;
    p->alias = CDS_VIRTUAL + (p->rom & (CDS_MAP_PAGE - 1));
    p->data = ((data + CDS_PAGE - 1) & ~(CDS_PAGE - 1)) + 4;
    for (unsigned body = 0; body < CDS_VARIANTS; ++body) {
        const unsigned offset = body * CDS_MAP_PAGE;
        const volatile uint32_t *const cart = (void *)(uintptr_t)(p->rom + offset + 0xa0000000u);
        for (unsigned i = 0; i < CDS_COPY / 4; ++i)
            if (cart[i] != cds_blocks[(bias + offset) / 4 + i])
                return false;
    }
    const volatile uint32_t *const sample = (void *)(uintptr_t)(p->data + 0xa0000000u);
    return sample[-1] == cds_words[0] && sample[0] == CDS_WORD &&
           sample[1] == cds_words[2] && sample[2] == cds_words[3] && !(*PI_STATUS & 15);
}

static void cds_visit(struct cds_packet *p, struct cds_row *r, struct cds_case c, unsigned physical)
{
    volatile uint32_t *const sink = cpw_sink(true);
    for (unsigned i = 0; i < CPW_DATA_WORDS; ++i)
        (sink - CPW_GUARDS)[i] = cpw_seed(i);
    r->physical = physical;
    r->mi[0] = *pending;
    r->pi[0] = *PI_STATUS;
    r->sp[0] = *(volatile uint32_t *)0xa4040010;
    const unsigned cut = c.groups == 1 ? CDS_SHORT : 0;
    const unsigned direct = physical + 0xa0000000u;
    const unsigned pc = c.route == CDS_DIRECT ? direct : p->alias;
    /* Execute the same two stub words for each route. The cold route
       reaches them through KSEG1 after TLBWI invalidates the mapping's
       instruction-side translation. Only the warm route primes it. */
    const unsigned warm = c.route == CDS_MAPPED_WARM ? p->alias : direct;
    ((void (*)(void))(uintptr_t)(warm + CDS_WARM))();
    CDS_LIVE = (struct cds_work){
        .entry = pc + cut, .source = p->data + 0xa0000000u, .origin = p->origin, .phase = c.phase,
    };
    __asm__ volatile("sync" ::: "memory");
    /* Prime the same data page before every warm caller and BANK gate. */
    const volatile uint32_t *const data = (void *)(uintptr_t)CDS_LIVE.source;
    if (data[0] != CDS_WORD) {
        r->flags = BAD_SAMPLE;
        return;
    }
    ((void (*)(struct cds_work *))CDS_CODE)(&CDS_LIVE);
    r->w = CDS_LIVE;
    r->mi[1] = *pending;
    r->pi[1] = *PI_STATUS;
    r->sp[1] = *(volatile uint32_t *)0xa4040010;
    const struct cds_work *const w = &r->w;
    const uint32_t *const s = w->stamps;
    const unsigned half = s[1] - s[0] - 1, age = s[2] - w->edge[1];
    if (!accu_count_phase_cycles(s, &r->clocks) || 2 * ((s[2] - p->origin) % 3) + half != c.phase ||
        w->edge[1] - w->edge[0] > 128 || age < CDS_AGE || age > CDS_AGE + 128 ||
        (w->ri[0] & 0x30000) != 0x30000 || w->ri[0] != w->ri[1] ||
        w->after - w->edge[0] >= CDS_QUIET_LIMIT || w->after - s[5] > 128)
        r->flags |= MPT_BAD_RI;
    const uint32_t first = w->taps[c.groups == 1 ? 1 : 0];
    if (first - s[2] > 512 || w->taps[1] - first > 2200 ||
        w->taps[2] - w->taps[1] > 2200 || s[3] - w->taps[2] > 512 ||
        w->tag != CDS_MARKER + c.variant || w->value != (cds_load(c.arm) ? c.groups * (uint32_t)CDS_WORD : 0))
        r->flags |= BAD_SAMPLE;
    if (r->mi[0] != r->mi[1] || r->pi[0] != r->pi[1] || (r->pi[0] & 15) ||
        r->sp[0] != r->sp[1] || (r->sp[0] & 0xd) != 1)
        r->flags |= BAD_IRQ;
    for (unsigned i = 0; i < CPW_DATA_WORDS; ++i) {
        const uint32_t word = (sink - CPW_GUARDS)[i];
        const bool write = cds_store(c.arm) && i >= CPW_GUARDS && i < CPW_GUARDS + 3 &&
                           (c.groups == 3 || i == CPW_GUARDS + 2);
        if (word != (write ? CDS_WORD : cpw_seed(i)))
            r->flags |= BAD_SAMPLE;
        if (i >= CPW_GUARDS && i < CPW_GUARDS + 3)
            r->sink[i - CPW_GUARDS] = word;
    }
}

static void cds_restore(void)
{
    struct cds_packet *const p = &CDS_PACKET;
    if (p->mapped) {
        semantic_tlb_write(cds_saved_tlb);
        const struct semantic_tlb_entry actual = semantic_tlb_read(CDS_TLB_INDEX);
        if (actual.hi != (cds_saved_tlb.hi & ~(uint64_t)cds_saved_tlb.mask) ||
            actual.lo0 != cds_saved_tlb.lo0 || actual.lo1 != cds_saved_tlb.lo1 || actual.mask != cds_saved_tlb.mask)
            p->flags |= BAD_RESTORE;
        semantic_tlb_regs(cds_saved_cp0);
        for (unsigned i = 0; i < 4; ++i)
            cds_domain[i] = p->timing[0][i];
        __asm__ volatile("sync" ::: "memory");
    }
    accu_probe_restore_rdp_sp_video();
}

static const struct cds_row *cds_row(const struct cds_packet *p, unsigned cell)
{
    return &p->rows[p->profile == CDS_REVERSE ? CDS_ROWS - 1 - cell : cell];
}

static bool cds_overlap(const struct cds_row *a, const struct cds_row *b)
{
    const struct cds_work *const x = &a->w, *const y = &b->w;
    return x->phase == y->phase && x->ri[0] == y->ri[0] &&
           x->stamps[2] - x->edge[1] <= y->stamps[2] - y->edge[0] &&
           y->stamps[2] - y->edge[1] <= x->stamps[2] - x->edge[0];
}

static bool cds_matched(const struct cds_packet *p, unsigned none, unsigned arms)
{
    /* Test all pairs. For one-dimensional closed brackets this proves
       that all arms share an opening age. */
    for (unsigned i = 0; i < arms; ++i)
        for (unsigned j = i + 1; j < arms; ++j)
            if (!cds_overlap(cds_row(p, none + i * CPW_PHASES), cds_row(p, none + j * CPW_PHASES)))
                return false;
    return true;
}

static void cds_timing(struct accu_result *result, const struct cds_row *r, struct cds_case c)
{
    /* CPW1's 216-clock cartridge opcode cadence, with calibrated
       213-clock reads, three-clock stores and a three-clock cold
       instruction translation. The cold entry flips the Count half. */
    static const int8_t phase_bias[] = {0, -1, 1};
    static const uint16_t entry[] = {323, 323, 324, 324, 323, 324};
    static const uint8_t direct_half[] = {1, 1, 0, 0, 0, 1};
    static const uint16_t quiet_outer[] = {1730, 1730, 3674, 3674, 3890};
    const bool cold = c.route == CDS_MAPPED_COLD;
    const unsigned first_half = direct_half[c.phase];
    const unsigned half = first_half ^ cold;
    const unsigned excess = 213 * cds_load(c.arm) + 3 * cds_store(c.arm);
    const unsigned prefix = c.groups == 1 ? 0 : c.shape == CDS_LOOP ? 1728 + excess : 1944 + 2 * excess;
    const unsigned last = (c.shape == CDS_LOOP ? 1512 : 1080) + excess;
    const uint32_t *const w = r->w.taps;
    const uint32_t *const s = r->w.stamps;
    const uint32_t first = w[c.groups == 1 ? 1 : 0];
    const unsigned predicted = quiet_outer[c.shape] + phase_bias[c.phase % 3] + 3 * cold + c.groups * excess;
    const unsigned open = entry[c.phase] + (cold ? (3 + first_half) / 2 : 0);
    const unsigned close = 1 + (half ^ ((c.groups * excess) & 1));
    accu_timing_check(result, r->clocks, predicted, predicted);
    accu_timing_check(result, first - s[2], open, open);
    accu_timing_check(result, w[1] - first, (prefix + half) / 2, (prefix + half) / 2);
    accu_timing_check(result, w[2] - first, (prefix + last + half) / 2, (prefix + last + half) / 2);
    accu_timing_check(result, s[3] - w[2], close, close);
}

static void cds_score(struct accu_result *result, struct cds_packet *p)
{
    const unsigned route_rows = CDS_CELLS * CPW_PHASES;
    const unsigned length_rows = CDS_SHORT_SHAPES * CDS_ARMS * CPW_PHASES;
    for (unsigned cell = 0; cell < CDS_ROWS; ++cell) {
        const struct cds_case c = cds_describe(cell);
        const struct cds_row *const r = cds_row(p, cell);
        const unsigned none = cell - c.arm * CPW_PHASES;
        const struct cds_row *const direct = cds_row(p, route_rows + cell % route_rows);
        const struct cds_row *const short_run = c.groups == 3 ? cds_row(p, cell - length_rows) : r;
        const unsigned arms = c.shape == CDS_LOOP ? CDS_LOOP_ARMS : CDS_ARMS;
        if ((c.arm == CDS_ALU && !cds_matched(p, none, arms)) ||
            !cds_overlap(r, direct) || !cds_overlap(r, short_run))
            p->flags |= BAD_FIT;
        if (!p->qualified)
            continue;
        cds_timing(result, r, c);
        if (c.arm == CDS_BOTH || c.arm == CDS_DEP) {
            const int32_t alu = cds_row(p, none)->clocks;
            const int32_t load = cds_row(p, none + CDS_LOAD * CPW_PHASES)->clocks;
            const int32_t store = cds_row(p, none + CDS_STORE * CPW_PHASES)->clocks;
            accu_timing_check(result, (int32_t)r->clocks - load - store + alu, 0, 0);
        }
        if (c.arm == CDS_DEP) {
            const int32_t both = cds_row(p, none + CDS_BOTH * CPW_PHASES)->clocks;
            accu_timing_check(result, (int32_t)r->clocks - both, 0, 0);
        }
        if (c.groups == 3) {
            const unsigned extra = 1944 + 426 * cds_load(c.arm) + 6 * cds_store(c.arm);
            accu_timing_check(result, (int32_t)r->clocks - (int32_t)short_run->clocks, extra, extra);
        }
        const unsigned restart = c.route == CDS_MAPPED_COLD ? 3 : 0;
        accu_timing_check(result, (int32_t)r->clocks - (int32_t)direct->clocks, restart, restart);
    }
}

static void cds_capture(struct accu_result *result)
{
    struct cds_packet *const p = &CDS_PACKET;
    cpw_pi_timing(p->timing[2]);
    if (memcmp(p->timing[0], p->timing[2], sizeof p->timing[0]))
        p->flags |= BAD_RESTORE;
    if (p->complete != CDS_ROWS)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        accu_exact(result, p->flags, 0);
        if (!p->flags)
            cds_score(result, p);
        if (p->flags)
            accu_exact(result, p->flags, 0);
    }
    accu_probe_capture(CPW_ID, p, offsetof(struct cds_packet, rows) + p->complete * sizeof *p->rows);
}

static void cds_run(struct accu_result *result, unsigned profile)
{
    struct cds_packet *const p = &CDS_PACKET;
    memset(p, 0, offsetof(struct cds_packet, rows));
    p->magic = CDS_MAGIC;
    p->version = 2;
    p->profile = profile;
    p->expected = CDS_ROWS;
    p->stride = sizeof *p->rows;
    p->runner = CDS_CODE;
    p->identity = *accu_boot_cart_identity();
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~INTERRUPT_MASK);
    cpw_pi_timing(p->timing[0]);
    accu_on_cleanup(cds_restore);
    accu_after_cleanup(cds_capture);
    if (!quiet() || (*PI_STATUS & 15) || !accu_probe_quiet_ntsc_video() ||
        !quiet() || !cds_claim_alias()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->mapped = 1;
    for (unsigned i = 0; i < 4; ++i)
        cds_domain[i] = cds_dom1[i];
    __asm__ volatile("sync" ::: "memory");
    cpw_pi_timing(p->timing[1]);
    p->horizontal = vi[7];
    const unsigned bytes = 4 * (cds_runner_end - cds_runner);
    if (p->horizontal != NTSC_H || bytes > ACCU_cop1_zero_code_BYTES ||
        memcmp(p->timing[1], cds_dom1, sizeof cds_dom1) || !cds_check_cart(p) ||
        !accu_rdp_entry_phase(&p->origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->qualified = p->identity.signature == 0x53437632u && p->identity.firmware_version == 0x00020014u &&
                   p->identity.firmware_revision == 2;
    accu_install_code((void *)CDS_CODE, cds_runner, bytes);
    const bool reverse = profile == CDS_REVERSE;
    for (unsigned i = 0; i < CDS_ROWS; i += CPW_PHASES) {
        const unsigned k = reverse ? CDS_ROWS - 1 - i : i;
        const struct cds_case first = cds_describe(k);
        const unsigned physical = p->rom + first.variant * CDS_MAP_PAGE;
        if (first.route == CDS_MAPPED_WARM && !cds_map(physical)) {
            p->flags |= BAD_SETUP;
            break;
        }
        for (unsigned j = 0; j < CPW_PHASES; ++j) {
            struct cds_row *const r = &p->rows[p->complete++];
            r->cell = reverse ? k - j : k + j;
            if (first.route == CDS_MAPPED_COLD && !cds_map(physical))
                r->flags = BAD_SETUP;
            else
                cds_visit(p, r, cds_describe(r->cell), physical);
            p->flags |= r->flags;
        }
    }
}
