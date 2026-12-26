#include "fault.h"
#include "rsp_beam_bank.h"
#include "test_policy.h"

enum { BBS_ID = 2840, BBS_MAGIC = 0x42425331, BBS_HALF_VERSION = 4, BBS_PREFIX_VERSION = 5 }; /* BBS1 */
enum { BBS_IDLE, BBS_DMEM, BBS_IMEM, BBS_RUNNING, BBS_ARMS };
enum { BBS_CLIPPED, BBS_PACKED, BBS_SPLIT, BBS_TRANSFERS };
enum { BBS_PREFIX_IDLE, BBS_PREFIX_ALIGNED, BBS_PREFIX_SHIFTED };
enum { BBS_SPACINGS = 3, BBS_PHASES = 2, BBS_VISITS = 2, BBS_PLACES = 3, BBS_PLACE_ARMS = 2,
       BBS_PLACE_COHORT = BBS_PHASES * BBS_SPACINGS * BBS_PLACES * BBS_PLACE_ARMS,
       BBS_ROWS = BBS_VISITS * BBS_PLACE_COHORT,
       BBS_PREFIX_LOADS = 36, BBS_PREFIX_ROWS = BBS_VISITS * BBS_PHASES * BBS_SPACINGS *
                                              BBS_TRANSFERS * BBS_PREFIX_LOADS };
enum { BBS_BANK_BYTES = 0x100000, BBS_DEVICE_BYTES = 2 * BBS_BANK_BYTES,
       BBS_OTHER_BANK = BEAM_FULL_LOAD + BBS_BANK_BYTES, BBS_OTHER_DEVICE = BEAM_FULL_LOAD - BBS_DEVICE_BYTES };
enum { BBS_SETUP = 1, BBS_PHASE = 2, BBS_CPU = 4, BBS_CURSOR = 8,
       BBS_DRAIN = 16, BBS_PAYLOAD = 32, BBS_DEVICE = 64, BBS_MATCH = 128, BBS_RING = 256 };
enum bbs_metric { BBS_RATIO, BBS_BYTES, BBS_LOAD_COUNT };

struct bbs_edge { uint32_t lo, hi, vi, status, mem, dram_lo, dram_hi, ri; };
struct bbs_live {
    struct bbs_edge before, after;
    uint32_t beam_lo, beam_hi, offer, open[3], elapsed, loads, checksum;
    uint32_t origin, length, release, offer_hi;
};
struct bbr_cause {
    uint32_t age, current_lo, current_hi, clear, rise;
};
struct bbs_row {
    struct bbs_live sample;
    uint32_t visit, phase, spacing, arm, flags, final_status, final_mem, final_dram, final_len;
    int32_t bytes_lo, bytes_hi;
};
struct bbs_placement { uint32_t load[BBS_PLACES], load_pc; };
struct bbs_transfer { uint32_t source, skip; };
struct bbs_geometry { struct bbs_transfer transfer[BBS_TRANSFERS]; uint32_t load_pc; };
struct bbs_packet {
    uint32_t magic, version, stride, count, flags, source, load, scanout, origin, budget, line, rows, skip;
    struct bbs_row row[];
};

#define BBS_LIVE (*(struct bbs_live *)ACCU_SCRATCH(cache_pressure_live))
#define BBS_PACKET (*(struct bbs_packet *)ACCU_SCRATCH(probe_packet))
#define BBR_CAUSE_LIVE (*(struct bbr_cause *)(ACCU_SCRATCH(cache_pressure_live) + BBR_EDGE_AGE))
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
               BBS_PREFIX_ROWS >= BBS_ROWS &&
               offsetof(struct bbs_packet, row) + BBS_PREFIX_ROWS * sizeof(struct bbs_row) +
               sizeof(struct bbs_geometry) <= ACCU_probe_packet_BYTES && BBS_LINE == BEAM_BLANK,
               "Beam bank sampler and capture layout");
_Static_assert(BBS_OTHER_DEVICE >= ACCU_EXPANSION_BASE && BBS_OTHER_DEVICE + sizeof beam_load_words + 4 < BEAM_FULL_LOAD - 4 &&
               BEAM_FULL_LOAD + sizeof beam_load_words == BEAM_FULL_SCANOUT &&
               BEAM_FULL_SOURCE + PROGRESS_SPAN < BBS_OTHER_BANK - 4 &&
               BBS_OTHER_BANK + sizeof beam_load_words + 4 <= ACCU_EXPANSION_FIXTURE_END &&
               BEAM_FULL_LOAD / BBS_BANK_BYTES == BEAM_FULL_SOURCE / BBS_BANK_BYTES &&
               PROGRESS_ROWS * PROGRESS_WIDTH + BBS_HALF_LAST <= PROGRESS_SPAN && BEAM_FULL_SOURCE % 2048 == 0 &&
               BEAM_FULL_SOURCE / BBS_BANK_BYTES == (BEAM_FULL_SOURCE + PROGRESS_SPAN - 1) / BBS_BANK_BYTES,
               "Placement rings and the fixed full SP source are disjoint");

extern const uint32_t accu_bbs_worker[], accu_bbs_len[], accu_bbs_back[], accu_bbs_loop[], accu_bbs_load[], accu_bbs_end[];
extern const uint32_t accu_bbs_limit[], accu_bbs_prefix_limit[];
extern const uint32_t accu_bbs_previous_line[], accu_bbs_edge_line[];
typedef unsigned bbs_sample_fn(struct bbs_live *, volatile const void *, void *, unsigned);

static bool bbs_dmem_saved;
static const uint32_t bbs_program[] = {0x34080000u | BEAM_RSP_VALUE, 0xac080000};
static const uint32_t bbs_last_first = 0x24080000u | BEAM_RSP_VALUE;
static const uint32_t bbs_sentinel = 0x3eb49f81;
static const uint32_t bbs_ring_guard = 0x391a80d7;
enum { BBS_VI_CONTROL = 0x13016, BBS_VI_H = 0x006c02ec, BBS_VI_V = 0x002501ff, BBS_VI_HSYNC = 0xc15,
       BBS_VI_WIDTH = 320, BBS_VI_X = 0x200, BBS_VI_Y = 0x400 };
static const struct bbs_transfer bbs_transfer[BBS_TRANSFERS] = {
    [BBS_CLIPPED] = {BEAM_FULL_SOURCE, PROGRESS_SKIP},
    [BBS_PACKED] = {BEAM_FULL_SOURCE, 0},
    [BBS_SPLIT] = {BEAM_FULL_SOURCE + BBS_HALF_ANCHOR, 0},
};
static const struct bbs_transfer bbs_half_transfer[BBS_TRANSFERS] = {
    {BEAM_FULL_SOURCE + BBS_HALF_FIRST, 0},
    {BEAM_FULL_SOURCE + BBS_HALF_ANCHOR, 0},
    {BEAM_FULL_SOURCE + BBS_HALF_LAST, 0},
};
static const struct bbs_transfer bbs_prefix_transfer[BBS_TRANSFERS] = {
    {BEAM_FULL_SOURCE, 0}, {BEAM_FULL_SOURCE, 0}, {BEAM_FULL_SOURCE + BBS_HALF_ANCHOR, 0},
};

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

static bool bbs_prepare_stopped(struct accu_result *result, uint8_t *full, uint32_t *const *ring,
                                unsigned places, bool geometry)
{
    /* #854–857's VI geometry. The worker selects the target line. */
    const uint32_t mode[BEAM_VI_REGS] = {
        BBS_VI_CONTROL, BEAM_FULL_SCANOUT, BBS_VI_WIDTH, 1023, 0, 0x03e52239, 0x20d, BBS_VI_HSYNC, 0x0c150c15,
        BBS_VI_H, BBS_VI_V, 0x000e0204, BBS_VI_X, BBS_VI_Y,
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

    uint8_t *const image = full + (BEAM_FULL_SCANOUT - BEAM_FULL_LOAD);
    uint8_t *const dma_source = full + (BEAM_FULL_SOURCE - BEAM_FULL_LOAD);
    data_cache_hit_writeback_invalidate(dma_source, PROGRESS_SPAN);
    if (geometry) {
        /* A single image supplies all three descriptors. Physical word tags
           identify the last row without changing backing data between arms. */
        volatile uint32_t *const dst = UncachedAddr(dma_source);
        for (unsigned i = 0; i < PROGRESS_SPAN / 4; ++i)
            dst[i] = stride_tag(i);
    } else {
        for (unsigned row = 0; row < PROGRESS_ROWS; ++row) {
            volatile uint32_t *const dst = UncachedAddr(dma_source + row * PROGRESS_STRIDE);
            for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i)
                dst[i] = row == PROGRESS_ROWS - 1 && i == 0 ? bbs_last_first : bbs_program[i & 1];
        }
    }
    for (unsigned place = 0; place < places; ++place) {
        uint32_t *const load = ring[place];
        for (unsigned i = 0; i < 1024; ++i)
            load[i] = beam_cpu_value;
        if (places > 1) {
            load[-1] = bbs_ring_guard;
            /* The original ring ends at the black framebuffer. The
               scanout initializer supplies its trailing zero word. */
            if (place)
                load[1024] = bbs_ring_guard;
            data_cache_hit_writeback_invalidate(load - 1, sizeof beam_load_words + 8);
        } else {
            data_cache_hit_writeback_invalidate(load, sizeof beam_load_words);
        }
    }
    memset(image, 0, sizeof beam_counter_scanout);
    data_cache_hit_writeback(image, sizeof beam_counter_scanout);
    for (unsigned i = 1; i < BEAM_VI_REGS; ++i)
        if (i != 4)
            vi_control[i] = mode[i];
    return true;
}

static bool bbs_prepare(struct accu_result *result, uint8_t *full, uint32_t *const *ring, unsigned places, bool geometry)
{
    return bbs_prepare_stopped(result, full, ring, places, geometry) &&
           accu_vi_start_scanout(BBS_VI_CONTROL, BBS_VI_H, BBS_VI_V);
}

static void bbs_image(uint32_t *image, size_t bytes, unsigned spacing, bool dma, unsigned prefix, unsigned line)
{
    const unsigned branch = accu_bbs_back - accu_bbs_worker;
    const unsigned head = accu_bbs_loop - accu_bbs_worker;
    memcpy(image, accu_bbs_worker, bytes);
    image[branch] = (image[branch] & 0xffff0000u) | ((head - spacing - branch - 1) & 0xffffu);
    if (!dma)
        image[accu_bbs_len - accu_bbs_worker] = 0;
    if (prefix)
        image[accu_bbs_limit - accu_bbs_worker] = *accu_bbs_prefix_limit | prefix;
    const uint16_t compare = 2 - line;
    image[accu_bbs_previous_line - accu_bbs_worker] = (*accu_bbs_previous_line & 0xffff0000u) | compare;
    image[accu_bbs_edge_line - accu_bbs_worker] = (*accu_bbs_edge_line & 0xffff0000u) | compare;
}

static void bbs_install(uint32_t *image, size_t bytes, unsigned spacing, bool dma, unsigned prefix, unsigned line)
{
    bbs_image(image, bytes, spacing, dma, prefix, line);
    accu_install_code(bbs_worker, image, bytes);
}

static unsigned bbs_span(uint32_t skip)
{
    return (PROGRESS_ROWS - 1) * (PROGRESS_WIDTH + skip) + PROGRESS_WIDTH;
}

static int32_t bbs_position(uint32_t cursor, const struct bbs_transfer *transfer)
{
    if (transfer->skip)
        return beam_dma_position(cursor, transfer->source, bbs_span(transfer->skip));
    const uint32_t offset = cursor - transfer->source;
    return offset < PROGRESS_ROWS * PROGRESS_WIDTH && (offset & 7) == 0 ? (int32_t)offset : -1;
}

static bool bbs_edge_window(const struct bbs_edge *e, unsigned bank, const struct bbs_transfer *transfer,
                            int32_t *lo, int32_t *hi)
{
    *lo = bbs_position(e->dram_lo, transfer);
    *hi = bbs_position(e->dram_hi, transfer);
    return *lo >= 0 && *hi >= *lo && (e->mem & 0x1007) == bank;
}

static void bbs_check(struct bbs_row *r, unsigned bank, bool drained, const struct bbs_transfer *transfer,
                      bool geometry, unsigned prefix, unsigned line, unsigned pre_age, const struct bbr_cause *cause)
{
    const struct bbs_live *const s = &r->sample;
    const struct bbs_edge *const a = &s->before, *const b = &s->after;
    const unsigned arm = r->arm % BBS_ARMS;
    const bool dma = arm != BBS_IDLE, running = arm == BBS_RUNNING;
    const unsigned mask = SP_HALT | SP_BROKE | SP_DMA_FLAGS;
    const unsigned expected = (running ? 0 : SP_HALT) | (dma ? SP_STATUS_DMA_BUSY : 0);
    const uint32_t half = s->open[1] - s->open[0];
    const unsigned advance = ((b->vi & 0x3fe) + BEAM_VI_PERIOD - line) % BEAM_VI_PERIOD;
    const uint32_t opening_age = s->open[2] - s->beam_hi;
    const unsigned snapshot_age = cause ? pre_age - BBR_SNAPSHOT_LEAD : pre_age;
    const bool opening_ok = cause ?
        opening_age - pre_age <= 2 && s->beam_hi - s->beam_lo <= 8 &&
        !(cause->clear & 0x400) && (cause->rise & 0x400) &&
        s->beam_lo - cause->current_lo <= 160 && cause->current_hi - s->beam_hi <= 64 :
        !prefix || (opening_age >= pre_age + (363 - BBS_PRE_AGE) && opening_age <= pre_age + (376 - BBS_PRE_AGE));
    if ((a->vi & 0x3fe) != line || (prefix ? advance > 2 : advance < 4 || advance > 12) ||
        s->beam_hi - s->beam_lo > 128 || s->offer - s->beam_hi > 64 || s->offer_hi - s->offer > 128 ||
        a->lo - s->beam_hi - snapshot_age > 8 ||
        a->hi - a->lo > 256 || b->hi - b->lo > 256 ||
        s->open[0] - a->hi > 128 || b->lo - (s->open[2] + s->elapsed) > 128 ||
        !opening_ok ||
        half < 1 || half > 2 || s->open[2] - s->open[0] != 4 ||
        2 * ((s->open[2] - s->origin) % 3) + half - 1 != r->phase)
        r->flags |= BBS_PHASE;
    if (!(a->ri & b->ri & 0x20000) || (*mi_irq & 1u) || (dpc[DPC_STATUS] & DPC_BUSY))
        r->flags |= BBS_DEVICE;
    const bool valid_span = prefix ? s->loads == prefix && s->elapsed < CPU_RSP_BEAM_BUDGET
                           : s->elapsed >= CPU_RSP_BEAM_BUDGET && s->elapsed < CPU_RSP_BEAM_BUDGET + 300;
    if (!valid_span ||
        !s->loads || s->checksum != (s->loads & 1 ? beam_cpu_value : 0))
        r->flags |= BBS_CPU;
    if ((a->status & mask) != expected || (b->status & mask) != expected)
        r->flags |= BBS_CURSOR;
    if (dma) {
        int32_t a_lo, a_hi, b_lo, b_hi;
        if (bbs_edge_window(a, bank, transfer, &a_lo, &a_hi) &&
            bbs_edge_window(b, bank, transfer, &b_lo, &b_hi) && (prefix ? b_lo >= a_hi : b_lo > a_hi)) {
            r->bytes_lo = b_lo - a_hi;
            r->bytes_hi = b_hi - a_lo;
        } else {
            r->flags |= BBS_CURSOR;
        }
    } else if (a->mem != b->mem || a->dram_lo != a->dram_hi || a->dram_lo != b->dram_lo ||
               a->dram_lo != b->dram_hi || a->mem != r->final_mem || a->dram_lo != r->final_dram) {
        r->flags |= BBS_CURSOR;
    }
    const unsigned span = bbs_span(transfer->skip);
    if (!drained || (r->final_status & mask) != SP_HALT ||
        (dma && (r->final_mem != bank || r->final_dram != transfer->source + span ||
                 r->final_len != ((transfer->skip << 20) | 0xff8))))
        r->flags |= BBS_DRAIN;
    if (drained) {
        /* Check all words of both banks, including the parked bank. */
        const unsigned last = (transfer->source - BEAM_FULL_SOURCE + span - PROGRESS_WIDTH) / 4;
        for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i) {
            uint32_t imem = dma && bank && !i ? bbs_last_first : bbs_program[i & 1];
            uint32_t dmem = dma && !bank ? (i ? bbs_program[i & 1] : bbs_last_first) :
                            running && !i ? BEAM_RSP_VALUE : bbs_sentinel;
            if (geometry && dma)
                dmem = stride_tag(last + i);
            if (sp_imem[i] != imem || sp_dmem[i] != dmem)
                r->flags |= BBS_PAYLOAD;
        }
    }
}

static bool bbs_visit_anchored(struct bbs_row *r, uint32_t origin, volatile const void *load,
                               const struct bbs_transfer *transfer, bool geometry, unsigned prefix, unsigned line,
                               unsigned pre_age, struct bbr_cause *cause)
{
    const unsigned arm = r->arm % BBS_ARMS;
    const bool running = arm == BBS_RUNNING;
    const unsigned bank = arm == BBS_DMEM ? 0 : 0x1000;
    for (unsigned i = 0; i < PROGRESS_WIDTH / 4; ++i) {
        sp_imem[i] = bbs_program[i & 1];
        sp_dmem[i] = bbs_sentinel;
    }
    *sp_pc = 0;
    sp_registers[MEM_ADDR] = bank;
    sp_registers[DRAM_ADDR] = transfer->source;
    BBS_LIVE = (struct bbs_live){
        /* RSP Programmer's Guide, Figure 4-1. Skip is independent of the
           minus-one row count and row length. */
        .origin = origin, .length = (transfer->skip << 20) | ((PROGRESS_ROWS - 1) << 12) | (PROGRESS_WIDTH - 1),
        .release = (running ? SP_RELEASE : 0) | SP_CLEAR_BROKE | SP_CLEAR_STEP | SP_CLEAR_BREAK_IRQ,
    };
    if (cause)
        BBR_CAUSE_LIVE = (struct bbr_cause){.age = pre_age};
    sync_access();
    const bool captured = ((bbs_sample_fn *)bbs_worker)(&BBS_LIVE, load, bbs_worker, r->phase);
    sp_registers[STATUS] = SP_STOP;
    const bool drained = wait_for_dma();
    r->sample = BBS_LIVE;
    if (cause)
        *cause = BBR_CAUSE_LIVE;
    r->final_status = sp_registers[STATUS];
    r->final_mem = sp_registers[MEM_ADDR];
    r->final_dram = sp_registers[DRAM_ADDR];
    r->final_len = sp_registers[READ_LEN];
    if (captured)
        bbs_check(r, bank, drained, transfer, geometry, prefix, line, pre_age, cause);
    else
        r->flags |= BBS_SETUP;
    return captured && drained;
}

static bool bbs_visit(struct bbs_row *r, uint32_t origin, volatile const void *load,
                      const struct bbs_transfer *transfer, bool geometry, unsigned prefix, unsigned line,
                      unsigned pre_age)
{
    return bbs_visit_anchored(r, origin, load, transfer, geometry, prefix, line, pre_age, NULL);
}

static unsigned bbs_arms(unsigned version)
{
    return version >= 3 ? BBS_TRANSFERS : version == 2 ? BBS_PLACES * BBS_PLACE_ARMS : BBS_ARMS;
}

static struct bbs_row *bbs_row(struct bbs_packet *p, unsigned visit, unsigned phase, unsigned clocks, unsigned arm)
{
    const unsigned arms = bbs_arms(p->version);
    const unsigned cohort = BBS_PHASES * BBS_SPACINGS * arms;
    const unsigned ordinal = p->version >= 3 ? arm / BBS_ARMS :
                             p->version == 2 ? arm / BBS_ARMS * BBS_PLACE_ARMS + arm % BBS_ARMS : arm;
    const unsigned slot = (phase * BBS_SPACINGS + clocks) * arms + ordinal;
    return &p->row[visit * cohort + (visit ? cohort - 1 - slot : slot)];
}

static bool bbs_same_opening(const struct bbs_live *a, const struct bbs_live *b)
{
    return a->before.ri == b->before.ri && a->after.ri == b->after.ri &&
           a->open[2] - a->beam_hi <= b->open[2] - b->beam_lo &&
           b->open[2] - b->beam_hi <= a->open[2] - a->beam_lo;
}

static void bbs_grade_pair(struct bbs_packet *p, unsigned phase, unsigned base_clocks, unsigned base_arm,
                           unsigned test_clocks, unsigned test_arm, int32_t lower, int32_t upper,
                           enum bbs_metric metric)
{
    bool base_matched[BBS_VISITS] = {0}, test_matched[BBS_VISITS] = {0};
    for (unsigned i = 0; i < BBS_VISITS; ++i) {
        const struct bbs_row *const a = bbs_row(p, i, phase, base_clocks, base_arm);
        for (unsigned j = 0; j < BBS_VISITS; ++j) {
            const struct bbs_row *const b = bbs_row(p, j, phase, test_clocks, test_arm);
            if (!bbs_same_opening(&a->sample, &b->sample))
                continue;
            base_matched[i] = test_matched[j] = true;
            int32_t lo = b->bytes_lo - a->bytes_hi, hi = b->bytes_hi - a->bytes_lo;
            if (metric == BBS_RATIO) {
                const int32_t na = a->sample.loads, nb = b->sample.loads;
                /* Round the two ends outwards in whole bytes per CPU load. */
                lo = b->bytes_lo / nb - (a->bytes_hi + na - 1) / na;
                hi = (b->bytes_hi + nb - 1) / nb - a->bytes_lo / na;
            } else if (metric == BBS_LOAD_COUNT) {
                accu_timing_in_range((int32_t)b->sample.loads - (int32_t)a->sample.loads, lower, upper);
                continue;
            }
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
            bbs_grade_pair(p, phase, 0, arm, 1, arm, 64, 192, BBS_RATIO);
            bbs_grade_pair(p, phase, 0, arm, 2, arm, 64, 192, BBS_RATIO);
            bbs_grade_pair(p, phase, 1, arm, 2, arm, -16, 16, BBS_RATIO);
        }
        for (unsigned clocks = 0; clocks < BBS_SPACINGS; ++clocks) {
            bbs_grade_pair(p, phase, clocks, BBS_DMEM, clocks, BBS_IMEM, -16, 16, BBS_RATIO);
            bbs_grade_pair(p, phase, clocks, BBS_IMEM, clocks, BBS_RUNNING, -16, 16, BBS_RATIO);
        }
    }
}

struct bbs_output_limits {
    int32_t loads_lo, loads_hi, bytes_lo, bytes_hi, ratio_lo, ratio_hi;
};

static void bbs_grade_output(const struct bbs_row *r, const struct bbs_output_limits *limit)
{
    const int32_t loads = r->sample.loads;
    accu_timing_in_range(loads, limit->loads_lo, limit->loads_hi);
    accu_timing_in_range(r->bytes_lo, limit->bytes_lo, limit->bytes_hi);
    accu_timing_in_range(r->bytes_hi, limit->bytes_lo, limit->bytes_hi);
    accu_timing_in_range(r->bytes_lo / loads, limit->ratio_lo, limit->ratio_hi);
    accu_timing_in_range((r->bytes_hi + loads - 1) / loads, limit->ratio_lo, limit->ratio_hi);
}

static void bbs_grade_placement(struct bbs_packet *p)
{
    /* Three original-console boots cover both opening phases and RI words.
       Pad completed-load extrema by three. Pad the outward-rounded
       ratio extrema by three bytes/load and the measured cursor endpoints
       by one full observed interval (384 or 512 bytes) plus 128 bytes. */
    static const struct bbs_output_limits limits[BBS_PLACES][BBS_SPACINGS] = {
        {{387, 394, 48608, 50144, 122, 131}, {263, 269, 65792, 67456, 246, 255}, {263, 269, 65792, 67328, 246, 255}},
        {{319, 326, 77592, 79640, 239, 248}, {312, 319, 78104, 80152, 246, 256}, {312, 319, 78104, 80152, 246, 256}},
        {{319, 325, 77592, 79384, 239, 248}, {313, 319, 78104, 80152, 246, 255}, {312, 319, 78104, 80152, 246, 256}},
    };
    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct bbs_row *const r = &p->row[i];
        if (r->arm % BBS_ARMS == BBS_IDLE) {
            const int32_t expected = r->spacing ? 528 : 546;
            accu_timing_in_range(r->sample.loads, expected - 4, expected + 4);
        } else {
            bbs_grade_output(r, &limits[r->arm / BBS_ARMS][r->spacing]);
        }
    }

    /* Adding a clock to the original placement produces the large step.
       The other bank and the other device already have a high ratio at
       gap zero, and neither has a large step when spacing is added. */
    for (unsigned phase = 0; phase < BBS_PHASES; ++phase) {
        for (unsigned place = 0; place < BBS_PLACES; ++place) {
            const unsigned arm = place * BBS_ARMS + BBS_DMEM;
            const int32_t lo = place ? -8 : 64, hi = place ? 24 : 192;
            bbs_grade_pair(p, phase, 0, arm, 1, arm, lo, hi, BBS_RATIO);
            bbs_grade_pair(p, phase, 0, arm, 2, arm, lo, hi, BBS_RATIO);
            bbs_grade_pair(p, phase, 1, arm, 2, arm, -8, 8, BBS_RATIO);
            if (place) {
                bbs_grade_pair(p, phase, 0, BBS_DMEM, 0, arm, 64, 176, BBS_RATIO);
                for (unsigned gap = 1; gap < BBS_SPACINGS; ++gap)
                    bbs_grade_pair(p, phase, gap, BBS_DMEM, gap, arm, -16, 16, BBS_RATIO);
            }
        }
        for (unsigned gap = 0; gap < BBS_SPACINGS; ++gap)
            bbs_grade_pair(p, phase, gap, BBS_ARMS + BBS_DMEM, gap, 2 * BBS_ARMS + BBS_DMEM, -16, 16, BBS_RATIO);
    }
}

/* The aligned packed transfer gains payload at each spacing. The
   64-byte offset removes most of that gain while preserving the
   one-clock step. The endpoint bands include at least one observed
   cursor interval and one 128-byte parcel of margin. */
static const struct bbs_output_limits bbs_geometry_limits[BBS_TRANSFERS][BBS_SPACINGS] = {
    [BBS_CLIPPED] = {{387, 394, 48608, 50144, 122, 131}, {263, 269, 65792, 67456, 246, 255},
                     {263, 269, 65792, 67456, 246, 255}},
    [BBS_PACKED] = {{384, 391, 49664, 51200, 126, 134}, {259, 265, 66944, 68352, 254, 262},
                    {259, 268, 66944, 68736, 253, 262}},
    [BBS_SPLIT] = {{388, 394, 48384, 50304, 122, 131}, {263, 270, 66304, 67712, 247, 256},
                   {263, 270, 66304, 67712, 247, 256}},
};

static void bbs_grade_geometry(struct bbs_packet *p, bool half)
{
    const unsigned clipped = BBS_CLIPPED * BBS_ARMS + BBS_DMEM;
    const unsigned packed = BBS_PACKED * BBS_ARMS + BBS_DMEM;
    const unsigned split = BBS_SPLIT * BBS_ARMS + BBS_DMEM;
    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct bbs_row *const r = &p->row[i];
        const unsigned layout = half ? BBS_SPLIT : r->arm / BBS_ARMS;
        bbs_grade_output(r, &bbs_geometry_limits[layout][r->spacing]);
    }
    for (unsigned phase = 0; phase < BBS_PHASES; ++phase) {
        for (unsigned layout = 0; layout < BBS_TRANSFERS; ++layout) {
            const unsigned arm = layout * BBS_ARMS + BBS_DMEM;
            bbs_grade_pair(p, phase, 0, arm, 1, arm, 64, 192, BBS_RATIO);
            bbs_grade_pair(p, phase, 0, arm, 2, arm, 64, 192, BBS_RATIO);
            bbs_grade_pair(p, phase, 1, arm, 2, arm, -8, 8, BBS_RATIO);
        }
        for (unsigned gap = 0; gap < BBS_SPACINGS; ++gap) {
            if (half) {
                /* +64 is the middle geometry in both orders. The matched
                   neighbors differ by at most one load in the scout. */
                for (unsigned layout = 0; layout < BBS_TRANSFERS; layout += 2) {
                    const unsigned neighbor = layout * BBS_ARMS + BBS_DMEM;
                    bbs_grade_pair(p, phase, gap, packed, gap, neighbor, -3, 3, BBS_LOAD_COUNT);
                    bbs_grade_pair(p, phase, gap, packed, gap, neighbor, -1024, 1024, BBS_BYTES);
                }
            } else {
                bbs_grade_pair(p, phase, gap, clipped, gap, packed, 128, 2304, BBS_BYTES);
                bbs_grade_pair(p, phase, gap, split, gap, packed, 0, 2304, BBS_BYTES);
                bbs_grade_pair(p, phase, gap, clipped, gap, split, -1536, 1536, BBS_BYTES);
            }
        }
    }
}

static const struct bbs_row *bbs_prefix_row(const struct bbs_packet *p, unsigned visit, unsigned phase,
                                             unsigned gap, unsigned layout, unsigned loads)
{
    const unsigned slot = ((phase * BBS_SPACINGS + gap) * BBS_TRANSFERS + layout) * BBS_PREFIX_LOADS + loads - 1;
    const unsigned cohort = BBS_PREFIX_ROWS / BBS_VISITS;
    return &p->row[visit * cohort + (visit ? cohort - 1 - slot : slot)];
}

static bool bbs_prefix_pair(const struct bbs_row *base, const struct bbs_row *sample, int lo, int hi)
{
    const struct bbs_live *a = &base->sample, *b = &sample->sample;
    /* Exact brackets qualify a tighter displacement. A distinct
       overlapping bracket can straddle a different first parcel. */
    if (!bbs_same_opening(a, b) || a->before.dram_lo > b->before.dram_hi || b->before.dram_lo > a->before.dram_hi)
        return false;
    const bool exact = a->before.dram_lo == b->before.dram_lo && a->before.dram_hi == b->before.dram_hi;
    const int margin = exact ? 0 : 8;
    accu_timing_in_range((int32_t)b->elapsed - (int32_t)a->elapsed, lo - margin, hi + margin);
    return true;
}

static void bbs_grade_prefix(struct bbs_packet *p)
{
    /* Residual bounds around a reference slope in quarter-Count/load.
       The measured VR4300 Count tap (§6.3.3) stays inside the loop.
       The parked slope has exact phase-specific rounding. Live bands
       allow the observed variation from SP and refresh service. */
    static const struct { int slope, lo, hi; } live[][BBS_SPACINGS] = {
        {{124, -12, 13}, {181, -28, 9}, {181, -28, 9}},
        {{122, -10, 17}, {178, -22, 7}, {178, -22, 7}},
    };
    static const int parked_slope[] = {87, 90, 90};
    static const int parked_bias[BBS_PHASES][BBS_SPACINGS] = {{100, 100, 102}, {102, 102, 104}};
    accu_timing_relative();
    for (unsigned i = 0; i < p->count; ++i) {
        const struct bbs_row *r = &p->row[i];
        const unsigned layout = r->arm / BBS_ARMS, gap = r->spacing, phase = r->phase / 3;
        const int count = r->sample.elapsed, loads = r->sample.loads;
        if (layout == BBS_PREFIX_IDLE) {
            const int expected = loads == 1 ? 25 : (parked_slope[gap] * (loads - 1) + parked_bias[phase][gap]) / 4;
            accu_timing_in_range(count, expected, expected);
        } else {
            const int nominal = live[layout - 1][gap].slope * loads / 4;
            accu_timing_in_range(count, nominal + live[layout - 1][gap].lo, nominal + live[layout - 1][gap].hi);
        }
    }

    /* At half and full length, the shifted geometry retains the
       +1/+2 plateau. Aligned packets take longer at both spacings. */
    for (unsigned phase = 0; phase < BBS_PHASES; ++phase)
        for (unsigned n = BBS_PREFIX_LOADS / 2; n <= BBS_PREFIX_LOADS; n += BBS_PREFIX_LOADS / 2) {
            bool spacing_match = false, aligned_match[BBS_SPACINGS] = {0};
            const int lo = n == BBS_PREFIX_LOADS ? 8 : 3;
            const int hi = n == BBS_PREFIX_LOADS ? 44 : 27;
            for (unsigned v = 0; v < BBS_VISITS; ++v)
                for (unsigned w = 0; w < BBS_VISITS; ++w) {
                    const struct bbs_row *a = bbs_prefix_row(p, v, phase, 1, BBS_PREFIX_SHIFTED, n);
                    const struct bbs_row *b = bbs_prefix_row(p, w, phase, 2, BBS_PREFIX_SHIFTED, n);
                    spacing_match |= bbs_prefix_pair(a, b, -7, 7);
                    for (unsigned gap = 1; gap < BBS_SPACINGS; ++gap) {
                        a = bbs_prefix_row(p, v, phase, gap, BBS_PREFIX_SHIFTED, n);
                        b = bbs_prefix_row(p, w, phase, gap, BBS_PREFIX_ALIGNED, n);
                        aligned_match[gap] |= bbs_prefix_pair(a, b, lo, hi);
                    }
                }
            if (!spacing_match || !aligned_match[1] || !aligned_match[2])
                p->flags |= BBS_MATCH;
        }
}

static void bbs_scanout_profile(struct accu_result *result, unsigned profile);
static void bbr_profile(struct accu_result *result, unsigned profile);
enum { BBR_REUSE_FORWARD = 9, BBR_REUSE_REVERSE = 10 };
static void bbr_reuse_profile(struct accu_result *result, unsigned profile);
enum { BBR_CADENCE_FORWARD = 11, BBR_CADENCE_REVERSE = 12 };
static void bbr_cadence_profile(struct accu_result *result, unsigned profile);
enum { BVP_FORWARD = 13, BVP_REVERSE = 14 };
static void bvp_profile(struct accu_result *result, unsigned profile);
enum { BBF_FORWARD = 15, BBF_REVERSE = 16, BBF_SHIFT_FORWARD = 17, BBF_SHIFT_REVERSE = 18 };
static void bbf_profile(struct accu_result *result, unsigned profile);
enum { BBR_PRECISE_FORWARD = 19, BBR_PRECISE_REVERSE = 20 };
static void bbr_precision_profile(struct accu_result *result, unsigned profile);
enum { BBR_HIGH_FORWARD = 21, BBR_HIGH_REVERSE = 22 };
static void bbr_high_profile(struct accu_result *result, unsigned profile);

static void beam_bank_spacing(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    const unsigned profile = accu_test_argument();
    if (profile == BBR_HIGH_FORWARD || profile == BBR_HIGH_REVERSE) {
        bbr_high_profile(result, profile);
        return;
    }
    if (profile == BBR_PRECISE_FORWARD || profile == BBR_PRECISE_REVERSE) {
        bbr_precision_profile(result, profile);
        return;
    }
    if (profile >= BBF_FORWARD && profile <= BBF_SHIFT_REVERSE) {
        bbf_profile(result, profile);
        return;
    }
    if (profile == BVP_FORWARD || profile == BVP_REVERSE) {
        bvp_profile(result, profile);
        return;
    }
    if (profile == BBR_CADENCE_FORWARD || profile == BBR_CADENCE_REVERSE) {
        bbr_cadence_profile(result, profile);
        return;
    }
    if (profile == BBR_REUSE_FORWARD || profile == BBR_REUSE_REVERSE) {
        bbr_reuse_profile(result, profile);
        return;
    }
    if (profile >= 7) {
        bbr_profile(result, profile);
        return;
    }
    if (profile >= 5) {
        bbs_scanout_profile(result, profile);
        return;
    }
    uint8_t *const full = accu_expansion_workspace(BEAM_FULL_LOAD, BEAM_FULL_SOURCE - BEAM_FULL_LOAD + PROGRESS_SPAN);
    struct bbs_packet *const p = &BBS_PACKET;
    const unsigned version = profile + 1;
    const bool placement = version == 2, geometry = version >= 3;
    const bool half = version == BBS_HALF_VERSION;
    const bool prefix = version == BBS_PREFIX_VERSION;
    const struct bbs_transfer *const transfers = prefix ? bbs_prefix_transfer : half ? bbs_half_transfer : bbs_transfer;
    const unsigned places = placement ? BBS_PLACES : 1;
    const unsigned arms = bbs_arms(version);
    const unsigned prefixes = prefix ? BBS_PREFIX_LOADS : 1;
    const unsigned cohort = BBS_PHASES * BBS_SPACINGS * arms * prefixes;
    const size_t bytes = (accu_bbs_end - accu_bbs_worker) * sizeof(uint32_t);
    *p = (struct bbs_packet){
        .magic = BBS_MAGIC, .version = version, .stride = sizeof(struct bbs_row), .source = BEAM_FULL_SOURCE,
        .load = BEAM_FULL_LOAD, .scanout = BEAM_FULL_SCANOUT,
        .budget = prefix ? BBS_PREFIX_LOADS : CPU_RSP_BEAM_BUDGET, .line = BEAM_BLANK,
        .rows = PROGRESS_ROWS, .skip = PROGRESS_SKIP,
    };
    const struct bbs_placement locations = {
        .load = {BEAM_FULL_LOAD, BBS_OTHER_BANK, BBS_OTHER_DEVICE},
        .load_pc = (uintptr_t)bbs_worker + 4 * (accu_bbs_load - accu_bbs_worker),
    };
    uint32_t *ring[BBS_PLACES] = {(uint32_t *)full};
    if (!full || !accu_guard_rcp_origin(&p->origin) || bytes > ACCU_cache_pressure_code_BYTES) {
        p->flags = BBS_SETUP;
        goto done;
    }
    if (placement) {
        for (unsigned i = 0; i < BBS_PLACES; ++i) {
            uint32_t *const guard = accu_expansion_workspace(locations.load[i] - 4, sizeof beam_load_words + 8);
            if (!guard) {
                p->flags = BBS_SETUP;
                goto done;
            }
            ring[i] = guard + 1;
        }
    }
    if (!bbs_prepare(result, full, ring, places, geometry)) {
        p->flags = BBS_SETUP;
        goto done;
    }
    uint32_t image[ACCU_cache_pressure_code_BYTES / sizeof(uint32_t)];
    for (unsigned visit = 0; visit < BBS_VISITS; ++visit) {
        for (unsigned i = 0; i < cohort; ++i) {
            const unsigned index = visit ? cohort - i - 1 : i;
            const unsigned limit = prefix ? index % prefixes + 1 : 0;
            const unsigned slot = index / prefixes;
            const unsigned place = placement ? slot % arms / BBS_PLACE_ARMS : 0;
            const unsigned layout = geometry ? slot % arms : BBS_CLIPPED;
            const unsigned arm = prefix && layout == BBS_PREFIX_IDLE ? BBS_IDLE :
                                 geometry ? BBS_DMEM : placement ? slot % BBS_PLACE_ARMS : slot % arms;
            struct bbs_row *const r = &p->row[p->count++];
            *r = (struct bbs_row){
                .visit = visit, .phase = 3 * (slot / (BBS_SPACINGS * arms)),
                .spacing = slot / arms % BBS_SPACINGS, .arm = (geometry ? layout : place) * BBS_ARMS + arm,
                .bytes_lo = -1, .bytes_hi = -1,
            };
            volatile const uint32_t *const load = UncachedAddr(ring[place]);
            bbs_install(image, bytes, r->spacing, arm != BBS_IDLE, limit, BEAM_BLANK);
            const bool complete = bbs_visit(r, p->origin, load, &transfers[layout], geometry, limit, BEAM_BLANK, BBS_PRE_AGE);
            if (placement && (load[-1] != bbs_ring_guard || load[1024] != (place ? bbs_ring_guard : 0)))
                r->flags |= BBS_RING;
            p->flags |= r->flags;
            if (!complete)
                goto done;
        }
    }
done:
    if (!p->flags && p->count == BBS_VISITS * cohort) {
        if (placement)
            bbs_grade_placement(p);
        else if (prefix)
            bbs_grade_prefix(p);
        else if (geometry)
            bbs_grade_geometry(p, half);
        else
            bbs_grade(p);
    }
    accu_exact(result, p->flags, 0);
    size_t size = offsetof(struct bbs_packet, row) + p->count * sizeof(struct bbs_row);
    if (placement) {
        memcpy((uint8_t *)p + size, &locations, sizeof locations);
        size += sizeof locations;
    } else if (geometry) {
        struct bbs_geometry shapes = {.load_pc = locations.load_pc};
        memcpy(shapes.transfer, transfers, sizeof shapes.transfer);
        memcpy((uint8_t *)p + size, &shapes, sizeof shapes);
        size += sizeof shapes;
    }
    accu_probe_capture(BBS_ID, p, size);
}

static const struct accu_parameter_range bbs_ranges[] = {
    {1, 1, 1, "CPU ring placement"}, {2, 2, 1, "SP row spacing and split"},
    {3, 3, 1, "CPU spacing at SP half packet"},
    {4, 4, 1, "CPU cuts during packed SP"},
    {5, 6, 1, "VI visible, blank, H closed"},
    {7, 8, 1, "Parked-SP visible/closed cuts"},
    {BBR_REUSE_FORWARD, BBR_REUSE_REVERSE, 1, "Parked CPU shared-row cuts"},
    {BBR_CADENCE_FORWARD, BBR_CADENCE_REVERSE, 1, "VI CPU read cadence"},
    {BVP_FORWARD, BVP_REVERSE, 1, "H-closed preload page"},
    {BBF_FORWARD, BBF_SHIFT_REVERSE, 1, "First VI fetch with live SP DMA"},
    {BBR_PRECISE_FORWARD, BBR_PRECISE_REVERSE, 1, "Parked CPU compare-edge prefixes"},
    {BBR_HIGH_FORWARD, BBR_HIGH_REVERSE, 1, "Parked CPU first-high prefixes"},
};
static const struct accu_parameters bbs_parameters = {.ranges = bbs_ranges, .range_count = sizeof bbs_ranges / sizeof *bbs_ranges};
const struct accu_test_meta accu_bbs_meta = {.parameters = &bbs_parameters};

#include "rsp_beam_scanout.inc"
#include "rsp_beam_release.inc"

#undef BBR_CAUSE_LIVE
#undef bbs_worker
#undef BBS_PACKET
#undef BBS_LIVE
