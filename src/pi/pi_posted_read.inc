#include "pi_posted_read_layout.h"

enum {
    MAR_MAGIC = 0x4d415231, /* MAR1 */
    MAR_FORWARD = 2, MAR_RECIPROCAL = 3, MAR_PAS_COMPACT = 4,
    MAR_PACKET_OFFSET = 0x8400, MAR_VISITS = 1700, MAR_PAGES = 3,
    MAR_BAD_PHASE = 64, MAR_BAD_STATE = 128,
    MAR_PRIME_WORD = 0x644df921,
};
enum { MAR_VERSION, MAR_INTR, MAR_MASK, MAR_PI_STATUS, MAR_GPR, MAR_TARGETS };

static const uint32_t mar_target[MAR_TARGETS] = {
    0xa4300004, 0xa4300008, 0xa430000c, 0xa4600010, 0,
};
static const uint32_t mar_primer[MAR_PAGES] = {
    (PAS_RAM | 0x20000000) + 0x100,
    (PAS_RAM | 0x20000000) + 0x800,
    ((PAS_RAM | 0x20000000) ^ 0x100000) + 0x100,
};
struct mar_shape { uint8_t stores, gap, late; };
static const struct mar_shape mar_shapes[] = {
    {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {1, 3, 0}, {1, 12, 0},
    {4, 0, 0}, {4, 1, 0}, {4, 3, 0}, {4, 12, 0},
    {5, 0, 0}, {5, 1, 0}, {5, 3, 0}, {5, 12, 0}, {0, 0, 1}, {5, 0, 1},
};
static const uint8_t mar_aux[] = {0, 1, 2, 3, 4, 9, 13, 14};
static const struct mar_arm { uint8_t target, page, shape; } mar_compact[] = {
    {MAR_VERSION, 0, 0}, {MAR_VERSION, 0, 1}, {MAR_VERSION, 0, 5},
    {MAR_VERSION, 0, 9}, {MAR_VERSION, 0, 13}, {MAR_VERSION, 0, 14},
    {MAR_VERSION, 1, 0}, {MAR_VERSION, 1, 1}, {MAR_VERSION, 1, 9},
    {MAR_VERSION, 2, 0}, {MAR_VERSION, 2, 1},
    {MAR_INTR, 0, 0}, {MAR_INTR, 0, 1},
    {MAR_MASK, 0, 0}, {MAR_MASK, 0, 1},
    {MAR_PI_STATUS, 0, 0}, {MAR_PI_STATUS, 0, 1},
    {MAR_GPR, 0, 0}, {MAR_GPR, 0, 1},
};

struct mar_cut { uint32_t previous, open, close, next; };
struct mar_work {
    uint32_t phase, address, unused, primer;
    uint32_t ri_lo, ri_hi, ri_value;
    uint32_t prime_lo, prime_hi, prime_word;
    uint32_t origin[3], store_lo, store_hi;
    struct mar_cut early, late;
    uint32_t value;
};
struct mar_row {
    uint32_t pass, target, page, shape, flags, ri_after, mi_before, mi_after, pi_after;
    struct mar_work w;
};
struct mar_packet {
    uint32_t magic, version, stride, profile, count, complete, flags, elapsed;
    uint32_t entry, origin_pc, read_pc, late_pc, ram, primer[MAR_PAGES];
    uint32_t vi_control, vi_h_start, mi_version, mi_mask;
    struct mar_row rows[MAR_VISITS];
};
#define MAR_CAPTURE (*(struct mar_packet *)(ACCU_SCRATCH(probe_packet) + MAR_PACKET_OFFSET))
#define MAR_LIVE (*(struct mar_work *)PAR_LIVE)
#define MAR_PC(label) (PAR_CODE + 4 * ((label) - mar_image))

extern const uint32_t mar_image[], mar_slots[], mar_early[], mar_late[], mar_origin[], mar_end[];

enum {
    MAR_SHAPES = sizeof mar_shapes / sizeof *mar_shapes,
    MAR_AUX = sizeof mar_aux / sizeof *mar_aux,
    MAR_FULL_ARMS = MAR_PAGES * (MAR_SHAPES + (MAR_TARGETS - 1) * MAR_AUX),
};
_Static_assert(MAR_VISITS >= PAS_PASSES * PHASES * MAR_FULL_ARMS &&
    offsetof(struct pas_packet, rows) + 240 * sizeof(struct pas_row) + PAS_PACKET_OFFSET < MAR_PACKET_OFFSET &&
    MAR_PACKET_OFFSET + sizeof MAR_CAPTURE <= ACCU_probe_packet_BYTES &&
    sizeof(struct mar_work) == MAR_WORK && offsetof(struct mar_work, prime_lo) == MAR_PRIMER &&
    offsetof(struct mar_work, origin) == MAR_ORIGIN && offsetof(struct mar_work, late) == MAR_LATE &&
    (PAS_RAM & 0x7ff) + 32 < 0x800, "MAR1 packet, cached worker and fixed RDRAM page");

static void mar_install(const struct mar_arm *arm)
{
    uint32_t code[PAR_CODE_MAX / 4];
    const struct mar_shape shape = mar_shapes[arm->shape];
    const size_t bytes = 4 * (mar_end - mar_image);
    memcpy(code, mar_image, bytes);
    uint32_t *const slots = code + (mar_slots - mar_image) + MAR_MAX_GAP - shape.gap;
    slots[0] = 0x400b4800; /* MFC0 t3,Count */
    slots[MAR_STORE_SLOTS + 1] = 0x400c4800; /* MFC0 t4,Count */
    for (unsigned i = 0; i < shape.stores; ++i)
        slots[1 + MAR_STORE_SLOTS - shape.stores + i] = 0xac690000 | (i * 4);
    if (arm->target != MAR_GPR)
        code[(shape.late ? mar_late : mar_early) - mar_image] = load(4, 2, 0);
    accu_install_code((void *)PAR_CODE, code, bytes);
}

static struct mar_arm mar_full_arm(unsigned index)
{
    const unsigned page = index % MAR_PAGES;
    index /= MAR_PAGES;
    if (index < MAR_SHAPES)
        return (struct mar_arm){MAR_VERSION, page, index};
    index -= MAR_SHAPES;
    return (struct mar_arm){1 + index / MAR_AUX, page, mar_aux[index % MAR_AUX]};
}

static void mar_sample(struct mar_row *row, const uint32_t *cart)
{
    const bool pending = row->target == MAR_INTR;
    volatile uint32_t *const data = (void *)(PAR_DMA | 0xa0000000);
    if (pending) {
        struct bracket completion = {0};
        if (!pas_seed(true, &completion)) {
            row->flags = BAD_IRQ;
            return;
        }
    } else {
        if (pi[REG_STATUS] & 15 || *mi & MI_PI) {
            row->flags = BAD_IRQ;
            return;
        }
        for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
            data[i] = GUARD;
    }
    volatile uint32_t *const ram = (void *)(PAS_RAM | 0x20000000);
    for (int i = -4; i < 12; ++i)
        ram[i] = PAS_SEED;

    row->mi_before = *mi;
    struct mar_work *const work = &MAR_LIVE;
    *work = (struct mar_work){
        .phase = row->w.phase, .address = mar_target[row->target], .primer = mar_primer[row->page],
    };
    ((void (*)(struct mar_work *))PAR_CODE)(work);
    row->w = *work;
    row->ri_after = *ri;
    row->mi_after = *mi;
    row->pi_after = pi[REG_STATUS];

    const struct mar_work *const w = &row->w;
    const struct mar_cut *const active = mar_shapes[row->shape].late ? &w->late : &w->early;
    const uint32_t half = w->origin[1] - w->origin[0] - 1;
    /* The phase-gate branch has eight fewer worker slots to MAR's
       origin than to PAS1's opening sample. Keep the original gate. */
    const unsigned phase = (w->phase + 4) % 6;
    const uint32_t age = w->prime_lo - w->ri_hi;
    if ((!w->ri_lo && !w->ri_hi) || w->ri_hi - w->ri_lo > 128 ||
        (w->ri_value & 0x30000) != 0x30000 || ((row->ri_after ^ w->ri_value) & ~0x10000u) ||
        age < PAR_RI_AGE || age > PAR_RI_AGE + 32 ||
        half > 1 || w->origin[2] - w->origin[0] != 3 ||
        (2 * (w->origin[2] % 3) + half) % 6 != phase ||
        active->open - active->previous > 1 || active->next - active->close > 1 ||
        w->late.open - w->origin[2] < MAR_LATE_AGE)
        row->flags |= MAR_BAD_PHASE;

    const uint32_t expected[] = {
        MAR_CAPTURE.mi_version, row->mi_before, MAR_CAPTURE.mi_mask, row->pi_after, 0,
    };
    if (w->prime_word != MAR_PRIME_WORD || w->value != expected[row->target] ||
        row->mi_before != row->mi_after || !!(row->mi_after & MI_PI) != pending ||
        row->pi_after != (pending ? 8u : 0u) || vi[0] & 3 || vi[9])
        row->flags |= MAR_BAD_STATE;

    for (int i = -4; i < 12; ++i)
        if (ram[i] != (i >= 0 && i < mar_shapes[row->shape].stores ? PAS_WRITTEN : PAS_SEED))
            row->flags |= BAD_DATA;
    for (int i = -4; i < PAR_BYTES / 4 + 4; ++i)
        if (data[i] != (pending && i >= 0 && i < PAR_BYTES / 4 ? cart[i] : GUARD))
            row->flags |= BAD_DATA;
    if (pending) {
        pi[REG_STATUS] = PI_ACK;
        dma_barrier();
    }
}

static void mar_measure(unsigned profile, uint32_t now)
{
    struct mar_packet *const p = &MAR_CAPTURE;
    memset(p, 0, offsetof(struct mar_packet, rows));
    p->elapsed = now;
    p->magic = MAR_MAGIC;
    p->version = 1;
    p->stride = sizeof(struct mar_row);
    p->profile = profile;
    p->entry = PAR_CODE;
    p->origin_pc = MAR_PC(mar_origin);
    p->read_pc = MAR_PC(mar_early);
    p->late_pc = MAR_PC(mar_late);
    p->ram = PAS_RAM & 0x1fffffff;
    const unsigned arms = profile ? MAR_FULL_ARMS : sizeof mar_compact / sizeof *mar_compact;
    const unsigned phases = profile ? PHASES : PAS_COMPACT_PHASES;
    p->count = arms * phases * PAS_PASSES;

    uint32_t cart[PAR_BYTES / 4];
    if (mar_end - mar_image > PAR_CODE_MAX / 4 || !pi_seed(cart) || !accu_probe_quiet_ntsc_video()) {
        p->flags = BAD_SETUP;
        return;
    }
    p->vi_control = vi[0];
    p->vi_h_start = vi[9];
    p->mi_version = *(volatile const uint32_t *)mar_target[MAR_VERSION];
    p->mi_mask = *(volatile const uint32_t *)mar_target[MAR_MASK];
    data_cache_hit_writeback_invalidate((void *)(PAS_RAM - 16), 64);
    data_cache_hit_writeback_invalidate((void *)((PAR_DMA | 0x80000000) - 16), PAR_BYTES + 32);
    for (unsigned i = 0; i < MAR_PAGES; ++i) {
        data_cache_hit_writeback_invalidate((void *)(mar_primer[i] & ~0x20000000u), 16);
        *(volatile uint32_t *)mar_primer[i] = MAR_PRIME_WORD;
        p->primer[i] = mar_primer[i] & 0x1fffffffu;
    }

    for (unsigned pass = 0; pass < PAS_PASSES; ++pass) {
        const bool reverse = (pass != 0) ^ (profile == MAR_RECIPROCAL);
        for (unsigned i = 0; i < arms; ++i) {
            const unsigned index = reverse ? arms - 1 - i : i;
            const struct mar_arm arm = profile ? mar_full_arm(index) : mar_compact[index];
            mar_install(&arm);
            for (unsigned j = 0; j < phases; ++j) {
                const unsigned phase = (reverse ? phases - 1 - j : j) * (PHASES / phases);
                struct mar_row *const row = &p->rows[p->complete++];
                *row = (struct mar_row){.pass = pass, .target = arm.target, .page = arm.page,
                    .shape = arm.shape, .w.phase = phase};
                mar_sample(row, cart);
                p->flags |= row->flags;
                if (row->flags & BAD_IRQ)
                    return;
            }
        }
    }
}

struct mar_band { uint8_t lo, hi; };

static void mar_score(struct accu_result *result, const struct mar_packet *p)
{
    /* Response in CPU clocks from the opening MFC0 through the dependent
       use. Convert the ranges to Count using this sample's measured half.
       The three MI targets shared the same hardware bands across the matrix. */
    static const struct mar_band mi_cycles[MAR_SHAPES][2] = {
        {{14,15}, {14,15}}, {{26,27}, {33,34}}, {{25,26}, {32,33}},
        {{23,24}, {30,31}}, {{14,15}, {21,22}}, {{72,73}, {80,81}},
        {{71,72}, {79,80}}, {{69,70}, {77,78}}, {{60,61}, {68,69}},
        {{86,87}, {94,94}}, {{85,86}, {93,93}}, {{83,84}, {91,91}},
        {{74,75}, {82,82}}, {{14,15}, {14,15}}, {{14,15}, {14,15}},
    };
    static const struct mar_band pi_cycles[MAR_SHAPES][2] = {
        [0] = {{25,26}, {25,26}}, [1] = {{33,34}, {41,42}},
        [2] = {{32,33}, {40,41}}, [3] = {{30,31}, {38,39}},
        [4] = {{25,26}, {29,30}}, [9] = {{94,94}, {101,102}},
        [13] = {{25,26}, {25,26}}, [14] = {{25,26}, {25,26}},
    };
    for (unsigned i = 0; i < p->complete; ++i) {
        const struct mar_row *const r = &p->rows[i];
        const struct mar_shape shape = mar_shapes[r->shape];
        const struct mar_cut cut = shape.late ? r->w.late : r->w.early;
        const unsigned open_half = 1 - (cut.open - cut.previous);
        const unsigned origin_half = r->w.origin[1] - r->w.origin[0] - 1;
        const unsigned opening = shape.late ? 263 : 21;
        const unsigned lo = opening + (shape.stores == 5);
        const unsigned hi = opening + (shape.stores == 5 ? 2 : 0);
        const struct mar_band response = r->target == MAR_GPR ? (struct mar_band){3, 3} :
            (r->target == MAR_PI_STATUS ? pi_cycles : mi_cycles)[r->shape][r->page == 1];
        accu_timing_check(result, cut.open - r->w.origin[2], (lo + origin_half) / 2, (hi + origin_half) / 2);
        accu_timing_check(result, cut.close - cut.open, (response.lo + open_half) / 2,
                          (response.hi + open_half) / 2);
    }
}

static void mar_capture(struct accu_result *result)
{
    struct mar_packet *const p = &MAR_CAPTURE;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->profile == 0) {
        pas_capture(result);
        if (result->kind != ACCU_EQUAL &&
            (result->kind != ACCU_TIMING_MATCH || accu_outside(result) != 0))
            return;
    }
    if (saved.sr != status() || pi[0] != saved.dram || pi[1] != saved.cart ||
        (pi[REG_STATUS] & 15) || (*mi & MI_PI))
        p->flags |= BAD_RESTORE;
    for (unsigned i = 0; i < 4; ++i)
        if (pi[DOM1_LAT + i] != saved.domain[i])
            p->flags |= BAD_RESTORE;

    if (result->kind != ACCU_FAULT) {
        if (p->flags)
            accu_exact(result, p->flags, 0);
        else {
            if (p->profile || p->complete != p->count)
                accu_exact(result, p->complete, p->count);
            if (p->complete == p->count)
                mar_score(result, p);
        }
    }
    accu_probe_capture(PAS_ID, p, offsetof(struct mar_packet, rows) + p->complete * sizeof(struct mar_row));
}
