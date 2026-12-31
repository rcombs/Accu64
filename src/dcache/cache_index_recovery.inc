#include "cache_index_recovery_layout.h"

#define CIR_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.999.zz_cache_index_recovery")))
#define CIR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.999.zz_cache_index_recovery")))

enum {
    CIR_ID = 4074, CIR_PREDECESSOR_ID = 4075, CIR_CACHED_ID = 4076, CIR_RAM_ID = 4077,
    CIR_MAGIC = 0x43495231, /* CIR1 */
    CIR_PHASES = 6, CIR_TAGS = 6, CIR_TRAIN_TAGS = CIR_TRAIN_SLOTS + 2,
    CIR_BAD_BANK = 64, CIR_BAD_DATA = 128,
    CIR_UNWRITTEN = 0x97812304, CIR_GUARD = 0x72453412,
    ACCU_cir_body_OFFSET = CIR_BODY_OFFSET, ACCU_cir_body_BYTES = CIR_BODY_BYTES,
    ACCU_cir_runner_OFFSET = CIR_RUN_OFFSET, ACCU_cir_runner_BYTES = CIR_RUN_BYTES,
    ACCU_cir_guard_OFFSET = CIR_GUARD_OFFSET, ACCU_cir_guard_BYTES = 16,
    ACCU_cir_row_same_OFFSET = CIR_ROW_SAME_OFFSET - 32, ACCU_cir_row_same_BYTES = 32 + CIR_BODY_BYTES,
    ACCU_cir_row_edge_OFFSET = CIR_ROW_EDGE_OFFSET - 32, ACCU_cir_row_edge_BYTES = 32 + CIR_BODY_BYTES,
};
ACCU_SCRATCH_CHECK(cir_body, CIR_BODY_BYTES, 32);
ACCU_SCRATCH_CHECK(cir_runner, CIR_RUN_BYTES, 32);
ACCU_SCRATCH_CHECK(cir_guard, 16, 16);
ACCU_SCRATCH_BEFORE(cir_body, cir_runner);
ACCU_SCRATCH_BEFORE(cir_runner, cir_guard);
ACCU_SCRATCH_CHECK(cir_row_same, ACCU_cir_row_same_BYTES, 32);
ACCU_SCRATCH_CHECK(cir_row_edge, ACCU_cir_row_edge_BYTES, 32);
ACCU_SCRATCH_BEFORE(cir_guard, cir_row_same);
ACCU_SCRATCH_BEFORE(cir_row_same, cir_row_edge);
ACCU_SCRATCH_BEFORE(cir_row_edge, probe_packet);
_Static_assert(((ACCU_SCRATCH_BASE + CIR_ROW_EDGE_OFFSET + CIR_FIRST_PC) & 0xfff) == 0,
               "First successor crosses the RDRAM page boundary");
_Static_assert((CIR_ROW_SAME_OFFSET & 0x7ff) >= 4 &&
               (CIR_ROW_SAME_OFFSET & 0x7ff) + CIR_BODY_BYTES <= 0x800 &&
               ((CIR_ROW_SAME_OFFSET | CIR_BODY_OFFSET | CST_DMEM | CIR_IMEM) & 31) == 0,
               "The port sweep has aligned bodies and keeps the uncached control in one row");
_Static_assert(((ACCU_SCRATCH_BASE + CIR_RUN_OFFSET) & 0x3fff) + CIR_RUN_BYTES <= CST_I_INDEX - 32,
               "Runner I-cache indices precede the tested tag and guards");

enum cir_issuer { CIR_DMEM, CIR_IMEM_ISSUER, CIR_KSEG1, CIR_CACHED };
enum cir_fill { CIR_HOT, CIR_COLD_NEXT, CIR_HOT_CURRENT, CIR_COLD_CURRENT };
enum { CIR_SPACED = 4, CIR_MIXED };
enum { CIR_SAME_ROW = 1, CIR_CROSS_ROW };
enum { CIR_SPACING_FORWARD = 4, CIR_SPACING_REVERSE };
enum { CIR_TRAIN_FORWARD = 6, CIR_TRAIN_REVERSE };
enum { CIR_PORT_FORWARD = 8, CIR_PORT_REVERSE };
enum { CIR_NO_STORE, CIR_RAM_STORE, CIR_MI_STORE, CIR_HIT_STORE, CIR_SINKS };
static const uint8_t cir_predecessor_issuers[] CIR_DATA = {CIR_DMEM, CIR_IMEM_ISSUER, CIR_CACHED};
static const uint8_t cir_predecessor_gaps[] CIR_DATA = {0, 1, 2, 4};
enum {
    CIR_PREDECESSOR_GAPS = sizeof cir_predecessor_gaps,
    CIR_PREDECESSOR_GROUPS = sizeof cir_predecessor_issuers * CIR_PREDECESSOR_GAPS * CIR_SINKS,
};
struct cir_group {
    uint8_t issuer, fill, slots, operation;
    bool alias;
    uint8_t store_distance;
    bool compact;
    uint8_t added[CACHES], pc, row;
};
static const struct cir_group cir_groups[] CIR_DATA = {
    /* I, D excess in exact CPU clocks over the corresponding sham. */
    {CIR_DMEM, CIR_HOT, 1, STORE, false, 0, true, {6, 3}, 0, 0},
    {CIR_DMEM, CIR_HOT, 4, STORE, false, 0, true, {24, 18}, 0, 0},
    {CIR_IMEM_ISSUER, CIR_HOT, 1, STORE, false, 0, false, {6, 3}, 0, 0},
    {CIR_IMEM_ISSUER, CIR_HOT, 4, STORE, false, 0, true, {24, 18}, 0, 0},
    {CIR_KSEG1, CIR_HOT, 1, STORE, false, 0, true, {6, 6}, 0, 0},
    {CIR_KSEG1, CIR_HOT, 4, STORE, false, 0, true, {24, 24}, 0, 0},
    {CIR_CACHED, CIR_HOT, 1, STORE, false, 0, true, {6, 5}, 0, 0},
    {CIR_CACHED, CIR_HOT, 4, STORE, false, 0, true, {24, 20}, 0, 0},
    {CIR_CACHED, CIR_COLD_NEXT, 1, STORE, false, 0, true, {6, 5}, 0, 0},
    {CIR_CACHED, CIR_HOT_CURRENT, 1, STORE, false, 0, true, {6, 5}, 0, 0},
    {CIR_CACHED, CIR_COLD_CURRENT, 1, STORE, false, 0, true, {6, 5}, 0, 0},
    {CIR_CACHED, CIR_HOT, 1, INVALIDATE, false, 0, true, {5, 4}, 0, 0},
    {CIR_CACHED, CIR_COLD_NEXT, 1, INVALIDATE, false, 0, false, {5, 4}, 0, 0},
    {CIR_DMEM, CIR_HOT, 1, STORE, true, 0, false, {6, 3}, 0, 0},
    {CIR_CACHED, CIR_HOT, 1, STORE, true, 0, true, {6, 5}, 0, 0},
    {CIR_DMEM, CIR_HOT, 1, STORE, false, 1, true, {0, 0}, 0, 0},
    {CIR_IMEM_ISSUER, CIR_HOT, 1, STORE, false, 1, false, {0, 0}, 0, 0},
    {CIR_DMEM, CIR_HOT, 4, CIR_SPACED, false, 0, true, {24, 12}, 0, 0},
    {CIR_CACHED, CIR_HOT, 4, CIR_SPACED, false, 0, true, {24, 20}, 0, 0},
    {CIR_DMEM, CIR_HOT, 1, CIR_MIXED, false, 0, true, {9, 9}, 0, 0},
};
/* The first element of each CACHE pair uses the same PC as the
   isolated operation. The second D word addresses the next tag. */
#define CIR_POSITION(issuer, pc, compact) {issuer, CIR_HOT, 1, STORE, false, 0, compact, {0, 0}, pc, 0}
#define CIR_PAIR(issuer, op, compact) {issuer, CIR_HOT, 2, op, false, 0, compact, {0, 0}, CIR_LAST_PC, 0}
#define CIR_POST(issuer, distance, compact) {issuer, CIR_HOT, 1, STORE, false, distance, compact, {0, 0}, CIR_POST_PC, 0}
static const struct cir_group cir_spacing[] CIR_DATA = {
    CIR_POSITION(CIR_KSEG1, 0x1c, true),
    CIR_POSITION(CIR_KSEG1, 0x20, true),
    CIR_POSITION(CIR_KSEG1, 0x24, false),
    CIR_POSITION(CIR_KSEG1, 0x28, true),
    CIR_PAIR(CIR_KSEG1, STORE, true),
    CIR_PAIR(CIR_KSEG1, CIR_SPACED, true),
    CIR_POSITION(CIR_DMEM, 0x1c, false),
    CIR_POSITION(CIR_DMEM, 0x20, true),
    CIR_POSITION(CIR_DMEM, 0x24, false),
    CIR_POSITION(CIR_DMEM, 0x28, false),
    CIR_PAIR(CIR_DMEM, STORE, true),
    CIR_PAIR(CIR_DMEM, CIR_SPACED, true),
    CIR_POSITION(CIR_CACHED, 0x1c, false),
    CIR_POSITION(CIR_CACHED, 0x20, true),
    CIR_POSITION(CIR_CACHED, 0x24, false),
    CIR_POSITION(CIR_CACHED, 0x28, false),
    CIR_PAIR(CIR_CACHED, STORE, false),
    CIR_PAIR(CIR_CACHED, CIR_SPACED, false),
    CIR_POST(CIR_DMEM, 0, true),
    CIR_POST(CIR_DMEM, 1, true),
    CIR_POST(CIR_DMEM, 2, true),
    CIR_POST(CIR_DMEM, 3, true),
    CIR_POST(CIR_DMEM, 5, true),
    CIR_POST(CIR_IMEM_ISSUER, 0, true),
    CIR_POST(CIR_IMEM_ISSUER, 1, true),
    CIR_POST(CIR_IMEM_ISSUER, 2, false),
    CIR_POST(CIR_IMEM_ISSUER, 3, false),
    CIR_POST(CIR_IMEM_ISSUER, 5, true),
    {CIR_KSEG1, CIR_HOT, 1, STORE, false, 0, true, {0, 0}, CIR_LAST_PC, CIR_SAME_ROW},
    {CIR_KSEG1, CIR_HOT, 1, STORE, false, 0, true, {0, 0}, CIR_LAST_PC, CIR_CROSS_ROW},
};
#undef CIR_POSITION
#undef CIR_PAIR
#undef CIR_POST

/* D writes occupy set bits from the lowest instruction address.
   A nonzero I slot is one-based and replaces an empty D slot.
   A nonzero index period wraps the D destination sequence. */
struct cir_train_pattern { uint8_t d_slots, i_slot, compact_issuers, index_period; };
enum { CIR_TRAIN_SP_COMPACT = 1, CIR_TRAIN_CACHED_COMPACT = 2 };
#define CIR_ENDING(n) (((1u << (n)) - 1) << (CIR_TRAIN_SLOTS - (n)))
static const struct cir_train_pattern cir_trains[] CIR_DATA = {
    {CIR_ENDING(1), 0, CIR_TRAIN_SP_COMPACT, 0},
    {CIR_ENDING(2), 0, CIR_TRAIN_SP_COMPACT, 0},
    {CIR_ENDING(3), 0, CIR_TRAIN_SP_COMPACT | CIR_TRAIN_CACHED_COMPACT, 0},
    {CIR_ENDING(4), 0, CIR_TRAIN_SP_COMPACT, 0},
    {CIR_ENDING(5), 0, 0, 0},
    {CIR_ENDING(6), 0, CIR_TRAIN_SP_COMPACT, 0},
    {CIR_ENDING(7), 0, CIR_TRAIN_SP_COMPACT | CIR_TRAIN_CACHED_COMPACT, 0},
    {0x58, 0, CIR_TRAIN_SP_COMPACT, 0}, /* DD.D */
    {0x6c, 0, CIR_TRAIN_SP_COMPACT | CIR_TRAIN_CACHED_COMPACT, 0}, /* DD.DD */
    {0x77, 0, CIR_TRAIN_SP_COMPACT, 0}, /* DDD.DDD */
    {0x6c, 5, CIR_TRAIN_SP_COMPACT | CIR_TRAIN_CACHED_COMPACT, 0}, /* DDIDD */
};
#undef CIR_ENDING
enum {
    CIR_PORT_DMEM = 1u << CIR_DMEM, CIR_PORT_IMEM = 1u << CIR_IMEM_ISSUER,
    CIR_PORT_RAM = 1u << CIR_KSEG1, CIR_PORT_CACHE = 1u << CIR_CACHED,
    CIR_PORT_ISSUERS = CIR_CACHED + 1,
};
#define CIR_SLIDE(n, shift, compact) {((1u << (n)) - 1) << (shift), 0, compact, 0}
static const struct cir_train_pattern cir_ports[] CIR_DATA = {
    CIR_SLIDE(2, 0, CIR_PORT_DMEM | CIR_PORT_IMEM),
    CIR_SLIDE(2, 1, 0), CIR_SLIDE(2, 2, 0),
    CIR_SLIDE(2, 3, CIR_PORT_DMEM | CIR_PORT_RAM),
    CIR_SLIDE(3, 0, CIR_PORT_DMEM | CIR_PORT_IMEM | CIR_PORT_CACHE),
    CIR_SLIDE(3, 1, 0), CIR_SLIDE(3, 2, 0),
    CIR_SLIDE(3, 3, CIR_PORT_DMEM | CIR_PORT_RAM),
    CIR_SLIDE(4, 0, CIR_PORT_DMEM),
    CIR_SLIDE(4, 1, 0), CIR_SLIDE(4, 2, 0),
    CIR_SLIDE(4, 3, CIR_PORT_DMEM | CIR_PORT_IMEM | CIR_PORT_RAM | CIR_PORT_CACHE),
    {0x17, 0, CIR_PORT_DMEM | CIR_PORT_RAM, 0}, /* DDD.D at offsets 0 through 4. */
    {0x5c, 0, CIR_PORT_DMEM | CIR_PORT_IMEM, 0}, /* Same split two instructions later. */
    {0x78, 0, CIR_PORT_DMEM, 1}, /* Four writes to one index. */
    {0x78, 0, CIR_PORT_DMEM, 2}, /* Four writes alternating between two indexes. */
};
#undef CIR_SLIDE
enum {
    CIR_GROUPS = sizeof cir_groups / sizeof *cir_groups,
    CIR_SPACING_GROUPS = sizeof cir_spacing / sizeof *cir_spacing,
    CIR_TRAIN_PATTERNS = sizeof cir_trains / sizeof *cir_trains,
    CIR_TRAIN_FIRST = CIR_GROUPS + CIR_SPACING_GROUPS,
    CIR_PORT_FIRST = CIR_TRAIN_FIRST + 2 * CIR_TRAIN_PATTERNS,
    CIR_PORT_PATTERNS = sizeof cir_ports / sizeof *cir_ports,
    CIR_PORT_GROUPS = CIR_PORT_PATTERNS * CIR_PORT_ISSUERS,
    CIR_PREDECESSOR_FIRST = CIR_PORT_FIRST + CIR_PORT_GROUPS,
    CIR_TOTAL_GROUPS = CIR_PREDECESSOR_FIRST + CIR_PREDECESSOR_GROUPS,
    CIR_ROWS = CIR_PREDECESSOR_GROUPS * CACHES * CIR_PHASES * 2,
};
_Static_assert(CIR_GROUPS * CACHES * CIR_PHASES * 2 <= CIR_ROWS &&
               CIR_SPACING_GROUPS * CACHES * CIR_PHASES * 2 <= CIR_ROWS &&
               CIR_TRAIN_PATTERNS * 2 * CIR_PHASES * 2 <= CIR_ROWS &&
               (CIR_TRAIN_FIRST * CACHES + 2 * CIR_TRAIN_PATTERNS + CIR_PORT_GROUPS +
                CIR_PREDECESSOR_GROUPS * CACHES) * 2 * 2 <= CIR_ROWS,
               "The capture fits all full and compact selections");
_Static_assert(CIR_LAST_PC + CIR_TRAIN_SLOTS * 4 == 0x38, "Train ends before the closing body tap");
_Static_assert(((ACCU_SCRATCH_BASE + CIR_GUARD_OFFSET) & 0x1ff0) > CST_D_INDEX + 16 * CIR_TRAIN_TAGS,
               "The warm store uses a disjoint D-cache index");

struct cir_sample {
    uint32_t origin, phase, entry, index, cold, edge[2], found;
    uint32_t timed[6], inner[2], pre_code[3], post_code[3], marker;
    uint32_t group, data, active, flags, clocks, before[CIR_TAGS], after[CIR_TAGS], store[3];
    uint32_t mixed_before[3], mixed_after[3];
    uint32_t train_before[CIR_TRAIN_TAGS - CIR_TAGS], train_after[CIR_TRAIN_TAGS - CIR_TAGS];
};
struct cir_packet {
    uint32_t magic, version, bytes, complete, flags, selector, runner;
    uint32_t saved_tag[2];
    struct bus before, after;
    uint32_t saved_local[2][CIR_BODY_BYTES / 4];
    struct cir_sample samples[CIR_ROWS];
};
_Static_assert(offsetof(struct cir_sample, origin) == CIR_ORIGIN &&
               offsetof(struct cir_sample, phase) == CIR_PHASE &&
               offsetof(struct cir_sample, entry) == CIR_ENTRY &&
               offsetof(struct cir_sample, index) == CIR_INDEX &&
               offsetof(struct cir_sample, cold) == CIR_COLD &&
               offsetof(struct cir_sample, edge) == CIR_BANK &&
               offsetof(struct cir_sample, found) == CIR_FOUND &&
               offsetof(struct cir_sample, timed) == CIR_TIMED &&
               offsetof(struct cir_sample, inner) == CIR_INNER &&
               offsetof(struct cir_sample, pre_code) == CIR_PRE_CODE &&
               offsetof(struct cir_sample, post_code) == CIR_POST_CODE &&
               offsetof(struct cir_sample, marker) == CIR_RETURN &&
               offsetof(struct cir_sample, train_before) == 49 * sizeof(uint32_t) &&
               offsetof(struct cir_sample, train_before) == CIR_SINK_PRE &&
               offsetof(struct cir_sample, train_after) == CIR_SINK_POST &&
               sizeof(struct cir_packet) <= ACCU_probe_packet_BYTES,
               "CIR1 fixed sampler and capture layout");
extern const uint32_t cir_body[], cir_runner[], cir_store[], cir_mixed[CACHES];
extern const uint32_t cir_train_ops[CIR_TRAIN_SLOTS];

#define CIR_REPORT ((volatile struct cir_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
#define CIR_DATA_WORDS ((volatile uint32_t *)UncachedAddr(ACCU_SCRATCH(cir_guard)))
#define CIR_HIT_WORD ((volatile uint32_t *)ACCU_SCRATCH(cir_guard) + 1)
#define CIR_MI ((volatile const uint32_t *)0xa4300000u)
#define CIR_LOCAL(index) ((volatile uint32_t *)(uintptr_t)((index) ? CIR_IMEM : CST_DMEM))

static CIR_CODE void cir_restore(void)
{
    volatile const struct cir_packet *const p = CIR_REPORT;
    for (unsigned local = 0; local < 2; ++local)
        for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
            CIR_LOCAL(local)[i] = p->saved_local[local][i];
    __asm__ volatile("sync" ::: "memory");
    accu_probe_restore_video();
    set_cop0_tag(p->saved_tag[0], p->saved_tag[1]);
}

static CIR_CODE const struct cir_train_pattern *cir_train_configuration(unsigned group)
{
    if (group >= CIR_PREDECESSOR_FIRST)
        return NULL;
    if (group >= CIR_PORT_FIRST)
        return &cir_ports[(group - CIR_PORT_FIRST) % CIR_PORT_PATTERNS];
    return group < CIR_TRAIN_FIRST ? NULL : &cir_trains[(group - CIR_TRAIN_FIRST) % CIR_TRAIN_PATTERNS];
}

static inline unsigned cir_predecessor_sink(unsigned group)
{
    return (group - CIR_PREDECESSOR_FIRST) % CIR_SINKS;
}

static struct cir_group cir_predecessor_configuration(unsigned group)
{
    const unsigned cell = (group - CIR_PREDECESSOR_FIRST) / CIR_SINKS;
    const unsigned issuer = cir_predecessor_issuers[cell / CIR_PREDECESSOR_GAPS];
    const unsigned gap = cir_predecessor_gaps[cell % CIR_PREDECESSOR_GAPS];
    const unsigned sink = cir_predecessor_sink(group);
    return (struct cir_group){
        .issuer = issuer, .slots = 1, .operation = STORE,
        .store_distance = sink != CIR_NO_STORE ? gap + 1 : 0,
        .compact = gap == 0 || (issuer == CIR_DMEM && gap == 2),
        .pc = CIR_POST_PC + gap * 4,
    };
}

static CIR_CODE struct cir_group cir_configuration(unsigned group)
{
    if (group >= CIR_PREDECESSOR_FIRST)
        return cir_predecessor_configuration(group);
    const struct cir_train_pattern *const train = cir_train_configuration(group);
    if (!train)
        return group < CIR_GROUPS ? cir_groups[group] : cir_spacing[group - CIR_GROUPS];
    if (group >= CIR_PORT_FIRST) {
        const unsigned issuer = (group - CIR_PORT_FIRST) / CIR_PORT_PATTERNS;
        return (struct cir_group){
            .issuer = issuer,
            .slots = train->index_period ? train->index_period : __builtin_popcount(train->d_slots),
            .operation = STORE,
            .compact = (train->compact_issuers & (1u << issuer)) != 0,
            .row = issuer == CIR_KSEG1 ? CIR_SAME_ROW : 0,
        };
    }
    const bool cached = group >= CIR_TRAIN_FIRST + CIR_TRAIN_PATTERNS;
    return (struct cir_group){
        .issuer = cached ? CIR_CACHED : CIR_DMEM,
        .slots = __builtin_popcount(train->d_slots),
        .operation = train->i_slot ? CIR_MIXED : STORE,
        .compact = (train->compact_issuers & (cached ? CIR_TRAIN_CACHED_COMPACT : CIR_TRAIN_SP_COMPACT)) != 0,
    };
}

static void cir_patch_train(uint32_t *ops, const struct cir_train_pattern *pattern)
{
    unsigned tag = 0;
    for (unsigned slot = 0; slot < CIR_TRAIN_SLOTS; ++slot)
        if (pattern->d_slots & (1u << slot)) {
            ops[slot] = cir_train_ops[tag++];
            if (tag == pattern->index_period)
                tag = 0;
        }
    if (pattern->i_slot)
        ops[pattern->i_slot - 1] = cir_mixed[1];
}

static CIR_CODE void cir_arm(volatile struct cir_sample *s, uint32_t origin, unsigned group,
                             unsigned phase, bool data, bool active)
{
    const struct cir_group g = cir_configuration(group);
    const struct cir_train_pattern *const train = cir_train_configuration(group);
    const bool predecessor = group >= CIR_PREDECESSOR_FIRST;
    const unsigned sink = predecessor ? cir_predecessor_sink(group) : CIR_RAM_STORE;
    const unsigned tags = train ? CIR_TRAIN_TAGS : CIR_TAGS;
    const bool local = g.issuer <= CIR_IMEM_ISSUER;
    const bool cached = g.issuer == CIR_CACHED;
    const bool current = g.fill >= CIR_HOT_CURRENT;
    const bool mixed = g.operation == CIR_MIXED;
    const unsigned step = data ? 16 : 32;
    const uintptr_t index = (g.alias ? 0xa0000000u : 0x80000000u) + (data ? CST_D_INDEX : CST_I_INDEX);
    const unsigned opposite_step = data ? 32 : 16;
    const uintptr_t opposite = 0x80000000u + (data ? CST_I_INDEX : CST_D_INDEX);
    const uint32_t seed = g.operation == INVALIDATE && !data ? SEED_TAG | 0x80 : SEED_TAG;
    const unsigned pc = g.pc ? g.pc : current ? CIR_FIRST_PC : CIR_LAST_PC;
    const unsigned body_offset = g.row == CIR_CROSS_ROW ? CIR_ROW_EDGE_OFFSET :
                                 g.row == CIR_SAME_ROW ? CIR_ROW_SAME_OFFSET : CIR_BODY_OFFSET;
    void *const body = (void *)(uintptr_t)(ACCU_SCRATCH_BASE + body_offset);
    uint32_t image[CIR_BODY_BYTES / 4];
    uint32_t flags = 0;
    memcpy(image, cir_body, sizeof image);
    if (predecessor) {
        /* Keep the old gap-zero SW at 0x28. Every later slot uses
           the same CACHE-independent ALU word when it is a sham.
           The Count tap follows all four possible CACHE positions. */
        const uint32_t sw_sham = image[CIR_STORE_PC / 4];
        const uint32_t tag_sham = image[CIR_LAST_PC / 4];
        image[CIR_FIXED_CLOSE_PC / 4] = image[0x38 / 4];
        image[0x38 / 4] = image[0x3c / 4] = tag_sham;
        image[0x20 / 4] = image[0x24 / 4] = image[CIR_FIXED_STORE_PC / 4] = sw_sham;
    } else if (g.pc == CIR_POST_PC) {
        const uint32_t store_sham = image[CIR_STORE_PC / 4];
        for (unsigned slot = 1; slot <= 3; ++slot)
            image[CIR_POST_PC / 4 - slot] = store_sham;
        image[CIR_POST_PC / 4 - 5] = store_sham;
    }
    if (g.store_distance)
        image[pc / 4 - g.store_distance] = cir_store[0];
    if (active) {
        uint32_t *const ops = image + pc / 4;
        if (train) {
            cir_patch_train(ops, train);
        } else if (g.slots > 1) {
            const unsigned spacing = g.operation == CIR_SPACED ? 2 : 1;
            for (unsigned i = 0; i < g.slots; ++i)
                ops[i * spacing] = cst_train_ops[data][i];
        } else {
            *ops = cst_operations[data][g.operation == INVALIDATE ? INVALIDATE : STORE];
            if (mixed)
                ops[1] = cir_mixed[data];
        }
    }
    if (local) {
        for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
            CIR_LOCAL(g.issuer)[i] = image[i];
    } else {
        accu_install_code(body, image, sizeof image);
    }
    if (g.row) {
        void *const row_guard = (void *)((uintptr_t)body - 16);
        data_cache_hit_writeback_invalidate(row_guard, 16);
        ((volatile uint32_t *)UncachedAddr(row_guard))[3] = CIR_ROW_SENTINEL;
    }
    s->origin = origin;
    s->phase = phase;
    s->entry = local ? (uintptr_t)CIR_LOCAL(g.issuer) : cached ? (uintptr_t)body :
                    (uintptr_t)UncachedAddr(body);
    s->index = index;
    s->cold = (g.fill == CIR_COLD_NEXT || g.fill == CIR_COLD_CURRENT) |
              (g.row ? CIR_ROW_PREPARE : 0);
    s->group = group;
    s->data = data;
    s->active = active;
    s->clocks = 0;
    for (unsigned i = 0; i < 3; ++i)
        s->pre_code[i] = s->post_code[i] = 0;
    if (sink == CIR_HIT_STORE)
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cir_guard), 16);
    CIR_DATA_WORDS[0] = CIR_GUARD;
    CIR_DATA_WORDS[1] = CIR_UNWRITTEN;
    CIR_DATA_WORDS[2] = CIR_GUARD;
    for (unsigned i = 0; i < sizeof s->train_before / sizeof s->train_before[0]; ++i)
        s->train_before[i] = s->train_after[i] = 0;
    for (unsigned i = 0; i < tags; ++i) {
        const uint32_t tag = i == 0 || i > g.slots ? GUARD_TAG : seed;
        seed_tag(index - step + i * step, tag, data);
    }
    for (unsigned i = 0; i < tags; ++i) {
        const uint32_t tag = i == 0 || i > g.slots ? GUARD_TAG : seed;
        const uint32_t observed = read_tag(index - step + i * step, data);
        if (i < CIR_TAGS)
            s->before[i] = observed;
        else
            s->train_before[i - CIR_TAGS] = observed;
        if ((observed & TAG_MASK) != tag)
            flags |= BAD_INITIAL;
    }
    if (mixed) {
        for (unsigned i = 0; i < 3; ++i) {
            const uintptr_t address = opposite - opposite_step + i * opposite_step;
            const uint32_t tag = i == 1 ? SEED_TAG : GUARD_TAG;
            seed_tag(address, tag, !data);
            s->mixed_before[i] = read_tag(address, !data);
            if ((s->mixed_before[i] & TAG_MASK) != tag)
                flags |= BAD_INITIAL;
        }
    } else {
        for (unsigned i = 0; i < 3; ++i)
            s->mixed_before[i] = s->mixed_after[i] = 0;
    }
    const uintptr_t destination = sink == CIR_HIT_STORE ? (uintptr_t)CIR_HIT_WORD :
                                  sink == CIR_MI_STORE ? (uintptr_t)&CIR_MI[3] : (uintptr_t)(CIR_DATA_WORDS + 1);
    const uint32_t value = sink == CIR_MI_STORE ? 0 : CIR_WRITTEN;
    if (predecessor) {
        s->mixed_before[0] = destination;
        s->mixed_before[1] = value;
        s->mixed_before[2] = CIR_MI[3];
        s->train_before[1] = CIR_MI[2];
        s->train_before[2] = CIR_MI[0];
    }
    __asm__ volatile("sync" ::: "memory");
    void (*const run)(volatile struct cir_sample *, uintptr_t, uint32_t) =
        (void *)UncachedAddr(ACCU_SCRATCH(cir_runner));
    run(s, destination, value);

    /* These checks are outside both Count windows. The code tags were
       read in the runner so C can't fill a line before our observation. */
    for (unsigned i = 0; i < tags; ++i) {
        const bool guard = i == 0 || i > g.slots;
        const uint32_t want = guard ? GUARD_TAG : active && g.operation != INVALIDATE ? STORE_TAG : seed;
        const bool invalidated = !guard && active && g.operation == INVALIDATE;
        const uint32_t observed = read_tag(index - step + i * step, data);
        if (i < CIR_TAGS)
            s->after[i] = observed;
        else
            s->train_after[i - CIR_TAGS] = observed;
        if (invalidated ? (observed & TAG_STATE) != 0 : (observed & TAG_MASK) != want)
            flags |= BAD_TAG;
    }
    if (mixed)
        for (unsigned i = 0; i < 3; ++i) {
            const uint32_t tag = i == 1 ? (active ? STORE_TAG : SEED_TAG) : GUARD_TAG;
            s->mixed_after[i] = read_tag(opposite - opposite_step + i * opposite_step, !data);
            if ((s->mixed_after[i] & TAG_MASK) != tag)
                flags |= BAD_TAG;
        }
    if (cached) {
        const uint32_t tag = ((s->entry & 0x1fffffff) >> 4 & 0x0fffff00u) | 0x80;
        if ((s->pre_code[0] & TAG_MASK) != tag ||
            (s->cold ? (s->pre_code[1] & 0x80) != 0 : (s->pre_code[1] & TAG_MASK) != tag) ||
            (s->post_code[0] & TAG_MASK) != tag || (s->post_code[1] & TAG_MASK) != tag ||
            (s->pre_code[2] & TAG_MASK) != tag || (s->post_code[2] & TAG_MASK) != tag)
            flags |= BAD_CACHE;
    }
    volatile const uint32_t *const installed = UncachedAddr((void *)s->entry);
    for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
        if (installed[i] != image[i])
            flags |= BAD_BODY;
    if (s->marker != CIR_MARKER)
        flags |= BAD_BODY;
    if (g.row && (s->pre_code[1] != CIR_ROW_SENTINEL || installed[-1] != CIR_ROW_SENTINEL))
        flags |= CIR_BAD_DATA;
    for (unsigned i = 0; i < 3; ++i)
        s->store[i] = CIR_DATA_WORDS[i];
    if (s->store[0] != CIR_GUARD || s->store[2] != CIR_GUARD ||
        s->store[1] != (sink == CIR_RAM_STORE && g.store_distance ? CIR_WRITTEN : CIR_UNWRITTEN))
        flags |= CIR_BAD_DATA;
    if (predecessor) {
        s->mixed_after[2] = CIR_MI[3];
        s->train_after[1] = CIR_MI[2];
        s->train_after[2] = CIR_MI[0];
        if (s->mixed_before[2] != s->mixed_after[2] ||
            s->train_before[1] != s->train_after[1] || s->train_before[2] != s->train_after[2])
            flags |= CIR_BAD_DATA;
    }
    if (sink == CIR_HIT_STORE) {
        /* Index Load Tag returns PState 11 for either valid D-cache
           state (VR4300 User's Manual, Figure 5-18). The load-only
           warmup and backing/dirty-drain checks establish the store. */
        const uint32_t tag = ((destination & 0x1ffff000) >> 4) | 0xc0;
        if ((s->train_before[0] & TAG_MASK) != tag || (s->train_after[0] & TAG_MASK) != tag)
            flags |= BAD_CACHE;
        s->mixed_after[0] = *CIR_HIT_WORD;
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cir_guard), 16);
        s->mixed_after[1] = CIR_DATA_WORDS[1];
        if (s->mixed_after[0] != CIR_WRITTEN || s->mixed_after[1] != CIR_WRITTEN ||
            CIR_DATA_WORDS[0] != CIR_GUARD || CIR_DATA_WORDS[2] != CIR_GUARD)
            flags |= CIR_BAD_DATA;
    }
    uint32_t clocks;
    const volatile uint32_t *const t = s->timed;
    if (!accu_count_phase_cycles(t, &clocks) ||
        2 * ((t[2] - origin) % 3) + t[1] - t[0] - 1 != phase ||
        t[3] - t[2] <= s->inner[1] - t[2] ||
        s->inner[1] - t[2] <= s->inner[0] - t[2]) {
        flags |= BAD_TIMING;
    } else {
        s->clocks = clocks;
    }
    if (!s->found || s->edge[1] - s->edge[0] > 96 ||
        t[2] - s->edge[1] < 192 || t[2] - s->edge[0] > 320 ||
        t[5] - s->edge[0] > 1600)
        flags |= CIR_BAD_BANK;
    s->flags = flags;
}

static unsigned cir_spacing_excess(struct cir_group g, bool data)
{
    if (g.issuer == CIR_KSEG1)
        return 6 * g.slots;
    if (g.issuer == CIR_CACHED)
        return (data ? 5 : 6) * g.slots;
    if (g.store_distance == 1)
        return 0;
    /* An adjacent SP D pair adds three more clocks than the spaced
       pair. The isolated operations and spaced pair add three each. */
    if (data)
        return 3 * g.slots + (g.slots == 2 && g.operation != CIR_SPACED ? 3 : 0);
    return 6 * g.slots;
}

static unsigned cir_train_excess(struct cir_group g, const struct cir_train_pattern *train)
{
    const unsigned i_excess = train->i_slot ? 6 : 0;
    const unsigned writes = __builtin_popcount(train->d_slots);
    if (g.issuer == CIR_KSEG1)
        return 6 * writes;
    if (g.issuer == CIR_CACHED)
        return 5 * writes + i_excess;

    /* Each disjoint adjacent D pair within a run adds three clocks
       over the isolated D costs. An ALU or I slot splits the run. */
    unsigned pairs = 0;
    for (unsigned slots = train->d_slots; slots; slots >>= 1)
        if ((slots & 3) == 3) {
            ++pairs;
            slots >>= 1;
        }
    return 3 * (writes + pairs) + i_excess;
}

static CIR_CODE void cir_grade(volatile struct cir_packet *p, struct accu_result *result)
{
    static const uint16_t sp_sham[] CIR_DATA = {572, 571, 573};
    static const uint16_t uncached_sham[] CIR_DATA = {630, 632, 631};
    /* Require the sham's service at each physical residue as well as
       the active excess. A common timing shift cannot cancel here. */
    for (unsigned i = 0; i < p->complete; ++i) {
        volatile struct cir_sample *const s = &p->samples[i];
        const struct cir_group g = cir_configuration(s->group);
        const struct cir_train_pattern *const train = cir_train_configuration(s->group);
        const unsigned residue = s->phase % 3;
        const bool fixed = s->group >= CIR_PREDECESSOR_FIRST;
        const bool ram_predecessor = fixed
            ? g.issuer <= CIR_IMEM_ISSUER && cir_predecessor_sink(s->group) == CIR_RAM_STORE
            : g.store_distance != 0;
        unsigned sham;
        if (g.issuer == CIR_CACHED)
            sham = s->cold ? 65 + (residue == 0) : 22;
        else if (g.issuer == CIR_KSEG1)
            sham = uncached_sham[residue] + (g.row == CIR_CROSS_ROW ? 9 : 0);
        else
            sham = sp_sham[residue] + (ram_predecessor ? 18 : 0);
        /* In SP code only, the immediately adjacent RDRAM SW covers
           the otherwise visible tag recovery. MI_MASK and D hits
           leave the same timing as the matched register sham. */
        const unsigned fixed_excess = ram_predecessor && g.store_distance == 1 ? 0 :
                                      !s->data ? 6 : g.issuer == CIR_CACHED ? 5 : 3;
        const unsigned excess = train ? cir_train_excess(g, train) :
                                fixed ? fixed_excess : s->group < CIR_GROUPS ? g.added[s->data] :
                                cir_spacing_excess(g, s->data);
        const unsigned expected = sham + (s->active ? excess : 0);
        accu_timing_check(result, (int32_t)s->clocks, expected, expected);
        if (s->clocks != expected) {
            s->flags |= BAD_TIMING;
            p->flags |= BAD_TIMING;
        }
    }
}

static CIR_CODE void cir_grade_legacy(volatile struct packet *p, struct accu_result *result)
{
    /* CST1 selector 0 brackets each CACHE with the same loop control.
       Score the short DMEM arms and their matched shams. The long
       observation crosses refresh opportunities. */
    static const unsigned added[CACHES][OPS] CIR_DATA = {{0, 6, 3}, {0, 3, 3}};
    for (unsigned visit = 0; visit < VISITS; ++visit)
        for (unsigned data = 0; data < CACHES; ++data)
            for (unsigned size = 0; size < 2; ++size) {
                volatile struct sample *const samples = p->samples[visit][0][data][size];
                const int32_t sham = samples[SHAM].close - samples[SHAM].open;
                for (unsigned op = 0; op < OPS; ++op) {
                    volatile struct sample *const s = &samples[op];
                    const int32_t span = s->close - s->open;
                    const int32_t clocks = op == SHAM ? 30 + 90 * lengths[size] : added[data][op] * lengths[size];
                    const int32_t value = op == SHAM ? span : span - sham;
                    const int32_t lo = clocks / 2 - 2, hi = (clocks + 1) / 2 + 2;
                    accu_timing_check(result, value, lo, hi);
                    if (!accu_timing_in_range(value, lo, hi)) {
                        s->flags |= BAD_TIMING;
                        p->flags |= BAD_TIMING;
                    }
                }
            }
}

static bool cir_legacy_predecessor(struct cir_group g)
{
    return g.store_distance ||
           (g.issuer <= CIR_IMEM_ISSUER && g.slots == 1 && g.operation == STORE &&
            !g.alias && (g.pc == 0 || g.pc == CIR_POST_PC));
}

static bool cir_selected_issuer(unsigned id, unsigned issuer)
{
    if (id == CIR_CACHED_ID)
        return issuer == CIR_CACHED;
    if (id == CIR_RAM_ID)
        return issuer == CIR_KSEG1;
    return issuer <= CIR_IMEM_ISSUER;
}

static CIR_CODE void cir_run(struct accu_result *result, unsigned id)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    volatile struct cir_packet *const p = CIR_REPORT;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof *p);
    memset((void *)p, 0, offsetof(struct cir_packet, samples));
    p->magic = CIR_MAGIC;
    p->bytes = sizeof(struct cir_sample);
    p->selector = accu_test_argument();
    const bool companion = id == CIR_PREDECESSOR_ID;
    const bool compact = p->selector == 0 || p->selector == ACCU_RECIPROCAL_COMPACT;
    const bool spacing = p->selector == CIR_SPACING_FORWARD || p->selector == CIR_SPACING_REVERSE;
    const bool train = p->selector == CIR_TRAIN_FORWARD || p->selector == CIR_TRAIN_REVERSE;
    const bool port = p->selector == CIR_PORT_FORWARD || p->selector == CIR_PORT_REVERSE;
    p->version = companion ? 5 : compact || port ? 4 : train ? 3 : spacing ? 2 : 1;
    p->runner = (uintptr_t)ACCU_SCRATCH(cir_runner);
    if ((sp[4] & 0xd) != 1 || sp[5] || sp[6]) {
        p->flags = BAD_DEVICE;
    } else {
        uint32_t lo, hi, origin;
        __asm__ volatile("mfc0 %0,$28; mfc0 %1,$29; nop; nop" : "=r"(lo), "=r"(hi));
        p->saved_tag[0] = lo;
        p->saved_tag[1] = hi;
        for (unsigned local = 0; local < 2; ++local)
            for (unsigned i = 0; i < CIR_BODY_BYTES / 4; ++i)
                p->saved_local[local][i] = CIR_LOCAL(local)[i];
        accu_probe_save_video();
        accu_on_cleanup(cir_restore);
        if (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&origin)) {
            p->flags = BAD_DEVICE;
        } else {
            p->before = observe_bus();
            if (!quiet(p->before) || (p->before.ri & ~TRAIN_RI_BANK) != TRAIN_RI_PROGRAM) {
                p->flags = BAD_DEVICE;
            } else {
                C0_WRITE_STATUS(C0_STATUS() & ~1u);
                data_cache_hit_writeback_invalidate(ACCU_SCRATCH(cir_guard), 16);
                accu_install_code(ACCU_SCRATCH(cir_runner), cir_runner, CIR_RUN_BYTES);
                const bool reverse = p->selector == ACCU_RECIPROCAL_REVERSE ||
                                     p->selector == CIR_SPACING_REVERSE || p->selector == CIR_TRAIN_REVERSE ||
                                     p->selector == CIR_PORT_REVERSE;
                unsigned first = 0, last = CIR_GROUPS;
                if (companion) {
                    first = compact || spacing ? 0 : CIR_PREDECESSOR_FIRST;
                    last = spacing ? CIR_TRAIN_FIRST : CIR_TOTAL_GROUPS;
                } else if (compact || port) {
                    first = compact ? 0 : CIR_PORT_FIRST;
                    last = CIR_PREDECESSOR_FIRST;
                } else if (train) {
                    first = CIR_TRAIN_FIRST;
                    last = CIR_PORT_FIRST;
                } else if (spacing) {
                    first = CIR_GROUPS;
                    last = CIR_TRAIN_FIRST;
                }
                for (unsigned g = first; g < last; ++g) {
                    const unsigned group = reverse ? last - 1 - (g - first) : g;
                    const struct cir_group config = cir_configuration(group);
                    if (compact && !config.compact)
                        continue;
                    if (companion && group < CIR_PREDECESSOR_FIRST && !cir_legacy_predecessor(config))
                        continue;
                    if (!companion && (compact || id != CIR_ID) &&
                        (config.store_distance || !cir_selected_issuer(id, config.issuer)))
                        continue;
                    const unsigned count = compact ? 2 : CIR_PHASES;
                    for (unsigned i = 0; i < CACHES * count * 2; ++i) {
                        const unsigned cell = reverse ? CACHES * count * 2 - 1 - i : i;
                        const unsigned phase = cell / 2 % count * (compact && group < CIR_PREDECESSOR_FIRST ? 3 : 1);
                        const bool data = cell / (2 * count);
                        if (((group >= CIR_TRAIN_FIRST && group < CIR_PREDECESSOR_FIRST) ||
                             config.slots == 2) && !data)
                            continue;
                        volatile struct cir_sample *const s = &p->samples[p->complete];
                        cir_arm(s, origin, group, phase, data, cell % 2);
                        p->flags |= s->flags;
                        ++p->complete;
                    }
                }
                if (!p->complete)
                    p->flags |= BAD_DEVICE;
                p->after = observe_bus();
                if (!quiet(p->after) || ((p->before.ri ^ p->after.ri) & ~TRAIN_RI_BANK))
                    p->flags |= BAD_DEVICE;
            }
        }
    }
    accu_exact(result, p->flags, 0);
    if (!p->flags)
        cir_grade(p, result);
    if (p->version < 3) {
        /* Keep the existing CIR1 wire strides for the legacy selectors.
           The longer tag bands are only present in version 3. */
        p->bytes = offsetof(struct cir_sample, train_before);
        unsigned char *out = (void *)p->samples;
        for (unsigned i = 0; i < p->complete; ++i, out += p->bytes)
            memmove(out, (const void *)&p->samples[i], p->bytes);
    }
    accu_probe_capture(id, (const void *)p, offsetof(struct cir_packet, samples) + p->complete * p->bytes);
}

static CIR_CODE void cir_test(struct accu_result *result)
{
    cir_run(result, CIR_ID);
}

static CIR_CODE void cir_predecessor_test(struct accu_result *result)
{
    cir_run(result, CIR_PREDECESSOR_ID);
}

static CIR_CODE void cir_cached_test(struct accu_result *result)
{
    cir_run(result, CIR_CACHED_ID);
}

static CIR_CODE void cir_ram_test(struct accu_result *result)
{
    cir_run(result, CIR_RAM_ID);
}

static const struct accu_parameter_range cir_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Recovery matrix, reverse and compact"},
    {CIR_SPACING_FORWARD, CIR_SPACING_REVERSE, 1, "Grant spacing, forward and reverse"},
    {CIR_TRAIN_FORWARD, CIR_TRAIN_REVERSE, 1, "D-tag trains, forward and reverse"},
    {CIR_PORT_FORWARD, CIR_PORT_REVERSE, 1, "D-tag position and index sequences, forward and reverse"},
};
static const struct accu_parameters cir_parameters = {
    .ranges = cir_ranges, .range_count = sizeof cir_ranges / sizeof *cir_ranges,
};
const struct accu_test_meta accu_meta_4074 = {.parameters = &cir_parameters};
const struct accu_test_meta accu_meta_4076 = {.parameters = &cir_parameters};

static const struct accu_parameter_range cir_ram_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_COMPACT, 1, "Recovery matrix, reverse and compact"},
    {CIR_SPACING_FORWARD, CIR_SPACING_REVERSE, 1, "Grant spacing, forward and reverse"},
    {CIR_PORT_FORWARD, CIR_PORT_REVERSE, 1, "D-tag position and index sequences, forward and reverse"},
};
static const struct accu_parameters cir_ram_parameters = {
    .ranges = cir_ram_ranges, .range_count = sizeof cir_ram_ranges / sizeof *cir_ram_ranges,
};
const struct accu_test_meta accu_meta_4077 = {.parameters = &cir_ram_parameters};

static const struct accu_parameter_range cir_predecessor_ranges[] = {
    {ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "Fixed store predecessor, forward and reverse"},
    {ACCU_RECIPROCAL_COMPACT, ACCU_RECIPROCAL_COMPACT, 1, "Compact fixed and legacy predecessors"},
    {CIR_SPACING_FORWARD, CIR_SPACING_REVERSE, 1, "Legacy SW predecessors, forward and reverse"},
};
static const struct accu_parameters cir_predecessor_parameters = {
    .ranges = cir_predecessor_ranges, .range_count = sizeof cir_predecessor_ranges / sizeof *cir_predecessor_ranges,
};
const struct accu_test_meta accu_meta_4075 = {.parameters = &cir_predecessor_parameters};
