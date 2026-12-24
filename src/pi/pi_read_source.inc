#include "cpu/count_phase.h"
#include "pi_read_source_layout.h"
#include "probe_capture.h"
#include "probe_devices.h"
#include "refresh.h"
#include "scratch_code.h"

enum {
    PRC_MAGIC = 0x50524331, /* PRC1 */
    PRC_SHAM = 0, PRC_RD = 1, PRC_WR = 2,
    PRC_MODES = 3, PRC_SITES = 3, PRC_VISITS = 2, PRC_DELAYS = 8,
    PRC_ROWS = PRC_VISITS * PRC_SITES * PRC_MODES * (PRC_DELAYS + 1),
    PRC_SETUP = 1, PRC_PHASE_ERROR = 2, PRC_DEVICE = 4, PRC_PAYLOAD = 8,
    PRC_BANK = 0x10000, PRC_ENABLE = 0x20000,
};

struct prc_trace {
    uint32_t pad, phase, irq_only, edge[2], offer[4], tap[6], irq[2], pending, word, prime, done;
};
struct prc_row {
    uint32_t visit, site, mode, delay, irq_only, flags, clocks;
    uint32_t status, mi, dram, cart, ri_before, ri_after;
    struct prc_trace trace;
};
struct prc_header {
    uint32_t magic, version, parameter, count, expected, stride, flags;
    uint32_t code, offer_pc, load_pc, cpu, source[PRC_SITES], sink, rom;
    uint32_t initial_ri, final_ri, control, hstart, vstart, rom_words[2];
    uint32_t saved_dmem[2], restored_dmem[2];
};
struct prc_report {
    struct prc_header header;
    struct prc_row row[PRC_ROWS];
};

struct prc_gap {
    unsigned clocks;
    int same_or_remote_min, same_or_remote_max;
    int other_page_min, other_page_max;
};

extern const uint32_t prc_image[], prc_end[], prc_offer[], prc_cpu_read[], prc_pad_end[], prc_rd_len[], prc_wr_len[];
static const uintptr_t prc_sources[] = {PRC_SAME, PRC_OTHER, PRC_REMOTE};
/* Paired CPU clocks from the guarded #1288 sink. Permit the phase
   variation witnessed by the Count triplets. ROM timing is retained
   separately because it also includes the external cartridge access. */
static const struct prc_gap prc_full[PRC_DELAYS] = {
    {0,    12, 16, 27, 31},
    {8,     4,  8, 19, 23},
    {16,   -2,  2, 12, 16},
    {32,   -2,  2,  5, 10},
    {64,   -2,  2,  5, 10},
    {128,  -2,  2,  5, 10},
    {256,  -2,  2,  5, 10},
    {512,  -2,  2,  5, 10},
};
static const unsigned prc_compact[] = {0, 2, 4, 7};
static volatile const uint32_t *const prc_refresh = (void *)0xa4700010u;
static volatile const uint32_t *const prc_vi = (void *)0xa4400000u;

#define PRC_REPORT (*(struct prc_report *)ACCU_SCRATCH(probe_packet))
#define PRC_WORK (*(struct prc_trace *)(uintptr_t)PRC_LIVE)
#define PRC_ROW_ADDRESS_MASK 0x1ffff800u
#define PRC_REGION_ADDRESS_MASK 0x1ff00000u

_Static_assert(sizeof(struct prc_trace) == PRC_LIVE_BYTES &&
               offsetof(struct prc_trace, offer) == PRC_OFFER &&
               offsetof(struct prc_trace, tap) == PRC_TAP &&
               offsetof(struct prc_trace, done) == PRC_DONE &&
               sizeof(struct prc_row) == 136 && offsetof(struct prc_report, row) == 108 &&
               sizeof(struct prc_report) <= ACCU_probe_packet_BYTES, "PRC1 raw packet ABI");
_Static_assert(PRC_CODE >= ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET &&
               PRC_CODE + PRC_LIMIT <= ACCU_SCRATCH_BASE + ACCU_cache_probe_arena_OFFSET + ACCU_cache_probe_arena_BYTES &&
               PRC_LIVE == ACCU_SCRATCH_BASE + ACCU_cop1_zero_live_OFFSET &&
               PRC_LIVE_BYTES <= ACCU_cop1_zero_live_BYTES &&
               PRC_CPU >= (ACCU_SCRATCH_BASE & 0x1fffffffu) &&
               PRC_REMOTE + 16 <= (ACCU_SCRATCH_BASE & 0x1fffffffu) + ACCU_SCRATCH_BYTES &&
               ((PRC_CPU ^ PRC_SAME) & PRC_ROW_ADDRESS_MASK) == 0 &&
               ((PRC_CPU ^ PRC_OTHER) & PRC_ROW_ADDRESS_MASK) != 0 &&
               ((PRC_CPU ^ PRC_OTHER) & PRC_REGION_ADDRESS_MASK) == 0 &&
               ((PRC_CPU ^ PRC_REMOTE) & PRC_REGION_ADDRESS_MASK) != 0 &&
               (PRC_CPU | PRC_SAME | PRC_OTHER | PRC_REMOTE) % 16 == 0 &&
               PRC_SAME - PRC_CPU >= 32, "PRC1 disjoint lines and fixed row placement");

static uintptr_t prc_pc(const uint32_t *start)
{
    return PRC_CODE + (uintptr_t)start - (uintptr_t)prc_image;
}

static volatile uint32_t *prc_ram(uintptr_t physical)
{
    return (void *)(0xa0000000u | physical);
}

static uint32_t prc_seed(uintptr_t physical)
{
    return 0xe7d349b5u ^ (physical * 17u);
}

static void prc_seed_line(uintptr_t physical)
{
    data_cache_hit_writeback_invalidate((void *)(0x80000000u | physical), 16);
    for (unsigned i = 0; i < 4; ++i)
        prc_ram(physical)[i] = prc_seed(physical + i * 4);
}

static void prc_restore(void)
{
    restore_pi_probe();
    accu_probe_restore_video();
}

static void prc_capture_report(struct accu_result *result, struct prc_header *p,
                               unsigned id, size_t bytes)
{
    for (unsigned i = 0; i < 2; ++i) {
        p->saved_dmem[i] = pi_probe_saved_dmem[i];
        p->restored_dmem[i] = pi_probe_dmem[i];
        if (p->restored_dmem[i] != p->saved_dmem[i])
            p->flags |= PRC_PAYLOAD;
    }

    if (p->flags && (result->kind == ACCU_EQUAL || accu_has_timing(result)))
        accu_exact(result, p->flags, 0);
    accu_probe_capture(id, p, bytes);
}

static void prc_capture(struct accu_result *result)
{
    struct prc_report *const p = &PRC_REPORT;
    prc_capture_report(result, &p->header, PRC_ID,
                       offsetof(struct prc_report, row) + p->header.count * sizeof p->row[0]);
}

/* Verify the launch phase before comparing source placements. The IRQ-only path
 * brackets PI completion. The other path measures the CPU access from its Count
 * samples. */
static bool prc_launch_valid(const struct prc_trace *t, uint32_t origin)
{
    const uint32_t age = t->offer[2] - t->edge[1];
    const uint32_t a = t->offer[1] - t->offer[0];
    return t->done && t->edge[1] - t->edge[0] <= 128 && age >= PRC_GATE && age <= PRC_GATE + 48 &&
           a >= 1 && a <= 2 && t->offer[2] - t->offer[0] == 4 &&
           (2 * ((t->offer[2] - origin) % 3) + a - 1) % 6 == t->phase && t->offer[3] - t->offer[2] <= 128;
}

static unsigned prc_check(struct prc_row *r, uintptr_t source, const struct prc_header *header,
                          uint32_t origin, uint32_t irq_mask)
{
    const struct prc_trace *const t = &r->trace;
    const bool active = r->mode != PRC_SHAM;
    const uint32_t close = t->irq_only ? t->irq[1] : t->tap[5];
    unsigned flags = 0;
    if (!prc_launch_valid(t, origin) || close - t->edge[0] > 1600 ||
        (r->ri_after & (PRC_ENABLE | PRC_BANK)) != (PRC_ENABLE | PRC_BANK) ||
        ((r->ri_before ^ r->ri_after) & ~PRC_BANK))
        flags |= PRC_PHASE_ERROR;

    if (t->done && t->irq_only) {
        if (t->irq[1] - t->irq[0] > 128 || t->irq[1] - t->offer[2] > PRC_IRQ_CAP + 128 ||
            !!(t->pending & irq_mask) != active)
            flags |= PRC_DEVICE;
    } else if (!accu_count_phase_cycles(t->tap, &r->clocks) ||
               t->tap[2] - t->offer[2] > 512 || r->clocks > 256) {
        flags |= PRC_PHASE_ERROR;
    }
    if ((r->status & (PI_DMA_BUSY | IO_BUSY | PI_ERROR)) || !!(r->status & PI_INTERRUPT) != active ||
        !!(r->mi & MI_PI) != active)
        flags |= PRC_DEVICE;

    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t expected = r->mode == PRC_WR && i < 2 ? header->rom_words[i] : prc_seed(source + 4 * i);
        if (prc_ram(source)[i] != expected || prc_ram(PRC_CPU)[i] != prc_seed(PRC_CPU + 4 * i))
            flags |= PRC_PAYLOAD;
    }
    if (t->prime != prc_seed(PRC_CPU + 4) ||
        (!t->irq_only && t->word != prc_seed(PRC_CPU)) ||
        pi_probe_dmem[0] != PI_PROBE_TAG || pi_probe_dmem[1] != ~PI_PROBE_TAG)
        flags |= PRC_PAYLOAD;
    return flags;
}

static bool prc_prepare_cursors(struct prc_row *r, uintptr_t source, uint32_t cart)
{
    /* Only the original #1288 sink can meet RD_LEN. CART_ROM is used
       solely with WR_LEN, as in the same fixture's positive control. */
    if (!wait_idle()) {
        r->flags = PRC_DEVICE;
        return false;
    }
    *PI_STATUS = PI_ACK;
    *PI_DRAM_ADDR = source;
    *PI_CART_ADDR = cart;
    if (*PI_DRAM_ADDR != source || *PI_CART_ADDR != cart ||
        (*PI_STATUS & 15) || (*mi_pending & MI_PI)) {
        r->flags = PRC_SETUP;
        return false;
    }
    return true;
}

static bool prc_prepare_offer(struct prc_row *r, uintptr_t source, uint32_t cart)
{
    const uint32_t nop = 0;
    const uint32_t *offer = r->mode == PRC_RD ? prc_rd_len : r->mode == PRC_WR ? prc_wr_len : &nop;
    accu_install_code((void *)prc_pc(prc_offer), offer, 4);
    prc_seed_line(source);
    prc_seed_line(PRC_CPU);
    __asm__ volatile("sync" ::: "memory");
    return prc_prepare_cursors(r, source, cart);
}

static bool prc_run_worker(struct prc_row *r)
{
    r->ri_before = *prc_refresh;
    typedef void (*runner)(struct prc_trace *);
    ((runner)PRC_CODE)(&PRC_WORK);

    const bool idle = wait_idle();
    r->trace = PRC_WORK;
    r->status = *PI_STATUS;
    r->mi = *mi_pending;
    r->dram = *PI_DRAM_ADDR;
    r->cart = *PI_CART_ADDR;
    r->ri_after = *prc_refresh;
    return idle;
}

static void prc_measure(struct prc_row *r, const struct prc_header *header)
{
    const uintptr_t source = prc_sources[r->site];
    const uint32_t cart = r->mode == PRC_WR ? CART_ROM : PI_PROBE_SINK;
    if (!prc_prepare_offer(r, source, cart))
        return;
    PRC_WORK = (struct prc_trace){
        .pad = prc_pc(prc_pad_end) - 4 * r->delay, .phase = 3 * r->visit, .irq_only = r->irq_only,
    };
    r->flags = prc_run_worker(r) ? prc_check(r, source, header, 0, MI_PI) : PRC_DEVICE;
}

static void prc_grade(struct accu_result *result, const struct prc_report *p,
                      unsigned length)
{
    const unsigned cells = PRC_SITES * PRC_MODES * (length + 1);
    for (unsigned i = 0; i < p->header.count; i += PRC_MODES) {
        const struct prc_row *const rd = &p->row[i + 1];
        if (rd->irq_only)
            continue;
        const unsigned pair = i % cells;

        const unsigned delay = (rd->visit ? cells - 1 - pair : pair) / (PRC_SITES * PRC_MODES);
        const struct prc_gap *const gap = &prc_full[p->header.parameter ? delay : prc_compact[delay]];
        const struct prc_row *const sham = &p->row[i + (rd->visit ? 2 : 0)];
        const int delta = (int)rd->clocks - (int)sham->clocks;
        accu_timing_check(result, sham->clocks, 34, 37);
        if (rd->site == 1)
            accu_timing_check(result, delta, gap->other_page_min, gap->other_page_max);
        else
            accu_timing_check(result, delta, gap->same_or_remote_min, gap->same_or_remote_max);
    }
}

static struct prc_header prc_header(unsigned parameter, unsigned expected, size_t stride)
{
    return (struct prc_header){
        .magic = PRC_MAGIC, .version = 1, .parameter = parameter, .expected = expected,
        .stride = stride, .code = PRC_CODE, .offer_pc = prc_pc(prc_offer),
        .load_pc = prc_pc(prc_cpu_read), .cpu = PRC_CPU, .source = {PRC_SAME, PRC_OTHER, PRC_REMOTE},
        .sink = PI_PROBE_SINK, .rom = CART_ROM,
    };
}

static bool prc_configure(struct prc_header *p)
{
    if (saved_irq || accu_refresh_devices_busy())
        return false;
    accu_probe_save_video();
    accu_on_cleanup(prc_restore);
    if (!accu_probe_quiet_ntsc_video())
        return false;
    p->initial_ri = *prc_refresh;
    p->control = prc_vi[0];
    p->hstart = prc_vi[9];
    p->vstart = prc_vi[10];

    const size_t bytes = (uintptr_t)prc_end - (uintptr_t)prc_image;
    if (!(p->initial_ri & PRC_ENABLE) || p->control || p->hstart || p->vstart != 0x03ff0000 ||
        bytes > PRC_LIMIT)
        return false;
    p->rom_words[0] = prc_ram(CART_ROM)[0];
    p->rom_words[1] = prc_ram(CART_ROM)[1];
    if (p->rom_words[0] != 0x80371240 || !pi_probe_transfer(PRC_SAME, CART_ROM, false) ||
        prc_ram(PRC_SAME)[0] != p->rom_words[0] || prc_ram(PRC_SAME)[1] != p->rom_words[1])
        return false;
    pi_probe_dmem[0] = PI_PROBE_TAG;
    pi_probe_dmem[1] = ~PI_PROBE_TAG;
    accu_install_code((void *)PRC_CODE, prc_image, bytes);
    return true;
}

static void prc_admission_run(struct accu_result *result, unsigned argument);
static void prc_chunk_run(struct accu_result *result, unsigned argument);

static void prc_test(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned argument = accu_test_argument();
    if (argument >= 5) {
        prc_chunk_run(result, argument);
        return;
    }
    if (argument >= 3) {
        prc_admission_run(result, argument);
        return;
    }
    if (!claim_pi_probe(result))
        return;
    const unsigned length = argument ? PRC_DELAYS : sizeof prc_compact / sizeof *prc_compact;
    const unsigned cells = PRC_SITES * PRC_MODES * (length + 1);
    struct prc_report *const p = &PRC_REPORT;
    struct prc_header *const h = &p->header;
    *h = prc_header(argument, PRC_VISITS * cells, sizeof(struct prc_row));
    accu_after_cleanup(prc_capture);
    if (!prc_configure(h)) {
        h->flags = PRC_SETUP;
        goto finish;
    }

    for (unsigned pass = 0; pass < PRC_VISITS; ++pass) {
        const unsigned visit = pass ^ (argument == 2);
        for (unsigned i = 0; i < cells; ++i) {
            const unsigned cell = visit ? cells - 1 - i : i;
            const unsigned delay = cell / (PRC_SITES * PRC_MODES);
            const bool irq = delay == length;
            const unsigned gap = irq ? 0 : argument ? delay : prc_compact[delay];
            struct prc_row *const r = &p->row[h->count++];
            *r = (struct prc_row){
                .visit = visit, .site = cell / PRC_MODES % PRC_SITES, .mode = cell % PRC_MODES,
                .irq_only = irq, .delay = prc_full[gap].clocks,
            };
            prc_measure(r, h);
            h->flags |= r->flags;
            if (r->flags & (PRC_SETUP | PRC_DEVICE))
                goto finish;
        }
    }
finish:
    h->final_ri = *prc_refresh;

    if (h->count != h->expected || ((h->initial_ri ^ h->final_ri) & ~PRC_BANK))
        h->flags |= PRC_SETUP;
    accu_exact(result, h->flags, 0);
    if (!h->flags)
        prc_grade(result, p, length);
}

static const struct accu_parameter_range prc_ranges[] = {
    {1, 1, 1, "Full source and launch gap sweep"},
    {2, 2, 1, "Full sweep, reverse first"},
    {3, 4, 1, "CPU word, refill and hit, reciprocal source admission"},
    {5, 6, 1, "Outbound source lengths and row clipping, reciprocal visits"},
    {7, 8, 1, "Intermediate aligned outbound source widths, reciprocal visits"},
    {9, 10, 1, "Outbound PI buffer-reuse onset and release, reciprocal visits"},
};
static const struct accu_parameters prc_parameters = {
    .ranges = prc_ranges, .range_count = sizeof prc_ranges / sizeof *prc_ranges,
};
const struct accu_test_meta accu_meta_2524 = {.parameters = &prc_parameters};
