#include "sp_page_first_grant_layout.h"

enum {
    PFG_ID = 1538, PFG_MAGIC = 0x50464731, /* PFG1 */
    SAME_PAGE = SOURCE + 0x700, NEXT_PAGE = SAME_PAGE + 0x800,
    PFG_LOCAL = PCR_LOCAL, SHAM_WORD = 0x5a62,
    BAD_PRIMER = 128,
};
enum { PAGE_CURSOR, PAGE_LOCAL, PAGE_BUSY, PAGE_LW, PAGE_SHAM };

struct page_cut { uint8_t mode, slots; };

static const struct page_cut cuts128[] = {
    {PAGE_CURSOR, 88}, {PAGE_CURSOR, 96}, {PAGE_CURSOR, 100}, {PAGE_CURSOR, 104},
    {PAGE_CURSOR, 108}, {PAGE_CURSOR, 116}, {PAGE_CURSOR, 128},
    {PAGE_LOCAL, 96}, {PAGE_LOCAL, 102}, {PAGE_LOCAL, 108}, {PAGE_LOCAL, 122},
    {PAGE_BUSY, 88}, {PAGE_BUSY, 106}, {PAGE_BUSY, 114}, {PAGE_BUSY, 120},
    {PAGE_BUSY, 126}, {PAGE_BUSY, 134}, {PAGE_BUSY, 144}, {PAGE_BUSY, 154},
    {PAGE_BUSY, 166}, {PAGE_BUSY, 188},
    {PAGE_LW, 84}, {PAGE_LW, 104}, {PAGE_LW, 106}, {PAGE_LW, 108}, {PAGE_LW, 110},
    {PAGE_LW, 112}, {PAGE_LW, 116}, {PAGE_LW, 136}, {PAGE_LW, 174},
    {PAGE_SHAM, 96}, {PAGE_SHAM, 120}, {PAGE_SHAM, 174},
};

static const struct page_cut cuts320[] = {
    {PAGE_CURSOR, 80}, {PAGE_CURSOR, 92}, {PAGE_CURSOR, 96}, {PAGE_CURSOR, 100},
    {PAGE_CURSOR, 102}, {PAGE_CURSOR, 104}, {PAGE_CURSOR, 106}, {PAGE_CURSOR, 108},
    {PAGE_CURSOR, 112}, {PAGE_CURSOR, 116}, {PAGE_CURSOR, 124}, {PAGE_CURSOR, 136},
    {PAGE_CURSOR, 154}, {PAGE_CURSOR, 174}, {PAGE_CURSOR, 194},
    {PAGE_LOCAL, 92}, {PAGE_LOCAL, 98}, {PAGE_LOCAL, 102}, {PAGE_LOCAL, 106},
    {PAGE_LOCAL, 112}, {PAGE_LOCAL, 128}, {PAGE_LOCAL, 164},
    {PAGE_BUSY, 84}, {PAGE_BUSY, 104}, {PAGE_BUSY, 130}, {PAGE_BUSY, 150},
    {PAGE_BUSY, 160}, {PAGE_BUSY, 166}, {PAGE_BUSY, 170}, {PAGE_BUSY, 174},
    {PAGE_BUSY, 178}, {PAGE_BUSY, 182}, {PAGE_BUSY, 188}, {PAGE_BUSY, 194},
    {PAGE_BUSY, 204}, {PAGE_BUSY, 218},
    {PAGE_LW, 84}, {PAGE_LW, 104}, {PAGE_LW, 106}, {PAGE_LW, 108}, {PAGE_LW, 110},
    {PAGE_LW, 112}, {PAGE_LW, 116}, {PAGE_LW, 136}, {PAGE_LW, 174},
    {PAGE_SHAM, 96}, {PAGE_SHAM, 120}, {PAGE_SHAM, 174},
};

enum {
    PFG_CUTS128 = sizeof cuts128 / sizeof *cuts128,
    PFG_CUTS320 = sizeof cuts320 / sizeof *cuts320,
    PFG_PER_VISIT = 4 * (PFG_CUTS128 + PFG_CUTS320), PFG_ROWS = 2 * PFG_PER_VISIT,
};

struct page_primer {
    uint32_t address, offer_lo, offer_hi, busy_lo, busy_hi, idle_lo, idle_hi, cursor;
};

struct page_live {
    struct live_sample sample;
    struct page_primer prior;
};

struct page_row {
    struct row work;
    struct page_primer prior;
    uint32_t page, phase;
};

struct page_packet {
    uint32_t magic, version, expected, completed, flags, stride, per_visit, cuts128, cuts320;
    uint32_t code, code_bytes, live, i_first, i_last, release, tap, second_pc;
    uint32_t source, same_page, next_page, local, tap_word, primer_local, primer_lead;
    uint32_t rsp_start, rsp_offer, rsp_break, line, age, parked, prime_cpu, warm_data, vi[7];
    struct page_row rows[PFG_ROWS];
};

extern const uint32_t accu_tlp_gate[];
extern const uint32_t accu_pfg_prime[], accu_pfg_prime_end[], accu_pfg_prime_return[], accu_pfg_prime_timeout[];

#define pfg_live (*(struct page_live *)ACCU_SCRATCH(cache_pressure_live))
#define page_report (*(struct page_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(offsetof(struct page_live, prior) == PFG_PRIOR &&
    offsetof(struct page_live, prior.cursor) == PFG_PRIMER_CURSOR &&
    sizeof(struct page_live) <= ACCU_cache_pressure_live_BYTES &&
    sizeof(struct page_row) == 316 && offsetof(struct page_packet, rows) == 156 &&
    sizeof page_report + 64 <= ACCU_probe_packet_BYTES, "PFG1 sampler and packet layout");
_Static_assert(SAME_PAGE / 2048 == SOURCE / 2048 && NEXT_PAGE / 2048 == 1 + SAME_PAGE / 2048 &&
    NEXT_PAGE / 0x100000 == SOURCE / 0x100000 && SAME_PAGE + 16 < NEXT_PAGE &&
    PCR_LENGTH + 32 < SAME_PAGE - SOURCE && PFG_PRIMER_LOCAL == PRIMER_LOCAL,
    "PFG1 identical in-page primer offsets and disjoint SP writes");

static bool page_install(unsigned mode)
{
    uint32_t image[SIM_CODE_BYTES / 4];
    tlp_image(image, PAIR_ORI);
    const uint32_t bases[] = {0xa404, 0xa400, 0xa404};
    const uint32_t offsets[] = {4, PFG_LOCAL, 24};
    const unsigned base = (SLED_PC(accu_tlp_prime_base) - CPU_PC(accu_tlp_cpu)) / 4;
    const unsigned load = (SLED_PC(accu_tlp_prime_lw) - CPU_PC(accu_tlp_cpu)) / 4;
    if (mode <= PAGE_BUSY) {
        image[base] = (image[base] & 0xffff0000u) | bases[mode];
        image[load] = (image[load] & 0xffff0000u) | offsets[mode];
    }

    if (mode == PAGE_SHAM)
        image[load] = 0x34060000u | SHAM_WORD; /* ORI a2, zero, SHAM_WORD. */

    const unsigned gate = accu_tlp_gate - accu_tlp_cpu;
    const unsigned prime = (accu_tlp_spare - accu_tlp_cpu) + (accu_tlp_publish_end - accu_tlp_publish);
    const unsigned words = accu_pfg_prime_end - accu_pfg_prime;
    if (prime + words > sizeof image / sizeof *image)
        return false;
    memcpy(image + prime, accu_pfg_prime, words * 4);
    const unsigned resume = prime + (accu_pfg_prime_return - accu_pfg_prime);
    const unsigned timeout = prime + (accu_pfg_prime_timeout - accu_pfg_prime);
    image[gate] = branch_word(gate, prime);
    image[resume] = branch_word(resume, gate + 1);
    image[timeout] = branch_word(timeout, accu_tlp_restore - accu_tlp_cpu);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, sizeof image);
    return true;
}

static bool page_value(const struct page_row *r, unsigned bytes)
{
    const uint32_t value = r->work.prime.value;
    switch (r->work.mode) {
    case PAGE_CURSOR:
        return value == r->prior.cursor || (!(value & 7u) && value - SOURCE <= bytes);
    case PAGE_LOCAL:
        return value == SENTINEL || value == source_word(0);
    case PAGE_BUSY:
        return value <= 1;
    case PAGE_LW:
        return value == PRIME_WORD;
    case PAGE_SHAM:
        return value == SHAM_WORD;
    }
    return false;
}

static void page_capture(struct page_row *r, const struct page_packet *p)
{
    struct row *const w = &r->work;
    const unsigned bytes = lengths[w->transfer];
    if (!parked() || (*mi & (MI_SP | MI_DP)) || !other_devices_quiet() ||
        !stage_transfer(bytes) || !page_install(w->mode)) {
        w->flags |= BAD_SETUP;
        return;
    }
    w->before = sp_snapshot();
    w->ri_before = *ri;
    pfg_live = (struct page_live){
        .sample = {
            .clock = {.address = (uintptr_t)cached(DATA), .d_seed = (uintptr_t)cached(DATA),
                .entry = CPU_PC(accu_tlp_sled_end) - 4 * w->slots,
                .i_seed = (uintptr_t)cached(TARGET), .target = (uintptr_t)cached(TARGET)},
            .second = {.address = (uintptr_t)ram(SECOND)},
            .i_first = p->i_first, .i_last = p->i_last, .i_missing = UINT32_MAX,
        },
        .prior.address = r->page ? NEXT_PAGE : SAME_PAGE,
    };

    void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*sampler)(struct sim_clock *, const void *);
    const unsigned run = ((sampler)(uintptr_t)code)(&pfg_live.sample.clock, code);
    w->clock = pfg_live.sample.clock;
    r->prior = pfg_live.prior;
    if (run) {
        w->flags |= run == 2 ? BAD_PRIMER : BAD_PHASE;
        return;
    }
    w->mi_lo = TICKS_READ();
    w->raw_mi = *mi;
    w->mi_hi = TICKS_READ();
    w->after = sp_snapshot();
    w->ri_after = *ri;
    w->busy_polls = dmem[PCR_RSP_POLL_COUNT / 4];
    w->dpc_end = dp[1];
    w->dpc_current = dp[2];
    w->dpc_status = dp[3];
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    w->ack = *mi;
    w->second = pfg_live.sample.second;
    w->prime = pfg_live.sample.prime;
    w->i_missing = pfg_live.sample.i_missing;

    const struct sim_clock *const c = &w->clock;
    const unsigned nominal = (w->slots - UPR_SLED_WORDS) / 2;
    const unsigned opening = w->prime.lo - c->release_hi;
    const struct page_primer *const q = &r->prior;
    if (q->offer_lo - c->edge_hi < PCR_RELEASE_AGE - PFG_PRIMER_LEAD ||
        q->offer_lo - c->edge_hi >= PCR_RELEASE_AGE - PFG_PRIMER_LEAD + 64 ||
        q->offer_hi - q->offer_lo >= 64 || q->idle_lo - q->offer_hi >= 128 ||
        q->idle_hi - q->idle_lo >= 64 || c->release_lo - q->idle_hi >= PFG_PRIMER_LEAD ||
        q->cursor != q->address + 8)
        w->flags |= BAD_PRIMER;

    if ((w->before.status & 15) != 1 || (w->after.status & 15) != 3 ||
        w->before.pc != PCR_RSP_START || w->after.pc != p->rsp_break + 4 ||
        w->after.wr != w->before.wr || w->after.mem != PCR_LOCAL + bytes ||
        w->after.dram != SOURCE + bytes || w->after.rd != 0xff8 || w->busy_polls > 200)
        w->flags |= BAD_SP;
    if ((w->raw_mi & (MI_SP | MI_DP)) != MI_SP || (w->ack & (MI_SP | MI_DP)) ||
        !(c->cause & 0x400) || c->positive_hi - c->release_hi >= PCR_IRQ_LIMIT)
        w->flags |= BAD_IRQ;
    if (w->i_missing || !i_tag(c->i_before, TARGET) || !i_tag(c->i_after, TARGET) ||
        !i_tag(c->next_before, TARGET + 32) || !i_tag(c->next_after, TARGET + 32) ||
        (c->d_before & 0xffffffc0u) != ((DATA & ~0xfffu) >> 4 | 0xc0u) ||
        (c->d_after & 0xffffffc0u) != ((DATA & ~0xfffu) >> 4 | 0xc0u))
        w->flags |= BAD_TAG;

    if (!page_value(r, bytes) || w->second.value != (SECOND_WORD & 0xffff) ||
        c->value != DATA_WORD || c->cookie != SIM_COOKIE)
        w->flags |= BAD_CPU;
    if ((c->previous & 0x3fe) != PCR_LINE - 2 || (c->beam & 0x3fe) != PCR_LINE ||
        c->edge_hi - c->edge_lo >= 128 || c->release_lo - c->edge_hi < PCR_RELEASE_AGE ||
        c->release_lo - c->edge_hi >= PCR_RELEASE_AGE + 32 || c->release_hi - c->release_lo >= 64 ||
        opening < nominal || opening >= nominal + 12 || w->prime.hi - w->prime.lo >= 128 ||
        w->second.lo - w->prime.hi >= 32 || c->close - c->entered >= 256)
        w->flags |= BAD_PHASE;

    if (!parked() || vi[9] || vi[10] != WINDOW || !(w->ri_before & w->ri_after & 0x20000))
        w->flags |= BAD_SETUP;
    if (!(w->flags & BAD_SP))
        check_payload(w, bytes);
    for (unsigned page = 0; page < 2; ++page) {
        const volatile uint32_t *const source = ram(page ? NEXT_PAGE : SAME_PAGE);
        if (source[-1] != GUARD || source[0] != PRIMER_WORD || source[1] != ~PRIMER_WORD || source[4] != GUARD) {
            ++w->guards;
            w->flags |= BAD_DATA;
        }
    }
}

/* Place the start of the request relative to the page edge. A delay before the
 * first grant affects every later observation in the transfer. */
static struct page_row page_plan(unsigned visit, unsigned arm)
{
    const unsigned cut = arm / 4;
    const bool long_read = cut >= PFG_CUTS128;
    const struct page_cut c = long_read ? cuts320[cut - PFG_CUTS128] : cuts128[cut];
    const unsigned phase = arm & 1;
    return (struct page_row){
        .work = {.visit = visit, .slots = c.slots + phase, .transfer = long_read ? READ320 : READ128,
                 .mode = c.mode},
        .page = arm / 2 % 2, .phase = phase,
    };
}

static void page_first_grant(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();

    C0_WRITE_STATUS(status & ~1u);
    struct page_packet *const p = &page_report;
    *p = (struct page_packet){
        .magic = PFG_MAGIC, .version = 1, .expected = PFG_ROWS, .stride = sizeof(struct page_row),
        .per_visit = PFG_PER_VISIT, .cuts128 = PFG_CUTS128, .cuts320 = PFG_CUTS320,
        .code = CPU_PC(accu_tlp_cpu), .code_bytes = SIM_CODE_BYTES, .live = (uintptr_t)&pfg_live,
        .i_first = CPU_PC(accu_tlp_release) & ~31u, .i_last = (CPU_PC(accu_tlp_return) + 12) & ~31u,
        .release = CPU_PC(accu_tlp_release), .tap = SLED_PC(accu_tlp_prime_lw), .second_pc = SLED_PC(accu_tlp_second_lw),
        .source = SOURCE, .same_page = SAME_PAGE, .next_page = NEXT_PAGE, .local = PCR_LOCAL,
        .tap_word = PFG_LOCAL, .primer_local = PFG_PRIMER_LOCAL, .primer_lead = PFG_PRIMER_LEAD,
        .rsp_start = PCR_RSP_START, .rsp_offer = RSP_PC(accu_tlp_rsp_offer), .rsp_break = RSP_PC(accu_tlp_rsp_break),
        .line = PCR_LINE, .age = PCR_RELEASE_AGE, .parked = PARKED_DPC, .prime_cpu = PRIME, .warm_data = DATA,
    };

    if ((accu_tlp_cpu_end - accu_tlp_cpu) * 4 != SIM_CODE_BYTES ||
        accu_tlp_sled_patch_end - accu_tlp_sled != UPR_SLED_WORDS ||
        (accu_tlp_target_end - accu_tlp_target) * 4 != 64 ||
        p->i_last - p->i_first >= 32 * 32 || RSP_PC(accu_tlp_rsp_end) > 4096 || !configure()) {
        p->flags |= BAD_SETUP;
        goto done;
    }
    const unsigned registers[] = {0, 1, 9, 10, 2, 12, 13};
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        p->vi[i] = vi[registers[i]];

    for (unsigned i = 0; i < accu_tlp_rsp_end - accu_tlp_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = accu_tlp_rsp[i];
    seed_memory();
    seed_line(SAME_PAGE, PRIMER_WORD);
    seed_line(NEXT_PAGE, PRIMER_WORD);
    ram(SAME_PAGE)[1] = ram(NEXT_PAGE)[1] = ~PRIMER_WORD;
    fence();

    for (unsigned i = 0; i < PFG_ROWS; ++i) {
        const unsigned visit = i / PFG_PER_VISIT, ordinal = i % PFG_PER_VISIT;
        struct page_row *const r = &p->rows[p->completed++];
        *r = page_plan(visit, visit ? PFG_PER_VISIT - 1 - ordinal : ordinal);
        page_capture(r, p);
        p->flags |= r->work.flags;
        if (r->work.flags & (BAD_SETUP | BAD_SP | BAD_IRQ | BAD_PRIMER))
            break;
    }
done:
    C0_WRITE_STATUS(status);

    accu_probe_capture(PFG_ID, p, offsetof(struct page_packet, rows) + p->completed * sizeof(struct page_row));
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->completed, p->expected);
}
