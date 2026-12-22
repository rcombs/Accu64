#include "sp_row_edge_layout.h"

#define RWE_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.130.sp_row_edge")))
#define RWE_DATA __attribute__((section(".rodata.accu64.after_scopes.final.130.sp_row_edge_c")))

enum { RWE_FULL, RWE_PREFIX_BEFORE, RWE_PREFIX_AFTER, RWE_OFFER_BEFORE, RWE_OFFER_AFTER, RWE_CUTS,
       RWE_SCALAR = RWE_CUTS, SLT_SCALAR_AFTER_POLL, SLT_FIRST_TAP };
enum {
    RWE_MAGIC = 0x52574531, /* RWE1 */
    SLT_MAGIC = 0x534c5431, /* SLT1 */
    LTE_MAGIC = 0x4c544531, /* LTE1 */
    LBP_MAGIC = 0x4c425031, /* LBP1 */
    RWE_EMPTY_V = 0x03ff0000, RWE_WINDOWS = 2, RWE_AGES = 3, RWE_WIDTHS = 3,
    RWE_SCALAR_ARMS = 3, RWE_ARMS = RWE_AGES * RWE_WIDTHS * RWE_CUTS + RWE_SCALAR_ARMS,
    RWE_PER_VISIT = RWE_WINDOWS * RWE_ARMS, RWE_VISITS = VISITS * RWE_PER_VISIT,
    RWE_PAGE_BYTES = 2048,
    SLT_GAPS = 3, SLT_OPS = 3, SLT_TAPS = SLT_GAPS * SLT_OPS,
    SLT_PER_WIDTH = SLT_TAPS * 2 + 2, SLT_REPEATS = 2,
    SLT_PER_VISIT = RWE_WIDTHS * SLT_PER_WIDTH * SLT_REPEATS, SLT_VISITS = VISITS * SLT_PER_VISIT,
    SLT_WORD = 0x91b35d6f,
};
static const unsigned rwe_widths[RWE_WIDTHS] RWE_DATA = {32, 200, 272};
static const unsigned slt_widths[RWE_WIDTHS] RWE_DATA = {32, 128, 200};
static const unsigned slt_gaps[SLT_GAPS] RWE_DATA = {4, 20, 192};
enum { LTE_NOP, LTE_BUSY, LTE_DMEM, LTE_ALU };
static const uint32_t slt_ops[] RWE_DATA = {
    0, 0x40093000u, 0x8c090000u | SLT_LOCAL_TAP, /* NOP, MFC0 t1,BUSY, LW t1,tap(zero) */
    0x00004821u, /* ADDU t1,zero,zero */
};
struct lte_arm { uint8_t direction, gap, op; };
#define LTE_TAPS(mode, gap) {mode, gap, LTE_BUSY}, {mode, gap, LTE_DMEM}
#define LTE_CONTROL(mode, gap) {mode, gap, LTE_NOP}, {mode, gap, LTE_ALU}
static const struct lte_arm lte_arms[] RWE_DATA = {
    LTE_CONTROL(RWS_READ, 4), LTE_TAPS(RWS_READ, 4), LTE_TAPS(RWS_READ, 12), LTE_TAPS(RWS_READ, 15),
    {RWS_READ, 16, LTE_ALU}, LTE_TAPS(RWS_READ, 16), LTE_TAPS(RWS_READ, 17), LTE_TAPS(RWS_READ, 18),
    {RWS_READ, 19, LTE_ALU}, LTE_TAPS(RWS_READ, 19), LTE_CONTROL(RWS_READ, 20), LTE_TAPS(RWS_READ, 20),
    {RWS_READ, 21, LTE_ALU}, LTE_TAPS(RWS_READ, 21), LTE_TAPS(RWS_READ, 22), LTE_TAPS(RWS_READ, 23),
    {RWS_READ, 24, LTE_ALU}, LTE_TAPS(RWS_READ, 24), LTE_TAPS(RWS_READ, 26), LTE_TAPS(RWS_READ, 28),
    LTE_CONTROL(RWS_READ, 32), LTE_TAPS(RWS_READ, 32), LTE_TAPS(RWS_READ, 36),
    {RWS_READ, 40, LTE_ALU}, LTE_TAPS(RWS_READ, 40), LTE_TAPS(RWS_READ, 44), LTE_TAPS(RWS_READ, 48),
    LTE_CONTROL(RWS_READ, 52), LTE_TAPS(RWS_READ, 52), LTE_CONTROL(RWS_READ, 192), LTE_TAPS(RWS_READ, 192),
    LTE_CONTROL(RWS_DRY, 4), LTE_TAPS(RWS_DRY, 4), LTE_TAPS(RWS_DRY, 16),
    LTE_CONTROL(RWS_DRY, 20), LTE_TAPS(RWS_DRY, 20), LTE_TAPS(RWS_DRY, 24), LTE_TAPS(RWS_DRY, 32),
    LTE_TAPS(RWS_DRY, 52), LTE_CONTROL(RWS_DRY, 192), LTE_TAPS(RWS_DRY, 192),
};
#undef LTE_CONTROL
#undef LTE_TAPS
static const unsigned lte_widths[] RWE_DATA = {32, 200};

#define LBP_DATA __attribute__((section(".rodata.accu64.after_scopes.final.137.sp_local_beat_phase")))
enum { LBP_128, LBP_136, LBP_200, LBP_272 };
static const unsigned lbp_widths[] LBP_DATA = {128, 136, 200, 272};
struct lbp_arm { uint8_t profile; struct lte_arm tap; };
#define LBP_LIVE(width, gap, op) {LBP_##width, {RWS_READ, gap, LTE_##op}}
#define LBP_DRY(gap, op) {LBP_200, {RWS_DRY, gap, LTE_##op}}
#define LBP_LW(width, gap) LBP_LIVE(width, gap, DMEM)
#define LBP_CONTROL_WIDTH(width) \
    LBP_LIVE(width, 31, NOP), LBP_LW(width, 31), LBP_LW(width, 32), LBP_LW(width, 33), \
    LBP_LW(width, 34), LBP_LW(width, 35), LBP_LW(width, 36), LBP_LW(width, 37), LBP_LW(width, 41)
static const struct lbp_arm lbp_arms[] LBP_DATA = {
    LBP_CONTROL_WIDTH(128), LBP_CONTROL_WIDTH(136),
    LBP_LIVE(200, 28, NOP), LBP_LW(200, 28), LBP_LW(200, 29), LBP_LW(200, 30),
    LBP_LW(200, 31), LBP_LW(200, 32), LBP_LW(200, 33), LBP_LW(200, 34),
    LBP_LIVE(200, 35, BUSY), LBP_LW(200, 35), LBP_LIVE(200, 36, BUSY), LBP_LW(200, 36),
    LBP_LW(200, 37), LBP_LW(200, 38), LBP_LIVE(200, 39, BUSY), LBP_LW(200, 39),
    LBP_LIVE(200, 40, BUSY), LBP_LW(200, 40), LBP_LW(200, 41), LBP_LW(200, 42),
    LBP_LW(200, 43), LBP_LW(200, 44), LBP_LIVE(200, 45, NOP), LBP_LW(200, 45),
    LBP_DRY(35, NOP), LBP_DRY(35, BUSY), LBP_DRY(35, DMEM), LBP_DRY(36, BUSY), LBP_DRY(36, DMEM),
    LBP_LW(272, 16), LBP_LIVE(272, 29, NOP), LBP_LW(272, 29), LBP_LW(272, 30), LBP_LW(272, 33),
    LBP_LW(272, 34), LBP_LW(272, 35), LBP_LW(272, 36), LBP_LW(272, 39), LBP_LW(272, 40),
    LBP_LW(272, 43), LBP_LW(272, 44), LBP_LW(272, 47), LBP_LW(272, 48), LBP_LW(272, 53),
    LBP_LW(272, 54), LBP_LW(272, 56), LBP_LIVE(272, 57, NOP), LBP_LW(272, 57),
};
#undef LBP_CONTROL_WIDTH
#undef LBP_LW
#undef LBP_DRY
#undef LBP_LIVE
#undef LBP_DATA
static const int rwe_shifts[RWE_AGES] RWE_DATA = {-384, 0, 384};
/* Short replays covering the expected nominal line-194 crossing.
   The decoder retains the actual edge-relative samples from these replays. */
static const unsigned rwe_prefix[RWE_AGES][RWE_WIDTHS] RWE_DATA = {
    {60, 40, 39}, {50, 33, 32}, {39, 26, 25},
};

struct rwe_edge {
    uint32_t previous, current, lo, hi;
};
struct rwe_row {
    struct rws_row base;
    uint32_t cut, release_age, visible, first_status;
    struct rwe_edge line188, line190;
    uint32_t ri_before_lo, ri_before_hi, ri_after_lo, ri_after_hi;
};
enum {
    LTE_ARMS = sizeof lte_arms / sizeof *lte_arms,
    LTE_WIDTHS = sizeof lte_widths / sizeof *lte_widths,
    LTE_PER_VISIT = LTE_WIDTHS * LTE_ARMS * SLT_REPEATS, LTE_VISITS = VISITS * LTE_PER_VISIT,
    LBP_PER_VISIT = sizeof lbp_arms / sizeof *lbp_arms * SLT_REPEATS,
    LTE_PREFIX_BYTES = offsetof(struct rwe_row, base.polls),
    LTE_SUFFIX = offsetof(struct rwe_row, cut),
    LTE_ROW_BYTES = LTE_PREFIX_BYTES + sizeof(struct rwe_row) - LTE_SUFFIX,
};
struct rwe_packet {
    uint32_t magic, version, completed, errors, count, stride, per_visit;
    uint32_t code, live, source, toggle, local, scalar_local, scalar_stride, scalar_delay;
    uint32_t sp_start, sp_offer, sp_poll, sp_break, scalar_break;
    uint32_t line, command, scan, scan_hash, hsync, leap, vsync;
    union {
        struct rwe_row rows[SLT_VISITS];
        struct {
            uint8_t rows[LTE_VISITS][LTE_ROW_BYTES];
            struct rwe_row staging;
        } dense;
    };
};

extern const uint32_t accu_sustained_end_age[], accu_sustained_pre_age[], accu_sustained_sp_age[];
extern const uint32_t accu_rwe_scalar[], accu_rwe_scalar_offer[], accu_rwe_scalar_break[], accu_rwe_scalar_end[];
extern const uint32_t accu_slt_worker[], accu_slt_stride[], accu_slt_offer[], accu_slt_break[], accu_slt_end[];

#define rwe_report (*(struct rwe_packet *)ACCU_SCRATCH(probe_packet))

_Static_assert(sizeof(struct rwe_row) == 660 && offsetof(struct rwe_packet, rows) == 108 &&
    sizeof rwe_report + 64 <= ACCU_probe_packet_BYTES, "RWE1 packet layout");
_Static_assert(LTE_ROW_BYTES == 404 && offsetof(struct rwe_packet, dense.rows) == 108 &&
    offsetof(struct rwe_packet, dense.staging) == 108 + LTE_VISITS * LTE_ROW_BYTES,
    "LTE1 stores the same observations except for the unused poll array");
_Static_assert(VISITS * LBP_PER_VISIT <= LTE_VISITS && 272 <= LBP_WIDE_STRIDE &&
    (4096 - RWE_SCALAR_LOCAL) % LBP_WIDE_STRIDE == 0 && LBP_WIDE_STRIDE % RWE_SCALAR_STRIDE == 0,
    "LBP1 uses the compact packet and a non-overlapping destination ring");
_Static_assert(RWS_OFFSET + 1024 + 272 <= RWE_PAGE_BYTES &&
    RWE_SCALAR_LOCAL + RWE_SCALAR_SLOTS * RWE_SCALAR_STRIDE == 4096 &&
    RWE_SCALAR_LOCAL > RWS_LOCAL + RWS_MAX_BYTES && SCA_CODE_BYTES <= ACCU_cache_pressure_code_BYTES,
    "RWE1 resident and backing bounds");
_Static_assert(RWE_VISITS <= SLT_VISITS &&
    SLT_LOCAL_TAP > RWS_LOCAL + RWS_MAX_BYTES &&
    SLT_LOCAL_TAP + 4 < RWE_SCALAR_LOCAL && 192 < SLT_DELAY_SLOTS,
    "SLT1 packet size and a local tap clear of all destinations");

static inline bool rwe_scalar(unsigned cut)
{
    return cut == RWE_SCALAR || cut >= SLT_FIRST_TAP;
}

static inline bool rwe_polled(unsigned cut)
{
    return cut <= RWE_PREFIX_AFTER || cut == SLT_SCALAR_AFTER_POLL;
}

static RWE_CODE void rwe_install_cpu(int shift)
{
    uint32_t image[SCA_CODE_BYTES / 4];
    memcpy(image, accu_sustained_cpu, sizeof image);
    image[accu_sustained_end_age - accu_sustained_cpu] = (*accu_sustained_end_age & 0xffff0000) | (SCA_END_AGE + shift);
    image[accu_sustained_pre_age - accu_sustained_cpu] = (*accu_sustained_pre_age & 0xffff0000) | (SCA_PRE_AGE + shift);
    image[accu_sustained_sp_age - accu_sustained_cpu] = (*accu_sustained_sp_age & 0xffff0000) | (SCA_SP_AGE + shift);
    accu_install_code(ACCU_SCRATCH(cache_pressure_code), image, sizeof image);
}

static RWE_CODE bool rwe_edge(unsigned line, struct rwe_edge *sample)
{
    const uint32_t start = TICKS_READ();
    uint32_t previous = vi[4], lo = start;
    do {
        const uint32_t next_lo = TICKS_READ();
        const uint32_t current = vi[4];
        const uint32_t hi = TICKS_READ();
        if ((previous & 0x3ff) == line - 2 && (current & 0x3ff) == line) {
            *sample = (struct rwe_edge){previous, current, lo, hi};
            return true;
        }
        previous = current;
        lo = next_lo;
    } while (lo - start < SCA_EDGE_LIMIT);
    return false;
}

static inline unsigned rwe_scalar_stride(unsigned width)
{
    return width > RWE_SCALAR_STRIDE ? LBP_WIDE_STRIDE : RWE_SCALAR_STRIDE;
}

static RWE_CODE void rwe_stage_worker(const struct rwe_row *row, const struct lte_arm *edge)
{
    volatile uint32_t *const imem = (void *)0xa4001000u;
    const unsigned offer = rws_sp_pc(accu_rws_issue) / 4;
    if (rwe_scalar(row->cut)) {
        const bool tap = row->cut >= SLT_FIRST_TAP;
        const uint32_t *const body = tap ? accu_slt_worker : accu_rwe_scalar;
        const uint32_t *const end = tap ? accu_slt_end : accu_rwe_scalar_end;
        for (unsigned i = 0; i < end - body; ++i)
            imem[SCA_RSP_PC / 4 + i] = body[i];
        if (row->base.direction == RWS_DRY)
            imem[offer] = 0;
        for (unsigned i = RWE_SCALAR_LOCAL / 4; i < 4096 / 4; ++i)
            sca_dmem[i] = sca_write_word(i);
        if (tap) {
            if (row->base.width > RWE_SCALAR_STRIDE)
                imem[SCA_RSP_PC / 4 + (accu_slt_stride - accu_slt_worker)] =
                    (*accu_slt_stride & 0xffff0000u) | rwe_scalar_stride(row->base.width);
            if (edge) {
                imem[offer + 1 + edge->gap] = slt_ops[edge->op];
            } else {
                const unsigned selection = row->cut - SLT_FIRST_TAP;
                imem[offer + 1 + slt_gaps[selection / SLT_OPS]] = slt_ops[selection % SLT_OPS];
            }
            sca_dmem[SLT_LOCAL_TAP / 4] = SLT_WORD;
        }
    } else if (row->cut == SLT_SCALAR_AFTER_POLL) {
        /* Keep the poll log, arithmetic slots and register dependencies. */
        const unsigned after_pad = rws_sp_pc(accu_rws_after_pad) / 4;
        imem[after_pad + 1] = 0x00004821u; /* ADDU t1,zero,zero */
        imem[after_pad + 2] = 0x00005021u; /* ADDU t2,zero,zero */
    } else if (row->cut == RWE_OFFER_BEFORE || row->cut == RWE_OFFER_AFTER) {
        /* Stop in the length slot or the immediately following slot.
           The latter keeps the real offer, so DMA can outlive BREAK. */
        imem[offer + (row->cut == RWE_OFFER_AFTER)] = 0x0d;
    }
    fence();
}

static RWE_CODE void rwe_payload(struct rwe_row *row, const struct rws_sequence *seq)
{
    struct rws_row *const b = &row->base;
    struct sdc_row *const r = &b->run;
    const bool scalar = rwe_scalar(row->cut), read = b->direction == RWS_READ, write = b->direction == RWS_WRITE;
    const unsigned words = b->width / 4;
    const unsigned n = b->repetitions;
    const uint32_t last = n ? rws_source(seq, n - 1) : seq->start;
    const unsigned local_base = RWS_LOCAL / 4;
    const volatile uint32_t *const local = sca_dmem + local_base;
    unsigned bad = (local[-1] != SCA_GUARD) + (local[RWS_MAX_BYTES / 4] != SCA_GUARD);
    uint32_t sum = 0;
    const bool polled = rwe_polled(row->cut);
    for (unsigned i = 0; i < RWS_ROWS; ++i) {
        b->polls[i] = sca_dmem[RWS_POLLS / 4 + i];
        bad += !!b->polls[i] != (polled && i < n);
        if (polled && row->cut != SLT_SCALAR_AFTER_POLL && i < n) {
            const uint32_t address = rws_source(seq, i);
            sum += read ? rwp_source_word(address) + rwp_source_word(address + b->width - 4) :
                          sca_write_word(0) + sca_write_word(words - 1);
        }
    }
    for (unsigned i = 0; i < RWS_MAX_BYTES / 4; ++i)
        bad += local[i] != (!scalar && read && n && i < words ? rwp_source_word(last + 4 * i) : sca_write_word(i));
    if (scalar) {
        if (row->cut >= SLT_FIRST_TAP)
            bad += sca_dmem[SLT_LOCAL_TAP / 4] != SLT_WORD;
        const unsigned stride = rwe_scalar_stride(b->width);
        for (unsigned slot = 0; slot < (4096 - RWE_SCALAR_LOCAL) / stride; ++slot) {
            const unsigned start = (RWE_SCALAR_LOCAL + slot * stride) / 4;
            const uint32_t address = rws_source(seq, slot);
            for (unsigned i = 0; i < stride / 4; ++i)
                bad += sca_dmem[start + i] != (read && i < words ?
                    rwp_source_word(address + 4 * i) : sca_write_word(start + i));
        }
        b->local_hash = hash(sca_dmem + RWE_SCALAR_LOCAL / 4, (4096 - RWE_SCALAR_LOCAL) / 4);
    } else {
        b->local_hash = hash(local - 1, RWS_MAX_BYTES / 4 + 2);
    }
    const volatile uint32_t *const ram = sca_ram(RWS_PAGE);
    for (unsigned i = 0; i < RWE_PAGE_BYTES / 4; ++i) {
        const uint32_t address = RWS_PAGE + 4 * i;
        const unsigned off = (address - seq->start) & (seq->toggle - 1);
        const bool wrote = write && n && (n >= 2 || address < seq->start + seq->toggle) && off < b->width;
        bad += ram[i] != (wrote ? sca_write_word(off / 4) : rwp_source_word(address));
    }
    r->output_hash = hash(ram, RWE_PAGE_BYTES / 4);
    r->bad_payload = bad + (r->sum != sum);
    if (r->bad_payload)
        r->errors |= SCA_BAD_PAYLOAD;
}

static RWE_CODE void rwe_trial(struct rwe_row *row, const struct rwe_packet *p, int shift, const struct lte_arm *edge)
{
    static const struct rws_sequence seq RWE_DATA = {RWS_SOURCE, 0, 1024};
    struct rws_row *const b = &row->base;
    struct sdc_row *const r = &b->run;
    volatile uint32_t *const ram = sca_ram(RWS_PAGE);
    for (unsigned i = 0; i < RWE_PAGE_BYTES / 4; ++i)
        ram[i] = rwp_source_word(RWS_PAGE + 4 * i);
    if (!quiet() || !pcr_parked() || *sca_mi_mask != SCA_MI_SP || !rws_stage(b, &seq)) {
        r->errors |= BAD_SETUP;
        return;
    }
    rwe_stage_worker(row, edge);
    r->before = sdc_sp();
    sca_stage_cpu(SCA_HOT, PRESS_COMMAND, SCA_CURSOR);
    if (!rwe_edge(SCA_LINE - 4, &row->line188) || !rwe_edge(SCA_LINE - 2, &row->line190)) {
        r->errors |= BAD_PHASE;
        return;
    }
    row->ri_before_lo = TICKS_READ();
    r->ri_before = *(volatile const uint32_t *)FOOTPRINT_RI;
    row->ri_before_hi = TICKS_READ();

    r->setup = 3;
    ((void (*)(struct sca_clock *))(uintptr_t)ACCU_SCRATCH(cache_pressure_code))(&sca_live);
    r->clock = sca_live;
    row->first_status = *sp_status;
    r->pending = *mi;
    const uint32_t start = TICKS_READ();
    while ((sca_regs[5] | sca_regs[6]) && TICKS_READ() - start < TICKS_FROM_MS(2)) {}
    r->after = sdc_sp();
    if ((r->after.status & 15u) == 3) {
        row->ri_after_lo = TICKS_READ();
        r->ri_after = *(volatile const uint32_t *)FOOTPRINT_RI;
        row->ri_after_hi = TICKS_READ();
    }
    r->groups = sca_dmem[RWS_DONE / 4];
    r->sum = sca_dmem[RWS_SUM / 4];
    r->dpc_start = dp[0];
    r->dpc_end = dp[1];
    r->dpc_current = dp[2];
    r->dpc_status = dp[3];
    *sp_status = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR;
    fence();
    r->ack = *mi;

    struct sca_clock *const s = &r->clock;
    /* Compare to the same clock gates as RWP1 after removing the planned shift. */
    struct sca_clock reference = *s;
    reference.offer_lo -= shift;
    reference.offer_hi -= shift;
    reference.before_sp.lo -= shift;
    reference.before_sp.hi -= shift;
    reference.release_lo -= shift;
    reference.release_hi -= shift;
    reference.sp_last_lo -= shift;
    reference.sp_first_hi -= shift;
    reference.current.lo -= shift;
    reference.current.hi -= shift;
    if (!sdc_clock_matches(&reference) || s->edge_hi - row->line190.hi > 3400 ||
        s->edge_hi - row->line190.hi < 2600 || row->line190.hi - row->line188.hi > 3400 ||
        row->line190.hi - row->line188.hi < 2600)
        r->errors |= BAD_PHASE;
    const bool scalar = rwe_scalar(row->cut);
    const bool marker = row->cut == RWE_OFFER_BEFORE || row->cut == RWE_OFFER_AFTER;
    const unsigned break_pc = scalar ? p->scalar_break : marker ?
        p->sp_offer + 4 * (row->cut == RWE_OFFER_AFTER) : p->sp_break;
    if ((r->after.status & 15u) != 3 || r->after.pc != break_pc + 4 ||
        r->groups != (marker ? 0 : b->repetitions) || !(s->cause & 0x400))
        r->errors |= SCA_BAD_SP;
    if (!pcr_parked() || s->before_sp.value != PRESS_COMMAND ||
        s->current.value != PRESS_COMMAND || (s->dpc_status & SCA_IDLE_DPC))
        r->errors |= BAD_DMA;
    if (r->descriptors) {
        const unsigned last = b->repetitions - 1;
        const unsigned stride = rwe_scalar_stride(b->width);
        const unsigned slots = (4096 - RWE_SCALAR_LOCAL) / stride;
        const unsigned local = scalar ? RWE_SCALAR_LOCAL + last % slots * stride : RWS_LOCAL;
        const unsigned mem = (local + b->width) & 0xff8;
        if (r->after.dram != rws_source(&seq, last) + b->width || r->after.mem != mem ||
            r->after.rd != 0xff8 || r->after.wr != 0xff8)
            r->errors |= BAD_DMA;
    } else if (r->before.rd != r->after.rd || r->before.wr != r->after.wr) {
        r->errors |= BAD_DMA;
    }
    if ((r->pending & (SCA_MI_SP | MI_DP)) != SCA_MI_SP || r->ack & (SCA_MI_SP | MI_DP))
        r->errors |= BAD_IRQ;

    r->vi_control = vi[0];
    r->vi_origin = vi[1];
    r->vi_width = vi[2];
    r->vi_h = vi[9];
    r->vi_v = vi[10];
    r->vi_x = vi[12];
    r->vi_y = vi[13];
    if (!(r->ri_before & r->ri_after & 0x20000) || r->vi_control != VI_CONTROL ||
        r->vi_origin != PRESS_SCAN || r->vi_width != PRESS_WIDTH || r->vi_h ||
        r->vi_v != (row->visible ? V_WINDOW : RWE_EMPTY_V) || r->vi_x != 512 || r->vi_y != 1024 || !quiet())
        r->errors |= BAD_SETUP;
    r->errors |= sca_finish_cpu(s, SCA_HOT, &r->cpu_backing);
    if (!(r->errors & SCA_BAD_SP))
        rwe_payload(row, &seq);
}

static RWE_CODE void raster_sp_row_edge(struct accu_result *result, unsigned profile_id)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    if (!accu_probe_claim_rdp_sp_video(result))
        return;
    const uint32_t status = C0_STATUS();
    C0_WRITE_STATUS(status & ~1u);
    struct rwe_packet *const p = &rwe_report;
    const bool local_taps = profile_id != ACCU_RDP_PUBLICATION_SP_LINE_EDGE;
    const bool late = profile_id == ACCU_RDP_PUBLICATION_SP_LOCAL_BEAT_PHASE;
    const bool dense = late || profile_id == ACCU_RDP_PUBLICATION_SP_TAP_EDGES;
    const unsigned per_visit = late ? LBP_PER_VISIT : dense ? LTE_PER_VISIT : local_taps ? SLT_PER_VISIT : RWE_PER_VISIT;
    *p = (struct rwe_packet){
        .magic = late ? LBP_MAGIC : dense ? LTE_MAGIC : local_taps ? SLT_MAGIC : RWE_MAGIC,
        .version = 1, .count = VISITS * per_visit,
        .stride = dense ? LTE_ROW_BYTES : sizeof(struct rwe_row), .per_visit = per_visit,
        .code = PhysicalAddr(ACCU_SCRATCH(cache_pressure_code)),
        .live = PhysicalAddr(&sca_live), .source = RWS_SOURCE, .toggle = 1024, .local = RWS_LOCAL,
        .scalar_local = RWE_SCALAR_LOCAL, .scalar_stride = RWE_SCALAR_STRIDE,
        .scalar_delay = local_taps ? SLT_DELAY_SLOTS : RWE_SCALAR_DELAY,
        .sp_start = SCA_RSP_PC, .sp_offer = rws_sp_pc(accu_rws_issue), .sp_poll = rws_sp_pc(accu_rws_poll),
        .sp_break = rws_sp_pc(accu_rws_break), .scalar_break = SCA_RSP_PC + 4 * (local_taps ?
            accu_slt_break - accu_slt_worker : accu_rwe_scalar_break - accu_rwe_scalar),
        .line = SCA_LINE, .command = PRESS_COMMAND, .scan = PRESS_SCAN,
    };
    data_cache_hit_writeback_invalidate(pressure_ram(RWS_PAGE), RWE_PAGE_BYTES);
    data_cache_hit_writeback_invalidate(pressure_ram(PCR_PRIME), 16);
    sca_ram(PCR_PRIME)[0] = PCR_PRIME_WORD;
    sca_ram(PCR_PRIME)[1] = ~PCR_PRIME_WORD;
    data_cache_hit_writeback_invalidate(pressure_ram(PRESS_COMMAND), 16);
    sca_ram(PRESS_COMMAND)[0] = SDC_COMMAND_GUARD;
    sca_ram(PRESS_COMMAND)[1] = ~SDC_COMMAND_GUARD;
    pressure_surface_init(PRESS_SCAN, 0x39cf);
    const volatile uint32_t *const scan = sca_ram(PRESS_SCAN);
    p->scan_hash = hash(scan - 8, PRESS_PIXELS / 2 + 16);
    fence();
    if (!texture_scanout_video(PRESS_SCAN, 0) ||
        accu_rwe_scalar_offer - accu_rwe_scalar != accu_rws_issue - accu_rws_rsp ||
        (local_taps && (accu_slt_offer - accu_slt_worker != accu_rws_issue - accu_rws_rsp ||
                        (accu_slt_end - accu_slt_worker) * 4 + SCA_RSP_PC > 4096))) {
        p->errors |= BAD_SETUP;
        goto done;
    }
    p->hsync = vi[7];
    p->leap = vi[8];
    p->vsync = vi[6];
    dp[0] = PRESS_COMMAND;
    dp[1] = PRESS_COMMAND;
    *sca_mi_mask = 0x556;
    fence();
    const uint32_t start = TICKS_READ();
    while (!pcr_parked() && TICKS_READ() - start < SCA_LIMIT) {}

    unsigned previous_window = RWE_WINDOWS, previous_age = RWE_AGES;
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned i = 0; i < per_visit; ++i) {
            const unsigned arm = visit ? per_visit - 1 - i : i;
            unsigned age, profile, cut, width, direction, visible;
            const struct lte_arm *edge = NULL;
            if (dense) {
                const unsigned key = arm / SLT_REPEATS;
                const unsigned mode = late ? key : key % LTE_ARMS;
                edge = late ? &lbp_arms[mode].tap : &lte_arms[mode];
                visible = 0;
                age = 1;
                profile = late ? lbp_arms[mode].profile : key / LTE_ARMS;
                width = late ? lbp_widths[profile] : lte_widths[profile];
                direction = edge->direction;
                cut = SLT_FIRST_TAP + mode;
            } else if (local_taps) {
                /* Consecutive visits retain both observed starting RI bank states. */
                const unsigned key = arm / SLT_REPEATS;
                const unsigned mode = key % SLT_PER_WIDTH;
                visible = 0;
                age = 1;
                profile = key / SLT_PER_WIDTH;
                width = slt_widths[profile];
                direction = mode >= SLT_TAPS && mode < 2 * SLT_TAPS ? RWS_DRY : RWS_READ;
                cut = mode < 2 * SLT_TAPS ? SLT_FIRST_TAP + mode % SLT_TAPS :
                    mode == 2 * SLT_TAPS ? RWE_FULL : SLT_SCALAR_AFTER_POLL;
            } else {
                const unsigned mode = arm % RWE_ARMS;
                const bool scalar = mode >= RWE_ARMS - RWE_SCALAR_ARMS;
                visible = arm / RWE_ARMS;
                age = scalar ? 1 : mode / (RWE_CUTS * RWE_WIDTHS);
                profile = scalar ? mode + RWE_SCALAR_ARMS - RWE_ARMS : mode / RWE_CUTS % RWE_WIDTHS;
                cut = scalar ? RWE_SCALAR : mode % RWE_CUTS;
                width = scalar ? (profile == 0 ? 128 : 200) : rwe_widths[profile];
                direction = scalar ? (profile == 2 ? RWS_DRY : RWS_READ) :
                    (profile == 2 ? RWS_WRITE : RWS_READ);
            }
            unsigned n = RWS_ROWS;
            if (cut == RWE_PREFIX_BEFORE)
                n = rwe_prefix[age][profile] - 2;
            if (cut == RWE_PREFIX_AFTER)
                n = rwe_prefix[age][profile] + 2;
            if (cut == RWE_OFFER_BEFORE || cut == RWE_OFFER_AFTER)
                n = cut == RWE_OFFER_AFTER;
            const unsigned descriptors = direction == RWS_DRY ? 0 : n;
            if (visible != previous_window && !accu_vi_start_scanout(VI_CONTROL, 0, visible ? V_WINDOW : RWE_EMPTY_V)) {
                p->errors |= BAD_SETUP;
                goto done;
            }
            previous_window = visible;
            if (age != previous_age)
                rwe_install_cpu(rwe_shifts[age]);
            previous_age = age;
            const unsigned index = p->completed++;
            struct rwe_row *const row = dense ? &p->dense.staging : &p->rows[index];
            *row = (struct rwe_row){
                .base = {.run = {.visit = visit, .profile = profile, .mode = SCA_HOT,
                                .bytes = width * descriptors, .descriptors = descriptors},
                         .arm = arm, .width = width, .direction = direction, .repetitions = n},
                .cut = cut, .release_age = SCA_SP_AGE + rwe_shifts[age], .visible = visible,
            };
            rwe_trial(row, p, rwe_shifts[age], edge);
            if (dense) {
                uint8_t *const output = p->dense.rows[index];
                memcpy(output, row, LTE_PREFIX_BYTES);
                memcpy(output + LTE_PREFIX_BYTES, &row->cut, sizeof *row - LTE_SUFFIX);
            }
            p->errors |= row->base.run.errors;
            if (row->base.run.errors & (BAD_SETUP | SCA_BAD_SP | BAD_DMA | BAD_IRQ))
                goto done;
        }
done:
    if (hash(scan - 8, PRESS_PIXELS / 2 + 16) != p->scan_hash ||
        sca_ram(PRESS_COMMAND)[0] != SDC_COMMAND_GUARD || sca_ram(PRESS_COMMAND)[1] != ~SDC_COMMAND_GUARD)
        p->errors |= BAD_RENDER;
    C0_WRITE_STATUS(status);
    accu_probe_capture(ACCU_RDP_SECOND_YIELD_PUBLICATION, p,
                       offsetof(struct rwe_packet, rows) + p->completed * p->stride);
    accu_exact(result, p->errors, 0);
}

#undef RWE_DATA
#undef RWE_CODE
