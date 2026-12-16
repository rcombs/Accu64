#include "sp_parcel_refill_layout.h"

#define PCR_CODE(name) __attribute__((noipa, section(".text.accu64.after_scopes.final.121.sp_parcel_refill." #name)))
#define PCR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.121.sp_parcel_refill")))

enum {
    PCR_MAGIC = 0x50435231, /* PCR1 */
    PCR_PRIME = SCA_SOURCE - 0x100, PCR_PRIME_LOCAL = 0x100,
    PCR_SENTINEL = 0x709341c5, PCR_PRIME_WORD = 0xa5d7f163, PCR_CPU_WORD = 0x48c59ea1,
};
enum { PCR_LIVE_WARM, PCR_LIVE_MISS, PCR_DRY_WARM, PCR_DRY_MISS, PCR_PARKED_MISS, PCR_CURSOR, PCR_BUSY, PCR_ARMS };
enum { PCR_OFFER_MARK = PCR_ARMS };

static const uint16_t pcr_slots[] PCR_DATA = {
    0, 12, 24, 36, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120,
    128, 136, 144, 152, 160, 168, 176, 184, 192, 208, 224, 256, 288,
};
static const uint16_t pcr_visible_slots[] PCR_DATA = {
    24, 56, 72, 88, 104, 120, 136, 160, 192, 256,
};
enum {
    PCR_CLOSED_SLOTS = sizeof pcr_slots / sizeof *pcr_slots,
    PCR_VISIBLE_SLOTS = sizeof pcr_visible_slots / sizeof *pcr_visible_slots,
    PCR_ROWS = VISITS * (PCR_CLOSED_SLOTS + PCR_VISIBLE_SLOTS) * PCR_ARMS,
};

struct pcr_clock {
    uint32_t address, seed, entry, release_word, expect_irq;
    uint32_t previous, beam, edge_lo, edge_hi;
    uint32_t release_lo, release_hi, load_lo, load_hi, value;
    uint32_t negative_lo, negative_hi, positive_lo, positive_hi, cause;
    uint32_t tag_before, tag_after, saved_lo, saved_hi, reserved;
};
struct pcr_row {
    uint32_t sequence, visit, video, phase, slots, arm, flags, ri_before, ri_after;
    uint32_t vi[7];
    struct sdc_sp_state before, after;
    uint32_t dpc[4], pending, ack, mi_lo, mi_hi, busy_polls, dma_hash, guard_errors;
    struct pcr_clock clock;
};
struct pcr_packet {
    uint32_t magic, version, expected, count, stride, flags;
    uint32_t closed_slots, visible_slots, arms, code, release, demand, live;
    uint32_t target, alias, source, length, local, primer, sp_start, sp_offer, sp_break;
    uint32_t scan, scan_hash, dpc, line, release_age;
    struct pcr_row rows[];
};

extern const uint32_t accu_pcr_cpu[], accu_pcr_cpu_end[], accu_pcr_gate[], accu_pcr_release[], accu_pcr_sled_end[], accu_pcr_load[];
extern const uint32_t accu_pcr_rsp[], accu_pcr_rsp_end[], accu_pcr_pre_marker[], accu_pcr_rsp_offer[], accu_pcr_rsp_break[];
extern const uint32_t accu_pcr_rsp_length[];

enum { PCR_NEAR_EDGES = 5 };
struct pcr_edge {
    uint32_t previous, beam, lo, hi;
};
static bool pcr3_trace_edges(struct pcr_edge *edges);

#define pcr_live (*(struct pcr_clock *)ACCU_SCRATCH(cache_pressure_live))
_Static_assert(sizeof(struct pcr_clock) == PCR_SAVED &&
               offsetof(struct pcr_clock, previous) == PCR_EDGE &&
               offsetof(struct pcr_clock, release_lo) == PCR_RELEASE &&
               offsetof(struct pcr_clock, load_lo) == PCR_LOAD &&
               offsetof(struct pcr_clock, negative_lo) == PCR_IRQ &&
               offsetof(struct pcr_clock, tag_before) == PCR_TAG &&
               PCR_SAVED + 64 <= ACCU_cache_pressure_live_BYTES &&
               PCR_CODE_BYTES <= ACCU_cache_pressure_code_BYTES &&
               sizeof(struct pcr_row) == 252 && offsetof(struct pcr_packet, rows) == 108 &&
               sizeof(struct pcr_packet) + PCR_ROWS * sizeof(struct pcr_row) + 64 <= ACCU_probe_packet_BYTES,
               "Single parcel packet and sampler layout");
_Static_assert((SCA_SOURCE & 0x7ff) + PCR_LENGTH <= 2048 &&
               (SCA_CPU_FIRST & 0x1fff) == (SCA_CPU_ALIAS & 0x1fff) &&
               SCA_CPU_FIRST % 16 == 0 && SCA_CPU_ALIAS + 32 < PCR_PRIME &&
               PCR_RSP_POLL_COUNT + 4 < PCR_PRIME_LOCAL - 4 &&
               PCR_PRIME_LOCAL + 8 < PCR_LOCAL - 4 && PCR_LOCAL + PCR_LENGTH + 4 < 4096,
               "One in-page read and disjoint cacheable data, source and local witnesses");

static inline unsigned pcr_sp_pc(const uint32_t *pc)
{
    return PCR_RSP_START + 4 * (pc - accu_pcr_rsp);
}

static inline uint32_t pcr_cpu_pc(const uint32_t *pc)
{
    return (uintptr_t)ACCU_SCRATCH(cache_pressure_code) + 4 * (pc - accu_pcr_cpu);
}

static inline bool pcr_dma(unsigned arm)
{
    return arm <= PCR_LIVE_MISS || arm >= PCR_CURSOR;
}

static inline bool pcr_miss(unsigned arm)
{
    return arm == PCR_LIVE_MISS || arm == PCR_DRY_MISS || arm == PCR_PARKED_MISS;
}

static inline bool pcr_parked(void)
{
    return dp[0] == PRESS_COMMAND && dp[1] == PRESS_COMMAND && dp[2] == PRESS_COMMAND &&
           !(dp[3] & SCA_IDLE_DPC);
}

static PCR_CODE(seed) void pcr_seed(void)
{
    uint32_t *const source = pressure_ram(SCA_SOURCE);
    data_cache_hit_writeback_invalidate(source - 4, PCR_LENGTH + 32);
    volatile uint32_t *const src = UncachedAddr(source);
    src[-1] = src[PCR_LENGTH / 4] = SCA_GUARD;
    for (unsigned i = 0; i < PCR_LENGTH / 4; ++i)
        src[i] = sca_source_word(0, i);
    uint32_t *const primer = pressure_ram(PCR_PRIME);
    data_cache_hit_writeback_invalidate(primer, 16);
    volatile uint32_t *const prep = UncachedAddr(primer);
    prep[0] = PCR_PRIME_WORD;
    prep[1] = ~PCR_PRIME_WORD;
    const uint32_t addresses[] = {SCA_CPU_FIRST, SCA_CPU_ALIAS};
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t *const target = pressure_ram(addresses[i]);
        data_cache_hit_writeback_invalidate(target - 4, 48);
        volatile uint32_t *const line = UncachedAddr(target);
        line[-1] = line[4] = SCA_GUARD;
        for (unsigned j = 0; j < 4; ++j)
            line[j] = PCR_CPU_WORD ^ addresses[i] ^ j;
    }
    fence();
}

static PCR_CODE(stage) bool pcr_stage(unsigned arm, unsigned length)
{
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
                 SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    *sca_pc = PCR_RSP_START;
    volatile uint32_t *const imem = (void *)0xa4001000u;
    for (unsigned i = 0; i < accu_pcr_rsp_end - accu_pcr_rsp; ++i)
        imem[PCR_RSP_START / 4 + i] = accu_pcr_rsp[i];
    if (length != PCR_LENGTH)
        imem[pcr_sp_pc(accu_pcr_rsp_length) / 4] = (*accu_pcr_rsp_length & 0xffff0000u) | (length - 1);
    if (!pcr_dma(arm))
        imem[pcr_sp_pc(accu_pcr_rsp_offer) / 4] = 0;
    if (arm == PCR_OFFER_MARK) {
        const unsigned slot = pcr_sp_pc(accu_pcr_pre_marker) / 4;
        imem[slot] = 0x34040400;     /* ORI r4, zero, SET_SIG0. */
        imem[slot + 1] = 0x40842000; /* MTC0 r4, SP_STATUS. */
        imem[slot + 2] = 0x34040000; /* Restore the BUSY poll counter. */
    }
    sca_dmem[(PCR_RSP_SAVED + 16) / 4] = SCA_SOURCE;
    sca_dmem[PCR_RSP_POLL_COUNT / 4] = PCR_SENTINEL;
    sca_dmem[PCR_LOCAL / 4 - 1] = sca_dmem[(PCR_LOCAL + PCR_LENGTH) / 4] = SCA_GUARD;
    for (unsigned i = 0; i < PCR_LENGTH / 4; ++i)
        sca_dmem[PCR_LOCAL / 4 + i] = PCR_SENTINEL;
    sca_dmem[PCR_PRIME_LOCAL / 4] = sca_dmem[PCR_PRIME_LOCAL / 4 + 1] = PCR_SENTINEL;
    sca_regs[0] = PCR_PRIME_LOCAL;
    sca_regs[1] = PCR_PRIME;
    fence();
    sca_regs[2] = 7;
    fence();
    const uint32_t start = TICKS_READ();
    while ((sca_regs[5] | sca_regs[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    return quiet() && !(sca_regs[5] | sca_regs[6]) &&
           sca_dmem[PCR_PRIME_LOCAL / 4] == PCR_PRIME_WORD &&
           sca_dmem[PCR_PRIME_LOCAL / 4 + 1] == ~PCR_PRIME_WORD;
}

static PCR_CODE(payload) void pcr_payload(struct pcr_row *row, unsigned length)
{
    const volatile uint32_t *const local = sca_dmem + PCR_LOCAL / 4;
    const volatile uint32_t *const source = sca_ram(SCA_SOURCE);
    unsigned bad = (local[-1] != SCA_GUARD) + (local[PCR_LENGTH / 4] != SCA_GUARD) +
                   (source[-1] != SCA_GUARD) + (source[PCR_LENGTH / 4] != SCA_GUARD) +
                   (sca_dmem[PCR_PRIME_LOCAL / 4] != PCR_PRIME_WORD) +
                   (sca_dmem[PCR_PRIME_LOCAL / 4 + 1] != ~PCR_PRIME_WORD);
    const unsigned transferred = pcr_dma(row->arm) ? length / 4 : 0;
    for (unsigned i = 0; i < PCR_LENGTH / 4; ++i) {
        const uint32_t word = sca_source_word(0, i);
        bad += source[i] != word;
        bad += local[i] != (i < transferred ? word : PCR_SENTINEL);
    }
    row->dma_hash = hash(local, PCR_LENGTH / 4);
    const uint32_t addresses[] = {SCA_CPU_FIRST, SCA_CPU_ALIAS};
    for (unsigned i = 0; i < 2; ++i) {
        const volatile uint32_t *const line = sca_ram(addresses[i]);
        bad += (line[-1] != SCA_GUARD) + (line[4] != SCA_GUARD);
        for (unsigned j = 0; j < 4; ++j)
            bad += line[j] != (PCR_CPU_WORD ^ addresses[i] ^ j);
    }
    row->guard_errors = bad;
    if (bad)
        row->flags |= SCA_BAD_PAYLOAD;
}

static PCR_CODE(check) unsigned pcr_checks(const struct pcr_row *row, uint32_t h_start, unsigned age, unsigned length)
{
    unsigned flags = 0;
    const bool live = pcr_dma(row->arm), parked = row->arm == PCR_PARKED_MISS;
    const struct pcr_clock *const c = &row->clock;
    const struct sdc_sp_state *const b = &row->before, *const a = &row->after;
    if ((b->status & 0xf) != 1 || (a->status & 0xf) != (parked ? 1u : 3u) ||
        a->pc != (parked ? PCR_RSP_START : pcr_sp_pc(accu_pcr_rsp_break) + 4) ||
        (live && (a->mem != PCR_LOCAL + length || a->dram != SCA_SOURCE + length)) ||
        (!live && ((a->mem != b->mem && a->mem != PCR_LOCAL) ||
                   (a->dram != b->dram && a->dram != SCA_SOURCE))) ||
        a->rd != b->rd || a->wr != b->wr ||
        (row->arm == PCR_OFFER_MARK && ((b->status & SP_STATUS_SIG0) || !(a->status & SP_STATUS_SIG0))))
        flags |= SCA_BAD_SP;
    if ((row->pending & (SCA_MI_SP | MI_DP)) != (parked ? 0u : SCA_MI_SP) ||
        (row->ack & (SCA_MI_SP | MI_DP)) || (!!(c->cause & 0x400) != !parked) ||
        (!parked && c->positive_hi - c->release_hi >= PCR_IRQ_LIMIT) ||
        (!live && row->busy_polls != (parked ? PCR_SENTINEL : 0u)))
        flags |= BAD_IRQ;
    const uint32_t seed = pcr_miss(row->arm) ? SCA_CPU_ALIAS : SCA_CPU_FIRST;
    if ((c->tag_before & 0xffffffc0u) != ((seed & ~0xfffu) >> 4 | 0xc0u) ||
        (c->tag_after & 0xffffffc0u) != ((SCA_CPU_FIRST & ~0xfffu) >> 4 | 0xc0u))
        flags |= PRESS_BAD_TAG;
    if ((row->arm < PCR_CURSOR && c->value != (PCR_CPU_WORD ^ SCA_CPU_FIRST)) ||
        (row->arm == PCR_CURSOR && (c->value & 7 ||
          (c->value != b->dram && c->value - SCA_SOURCE > length))) ||
        (row->arm == PCR_BUSY && c->value > 1))
        flags |= BAD_DMA;
    if ((c->previous & 0x3fe) != PCR_LINE - 2 || (c->beam & 0x3fe) != PCR_LINE ||
        c->edge_hi - c->edge_lo >= 128 || c->release_lo - c->edge_hi < age ||
        c->release_lo - c->edge_hi >= age + 32 || c->release_hi - c->release_lo >= 64 ||
        c->load_lo - c->release_hi < row->slots / 2 ||
        c->load_lo - c->release_hi > row->slots / 2 + 24 || c->load_hi - c->load_lo >= 256)
        flags |= BAD_PHASE;
    if (!(row->ri_before & row->ri_after & 0x20000) || row->vi[0] != VI_CONTROL ||
        row->vi[1] != PRESS_SCAN || row->vi[2] != h_start ||
        row->vi[3] != V_WINDOW || row->vi[4] != PRESS_WIDTH || row->vi[5] != 512 || row->vi[6] != 1024 ||
        row->dpc[0] != PRESS_COMMAND || row->dpc[1] != PRESS_COMMAND || row->dpc[2] != PRESS_COMMAND ||
        row->dpc[3] & SCA_IDLE_DPC)
        flags |= BAD_SETUP;
    return flags;
}

static PCR_CODE(visit) void pcr_visit_length(struct pcr_row *row, uint32_t h_start, unsigned age,
                                            unsigned length, struct pcr_edge *edges)
{
    if (!quiet() || !pcr_parked() || (*mi & (SCA_MI_SP | MI_DP)) || !pcr_stage(row->arm, length)) {
        row->flags = BAD_SETUP;
        return;
    }
    const bool parked = row->arm == PCR_PARKED_MISS;
    pcr_live = (struct pcr_clock){
        .address = row->arm == PCR_CURSOR ? 0xa4040004u :
                   row->arm == PCR_BUSY ? 0xa4040018u :
                   row->arm == PCR_OFFER_MARK ? 0xa4040010u : 0x80000000u | SCA_CPU_FIRST,
        .seed = 0x80000000u | (pcr_miss(row->arm) ? SCA_CPU_ALIAS : SCA_CPU_FIRST),
        .entry = pcr_cpu_pc(accu_pcr_sled_end) - 4 * row->slots,
        .release_word = parked ? SP_WSTATUS_SET_HALT : SP_WSTATUS_CLEAR_HALT,
        .expect_irq = !parked,
        .reserved = row->arm == PCR_OFFER_MARK ? pcr_sp_pc(accu_pcr_pre_marker) + 4 : 0,
    };
    row->before = sdc_sp();
    row->ri_before = *(const volatile uint32_t *)FOOTPRINT_RI;
    if (edges && !pcr3_trace_edges(edges)) {
        row->flags = BAD_PHASE;
        return;
    }
    void *const code = ACCU_SCRATCH(cache_pressure_code);
    typedef unsigned (*run_fn)(struct pcr_clock *, const void *);
    if (((run_fn)(uintptr_t)code)(&pcr_live, code)) {
        row->flags = BAD_PHASE;
        return;
    }
    row->mi_lo = TICKS_READ();
    row->pending = *mi;
    row->mi_hi = TICKS_READ();
    row->clock = pcr_live;
    row->after = sdc_sp();
    row->ri_after = *(const volatile uint32_t *)FOOTPRINT_RI;
    row->busy_polls = sca_dmem[PCR_RSP_POLL_COUNT / 4];
    for (unsigned i = 0; i < 4; ++i)
        row->dpc[i] = dp[i];
    const unsigned registers[] = {0, 1, 9, 10, 2, 12, 13};
    for (unsigned i = 0; i < sizeof registers / sizeof *registers; ++i)
        row->vi[i] = vi[registers[i]];
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    row->ack = *mi;
    row->flags = pcr_checks(row, h_start, age, length);
    if (edges) {
        const uint32_t last = edges[PCR_NEAR_EDGES - 1].hi;
        const uint32_t period = last - edges[PCR_NEAR_EDGES - 2].hi;
        const uint32_t elapsed = row->clock.edge_hi - last;
        if (elapsed < period / 2 || elapsed > period + period / 2)
            row->flags |= BAD_PHASE;
    }
    if (!(row->flags & SCA_BAD_SP))
        pcr_payload(row, length);
}

static PCR_CODE(default_visit) void pcr_visit(struct pcr_row *row, uint32_t h_start, unsigned age)
{
    pcr_visit_length(row, h_start, age, PCR_LENGTH, NULL);
}

static PCR_CODE(prepare) bool pcr_prepare(struct pcr_packet *p)
{
    if (!quiet() || pcr_sp_pc(accu_pcr_rsp_end) > 4096 ||
        4 * (accu_pcr_cpu_end - accu_pcr_cpu) != PCR_CODE_BYTES) {
        p->flags = BAD_SETUP;
        return false;
    }
    pcr_seed();
    pressure_surface_init(PRESS_SCAN, 0x39cf);
    const volatile uint32_t *const scan = sca_ram(PRESS_SCAN);
    p->scan_hash = hash(scan - 8, PRESS_PIXELS / 2 + 16);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), accu_pcr_cpu, PCR_CODE_BYTES);

    *sca_mi_mask = 0x556;
    dp[0] = PRESS_COMMAND;
    dp[1] = PRESS_COMMAND;
    fence();
    const uint32_t start = TICKS_READ();
    while (!pcr_parked() && TICKS_READ() - start < SCA_LIMIT) {}
    return true;
}

static PCR_CODE(run) void raster_sp_parcel_refill(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    struct pcr_packet *const p = (void *)ACCU_SCRATCH(probe_packet);
    *p = (struct pcr_packet){
        .magic = PCR_MAGIC, .version = 1, .expected = PCR_ROWS, .stride = sizeof(struct pcr_row),
        .closed_slots = PCR_CLOSED_SLOTS, .visible_slots = PCR_VISIBLE_SLOTS, .arms = PCR_ARMS,
        .code = (uintptr_t)ACCU_SCRATCH(cache_pressure_code), .release = pcr_cpu_pc(accu_pcr_release),
        .demand = pcr_cpu_pc(accu_pcr_load), .live = (uintptr_t)&pcr_live,
        .target = SCA_CPU_FIRST, .alias = SCA_CPU_ALIAS, .source = SCA_SOURCE, .length = PCR_LENGTH,
        .local = PCR_LOCAL, .primer = PCR_PRIME, .sp_start = PCR_RSP_START,
        .sp_offer = pcr_sp_pc(accu_pcr_rsp_offer), .sp_break = pcr_sp_pc(accu_pcr_rsp_break),
        .scan = PRESS_SCAN, .dpc = PRESS_COMMAND, .line = PCR_LINE, .release_age = PCR_RELEASE_AGE,
    };
    if (!pcr_prepare(p))
        goto done;
    const volatile uint32_t *const scan = sca_ram(PRESS_SCAN);
    for (unsigned display = 0; display < 2; ++display) {
        if (!pcr_parked() || *sca_mi_mask != SCA_MI_SP ||
            !texture_scanout_video(PRESS_SCAN, display ? H_OPEN : 0)) {
            p->flags |= BAD_SETUP;
            goto done;
        }
        const uint16_t *const slots = display ? pcr_visible_slots : pcr_slots;
        const unsigned count = (display ? PCR_VISIBLE_SLOTS : PCR_CLOSED_SLOTS) * PCR_ARMS;
        for (unsigned visit = 0; visit < VISITS; ++visit)
            for (unsigned i = 0; i < count; ++i) {
                const unsigned slot = visit ? count - 1 - i : i;
                struct pcr_row *const row = &p->rows[p->count++];
                *row = (struct pcr_row){
                    .sequence = p->count, .video = display, .visit = visit,
                    .phase = slot / PCR_ARMS, .slots = slots[slot / PCR_ARMS], .arm = slot % PCR_ARMS,
                };
                pcr_visit(row, display ? H_OPEN : 0, PCR_RELEASE_AGE);
                p->flags |= row->flags;
                if (row->flags & (BAD_SETUP | SCA_BAD_SP))
                    goto done;
            }
    }
    if (hash(scan - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash)
        p->flags |= BAD_RENDER;

done:
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct pcr_packet, rows) + p->count * p->stride);
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        accu_exact(result, p->count, p->expected);
}

#include "sp_parcel_horizontal.inc"
#include "sp_parcel_length.inc"

#undef pcr_live
#undef PCR_DATA
#undef PCR_CODE
