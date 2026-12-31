#include "sp_dram_register_return_layout.h"

bool accu_rdp_entry_phase(uint32_t *origin);

enum {
    MRG_FORWARD = 2, MRG_REVERSE = 3, MRG_MAGIC = 0x4d524731,
    MRG_CACHED_CODE = MIX_GATE_LAUNCH + 0x2c0, MRG_PLAN = PLAN_ADDR,
    MRG_PHASES = 6, MRG_ISSUERS = 3, MRG_GAPS = 4,
    MRG_MANUFACTURER_ADDR = TYPE_ADDR + 36,
};
enum { MRG_MODE, MRG_TYPE, MRG_MANUFACTURER, MRG_LOCAL, MRG_SHAM, MRG_LOCAL_FREE, MRG_SHAM_FREE, MRG_ARMS };
enum { MRG_WORD, MRG_BYTE, MRG_HALF, MRG_UWORD };

struct mrg_shape {
    unsigned gate_gap, pair_gap, reads, width;
    uint32_t local;
    bool gated;
};

extern const uint32_t mrg_image[], mrg_ops[], mrg_set_first[], mrg_set_second[];
extern const uint32_t mrg_lw_first[], mrg_lw_second[], mrg_clear_first[], mrg_clear_second[];
extern const uint32_t mrg_phase_launch[];

struct mrg_stamp {
    uint32_t open[3], first[2], second[2], ordered, values[2], mi, guard, release[2];
};
struct mrg_plan {
    uint32_t target, sham, set, clear;
    struct mrg_stamp stamp;
    uint32_t lower_guard, local, upper_guard;
    uint32_t high[2];
};
struct mrg_row {
    uint32_t issuer, phase, gap, arm, target, outer_lo, outer_hi;
    struct edge edge;
    struct mrg_stamp stamp;
    uint32_t after_local, mi_before, mi_after, flags;
    uint32_t high[2];
};
struct mrg_report {
    uint32_t magic, version, profile, flags, expected, visits, origin, origin_known;
    uint32_t reference[3], final[3];
    struct state before, after;
    uint32_t closed_type;
    struct mrg_row rows[];
};
struct mrg_edge {
    struct edge bank;
    uint32_t entry, origin, phase;
};

static volatile struct mrg_plan *const mrg_plan = (void *)MRG_PLAN;

_Static_assert(offsetof(struct mrg_plan, stamp.open) == MRG_OPEN &&
               offsetof(struct mrg_plan, stamp.guard) == MRG_GUARD &&
               offsetof(struct mrg_plan, stamp.release) == MRG_RELEASE &&
               offsetof(struct mrg_plan, high) == MRG_HIGH &&
               offsetof(struct mrg_report, rows) == 188 && sizeof(struct mrg_row) == 124 &&
               offsetof(struct mrg_edge, entry) == MRG_LAUNCH_ENTRY &&
               offsetof(struct mrg_edge, origin) == MRG_LAUNCH_ORIGIN &&
               offsetof(struct mrg_edge, phase) == MRG_LAUNCH_PHASE &&
               MRG_PLAN + sizeof(struct mrg_plan) < DMEM_CODE - 4 &&
               IMEM_CODE + MRG_CODE_BYTES < 0xa4002000 &&
               MIX_GATE_LAUNCH + MIX_GATE_LAUNCH_BYTES + sizeof(struct mrg_edge) <= MRG_PHASE_CODE &&
               MRG_PHASE_CODE + MRG_PHASE_CODE_BYTES < MRG_CACHED_CODE - 4 &&
               MRG_CACHED_CODE + MRG_CODE_BYTES + 4 <= MIX_GATE_LAUNCH + ACCU_semantic_code_BYTES,
               "MRG1 guards, plan and copied images are disjoint");
_Static_assert(sizeof(struct mrg_report) + MRG_PHASES * MRG_ISSUERS * MRG_GAPS * MRG_ARMS *
               sizeof(struct mrg_row) + sizeof(struct report) <= ACCU_probe_packet_BYTES,
               "MRG1 sweep fits the shared capture packet");

static bool mrg_data_valid(const volatile struct mrg_row *r, struct mrg_shape shape, uint32_t expected)
{
    if (r->after_local != shape.local)
        return false;
    for (unsigned slot = 0; slot < 2; ++slot) {
        const bool read = shape.reads & (1u << slot);
        const uint32_t mask = read && r->target == MODE_ADDR ? ~0x00c0c0c0u : UINT32_MAX;
        const uint32_t high = read && shape.width == MRG_WORD && (expected >> 31) ? UINT32_MAX : 0;
        if (((r->stamp.values[slot] ^ (read ? expected : LOCAL_WORD)) & mask) || r->high[slot] != high)
            return false;
    }
    return true;
}

__attribute__((section(".text.accu64.after_scopes.final.8.sp_dram_register_return")))
static unsigned mrg_visit(volatile struct mrg_row *r, uintptr_t entry, struct mrg_shape shape,
                          uint32_t origin, uint32_t active_mi, uint32_t expected,
                          uint32_t initial_ri)
{
    uint32_t image[MRG_CODE_BYTES / 4];
    memcpy(image, mrg_image, sizeof image);
    if (shape.gated) {
        image[(mrg_set_first - mrg_image) + 6 - shape.gate_gap] = mrg_ops[0];
        image[(mrg_set_second - mrg_image) + 6 - shape.gate_gap] = mrg_ops[0];
        image[mrg_clear_first - mrg_image] = mrg_ops[1];
        image[mrg_clear_second - mrg_image] = mrg_ops[1];
    }
    if (shape.reads & 1)
        image[mrg_lw_first - mrg_image] = mrg_ops[2 + shape.width];
    if (shape.reads & 2)
        image[mrg_lw_second - mrg_image] = mrg_ops[2 + shape.width];
    if (shape.pair_gap) {
        const size_t slot = mrg_set_second - mrg_image;
        const size_t tail_words = MRG_CODE_BYTES / 4 - slot - shape.pair_gap;
        memmove(image + slot + shape.pair_gap, image + slot, tail_words * sizeof *image);
        memset(image + slot, 0, shape.pair_gap * sizeof *image);
    }

    volatile uint32_t *const code = UncachedAddr((void *)entry);
    if (entry == MRG_CACHED_CODE)
        accu_install_code((void *)entry, image, sizeof image);
    else
        for (unsigned i = 0; i < MRG_CODE_BYTES / 4; ++i)
            code[i] = image[i];
    code[-1] = code[MRG_CODE_BYTES / 4] = WORD_GUARD;
    mrg_plan->target = r->target;
    mrg_plan->sham = LOCAL_WORD;
    mrg_plan->set = active_mi | SET_UPPER;
    mrg_plan->clear = active_mi | CLR_UPPER;
    mrg_plan->local = shape.local;
    mrg_plan->lower_guard = mrg_plan->upper_guard = WORD_GUARD;
    mrg_plan->stamp.guard = 0;
    enum { LEAD = 384 };
    volatile struct mrg_edge *const launch_edge = (volatile void *)edge;
    *launch_edge = (struct mrg_edge){.bank.lead = LEAD, .entry = entry, .origin = origin, .phase = r->phase};

    typedef void (*mrg_launch)(volatile struct mrg_plan *, unsigned, uintptr_t, volatile struct edge *);
    r->mi_before = mi[0];
    r->outer_lo = TICKS_READ();
    ((mrg_launch)MIX_GATE_LAUNCH)(mrg_plan, 1, MRG_PHASE_CODE, edge);
    r->outer_hi = TICKS_READ();
    r->edge = *edge;
    r->mi_after = mi[0];
    r->after_local = mrg_plan->local;
    /* SP DMEM supports only explicit 32-bit CPU transactions. */
    volatile const uint32_t *const from = (const volatile void *)&mrg_plan->stamp;
    volatile uint32_t *const to = (volatile void *)&r->stamp;
    for (unsigned i = 0; i < sizeof r->stamp / 4; ++i)
        to[i] = from[i];
    r->high[0] = mrg_plan->high[0];
    r->high[1] = mrg_plan->high[1];

    unsigned flags = 0;
    if (r->stamp.guard != MRG_GUARD_VALUE || code[-1] != WORD_GUARD ||
        code[MRG_CODE_BYTES / 4] != WORD_GUARD || mrg_plan->lower_guard != WORD_GUARD ||
        mrg_plan->upper_guard != WORD_GUARD)
        flags |= BAD_GUARD;
    for (unsigned i = 0; i < MRG_CODE_BYTES / 4; ++i)
        if (code[i] != image[i])
            flags |= BAD_GUARD;
    if (r->mi_before != active_mi || r->stamp.mi != active_mi || r->mi_after != active_mi)
        flags |= BAD_GATE;
    const uint32_t start = r->stamp.open[2];
    if (!(r->edge.bank & REFRESH_BANK) || (r->edge.bank ^ initial_ri) & ~REFRESH_BANK ||
        r->edge.hi - r->edge.lo > 64 || start - r->edge.hi - LEAD > 512)
        flags |= BAD_SETUP;
    const uint32_t release_span = r->stamp.release[1] - r->stamp.release[0];
    if (release_span < 1 || release_span > 2 ||
        (2 * ((r->stamp.release[0] - origin) % 3) + release_span - 1) % 6 != r->phase)
        flags |= BAD_SETUP;
    if (!mrg_data_valid(r, shape, expected))
        flags |= BAD_DATA;
    if (r->stamp.first[0] == start || r->stamp.first[0] - start >= r->stamp.second[0] - start ||
        r->stamp.second[0] - start >= r->stamp.ordered - start ||
        r->stamp.ordered - start >= r->outer_hi - start || r->outer_hi - r->outer_lo > 32000)
        flags |= BAD_TIMING;
    return flags;
}

__attribute__((section(".text.accu64.after_scopes.final.8.sp_dram_register_return")))
static bool mrg_manufacturer(uint32_t *manufacturer, uint32_t active_mi)
{
    struct visit sample;
    if (capture(&sample, DMEM_CODE, MODE_GAP, MRG_MANUFACTURER_ADDR, 384, active_mi))
        return false;
    *manufacturer = sample.t.value;
    return *manufacturer && *manufacturer != UINT32_MAX;
}

static const uintptr_t mrg_entries[] = {DMEM_CODE, IMEM_CODE, MRG_CACHED_CODE};

__attribute__((section(".text.accu64.after_scopes.final.8.sp_dram_register_return")))
static bool mrg_prepare(volatile struct mrg_report *p, unsigned magic, unsigned profile, unsigned expected,
                        uint32_t active_mi, uint32_t type, uint32_t mode)
{
    accu_probe_clear_buffers(CachedAddr((void *)p), sizeof *p + expected * sizeof p->rows[0]);
    p->magic = magic;
    p->version = 3;
    p->profile = profile;
    p->expected = expected;
    p->before = devices();

    uint32_t manufacturer;
    p->reference[MRG_MODE] = mode;
    p->reference[MRG_TYPE] = type;
    if (!mrg_manufacturer(&manufacturer, active_mi)) {
        p->flags = BAD_SETUP;
        return false;
    }
    p->reference[MRG_MANUFACTURER] = manufacturer;
    uint32_t origin = 0;
    p->origin_known = accu_rdp_entry_phase(&origin);
    p->origin = origin;
    accu_install_code((void *)MRG_PHASE_CODE, mrg_phase_launch, MRG_PHASE_CODE_BYTES);
    if (!p->origin_known) {
        p->flags = BAD_SETUP;
        return false;
    }
    return true;
}

__attribute__((section(".text.accu64.after_scopes.final.8.sp_dram_register_return")))
static void mrg_finish(volatile struct mrg_report *p, uint32_t active_mi)
{
    uint32_t manufacturer;
    if (!read_installed(&p->final[MRG_TYPE], &p->final[MRG_MODE], active_mi) ||
        !mrg_manufacturer(&manufacturer, active_mi)) {
        p->flags |= BAD_SETUP;
        return;
    }
    p->final[MRG_MANUFACTURER] = manufacturer;
    if (p->final[MRG_TYPE] != p->reference[MRG_TYPE] ||
        ((p->final[MRG_MODE] ^ p->reference[MRG_MODE]) & ~0x00c0c0c0u) ||
        p->final[MRG_MANUFACTURER] != p->reference[MRG_MANUFACTURER])
        p->flags |= BAD_DATA;
}

__attribute__((section(".text.accu64.after_scopes.final.8.sp_dram_register_return")))
static void mrg_sweep(volatile struct mrg_report *p, unsigned profile, uint32_t active_mi,
                      uint32_t type, uint32_t mode)
{
    const bool compact = !profile;
    const bool reverse = profile == MRG_REVERSE;
    const unsigned issuers = compact ? ISSUERS : MRG_ISSUERS;
    const unsigned phases = compact ? 1 : MRG_PHASES;
    const unsigned gaps = compact ? 2 : MRG_GAPS;
    if (!mrg_prepare(p, MRG_MAGIC, profile, issuers * phases * gaps * MRG_ARMS, active_mi, type, mode))
        return;

    const uint32_t local = (uintptr_t)&mrg_plan->local;
    const uint32_t targets[] = {MODE_ADDR, TYPE_ADDR, MRG_MANUFACTURER_ADDR, local, local, local, local};
    const uint32_t values[] = {mode, type, p->reference[MRG_MANUFACTURER], LOCAL_WORD, LOCAL_WORD, LOCAL_WORD, LOCAL_WORD};
    const unsigned slots[] = {0, 1, 2, 6};
    for (unsigned i = 0; i < issuers; ++i) {
        const unsigned issuer = reverse ? issuers - 1 - i : i;
        for (unsigned j = 0; j < phases; ++j) {
            const unsigned phase = reverse ? phases - 1 - j : j;
            for (unsigned k = 0; k < gaps; ++k) {
                const unsigned gap = slots[reverse ? gaps - 1 - k : k];
                for (unsigned n = 0; n < MRG_ARMS; ++n) {
                    const unsigned arm = (reverse ^ (phase & 1)) ? MRG_ARMS - 1 - n : n;
                    volatile struct mrg_row *const r = &p->rows[p->visits++];
                    r->issuer = issuer;
                    r->phase = compact ? gap : phase;
                    r->gap = gap;
                    r->arm = arm;
                    r->target = targets[arm];
                    const struct mrg_shape shape = {
                        .gate_gap = gap, .gated = arm < MRG_LOCAL_FREE, .local = LOCAL_WORD,
                        .reads = arm == MRG_SHAM || arm == MRG_SHAM_FREE ? 0 : 3,
                    };
                    r->flags = mrg_visit(r, mrg_entries[issuer], shape, p->origin,
                                         active_mi, values[arm], p->before.refresh);
                    p->flags |= r->flags;
                    if (p->flags)
                        return;
                }
            }
        }
    }
    mrg_finish(p, active_mi);
}

static size_t mrg_bytes(const volatile struct mrg_report *p)
{
    return sizeof *p + p->visits * sizeof p->rows[0];
}
