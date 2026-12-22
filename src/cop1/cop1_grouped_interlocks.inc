#include "cop1_grouped_interlocks_layout.h"

#define GCI_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.105.grouped_interlocks")))
#define GCI_DATA __attribute__((section(".rodata.accu64.after_scopes.final.105.grouped_interlocks")))

enum {
    GCI_MAGIC = 0x47434931, /* GCI1 */
    ICT_MAGIC = 0x49435431, /* ICT1 */
    CBS_MAGIC = 0x43425331, /* CBS1 */
    COV_MAGIC = 0x434f5631, /* COV1 */
    GCI_VISITS = 2, GCI_PACK_CASES = 11, GCI_ARMS = 2 * GCI_PACK_CASES + 8,
    GCI_TOTAL_ROWS = GCI_VISITS * GCI_ARMS, GCI_LANES = 4,
    GCI_INPUT_WORDS = GCI_ROWS_PER_LOOP * GCI_LANES, GCI_WORDS = 2 * GCI_INPUT_WORDS,
    GCI_PACK = 0, GCI_MUL_TRUNC = 1, GCI_TRUNC_MOVE = 2,
    ICT_TRAIN = 3, ICT_GROUPED = 4, ICT_PRELOADED = 5, CBS_GROUPED = 6, COV_GROUPED = 7,
    CBS_NO_LOAD = 1, CBS_NO_TRANSFER = 2, CBS_NO_PACK = 4, CBS_SWAP_FIRST = 8,
    CBS_OPERAND = 10,
    COV_SWAP_DATA = 1, COV_SWAP_SOURCE = 2, COV_SWAP_DESTINATION = 4,
    COV_EXACT_POSITIVE = 8, COV_INEXACT_POSITIVE, COV_EXACT_NEGATIVE, COV_INEXACT_NEGATIVE,
    COV_TWO_LANES, COV_F0_THEN_F2, COV_F4_THEN_F2, COV_F2_THEN_F0, COV_VARIANTS,
    COV_DESTINATIONS = 5,
    COV_INTEGER_SEED = 0x13a673c0, COV_FPR_SEED = 0x24791aa0,
    ICT_BOUNDARIES = 4, ICT_GROUP_ARMS = 2 * ICT_BOUNDARIES,
    GCI_TIGHT = 0, GCI_GROUPED = 1,
    GCI_BAD_SETUP = 1, GCI_BAD_TAG = 2, GCI_BAD_DATA = 4,
};

struct gci_operand { float value; int32_t fixed; };
static const struct gci_operand gci_operands[] GCI_DATA = {
#include "cop1_pack_operands.inc"
};
/* Entry position of the relocated NOP, measured in the original body. */
static const uint8_t gci_nop[] GCI_DATA = {32, 4, 8, 12, 16, 1, 5, 9, 13};

static const uint8_t ict_counts[] GCI_DATA = {1, 2, 3, 4, 5, 8};
static const float ict_inputs[ICT_LANES] GCI_DATA = {
    1.5f, -2.75f, 3.125f, -4.5f, 5.75f, -6.125f, 7.5f, -8.75f,
};
/* These values are already scaled, as are the four live source FPRs. */
static const struct gci_operand cov_uniform[] GCI_DATA = {
    {2.0f, 2}, {2.5f, 2}, {-2.0f, -2}, {-2.5f, -2},
};

static const uint8_t cov_pair_destinations[][2] GCI_DATA = {
    [COV_F0_THEN_F2 - COV_F0_THEN_F2] = {0, 2},
    [COV_F4_THEN_F2 - COV_F0_THEN_F2] = {4, 2},
    [COV_F2_THEN_F0 - COV_F0_THEN_F2] = {2, 0},
};

static const uint8_t cbs_subtractions[] GCI_DATA = {
    0, CBS_NO_LOAD, CBS_NO_TRANSFER, CBS_NO_PACK, CBS_NO_TRANSFER | CBS_NO_PACK,
    CBS_NO_LOAD | CBS_NO_TRANSFER | CBS_NO_PACK, CBS_SWAP_FIRST,
};
enum {
    CBS_ARMS = 2 * sizeof cbs_subtractions,
    COV_ARMS = 2 * COV_VARIANTS, COV_ROWS = GCI_VISITS * COV_ARMS,
    ICT_TRAIN_ARMS = sizeof ict_counts + ICT_BOUNDARIES - 1,
    ICT_ARMS = ICT_TRAIN_ARMS + 2 * ICT_GROUP_ARMS,
};

struct gci_sample {
    uint32_t open[3], close[3], fcsr, value, converted, product, end_input, end_output;
    uint32_t i_pre[GCI_I_LINES], i_post[GCI_I_LINES];
};
struct gci_live {
    struct gci_sample sample;
    uint32_t d_pre[GCI_D_LINES], d_post[GCI_D_LINES];
    uint32_t integer_seed[GCI_LANES], converted[GCI_LANES];
};
struct gci_row {
    uint32_t visit, family, schedule;
    union { uint32_t even, conversions; };
    union { uint32_t dependent, subtractions; };
    uint32_t flags, output_hash, tag_errors, data_errors;
    struct gci_sample sample;
    uint32_t d_before[4], d_after[4];
};
struct cov_row {
    struct gci_row timing;
    uint32_t source[GCI_LANES], destination[COV_DESTINATIONS];
};
struct gci_report {
    uint32_t magic, version, complete, flags, stride, arms, repeats;
    uint32_t code, open, body, close, input, output, live, vi_h, vi_v, ai_before, ai_after;
    struct mix_state before, after;
    union {
        struct gci_row rows[GCI_TOTAL_ROWS];
        struct cov_row operand_rows[COV_ROWS];
    };
};

_Static_assert((unsigned)ICT_ARMS <= GCI_ARMS && (unsigned)CBS_ARMS <= GCI_ARMS &&
               GCI_INPUT_WORDS * 4 == GCI_OUTPUT_OFFSET,
               "The throughput scope fits in the existing packet and operand buffers");
_Static_assert(sizeof(struct gci_sample) == GCI_D_PRE && offsetof(struct gci_sample, i_pre) == GCI_I_PRE &&
               offsetof(struct gci_live, d_post) == GCI_D_POST &&
               offsetof(struct gci_live, integer_seed) == CBS_INTEGER_SEED &&
               offsetof(struct gci_live, converted) == CBS_CONVERTED && sizeof(struct gci_live) == CBS_LIVE_BYTES &&
               offsetof(struct gci_report, rows) == 144 && sizeof(struct gci_row) == 180 &&
               sizeof(struct cov_row) == 216 && offsetof(struct gci_report, operand_rows) == 144 &&
               sizeof(struct gci_report) <= ACCU_probe_packet_BYTES, "Grouped COP1 packet layout");
_Static_assert(GCI_CODE_BYTES <= ACCU_fill_end_code_BYTES &&
               (ACCU_fill_end_code_OFFSET + GCI_BODY_OFFSET) % 32 == 0 &&
               GCI_LIVE_OFFSET + CBS_LIVE_BYTES <= ACCU_cache_probe_arena_BYTES &&
               (ACCU_cache_probe_arena_OFFSET & 0x1fff) == 0 &&
               (ACCU_cop1_cache_window_OFFSET & 0x1fff) == 0 &&
               COP1_WINDOW_INDEX + GCI_WORDS * sizeof(uint32_t) <= GCI_LIVE_OFFSET &&
               GCI_LIVE_OFFSET + CBS_LIVE_BYTES <= 0x2000,
               "Timed operand and clock lines use disjoint data-cache indices");
_Static_assert(GCI_BODY_OFFSET + GCI_BODY_WORDS * 4 + 28 <= GCI_I_BASE + GCI_I_LINES * 32,
               "Instruction tag window includes both Count brackets");

extern const uint32_t gci_image[], gci_open[], gci_body[], gci_close[];
extern const uint32_t ict_image[], ict_open[], ict_body[], ict_close[];
extern const uint32_t cbs_image[], cbs_open[], cbs_body[], cbs_close[], cbs_value_store[];
extern const uint32_t accu_pack_tight_body[], accu_pack_tight_end[];
extern const uint32_t accu_pack_spaced_body[], accu_pack_spaced_end[];
typedef void (*gci_run)(uint32_t *, struct gci_live *);

static uint32_t gci_even_registers(uint32_t instruction, unsigned stage, unsigned lane)
{
    const unsigned input = 2 * lane, scaled = 8 + input;
    switch (stage) {
    case 0:
        return (instruction & ~(31u << 16)) | (input << 16);
    case 1:
        return (instruction & ~((31u << 11) | (31u << 6))) | (input << 11) | (scaled << 6);
    case 2:
        return (instruction & ~((31u << 11) | (31u << 6))) | (scaled << 11) | (input << 6);
    default:
        return (instruction & ~(31u << 11)) | (input << 11);
    }
}

static inline bool gci_packs(unsigned family)
{
    return family == GCI_PACK || family == ICT_GROUPED || family == ICT_PRELOADED || family == CBS_GROUPED ||
           family == COV_GROUPED;
}

static GCI_CODE void cbs_patch(uint32_t *body, unsigned subtractions)
{
    if (subtractions & CBS_NO_LOAD)
        memset(body, 0, GCI_LANES * sizeof *body);
    if (subtractions & CBS_NO_TRANSFER)
        memset(body + 3 * GCI_LANES, 0, GCI_LANES * sizeof *body);
    if (subtractions & CBS_NO_PACK) {
        const unsigned pack = 4 * GCI_LANES, control = GCI_PACK_WORDS - 4;
        memset(body + pack, 0, (control - pack) * sizeof *body);
    }
    if (subtractions & CBS_SWAP_FIRST) {
        uint32_t *const conversions = body + 2 * GCI_LANES;
        const uint32_t first = conversions[0];
        /* Avoid adding a last-conversion dependency to the first MFC1. */
        conversions[0] = conversions[1];
        conversions[1] = first;
    }
}

static inline unsigned cov_lane(unsigned lane, bool swap)
{
    return swap && lane < 2 ? lane ^ 1u : lane;
}

static inline bool cov_swap(unsigned variant, unsigned mask)
{
    return variant < COV_EXACT_POSITIVE && (variant & mask);
}

static inline unsigned cov_destination(unsigned lane, unsigned variant)
{
    if (variant >= COV_F0_THEN_F2)
        return cov_pair_destinations[variant - COV_F0_THEN_F2][lane];
    return cov_lane(lane, cov_swap(variant, COV_SWAP_DESTINATION));
}

static GCI_CODE void cov_patch(uint32_t *body, unsigned variant)
{
    cbs_patch(body, CBS_NO_LOAD | CBS_NO_TRANSFER | CBS_NO_PACK);
    uint32_t *const conversions = body + 2 * GCI_LANES;
    const unsigned active = variant >= COV_TWO_LANES ? 2 : GCI_LANES;
    for (unsigned lane = 0; lane < active; ++lane) {
        const unsigned src = 8 + cov_lane(lane, cov_swap(variant, COV_SWAP_SOURCE));
        const unsigned dst = cov_destination(lane, variant);
        conversions[lane] = (conversions[lane] & ~((31u << 11) | (31u << 6))) | (src << 11) | (dst << 6);
    }
    for (unsigned lane = active; lane < GCI_LANES; ++lane)
        conversions[lane] = 0;
}

static GCI_CODE void gci_install(uint32_t *code, const struct gci_row *r)
{
    uint32_t image[GCI_CODE_BYTES / 4];
    const bool operands = r->family == COV_GROUPED;
    const bool boundary = r->family == CBS_GROUPED || operands;
    const uint32_t *const scaffold = boundary ? cbs_image : r->family == ICT_TRAIN ? ict_image : gci_image;
    memcpy(image, scaffold, sizeof image);
    uint32_t *const body = image + GCI_BODY_OFFSET / 4;
    unsigned words = GCI_BODY_WORDS;
    if (gci_packs(r->family)) {
        const bool tight = r->family == GCI_PACK && r->schedule == GCI_TIGHT;
        const uint32_t *const stock = tight ? accu_pack_tight_body : accu_pack_spaced_body;
        memcpy(body, stock, GCI_PACK_WORDS * sizeof *body);
        if (r->even)
            for (unsigned i = 0; i < 16; ++i)
                body[i] = gci_even_registers(body[i], tight ? i % 4 : i / 4, tight ? i / 4 : i % 4);
        if (r->family == ICT_PRELOADED || boundary)
            for (unsigned lane = 0; lane < GCI_LANES; ++lane) {
                /* Fetch directly into the original multiply destination. */
                const unsigned product = (body[GCI_LANES + lane] >> 6) & 31u;
                body[lane] = (body[lane] & ~(31u << 16)) | (product << 16);
                body[GCI_LANES + lane] = 0;
            }
        if (operands) {
            cov_patch(body, r->subtractions);
            /* Reuse the post-bracket GPR witness slot for f4. */
            uint32_t *const store = image + (cbs_value_store - cbs_image);
            *store = (*store & 0x03e0ffffu) | (0x39u << 26) | (4u << 16);
        } else if (boundary)
            cbs_patch(body, r->subtractions);
        if (r->family == GCI_PACK && r->schedule <= GCI_GROUPED) {
            words = GCI_PACK_WORDS;
        } else {
            const unsigned nop = r->family == GCI_PACK ? gci_nop[r->schedule - 2] :
                                 (r->schedule ? 2 * GCI_LANES + r->schedule : 32);
            memmove(body + nop + 1, body + nop, (GCI_PACK_WORDS - nop) * sizeof *body);
            body[nop] = 0;
        }
    } else if (r->family == ICT_TRAIN) {
        for (unsigned lane = 0; lane < r->conversions; ++lane) {
            const unsigned slot = lane + (r->schedule && lane >= r->schedule);
            body[slot] = 0x4600000du | (lane << 11) | ((ICT_LANES + lane) << 6);
        }
        body[words - 3] = accu_pack_spaced_body[GCI_PACK_WORDS - 3]; /* Decrement the repeat counter. */
        body[words - 2] = accu_pack_spaced_body[GCI_PACK_WORDS - 2]; /* Branch. */
    } else {
        const unsigned slot = 1 + r->schedule;
        if (r->family == GCI_MUL_TRUNC) {
            body[0] = 0x46101202u; /* MUL.S f8,f2,f16 */
            body[slot] = 0x4600000du | ((r->dependent ? 8u : 12u) << 11);
        } else {
            body[0] = 0x4600600du; /* TRUNC.W.S f0,f12 */
            body[slot] = 0x44080000u | ((r->dependent ? 0u : 18u) << 11);
        }
        memcpy(body + words - 4, accu_pack_spaced_body + GCI_PACK_WORDS - 4, 4 * sizeof *body);
    }
    /* The branch and delay slot are the original loop control. Only its
       relative displacement changes when a retained NOP lengthens the loop. */
    const unsigned branch = words - 2;
    body[branch] = (body[branch] & 0xffff0000u) | (uint16_t)(-(int)(branch + 1));
    accu_install_code(code, image, sizeof image);
}

static inline unsigned gci_operand(unsigned word, unsigned family)
{
    /* Reuse one ICT1 tuple in every record when loads are optional. */
    const unsigned record = family == CBS_GROUPED ? CBS_OPERAND : word / GCI_LANES;
    return (record + word % GCI_LANES) % (sizeof gci_operands / sizeof *gci_operands);
}

static inline struct gci_operand cov_operand(unsigned lane, unsigned variant)
{
    if (variant >= COV_EXACT_POSITIVE && variant < COV_TWO_LANES)
        return cov_uniform[variant - COV_EXACT_POSITIVE];
    const unsigned index = CBS_OPERAND + cov_lane(lane, cov_swap(variant, COV_SWAP_DATA));
    struct gci_operand operand = gci_operands[index];
    operand.value *= 65536.0f;
    return operand;
}

static inline uint32_t gci_input(unsigned word, const struct gci_row *r)
{
    const unsigned family = r->family;
    float operand = gci_operands[gci_operand(word, family)].value;
    if (family == ICT_PRELOADED || family == CBS_GROUPED)
        operand *= 65536.0f;
    else if (family == ICT_TRAIN && word < ICT_LANES)
        operand = ict_inputs[word];
    else if (family == COV_GROUPED)
        operand = cov_operand(word % GCI_LANES, r->subtractions).value;
    uint32_t value;
    memcpy(&value, &operand, sizeof value);
    return value;
}

static GCI_CODE unsigned cov_check(const struct gci_row *r, const struct gci_live *live)
{
    const unsigned variant = r->subtractions;
    uint32_t expected[COV_DESTINATIONS];
    for (unsigned lane = 0; lane < COV_DESTINATIONS; ++lane)
        expected[lane] = COV_FPR_SEED + lane;
    const unsigned active = variant >= COV_TWO_LANES ? 2 : GCI_LANES;
    for (unsigned lane = 0; lane < active; ++lane) {
        const unsigned src = cov_lane(lane, cov_swap(variant, COV_SWAP_SOURCE));
        const unsigned dst = cov_destination(lane, variant);
        expected[dst] = (uint32_t)cov_operand(src, variant).fixed;
    }
    unsigned errors = r->sample.value != expected[4] || r->sample.converted != expected[0];
    for (unsigned lane = 0; lane < GCI_LANES; ++lane)
        errors += live->converted[lane] != expected[lane];
    const bool exact = variant == COV_EXACT_POSITIVE || variant == COV_EXACT_NEGATIVE;
    errors += exact ? r->sample.fcsr != 0 : (r->sample.fcsr & ~0x1000u) != 4;
    return errors;
}

static GCI_CODE void gci_payload(struct gci_row *r, volatile uint32_t *ram, uint32_t base,
                                 const struct gci_live *live)
{
    uint32_t hash = 2166136261u;
    const bool train = r->family == ICT_TRAIN;
    const bool boundary = r->family == CBS_GROUPED;
    const bool operands = r->family == COV_GROUPED;
    const bool pack = gci_packs(r->family) && !operands && !(boundary && (r->subtractions & CBS_NO_PACK));
    unsigned errors = r->sample.end_input != base + (train ? 0 : GCI_OUTPUT_OFFSET);
    errors += r->sample.end_output != base + (train ? GCI_OUTPUT_OFFSET : 4 * GCI_WORDS);
    errors += ram[-1] != 0x17c2834bu || ram[GCI_WORDS] != 0xb7294d6eu;
    for (unsigned row = 0; row < GCI_ROWS_PER_LOOP; ++row) {
        uint32_t v[GCI_LANES];
        for (unsigned lane = 0; lane < GCI_LANES; ++lane) {
            const unsigned word = row * GCI_LANES + lane;
            errors += ram[word] != gci_input(word, r);
            v[lane] = (uint32_t)gci_operands[gci_operand(word, r->family)].fixed;
        }
        const uint32_t expected[GCI_LANES] = {
            (v[0] & 0xffff0000u) | (v[1] >> 16),
            (v[2] & 0xffff0000u) | (v[3] >> 16),
            (v[0] << 16) | (v[1] & 0xffffu),
            (v[2] << 16) | (v[3] & 0xffffu),
        };
        for (unsigned lane = 0; lane < GCI_LANES; ++lane) {
            const unsigned word = row * GCI_LANES + lane;
            const uint32_t actual = ram[GCI_INPUT_WORDS + word];
            uint32_t want = pack ? expected[lane] : (0x53a94b00u ^ word);
            if (train && word < ICT_LANES)
                want = word < r->conversions ? (uint32_t)(int32_t)ict_inputs[word] : 0;
            errors += actual != want;
            hash = (hash ^ actual) * 16777619u;
        }
    }
    if (boundary) {
        for (unsigned lane = 0; lane < GCI_LANES; ++lane)
            errors += live->converted[lane] != (uint32_t)gci_operands[gci_operand(lane, r->family)].fixed;
        errors += r->sample.value != live->converted[0];
    }
    if (operands)
        errors += cov_check(r, live);
    else if (gci_packs(r->family) || train)
        errors += (r->sample.fcsr & ~0x1000u) != 4;
    else {
        errors += r->sample.fcsr != 0 || r->sample.converted != 81920;
        if (r->family == GCI_MUL_TRUNC)
            errors += r->sample.product != 0x47a00000u;
        else
            errors += r->sample.value != 81920;
    }
    r->output_hash = hash;
    r->data_errors = errors;
    if (errors)
        r->flags |= GCI_BAD_DATA;
}

static GCI_CODE void gci_measure(struct gci_row *r, uint32_t *code, uint32_t *data)
{
    struct gci_live *const live = (void *)(ACCU_SCRATCH(cache_probe_arena) + GCI_LIVE_OFFSET);
    gci_install(code, r);
    data_cache_hit_writeback_invalidate(data - 4, (GCI_WORDS + 8) * sizeof *data);
    volatile uint32_t *const ram = UncachedAddr(data);
    ram[-1] = 0x17c2834bu;
    ram[GCI_WORDS] = 0xb7294d6eu;
    for (unsigned i = 0; i < GCI_INPUT_WORDS; ++i) {
        ram[i] = gci_input(i, r);
        ram[GCI_INPUT_WORDS + i] = 0x53a94b00u ^ i;
    }
    if (r->family == CBS_GROUPED)
        for (unsigned lane = 0; lane < GCI_LANES; ++lane)
            live->integer_seed[lane] = (uint32_t)gci_operands[gci_operand(lane, r->family)].fixed;
    if (r->family == COV_GROUPED) {
        for (unsigned lane = 0; lane < GCI_LANES; ++lane)
            live->integer_seed[lane] = COV_INTEGER_SEED + lane;
        /* Seed all candidate destinations for the inactive-register witnesses. */
        __asm__ volatile("mtc1 %0,$f0\n\tmtc1 %1,$f1\n\tmtc1 %2,$f2\n\tmtc1 %3,$f3\n\tmtc1 %4,$f4"
                         :: "r"(COV_FPR_SEED), "r"(COV_FPR_SEED + 1), "r"(COV_FPR_SEED + 2),
                            "r"(COV_FPR_SEED + 3), "r"(COV_FPR_SEED + 4)
                         : "$f0", "$f1", "$f2", "$f3", "$f4");
    }
    __asm__ volatile("sync" ::: "memory");
    ((gci_run)code)(data, live);
    r->sample = live->sample;

    const uint32_t physical = PhysicalAddr(data);
    for (unsigned i = 0; i < GCI_D_LINES; ++i) {
        const uint32_t tag = (((physical + i * 16) >> 4) & 0xffffff00u) | 0xc0;
        r->tag_errors += (live->d_pre[i] & 0xffffffc0u) != tag;
        r->tag_errors += (live->d_post[i] & 0xffffffc0u) != tag;
    }
    const uint8_t taps[] = {0, GCI_ROWS_PER_LOOP - 1, GCI_ROWS_PER_LOOP, GCI_D_LINES - 1};
    for (unsigned i = 0; i < sizeof taps; ++i) {
        r->d_before[i] = live->d_pre[taps[i]];
        r->d_after[i] = live->d_post[taps[i]];
    }
    for (unsigned i = 0; i < GCI_I_LINES; ++i) {
        const uint32_t address = PhysicalAddr(code) + GCI_I_BASE + i * 32;
        const uint32_t tag = ((address >> 4) & 0x0fffff00u) | 0x80;
        r->tag_errors += (r->sample.i_pre[i] & 0x0fffffc0u) != tag;
        r->tag_errors += (r->sample.i_post[i] & 0x0fffffc0u) != tag;
    }
    if (r->tag_errors)
        r->flags |= GCI_BAD_TAG;
    data_cache_hit_writeback_invalidate(data, GCI_WORDS * sizeof *data);
    gci_payload(r, ram, (uintptr_t)data, live);
}

static void gci_configure(struct gci_row *row, unsigned visit, unsigned cell)
{
    row->visit = visit;
    if (cell < 2 * GCI_PACK_CASES) {
        row->family = GCI_PACK;
        row->even = cell / GCI_PACK_CASES;
        row->schedule = cell % GCI_PACK_CASES;
    } else {
        cell -= 2 * GCI_PACK_CASES;
        row->family = GCI_MUL_TRUNC + cell / 4;
        row->dependent = (cell / 2) & 1;
        row->schedule = cell & 1;
    }
}

static GCI_CODE void ict_configure(struct gci_row *row, unsigned visit, unsigned cell)
{
    row->visit = visit;
    if (cell < ICT_TRAIN_ARMS) {
        row->family = ICT_TRAIN;
        row->conversions = cell < sizeof ict_counts ? ict_counts[cell] : GCI_LANES;
        row->schedule = cell < sizeof ict_counts ? 0 : cell - sizeof ict_counts + 1;
    } else {
        cell -= ICT_TRAIN_ARMS;
        row->family = ICT_GROUPED + cell / ICT_GROUP_ARMS;
        row->even = cell / ICT_BOUNDARIES % 2;
        row->schedule = cell % ICT_BOUNDARIES;
    }
}

static GCI_CODE void cbs_configure(struct gci_row *row, unsigned visit, unsigned cell)
{
    row->visit = visit;
    row->family = CBS_GROUPED;
    row->subtractions = cbs_subtractions[cell / 2];
    row->schedule = cell % 2;
}

static GCI_CODE void gci_score(struct accu_result *result, const struct gci_report *report)
{
    static const uint16_t pack_clocks[GCI_PACK_CASES] GCI_DATA = {
        4358, 3654, 3717, 3717, 3717, 3717, 3717, 3717, 3717, 3653, 3717,
    };
    for (unsigned i = 0; i < report->complete; ++i) {
        const struct gci_row *const r = &report->rows[i];
        const int32_t span = (int32_t)(r->sample.close[0] - r->sample.open[2]);
        int32_t clocks;
        if (r->family == GCI_PACK)
            clocks = pack_clocks[r->schedule];
        else
            clocks = (r->family == GCI_MUL_TRUNC ? 2693 : 2629) +
                     (r->dependent && !r->schedule ? GCI_ROWS_PER_LOOP : 0);
        /* The calibrated physical clock span permits either Count half-phase. */
        accu_timing_check(result, span, clocks / 2, (clocks + 1) / 2);
    }
}

static GCI_CODE void grouped_conversion_interlocks(struct accu_result *result, unsigned profile)
{
    const bool throughput = profile == COP1_CONVERSION_THROUGHPUT;
    const bool boundary = profile == COP1_CONVERSION_BOUNDARY;
    const bool operands = profile == COP1_CONVERSION_OPERANDS;
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    struct gci_report *const report = (void *)ACCU_SCRATCH(probe_packet);
    uint32_t *const data = (void *)(ACCU_SCRATCH(cop1_cache_window) + COP1_WINDOW_INDEX);
    uint32_t *const code = (void *)ACCU_SCRATCH(fill_end_code);
    const volatile uint32_t *const ai_length = (void *)0xa4500004u;
    memset(report, 0, sizeof *report);
    report->magic = operands ? COV_MAGIC : boundary ? CBS_MAGIC : throughput ? ICT_MAGIC : GCI_MAGIC;
    report->version = 1;
    report->stride = operands ? sizeof(struct cov_row) : sizeof(struct gci_row);
    report->arms = operands ? COV_ARMS : boundary ? CBS_ARMS : throughput ? ICT_ARMS : GCI_ARMS;
    report->repeats = GCI_ROWS_PER_LOOP;
    report->code = (uintptr_t)code;
    report->open = (uintptr_t)(code + (gci_open - gci_image));
    report->body = (uintptr_t)(code + (gci_body - gci_image));
    report->close = (uintptr_t)(code + (gci_close - gci_image));
    report->input = (uintptr_t)data;
    report->output = (uintptr_t)(data + GCI_INPUT_WORDS);
    report->live = (uintptr_t)(ACCU_SCRATCH(cache_probe_arena) + GCI_LIVE_OFFSET);

    saved_mask = mi[3];
    accu_probe_save_video();
    accu_cop1_begin_timing();
    accu_on_cleanup(restore);
    mi[3] = 0x555;
    if (!prepare_video(false) || !snapshot(&report->before, false) || *ai_length ||
        !(report->before.ri & 0xffu) || accu_pack_tight_end - accu_pack_tight_body != GCI_PACK_WORDS ||
        accu_pack_spaced_end - accu_pack_spaced_body != GCI_PACK_WORDS ||
        ict_open - ict_image != gci_open - gci_image ||
        ict_body - ict_image != gci_body - gci_image ||
        ict_close - ict_image != gci_close - gci_image ||
        cbs_open - cbs_image != gci_open - gci_image ||
        cbs_body - cbs_image != gci_body - gci_image ||
        cbs_close - cbs_image != gci_close - gci_image) {
        report->flags = GCI_BAD_SETUP;
        goto done;
    }
    report->vi_h = vi[9];
    report->vi_v = vi[10];
    report->ai_before = *ai_length;
    if (report->vi_h || report->vi_v != 0x03ff0000u) {
        report->flags = GCI_BAD_SETUP;
        goto done;
    }
    for (unsigned visit = 0; visit < GCI_VISITS; ++visit)
        for (unsigned i = 0; i < report->arms; ++i) {
            const unsigned index = report->complete++;
            struct cov_row *const cov = operands ? &report->operand_rows[index] : NULL;
            struct gci_row *const row = operands ? &cov->timing : &report->rows[index];
            const unsigned cell = visit ? report->arms - 1 - i : i;
            if (operands) {
                row->visit = visit;
                row->family = COV_GROUPED;
                row->conversions = cell / 2 >= COV_TWO_LANES ? 2 : GCI_LANES;
                row->subtractions = cell / 2;
                row->schedule = cell % 2;
            } else if (boundary)
                cbs_configure(row, visit, cell);
            else if (throughput)
                ict_configure(row, visit, cell);
            else
                gci_configure(row, visit, cell);
            gci_measure(row, code, data);
            if (operands) {
                const struct gci_live *const live = (void *)(ACCU_SCRATCH(cache_probe_arena) + GCI_LIVE_OFFSET);
                for (unsigned lane = 0; lane < GCI_LANES; ++lane)
                    cov->source[lane] = gci_input(lane, row);
                memcpy(cov->destination, live->converted, sizeof live->converted);
                cov->destination[4] = live->sample.value;
            }
            report->flags |= row->flags;
        }
    report->ai_after = *ai_length;
    if (!snapshot(&report->after, false) || report->ai_after ||
        ((report->before.ri ^ report->after.ri) & ~0x10000u))
        report->flags |= GCI_BAD_SETUP;

done:
    const size_t bytes = offsetof(struct gci_report, rows) + report->complete * report->stride;
    data_cache_hit_writeback(report, bytes);
    accu_probe_capture(COP1_EDGE_ID, report, bytes);
    accu_exact(result, report->flags, 0);
    if (!report->flags && (boundary || throughput || operands))
        accu_exact(result, report->complete, GCI_VISITS * report->arms);
    else if (!report->flags && report->complete == GCI_TOTAL_ROWS)
        gci_score(result, report);
}

#undef GCI_DATA
#undef GCI_CODE
