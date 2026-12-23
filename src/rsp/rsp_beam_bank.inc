#include "fault.h"
#include "rsp_beam_bank.h"

enum { BBS_ID = 2840, BBS_MAGIC = 0x42425331 }; /* BBS1 */
enum { BBS_IDLE, BBS_DMEM, BBS_IMEM, BBS_RUNNING, BBS_ARMS };
enum { BBS_SPACINGS = 3, BBS_PHASES = 2, BBS_VISITS = 2,
       BBS_COHORT = BBS_PHASES * BBS_SPACINGS * BBS_ARMS, BBS_ROWS = BBS_VISITS * BBS_COHORT };
enum { BBS_SETUP = 1, BBS_PHASE = 2, BBS_CPU = 4, BBS_CURSOR = 8,
       BBS_DRAIN = 16, BBS_PAYLOAD = 32, BBS_DEVICE = 64, BBS_MATCH = 128 };

struct bbs_edge { uint32_t lo, hi, vi, status, mem, dram_lo, dram_hi, ri; };
struct bbs_live {
    struct bbs_edge before, after;
    uint32_t beam_lo, beam_hi, offer, open[3], elapsed, loads, checksum;
    uint32_t origin, length, release, offer_hi;
};
struct bbs_row {
    struct bbs_live sample;
    uint32_t visit, phase, spacing, arm, flags, final_status, final_mem, final_dram, final_len;
    int32_t bytes_lo, bytes_hi;
};
struct bbs_packet {
    uint32_t magic, version, stride, count, flags, source, load, scanout, origin, budget, line, rows, skip;
    struct bbs_row row[BBS_ROWS];
};

#define BBS_LIVE (*(struct bbs_live *)ACCU_SCRATCH(cache_pressure_live))
#define BBS_PACKET (*(struct bbs_packet *)ACCU_SCRATCH(probe_packet))
#define bbs_worker ACCU_SCRATCH(cache_pressure_code)
ACCU_SCRATCH_CHECK(cache_pressure_live, ACCU_cache_pressure_live_BYTES, 16);
ACCU_SCRATCH_BEFORE(cache_pressure_live, beam_counter_source);
ACCU_SCRATCH_BEFORE(cache_pressure_code, beam_counter_source);
_Static_assert(sizeof(struct bbs_edge) == BBS_POST && offsetof(struct bbs_edge, ri) == 28 &&
               offsetof(struct bbs_live, beam_lo) == BBS_BEAM_LO && offsetof(struct bbs_live, open) == BBS_OPEN &&
               offsetof(struct bbs_live, elapsed) == BBS_ELAPSED && offsetof(struct bbs_live, origin) == BBS_ORIGIN &&
               offsetof(struct bbs_live, offer_hi) == BBS_OFFER_HI && sizeof(struct bbs_live) == BBS_LIVE_BYTES &&
               BBS_LIVE_BYTES <= ACCU_cache_pressure_live_BYTES &&
               ACCU_beam_counter_source_OFFSET + PROGRESS_WIDTH <= ACCU_probe_packet_OFFSET &&
               sizeof(struct bbs_packet) <= ACCU_probe_packet_BYTES && BBS_LINE == BEAM_BLANK,
               "Beam bank sampler and capture layout");

extern const uint32_t accu_bbs_worker[], accu_bbs_len[], accu_bbs_back[], accu_bbs_loop[], accu_bbs_end[];
typedef unsigned bbs_sample_fn(struct bbs_live *, const void *, void *, unsigned);

static bool bbs_dmem_saved;
static const uint32_t bbs_program[] = {0x34080000u | BEAM_RSP_VALUE, 0xac080000};
static const uint32_t bbs_last_first = 0x24080000u | BEAM_RSP_VALUE;
static const uint32_t bbs_sentinel = 0x3eb49f81;

static void bbs_restore(void)
{
    accu_vi_stop_scanout();
    sp_registers[STATUS] = SP_STOP;
    /* The backup includes the slot written by save_registers. Restore it
       before the SP register restore runs, then it restores the old slot. */
    if (bbs_dmem_saved && wait_for_dma())
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
            sp_dmem[i] = beam_counter_source[i];
    restore_rsp();
    restore_beam_vi();
}

static bool bbs_prepare(struct accu_result *result, uint8_t *full)
{
    /* #854–857's VI geometry. The measured window starts in vertical blank. */
    const uint32_t mode[BEAM_VI_REGS] = {
        0x13016, BEAM_FULL_SCANOUT, 320, 1023, 0, 0x03e52239, 0x20d, 0xc15, 0x0c150c15,
        0x006c02ec, 0x002501ff, 0x000e0204, 0x200, 0x400,
    };
    if (!claim_rsp(result, &restore.state))
        return false;
    bbs_dmem_saved = false;
    for (unsigned i = 0; i < BEAM_VI_REGS; ++i)
        beam_saved_vi[i] = vi_control[i];
    beam_saved_sr = C0_STATUS();
    accu_on_cleanup(bbs_restore);
    C0_WRITE_STATUS(beam_saved_sr & ~1u);
    *vi_control = 0;
    save_dma_addresses();
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        saved_dma_bank[i] = sp_imem[i];
    restore.dma_bank = sp_imem;
    const unsigned reg = 8;
    if (!save_registers(&reg, 1, 2))
        return false;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
        beam_counter_source[i] = sp_dmem[i];
    bbs_dmem_saved = true;

    uint32_t *const load = (uint32_t *)full;
    uint8_t *const image = full + (BEAM_FULL_SCANOUT - BEAM_FULL_LOAD);
    uint8_t *const dma_source = full + (BEAM_FULL_SOURCE - BEAM_FULL_LOAD);
    data_cache_hit_writeback_invalidate(dma_source, PROGRESS_SPAN);
    for (unsigned row = 0; row < PROGRESS_ROWS; ++row) {
        volatile uint32_t *const dst = UncachedAddr(dma_source + row * PROGRESS_STRIDE);
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
            dst[i] = row == PROGRESS_ROWS - 1 && i == 0 ? bbs_last_first : bbs_program[i & 1];
    }
    for (unsigned i = 0; i < 1024; ++i)
        load[i] = beam_cpu_value;
    data_cache_hit_writeback_invalidate(load, sizeof beam_load_words);
    memset(image, 0, sizeof beam_counter_scanout);
    data_cache_hit_writeback(image, sizeof beam_counter_scanout);
    for (unsigned i = 1; i < BEAM_VI_REGS; ++i)
        if (i != 4)
            vi_control[i] = mode[i];
    return accu_vi_start_scanout(mode[0], mode[9], mode[10]);
}

static void bbs_install(uint32_t *image, size_t bytes, unsigned spacing, bool dma)
{
    const unsigned branch = accu_bbs_back - accu_bbs_worker;
    const unsigned head = accu_bbs_loop - accu_bbs_worker;
    memcpy(image, accu_bbs_worker, bytes);
    image[branch] = (image[branch] & 0xffff0000u) | ((head - spacing - branch - 1) & 0xffffu);
    if (!dma)
        image[accu_bbs_len - accu_bbs_worker] = 0;
    accu_install_code(bbs_worker, image, bytes);
}

static bool bbs_edge_window(const struct bbs_edge *e, unsigned bank, int32_t *lo, int32_t *hi)
{
    *lo = beam_dma_position(e->dram_lo, BEAM_FULL_SOURCE, PROGRESS_SPAN);
    *hi = beam_dma_position(e->dram_hi, BEAM_FULL_SOURCE, PROGRESS_SPAN);
    return *lo >= 0 && *hi >= *lo && (e->mem & 0x1007) == bank;
}

static void bbs_check(struct bbs_row *r, unsigned bank, bool drained)
{
    const struct bbs_live *const s = &r->sample;
    const struct bbs_edge *const a = &s->before, *const b = &s->after;
    const bool dma = r->arm != BBS_IDLE, running = r->arm == BBS_RUNNING;
    const unsigned mask = SP_HALT | SP_BROKE | SP_DMA_FLAGS;
    const unsigned expected = (running ? 0 : SP_HALT) | (dma ? SP_STATUS_DMA_BUSY : 0);
    const uint32_t half = s->open[1] - s->open[0];
    const unsigned advance = ((b->vi & 0x3fe) + BEAM_VI_PERIOD - BEAM_BLANK) % BEAM_VI_PERIOD;
    if ((a->vi & 0x3fe) != BEAM_BLANK || advance < 4 || advance > 12 ||
        s->beam_hi - s->beam_lo > 128 || s->offer - s->beam_hi > 64 || s->offer_hi - s->offer > 128 ||
        a->lo - s->beam_hi < BBS_PRE_AGE || a->lo - s->beam_hi > BBS_PRE_AGE + 8 ||
        a->hi - a->lo > 256 || b->hi - b->lo > 256 ||
        s->open[0] - a->hi > 128 || b->lo - (s->open[2] + s->elapsed) > 128 ||
        half < 1 || half > 2 || s->open[2] - s->open[0] != 4 ||
        2 * ((s->open[2] - s->origin) % 3) + half - 1 != r->phase)
        r->flags |= BBS_PHASE;
    if (!(a->ri & b->ri & 0x20000) || (*mi_irq & 1u) || (dpc[DPC_STATUS] & DPC_BUSY))
        r->flags |= BBS_DEVICE;
    if (s->elapsed < CPU_RSP_BEAM_BUDGET || s->elapsed >= CPU_RSP_BEAM_BUDGET + 300 ||
        !s->loads || s->checksum != (s->loads & 1 ? beam_cpu_value : 0))
        r->flags |= BBS_CPU;
    if ((a->status & mask) != expected || (b->status & mask) != expected)
        r->flags |= BBS_CURSOR;
    if (dma) {
        int32_t a_lo, a_hi, b_lo, b_hi;
        if (bbs_edge_window(a, bank, &a_lo, &a_hi) && bbs_edge_window(b, bank, &b_lo, &b_hi) && b_lo > a_hi) {
            r->bytes_lo = b_lo - a_hi;
            r->bytes_hi = b_hi - a_lo;
        } else {
            r->flags |= BBS_CURSOR;
        }
    } else if (a->mem != b->mem || a->dram_lo != a->dram_hi || a->dram_lo != b->dram_lo ||
               a->dram_lo != b->dram_hi || a->mem != r->final_mem || a->dram_lo != r->final_dram) {
        r->flags |= BBS_CURSOR;
    }
    if (!drained || (r->final_status & mask) != SP_HALT ||
        (dma && (r->final_mem != bank || r->final_dram != BEAM_FULL_SOURCE + PROGRESS_SPAN ||
                 r->final_len != ((PROGRESS_SKIP << 20) | 0xff8))))
        r->flags |= BBS_DRAIN;
    if (drained) {
        /* Check all words of both banks, including the parked bank. */
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i) {
            uint32_t imem = dma && bank && !i ? bbs_last_first : bbs_program[i & 1];
            uint32_t dmem = dma && !bank ? (i ? bbs_program[i & 1] : bbs_last_first) :
                            running && !i ? BEAM_RSP_VALUE : bbs_sentinel;
            if (sp_imem[i] != imem || sp_dmem[i] != dmem)
                r->flags |= BBS_PAYLOAD;
        }
    }
}

static bool bbs_visit(struct bbs_row *r, uint32_t origin, const void *load)
{
    const bool running = r->arm == BBS_RUNNING;
    const unsigned bank = r->arm == BBS_DMEM ? 0 : 0x1000;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i) {
        sp_imem[i] = bbs_program[i & 1];
        sp_dmem[i] = bbs_sentinel;
    }
    *sp_pc = 0;
    sp_registers[MEM_ADDR] = bank;
    sp_registers[DRAM_ADDR] = BEAM_FULL_SOURCE;
    BBS_LIVE = (struct bbs_live){
        .origin = origin, .length = (PROGRESS_SKIP << 20) | ((PROGRESS_ROWS - 1) << 12) | (PROGRESS_WIDTH - 1),
        .release = (running ? SP_RELEASE : 0) | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ,
    };
    sync_access();
    const bool captured = ((bbs_sample_fn *)bbs_worker)(&BBS_LIVE, load, bbs_worker, r->phase);
    sp_registers[STATUS] = SP_STOP;
    const bool drained = wait_for_dma();
    r->sample = BBS_LIVE;
    r->final_status = sp_registers[STATUS];
    r->final_mem = sp_registers[MEM_ADDR];
    r->final_dram = sp_registers[DRAM_ADDR];
    r->final_len = sp_registers[READ_LEN];
    if (captured)
        bbs_check(r, bank, drained);
    else
        r->flags |= BBS_SETUP;
    return captured && drained;
}

static struct bbs_row *bbs_row(struct bbs_packet *p, unsigned visit, unsigned phase, unsigned clocks, unsigned arm)
{
    const unsigned slot = (phase * BBS_SPACINGS + clocks) * BBS_ARMS + arm;
    return &p->row[visit * BBS_COHORT + (visit ? BBS_COHORT - 1 - slot : slot)];
}

static bool bbs_same_opening(const struct bbs_live *a, const struct bbs_live *b)
{
    return a->before.ri == b->before.ri && a->after.ri == b->after.ri &&
           a->open[2] - a->beam_hi <= b->open[2] - b->beam_lo &&
           b->open[2] - b->beam_hi <= a->open[2] - a->beam_lo;
}

static void bbs_grade_pair(struct bbs_packet *p, unsigned phase, unsigned base_clocks, unsigned base_arm,
                           unsigned test_clocks, unsigned test_arm, int32_t lower, int32_t upper)
{
    bool base_matched[BBS_VISITS] = {0}, test_matched[BBS_VISITS] = {0};
    for (unsigned i = 0; i < BBS_VISITS; ++i) {
        const struct bbs_row *const a = bbs_row(p, i, phase, base_clocks, base_arm);
        for (unsigned j = 0; j < BBS_VISITS; ++j) {
            const struct bbs_row *const b = bbs_row(p, j, phase, test_clocks, test_arm);
            if (!bbs_same_opening(&a->sample, &b->sample))
                continue;
            base_matched[i] = test_matched[j] = true;
            const int32_t na = a->sample.loads, nb = b->sample.loads;
            /* Round the two ends outwards in whole bytes per CPU load. */
            const int32_t lo = b->bytes_lo / nb - (a->bytes_hi + na - 1) / na;
            const int32_t hi = (b->bytes_hi + nb - 1) / nb - a->bytes_lo / na;
            accu_timing_in_range(lo, lower, upper);
            accu_timing_in_range(hi, lower, upper);
        }
    }
    for (unsigned i = 0; i < BBS_VISITS; ++i) {
        if (!base_matched[i] || !test_matched[i])
            p->flags |= BBS_MATCH;
        if (!base_matched[i])
            bbs_row(p, i, phase, base_clocks, base_arm)->flags |= BBS_MATCH;
        if (!test_matched[i])
            bbs_row(p, i, phase, test_clocks, test_arm)->flags |= BBS_MATCH;
    }
}

static void bbs_grade(struct bbs_packet *p)
{
    /* Original NTSC brackets separate the zero-extra-clock baseline
       from both spaced arms by over 120 bytes/load. Swapping the bank,
       freeing the IMEM port or adding a second clock moves it by less
       than 3 bytes/load. Use broad signed bands for the two effects. */
    for (unsigned phase = 0; phase < BBS_PHASES; ++phase) {
        for (unsigned arm = BBS_DMEM; arm < BBS_ARMS; ++arm) {
            bbs_grade_pair(p, phase, 0, arm, 1, arm, 64, 192);
            bbs_grade_pair(p, phase, 0, arm, 2, arm, 64, 192);
            bbs_grade_pair(p, phase, 1, arm, 2, arm, -16, 16);
        }
        for (unsigned clocks = 0; clocks < BBS_SPACINGS; ++clocks) {
            bbs_grade_pair(p, phase, clocks, BBS_DMEM, clocks, BBS_IMEM, -16, 16);
            bbs_grade_pair(p, phase, clocks, BBS_IMEM, clocks, BBS_RUNNING, -16, 16);
        }
    }
}

static void beam_bank_spacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    struct bbs_packet *const p = &BBS_PACKET;
    const size_t bytes = (accu_bbs_end - accu_bbs_worker) * sizeof(uint32_t);
    *p = (struct bbs_packet){
        .magic = BBS_MAGIC, .version = 1, .stride = sizeof(struct bbs_row), .source = BEAM_FULL_SOURCE,
        .load = BEAM_FULL_LOAD, .scanout = BEAM_FULL_SCANOUT, .budget = CPU_RSP_BEAM_BUDGET, .line = BEAM_BLANK,
        .rows = PROGRESS_ROWS, .skip = PROGRESS_SKIP,
    };
    if (!full || !accu_guard_rcp_origin(&p->origin) || bytes > ACCU_cache_pressure_code_BYTES ||
        !bbs_prepare(result, full)) {
        p->flags = BBS_SETUP;
        goto done;
    }
    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    const void *const load = UncachedAddr(full);
    for (unsigned visit = 0; visit < BBS_VISITS; ++visit) {
        for (unsigned i = 0; i < BBS_COHORT; ++i) {
            const unsigned slot = visit ? BBS_COHORT - i - 1 : i;
            struct bbs_row *const r = &p->row[p->count++];
            *r = (struct bbs_row){
                .visit = visit, .phase = 3 * (slot / (BBS_SPACINGS * BBS_ARMS)),
                .spacing = slot / BBS_ARMS % BBS_SPACINGS, .arm = slot % BBS_ARMS,
                .bytes_lo = -1, .bytes_hi = -1,
            };
            bbs_install(image, bytes, r->spacing, r->arm != BBS_IDLE);
            const bool complete = bbs_visit(r, p->origin, load);
            p->flags |= r->flags;
            if (!complete)
                goto done;
        }
    }
done:
    if (!p->flags && p->count == BBS_ROWS)
        bbs_grade(p);
    accu_exact(result, p->flags, 0);
    accu_probe_capture(BBS_ID, p, offsetof(struct bbs_packet, row) + p->count * sizeof(struct bbs_row));
}

#undef bbs_worker
#undef BBS_PACKET
#undef BBS_LIVE
