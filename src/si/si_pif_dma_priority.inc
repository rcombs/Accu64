#include "fault.h"
#include "si_pif_dma_priority_layout.h"

#define PDA_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.470.si_pif_dma_priority")))
#define PTR_DATA __attribute__((section(".rodata.accu64.after_scopes.final.470.si_pif_dma_priority")))

/* PDA1. Keep the PIF command byte idle and change ordinary data only.
   Each visit measures a single choice of device state, CPU use or RAM
   visibility. The raw SI interrupt is shared by the two access types. */
enum {
    PDA_ID = 4035, PDA_MAGIC = 0x50444131, PDA_REVERSE = 2, PDA_LIMIT = 736,
    PTR_ID = 4052, PTR_MAGIC = 0x50545231,
    PDA_EARLY = 48, PDA_LATE = 12288,
};
enum {
    PDA_IDLE, PDA_RD, PDA_WR, PDA_LW, PDA_SW, PDA_STATUS, PDA_MI, PDA_CURSOR, PDA_RAM,
};
enum {
    PDA_SETUP = 1, PDA_PHASE_ERROR = 2, PDA_DATA_ERROR = 4, PDA_TERMINAL = 8,
    PDA_GUARDS = 16, PDA_RESTORE = 32, PDA_CONTROL = 64, PDA_CPU_DELAY = 128,
};
enum { PDA_GUARD_WORD = 6, PDA_TARGET = 1, PDA_DEST = 8, PDA_RI_BANK = 0x10000 };
#define PDA_OLD 0xb8972df1u
#define PDA_NEW 0x3e85ca67u
#define PDA_TAG 0x7d4b2a69u
#define PDA_RI_ENABLE 0x20000u

static const uint16_t pda_ages[] = {
    PDA_EARLY, 96, 480, 960, 1536, 2304, 2640, 2736, 2880, 3072, 4608, 5184, 5280,
    5328, 5376, 5472, 5568, 6144, 6240, 6336, 6432, 6528, 6720, 6912, 7680, 8064, 8448, 9216, PDA_LATE,
};
static const uint16_t pda_reverse_ages[] = {48, 96, 480, 1536, 3072, 12288};
static const uint16_t pda_half_phase_ages[] = {48, 2304, 2736, 5376, 6432, 9216};
#define PDA_COUNT(array) (sizeof(array) / sizeof((array)[0]))

struct pda_slot {
    uint32_t open[3], close[3], value;
};
struct pda_live {
    uint32_t address[2][2], age, phase, interlock;
    uint32_t reference[3], guard, precheck[3], held;
    struct pda_slot slot[2];
    _Alignas(16) uint64_t saved[10];
    uint32_t after_address, after_age;
    struct pda_slot after;
    uint32_t grid_count, grid_half, grid_valid;
};
struct pda_plan {
    uint16_t age, after_age;
    uint8_t first, second, geometry, phase, after, after_geometry;
};
struct pda_row {
    uint32_t age, first, second, geometry, phase, flags;
    uint32_t ri_before, ri_after, before_status, before_mi;
    uint32_t end_lo, end_hi, end_status, end_mi, end_cursor, ack_status, ack_mi;
    uint32_t ram[WORDS], pif[WORDS], ram_bad, pif_bad, guard_bad;
    uint32_t reference[3], guard, precheck[3], held;
    struct pda_slot slot[2];
    uint32_t after_action, after_age, after_geometry;
    struct pda_slot after;
};
struct pda_packet {
    uint32_t magic, version, stride, expected, count, flags, profile, elapsed;
    uint32_t code, first_pc, second_pc, live, ram_read, ram_write, origin;
    uint32_t ri, ri_mode, ri_select, ri_config, beam, vi_control, h_start, v_start, h_sync, leap;
    uint32_t saved_dram, saved_mask, saved_si, restored_dram, restored_mask, restored_si, restored_mi;
    uint32_t saved_pif[WORDS], restored_pif[WORDS], after_pc;
    struct pda_row rows[PDA_LIMIT];
};

#define PDA_REPORT (*(struct pda_packet *)ACCU_SCRATCH(probe_packet))
#define PDA_LIVE (*(struct pda_live *)ACCU_SCRATCH(cache_pressure_live))

static volatile const uint32_t *const pda_ri = (void *)0xa4700000u;
static volatile const uint32_t *const pda_vi = (void *)0xa4400000u;
extern const uint32_t pda_image[], pda_end[], pda_first[], pda_second[], pda_observe[];
extern const uint32_t pda_first_read[], pda_first_write[], pda_second_read[], pda_second_write[], pda_sham[];

_Static_assert(offsetof(struct pda_live, reference) == PDA_REF &&
               offsetof(struct pda_live, precheck) == PDA_PRECHECK &&
               offsetof(struct pda_live, slot[0]) == PDA_SLOT_0 &&
               offsetof(struct pda_live, slot[1]) == PDA_SLOT_1 &&
               offsetof(struct pda_live, saved) == PDA_SAVE &&
               offsetof(struct pda_live, after_address) == PDA_AFTER_ADDRESS &&
               offsetof(struct pda_live, after) == PDA_SLOT_2 &&
               offsetof(struct pda_live, grid_count) == PDA_GRID_COUNT &&
               offsetof(struct pda_live, grid_half) == PDA_GRID_HALF &&
               offsetof(struct pda_live, grid_valid) == PDA_GRID_VALID &&
               offsetof(struct pda_slot, value) == PDA_SLOT_VALUE &&
               offsetof(struct pda_slot, close) == PDA_SLOT_CLOSE &&
               sizeof(struct pda_live) == PDA_BYTES && sizeof PDA_LIVE <= ACCU_cache_pressure_live_BYTES &&
               sizeof PDA_REPORT <= ACCU_probe_packet_BYTES && PDA_DEST + WORDS < ZONE_WORDS,
               "PDA1 fixed trace, guarded packet and scope layout");
_Static_assert(17 * (PDA_COUNT(pda_ages) + PDA_COUNT(pda_half_phase_ages)) +
               17 * PDA_COUNT(pda_reverse_ages) + 24 <= PDA_LIMIT,
               "PDA1 schedule fits the raw packet");

static PDA_TEXT uintptr_t pda_pc(const uint32_t *label)
{
    return PDA_CODE + 4 * (label - pda_image);
}

static bool pda_dma(unsigned action)
{
    return action == PDA_RD || action == PDA_WR;
}

static unsigned pda_dma_action(const struct pda_row *r)
{
    return pda_dma(r->first) ? r->first : pda_dma(r->second) && !r->held ? r->second : PDA_IDLE;
}

static bool pda_interlock(const struct pda_row *r)
{
    return (r->first == PDA_SW && pda_dma(r->second)) ||
           (pda_dma(r->first) && r->second == PDA_SW && !(PDA_REPORT.saved_si & SI_ERROR));
}

static unsigned pda_target(const struct pda_row *r, unsigned slot)
{
    /* In the preexisting posted-write arm the first store always uses
       the focus word. The later access can use its independent neighbor. */
    return PDA_TARGET + (slot == 0 && r->second == PDA_LW ? 0 : r->geometry);
}

static uint32_t pda_word(unsigned i, bool upload)
{
    return i == PDA_TARGET ? upload ? PDA_NEW : PDA_OLD : packet_word(i);
}

static PDA_TEXT uintptr_t pda_observer(unsigned action, unsigned word)
{
    switch (action) {
    case PDA_LW:
    case PDA_SW:
        return (uintptr_t)&pif_ram[word];
    case PDA_STATUS:
        return (uintptr_t)&si[SI_STATUS];
    case PDA_MI:
        return (uintptr_t)mi_irq;
    case PDA_CURSOR:
        return (uintptr_t)&si[SI_DRAM];
    case PDA_RAM:
        return (uintptr_t)&uncached_scratch()->right[PDA_DEST + word];
    default:
        return 0;
    }
}

static PDA_TEXT void pda_stage_action(const struct pda_row *r, unsigned slot)
{
    const unsigned action = slot ? r->second : r->first;
    uint32_t *const operands = PDA_LIVE.address[slot];
    const uint32_t *instruction = pda_sham;
    if (action != PDA_IDLE)
        instruction = slot ? pda_second_read : pda_first_read;
    if (pda_dma(action)) {
        operands[0] = (uintptr_t)&si[action == PDA_RD ? SI_READ : SI_WRITE];
        operands[1] = PIF_DMA;
        instruction = slot ? pda_second_write : pda_first_write;
    } else {
        operands[0] = pda_observer(action, pda_target(r, slot));
        if (action == PDA_SW)
            instruction = slot ? pda_second_write : pda_first_write;
        operands[1] = PDA_TAG;
    }
    accu_install_code((void *)pda_pc(slot ? pda_second : pda_first), instruction, sizeof *instruction);
}

static PDA_TEXT bool pda_stage(const struct pda_row *r)
{
    volatile struct si_scratch *const work = uncached_scratch();
    for (unsigned i = 0; i < ZONE_WORDS; ++i) {
        work->left[i] = guard_word(0, i);
        work->right[i] = guard_word(1, i);
    }
    for (unsigned i = 0; i < WORDS; ++i) {
        work->packet[i] = pda_word(i, false);
        work->left[PDA_DEST + i] = pda_word(i, true);
    }
    if (!upload_packet())
        return false;
    const bool write = r->first == PDA_WR || r->second == PDA_WR;
    si[SI_DRAM] = write ? PDA_REPORT.ram_write : PDA_REPORT.ram_read;
    fence();

    PDA_LIVE = (struct pda_live){.age = r->age, .phase = r->phase,
        .interlock = pda_interlock(r), .after_age = r->after_age,
        .after_address = pda_observer(r->after_action, PDA_TARGET + r->after_geometry)};
    pda_stage_action(r, 0);
    pda_stage_action(r, 1);
    return true;
}

static unsigned pda_half(const uint32_t tap[3])
{
    return tap[1] - tap[0] - 1;
}

static bool pda_taps(const uint32_t tap[3])
{
    return pda_half(tap) <= 1 && tap[2] - tap[0] == 3;
}

static bool pda_separation(const struct pda_slot *a, const struct pda_slot *b, unsigned age)
{
    const unsigned offset = b->open[0] - a->open[0];
    return pda_taps(b->open) && pda_taps(b->close) && pda_half(b->open) == pda_half(a->open) &&
        offset >= age && (offset - age) % PDA_SERIAL_PERIOD == 0;
}

static PDA_TEXT unsigned pda_phase(const struct pda_row *r, const uint32_t grid[3])
{
    if (r->guard != pda_word(PDA_GUARD_WORD, false) || !pda_taps(r->reference))
        return PDA_PHASE_ERROR;
    const struct pda_slot *a = &r->slot[0];
    const unsigned target = PDA_FIRST + r->phase;
    const unsigned offset = (r->reference[0] - grid[0]) % PDA_SERIAL_PERIOD;
    const int32_t correction = offset < PDA_SERIAL_PERIOD / 2 ? -(int32_t)offset :
                               PDA_SERIAL_PERIOD - (int32_t)offset;
    if (!pda_taps(a->open) || !pda_taps(a->close) ||
        a->open[0] != r->reference[0] + target + correction ||
        pda_half(a->open) != pda_half(grid))
        return PDA_PHASE_ERROR;
    if (!r->held) {
        const struct pda_slot *b = &r->slot[1];
        if (!pda_separation(a, b, r->age) ||
            (r->after_action && !pda_separation(b, &r->after, r->after_age)))
            return PDA_PHASE_ERROR;
    } else {
        if (!pda_interlock(r) || !(r->precheck[1] & SI_BUSY))
            return PDA_CONTROL;
        if (r->after_action && !pda_separation(a, &r->after, r->age + r->after_age))
            return PDA_PHASE_ERROR;
    }
    return 0;
}

/* The stable word and guard checks are independent of the racing
   target. A race can report either whole tag on the affected word. */
static PDA_TEXT unsigned pda_payload(struct pda_row *r, unsigned dma)
{
    volatile struct si_scratch *const work = uncached_scratch();
    const bool store = r->first == PDA_SW || (r->second == PDA_SW && !r->held);
    const unsigned write_word = pda_target(r, r->first == PDA_SW ? 0 : 1);
    for (unsigned i = 0; i < WORDS; ++i) {
        const uint32_t pif = r->pif[i];
        const uint32_t ram = r->ram[i];
        const uint32_t expected = pda_word(i, dma == PDA_WR);
        const bool may_write = store && i == write_word;
        if (pif != expected && (!may_write || pif != PDA_TAG))
            r->pif_bad |= 1u << i;
        if (may_write) {
            if ((dma == PDA_IDLE || (r->first == PDA_SW && dma == PDA_RD)) && pif != PDA_TAG)
                r->pif_bad |= 1u << i;
            if (dma == PDA_WR && r->first == PDA_SW && pif != expected)
                r->pif_bad |= 1u << i;
        }
        if (dma == PDA_RD) {
            if (ram != pda_word(i, false) && (!may_write || ram != PDA_TAG))
                r->ram_bad |= 1u << i;
            if (may_write && r->first == PDA_SW && ram != PDA_TAG)
                r->ram_bad |= 1u << i;
        } else if (ram != guard_word(1, PDA_DEST + i)) {
            r->ram_bad |= 1u << i;
        }
        if (work->left[PDA_DEST + i] != pda_word(i, true))
            r->guard_bad |= 1u;
    }
    for (unsigned i = 0; i < ZONE_WORDS; ++i) {
        if (i >= PDA_DEST && i < PDA_DEST + WORDS)
            continue;
        if (work->left[i] != guard_word(0, i) || work->right[i] != guard_word(1, i))
            r->guard_bad |= 2u;
    }
    for (unsigned slot = 0; slot < 2; ++slot) {
        const unsigned action = slot ? r->second : r->first;
        const unsigned i = pda_target(r, slot);
        const uint32_t value = r->slot[slot].value;
        if (action == PDA_LW && value != pda_word(i, false) &&
            (dma != PDA_WR || slot == 0 || i != PDA_TARGET || value != PDA_NEW) &&
            (!store || i != write_word || value != PDA_TAG))
            r->pif_bad |= 1u << i;
        if (action == PDA_RAM && value != guard_word(1, PDA_DEST + i) &&
            (dma != PDA_RD || value != pda_word(i, false)))
            r->ram_bad |= 1u << i;
        if (r->first == PDA_IDLE && ((action == PDA_STATUS && (value & (SI_BUSY | SI_INTERRUPT))) ||
                                    (action == PDA_MI && (value & MI_SI))))
            r->flags |= PDA_CONTROL;
    }
    if (pda_dma(r->first) && r->second == PDA_STATUS &&
        ((r->age == PDA_EARLY && !(r->slot[1].value & 1)) ||
         (r->age == PDA_LATE && (r->slot[1].value & (SI_BUSY | SI_INTERRUPT)) != SI_INTERRUPT)))
        r->flags |= PDA_CONTROL;
    if (r->age == PDA_LATE &&
        ((r->first == PDA_WR && r->second == PDA_LW && r->slot[1].value != pda_word(PDA_TARGET + r->geometry, true)) ||
         (r->first == PDA_SW && r->second == PDA_LW && !r->geometry && r->slot[1].value != PDA_TAG) ||
         (r->first == PDA_RD && r->second == PDA_RAM && r->slot[1].value != pda_word(PDA_TARGET + r->geometry, false))))
        r->flags |= PDA_CONTROL;
    const unsigned i = PDA_TARGET + r->after_geometry;
    const uint32_t value = r->after.value;
    if (r->after_action == PDA_LW && value != pda_word(i, false) && value != pda_word(i, dma == PDA_WR) &&
        (!store || i != write_word || value != PDA_TAG))
        r->pif_bad |= 1u << i;
    if (r->after_action == PDA_RAM && value != guard_word(1, PDA_DEST + i) && value != pda_word(i, false) &&
        (!store || i != write_word || value != PDA_TAG))
        r->ram_bad |= 1u << i;
    return (r->pif_bad || r->ram_bad ? PDA_DATA_ERROR : 0) | (r->guard_bad ? PDA_GUARDS : 0);
}

static PDA_TEXT void pda_visit(struct pda_row *r, const uint32_t grid[3])
{
    if (!pda_stage(r)) {
        r->flags = PDA_SETUP;
        return;
    }
    r->before_status = si[SI_STATUS];
    r->before_mi = *mi_irq;
    r->ri_before = pda_ri[4];
    if ((r->before_status & (SI_BUSY | SI_INTERRUPT)) || (r->before_mi & MI_SI)) {
        r->flags = PDA_SETUP;
        return;
    }

    if (grid) {
        PDA_LIVE.grid_count = grid[0];
        PDA_LIVE.grid_half = pda_half(grid);
        PDA_LIVE.grid_valid = 1;
    }
    const unsigned error = ((unsigned (*)(struct pda_live *))(uintptr_t)PDA_CODE)(&PDA_LIVE);
    memcpy(r->reference, PDA_LIVE.reference, sizeof r->reference);
    r->guard = PDA_LIVE.guard;
    memcpy(r->precheck, PDA_LIVE.precheck, sizeof r->precheck);
    r->held = PDA_LIVE.held;
    memcpy(r->slot, PDA_LIVE.slot, sizeof r->slot);
    r->after = PDA_LIVE.after;
    if (error) {
        r->flags = PDA_SETUP;
        return;
    }
    r->flags = pda_phase(r, grid ? grid : r->reference);
    const unsigned dma = pda_dma_action(r);
    const bool expected_irq = dma != PDA_IDLE || r->first == PDA_SW || r->second == PDA_SW;
    if (expected_irq && !wait_completion()) {
        r->flags |= PDA_TERMINAL;
        return;
    }

    /* This is a settled snapshot after the independent timed sample.
       It can include a coalesced DMA/direct-write MI.SI assertion. */
    r->end_lo = count_now();
    r->end_status = si[SI_STATUS];
    r->end_mi = *mi_irq;
    r->end_cursor = si[SI_DRAM];
    r->end_hi = count_now();
    r->ri_after = pda_ri[4];
    acknowledge();
    for (unsigned i = 0; i < WORDS; ++i) {
        r->ram[i] = uncached_scratch()->right[PDA_DEST + i];
        r->pif[i] = pif_ram[i];
    }
    r->ack_status = si[SI_STATUS];
    r->ack_mi = *mi_irq;
    if ((r->end_status & SI_BUSY) || !!(r->end_mi & MI_SI) != expected_irq ||
        (r->ack_status & (SI_BUSY | SI_INTERRUPT)) || (r->ack_mi & MI_SI) ||
        ((r->before_status ^ r->ack_status) & SI_ERROR))
        r->flags |= PDA_TERMINAL;
    if (dma != PDA_IDLE && r->end_cursor != (dma == PDA_WR ? PDA_REPORT.ram_write : PDA_REPORT.ram_read) + 56)
        r->flags |= PDA_TERMINAL;
    if (((r->ri_before ^ PDA_REPORT.ri) | (r->ri_after ^ PDA_REPORT.ri)) & ~PDA_RI_BANK)
        r->flags |= PDA_RESTORE;
    r->flags |= pda_payload(r, dma);
}

static PDA_TEXT void pda_add(struct pda_plan *plan, unsigned *n, unsigned first, unsigned second,
                             unsigned age, unsigned geometry, unsigned phase)
{
    plan[(*n)++] = (struct pda_plan){.age = age, .first = first, .second = second, .geometry = geometry, .phase = phase};
}

static PDA_TEXT void pda_write_observers(struct pda_plan *plan, unsigned *n)
{
    static const struct {
        unsigned dma, age, after_age;
    } cuts[] = {{PDA_RD, 48, 48}, {PDA_WR, 48, 48}, {PDA_RD, 5376, 192}, {PDA_WR, 1536, 768}};
    for (unsigned i = 0; i < PDA_COUNT(cuts); ++i) {
        for (unsigned probe = PDA_LW; probe <= (cuts[i].dma == PDA_RD ? PDA_RAM : PDA_CURSOR); ++probe) {
            if (probe == PDA_SW)
                continue;
            const unsigned geometries = probe == PDA_LW ? 2 : 1;
            for (unsigned geometry = 0; geometry < geometries; ++geometry) {
                plan[(*n)++] = (struct pda_plan){.first = cuts[i].dma, .second = PDA_SW,
                    .age = cuts[i].age, .after = probe, .after_age = cuts[i].after_age, .after_geometry = geometry};
            }
        }
    }
}

static PDA_TEXT void pda_dma_first(struct pda_plan *plan, unsigned *n, unsigned age,
                                  unsigned phase, bool compact, bool sample)
{
    const bool compare_neighbor = !compact || age == PDA_EARLY;
    pda_add(plan, n, PDA_IDLE, PDA_LW, age, 0, phase);
    if (compare_neighbor)
        pda_add(plan, n, PDA_IDLE, PDA_LW, age, 1, phase);
    for (unsigned dma = PDA_RD; dma <= PDA_WR; ++dma) {
        pda_add(plan, n, dma, PDA_LW, age, 0, phase);
        if (compare_neighbor)
            pda_add(plan, n, dma, PDA_LW, age, 1, phase);
        if (compact) {
            if (age == PDA_EARLY || age == PDA_LATE) {
                pda_add(plan, n, dma, PDA_STATUS, age, 0, phase);
                if (dma == PDA_RD)
                    pda_add(plan, n, dma, PDA_RAM, age, 0, phase);
                if (age == PDA_LATE)
                    pda_add(plan, n, dma, PDA_SW, age, 0, phase);
            }
            continue;
        }
        for (unsigned probe = PDA_STATUS; probe <= (dma == PDA_RD ? PDA_RAM : PDA_CURSOR); ++probe)
            pda_add(plan, n, dma, probe, age, 0, phase);
        if (sample)
            for (unsigned geometry = 0; geometry < 2; ++geometry)
                pda_add(plan, n, dma, PDA_SW, age, geometry, phase);
    }
}

static PDA_TEXT unsigned pda_plan(struct pda_plan *plan, bool compact)
{
    unsigned n = 0;
    for (unsigned i = 0; i < PDA_COUNT(pda_ages); ++i) {
        const unsigned age = pda_ages[i];
        const bool sample = age == PDA_EARLY || age == 2304 || age == 2736 || age == 5568 ||
                            age == 6432 || age == 9216 || age == PDA_LATE;
        if (compact && !sample)
            continue;
        const unsigned phase = compact && (age == 5568 || age == 9216) ? 24 : 0;
        pda_dma_first(plan, &n, age, phase, compact, sample);
    }
    if (!compact)
        for (unsigned i = 0; i < PDA_COUNT(pda_half_phase_ages); ++i)
            pda_dma_first(plan, &n, pda_half_phase_ages[i], 24, false, false);

    for (unsigned i = 0; i < PDA_COUNT(pda_reverse_ages); ++i) {
        const unsigned age = pda_reverse_ages[i];
        if (compact && age != 96 && age != 12288)
            continue;
        pda_add(plan, &n, PDA_SW, PDA_LW, age, 0, 0);
        pda_add(plan, &n, PDA_IDLE, PDA_STATUS, age, 0, 0);
        pda_add(plan, &n, PDA_LW, PDA_RD, age, 0, 0);
        pda_add(plan, &n, PDA_LW, PDA_WR, age, 0, 0);
        if (compact)
            continue;
        pda_add(plan, &n, PDA_SW, PDA_LW, age, 1, 0);
        pda_add(plan, &n, PDA_SW, PDA_STATUS, age, 0, 0);
        pda_add(plan, &n, PDA_SW, PDA_MI, age, 0, 0);
        pda_add(plan, &n, PDA_IDLE, PDA_MI, age, 0, 0);
        pda_add(plan, &n, PDA_IDLE, PDA_RAM, age, 0, 0);
        for (unsigned dma = PDA_RD; dma <= PDA_WR; ++dma)
            for (unsigned geometry = 0; geometry < 2; ++geometry) {
                pda_add(plan, &n, PDA_LW, dma, age, geometry, 24);
                pda_add(plan, &n, PDA_SW, dma, age, geometry, 0);
            }
    }
    if (!compact)
        pda_write_observers(plan, &n);
    return n;
}

static PDA_TEXT void ptr_reads(struct pda_plan *plan, unsigned *n, unsigned dma,
                              const uint16_t *ages, unsigned count, unsigned phase)
{
    for (unsigned i = 0; i < count; ++i)
        for (unsigned geometry = 0; geometry < 2; ++geometry) {
            pda_add(plan, n, PDA_IDLE, PDA_LW, ages[i], geometry, phase);
            pda_add(plan, n, dma, PDA_LW, ages[i], geometry, phase);
        }
}

static PDA_TEXT void ptr_terminal(struct pda_plan *plan, unsigned *n, unsigned dma,
                                 const uint16_t *ages, unsigned count, unsigned phase)
{
    for (unsigned i = 0; i < count; ++i) {
        pda_add(plan, n, dma, PDA_STATUS, ages[i], 0, phase);
        pda_add(plan, n, dma, PDA_MI, ages[i], 0, phase);
    }
}

static PDA_TEXT void ptr_collisions(struct pda_plan *plan, unsigned *n, unsigned dma,
                                   const uint16_t *ages, unsigned count, unsigned phase)
{
    for (unsigned i = 0; i < count; ++i)
        for (unsigned geometry = 0; geometry < 2; ++geometry)
            pda_add(plan, n, dma, PDA_SW, ages[i], geometry, phase);
}

static PDA_TEXT void ptr_write_probe(struct pda_plan *plan, unsigned *n, unsigned first,
                                    unsigned second, unsigned age, unsigned geometry,
                                    unsigned phase, unsigned probe)
{
    plan[(*n)++] = (struct pda_plan){.first = first, .second = second, .age = age,
        .geometry = geometry, .phase = phase, .after = probe, .after_age = 192,
        .after_geometry = geometry};
}

/* Count ages select the same installed worker at two serial phases.
   The primary sweeps never add a second in-flight observer. DMA-first
   stores in the release window run only with an inherited sticky bit. */
static PDA_TEXT unsigned ptr_plan(struct pda_plan *plan, bool compact, bool inherited)
{
    static const uint16_t rd_idle[] PTR_DATA = {6384, 6432, 6480, 6528, 6576, 6624, 6672, 6720, 6768, 6816, 7680};
    static const uint16_t wr_idle[] PTR_DATA = {2304, 2352, 2400, 2448, 2496, 2544, 2592, 2640, 2688, 2736};
    static const uint16_t rd_read[] PTR_DATA = {
        6528, 6720, 6912, 7296, 7680, 7872, 7968, 8016, 8064, 8112, 8160, 8208, 8256, 8304, 8352, 8448,
    };
    static const uint16_t wr_read[] PTR_DATA = {
        2304, 2496, 2592, 2688, 2736, 2784, 2832, 2880, 2928, 2976, 3024, 3072, 3120, 3168, 3264,
    };
    static const uint16_t rd_publish[] PTR_DATA = {5088, 5184, 5232, 5280, 5328, 5376, 5424, 5472, 5520};
    static const uint16_t rd_write[] PTR_DATA = {
        6432, 6528, 6624, 6720, 6768, 6816, 6912, 7008, 7200, 7488, 7680, 7872, 8064, 8256,
    };
    static const uint16_t wr_write[] PTR_DATA = {2304, 2400, 2448, 2496, 2544, 2592, 2640, 2688, 2736, 2784};
    static const uint16_t protected_write[] PTR_DATA = {PDA_EARLY, PDA_LATE};
    static const uint16_t reversal[] PTR_DATA = {96, 1536, 1824, 2016, 2208, 3072};
    _Static_assert(2 * (4 * (PDA_COUNT(rd_read) + PDA_COUNT(wr_read)) +
                       2 * (PDA_COUNT(rd_idle) + PDA_COUNT(wr_idle) + PDA_COUNT(rd_publish) +
                            PDA_COUNT(rd_write) + PDA_COUNT(wr_write)) +
                       4 * PDA_COUNT(reversal) + 48) < PDA_LIMIT,
                   "PTR1 schedule fits the PDA trace workspace");

    unsigned n = 0;
    pda_dma_first(plan, &n, PDA_EARLY, 0, true, false);
    pda_dma_first(plan, &n, PDA_LATE, 0, true, false);
    if (compact) {
        const uint16_t rd = 7680, wr = 2736;
        ptr_reads(plan, &n, PDA_RD, &rd, 1, 24);
        ptr_reads(plan, &n, PDA_WR, &wr, 1, 24);
        ptr_terminal(plan, &n, PDA_RD, &rd, 1, 24);
        ptr_terminal(plan, &n, PDA_WR, &wr, 1, 24);
        pda_add(plan, &n, PDA_RD, PDA_RAM, rd, 0, 24);
        pda_add(plan, &n, PDA_SW, PDA_RD, 96, 0, 0);
        pda_add(plan, &n, PDA_SW, PDA_WR, 3072, 1, 0);
        pda_add(plan, &n, PDA_LW, PDA_RD, 96, 0, 24);
        pda_add(plan, &n, PDA_LW, PDA_WR, 96, 0, 24);
        return n;
    }

    /* Protected clear-latch controls stay at the parent's early and
       settled openings. No new ambiguous write can create an error. */
    for (unsigned phase = 0; phase <= 24; phase += 24) {
        ptr_reads(plan, &n, PDA_RD, rd_read, PDA_COUNT(rd_read), phase);
        ptr_reads(plan, &n, PDA_WR, wr_read, PDA_COUNT(wr_read), phase);
        ptr_terminal(plan, &n, PDA_RD, rd_idle, PDA_COUNT(rd_idle), phase);
        ptr_terminal(plan, &n, PDA_WR, wr_idle, PDA_COUNT(wr_idle), phase);
        for (unsigned i = 0; i < PDA_COUNT(rd_publish); ++i)
            pda_add(plan, &n, PDA_RD, PDA_RAM, rd_publish[i], 0, phase);
        for (unsigned dma = PDA_RD; dma <= PDA_WR; ++dma) {
            ptr_collisions(plan, &n, dma, protected_write, PDA_COUNT(protected_write), phase);
            for (unsigned i = 0; i < PDA_COUNT(reversal); ++i)
                for (unsigned geometry = 0; geometry < 2; ++geometry)
                    pda_add(plan, &n, PDA_SW, dma, reversal[i], geometry, phase);
            ptr_write_probe(plan, &n, PDA_SW, dma, 96, 0, phase, PDA_LW);
            ptr_write_probe(plan, &n, PDA_SW, dma, 3072, 1, phase, PDA_LW);
            pda_add(plan, &n, PDA_LW, dma, 96, 0, phase);
            pda_add(plan, &n, PDA_LW, dma, 1536, 1, phase);
        }
        if (!inherited)
            continue;
        ptr_collisions(plan, &n, PDA_RD, rd_write, PDA_COUNT(rd_write), phase);
        ptr_collisions(plan, &n, PDA_WR, wr_write, PDA_COUNT(wr_write), phase);
        for (unsigned geometry = 0; geometry < 2; ++geometry) {
            ptr_write_probe(plan, &n, PDA_RD, PDA_SW, 6624, geometry, phase, PDA_LW);
            ptr_write_probe(plan, &n, PDA_WR, PDA_SW, 2544, geometry, phase, PDA_LW);
        }
        ptr_write_probe(plan, &n, PDA_RD, PDA_SW, 6624, 0, phase, PDA_STATUS);
        ptr_write_probe(plan, &n, PDA_RD, PDA_SW, 6624, 0, phase, PDA_RAM);
        ptr_write_probe(plan, &n, PDA_WR, PDA_SW, 2544, 0, phase, PDA_STATUS);
        ptr_write_probe(plan, &n, PDA_WR, PDA_SW, 2544, 0, phase, PDA_MI);
    }
    return n;
}

static unsigned pda_rcp_phase(const uint32_t open[3])
{
    return (2 * ((open[0] - PDA_REPORT.origin) % 3) + pda_half(open)) % 6;
}

static int32_t pda_use_clocks(const struct pda_slot *slot)
{
    return 2 * (int32_t)(slot->close[0] - slot->open[0]) +
        (int32_t)pda_half(slot->close) - (int32_t)pda_half(slot->open) - 8;
}

static PDA_TEXT void pda_check_early_reads(void)
{
    const struct pda_row *quiet[2][2] = {0};
    for (unsigned i = 0; i < PDA_REPORT.count; ++i) {
        const struct pda_row *const r = &PDA_REPORT.rows[i];
        if (r->age == PDA_EARLY && r->first == PDA_IDLE && r->second == PDA_LW)
            quiet[r->phase != 0][r->geometry] = r;
    }
    for (unsigned i = 0; i < PDA_REPORT.count; ++i) {
        struct pda_row *const r = &PDA_REPORT.rows[i];
        if (r->age != PDA_EARLY || !pda_dma(r->first) || r->second != PDA_LW)
            continue;
        const struct pda_row *const k = quiet[r->phase != 0][r->geometry];
        if (!k || k->flags || r->flags ||
            pda_rcp_phase(r->slot[1].open) != pda_rcp_phase(k->slot[1].open)) {
            r->flags |= PDA_CONTROL;
        } else if (pda_use_clocks(&r->slot[1]) - pda_use_clocks(&k->slot[1]) < 1024) {
            /* The early cut arrives within a serial word of the offer.
               Both stock DMA directions retain the endpoint for many
               more words than the matched isolated CPU read. */
            r->flags |= PDA_CPU_DELAY;
        }
        PDA_REPORT.flags |= r->flags;
    }
}

static PDA_TEXT void ptr_check_release(void)
{
    const struct pda_row *quiet[2][2][2] = {0};
    for (unsigned i = 0; i < PDA_REPORT.count; ++i) {
        const struct pda_row *const r = &PDA_REPORT.rows[i];
        if (r->first == PDA_IDLE && r->second == PDA_LW && (r->age == 7680 || r->age == 2736))
            quiet[r->age == 2736][r->phase != 0][r->geometry] = r;
    }
    for (unsigned i = 0; i < PDA_REPORT.count; ++i) {
        struct pda_row *const r = &PDA_REPORT.rows[i];
        const bool read = r->first == PDA_RD && r->age == 7680;
        const bool write = r->first == PDA_WR && r->age == 2736;
        if (read || write) {
            /* These cuts lie after SI completion and before the CPU
               reply reaches its isolated duration in either phase. */
            const struct pda_row *const control = quiet[write][r->phase != 0][r->geometry];
            const uint32_t value = r->slot[1].value;
            if ((r->second == PDA_STATUS && (value & (SI_BUSY | SI_INTERRUPT)) != SI_INTERRUPT) ||
                (r->second == PDA_MI && !(value & MI_SI))) {
                r->flags |= PDA_CONTROL;
            } else if (r->second == PDA_LW) {
                if (!control || control->flags || r->flags ||
                    pda_rcp_phase(control->slot[1].open) != pda_rcp_phase(r->slot[1].open)) {
                    r->flags |= PDA_CONTROL;
                } else if (pda_use_clocks(&r->slot[1]) - pda_use_clocks(&control->slot[1]) < 512) {
                    r->flags |= PDA_CPU_DELAY;
                }
                if (write && value != pda_word(PDA_TARGET + r->geometry, true))
                    r->flags |= PDA_DATA_ERROR;
            }
        }
        if (r->second == PDA_SW && pda_dma(r->first)) {
            const unsigned word = pda_target(r, 1);
            if ((r->age == PDA_LATE && (r->held || r->pif[word] != PDA_TAG)) ||
                (r->age == PDA_EARLY && !(PDA_REPORT.saved_si & SI_ERROR) && !r->held))
                r->flags |= PDA_CONTROL;
        }
        if (r->first == PDA_SW && pda_dma(r->second) &&
            ((r->age == 96 && !r->held) || (r->age == 3072 && r->held)))
            r->flags |= PDA_CONTROL;
        PDA_REPORT.flags |= r->flags;
    }
}

static PDA_TEXT void pda_capture(struct accu_result *result)
{
    PDA_REPORT.elapsed = count_now() - PDA_REPORT.elapsed;
    PDA_REPORT.restored_dram = si[SI_DRAM];
    PDA_REPORT.restored_mask = *mi_mask;
    PDA_REPORT.restored_si = si[SI_STATUS];
    PDA_REPORT.restored_mi = *mi_irq;
    if ((PDA_REPORT.restored_si & (SI_BUSY | SI_INTERRUPT)) || (PDA_REPORT.restored_mi & MI_SI) ||
        PDA_REPORT.restored_dram != PDA_REPORT.saved_dram ||
        ((PDA_REPORT.restored_mask ^ PDA_REPORT.saved_mask) & MI_SI) ||
        ((PDA_REPORT.restored_si ^ PDA_REPORT.saved_si) & SI_ERROR) ||
        ((pda_ri[4] ^ PDA_REPORT.ri) & ~PDA_RI_BANK) || pda_ri[0] != PDA_REPORT.ri_mode ||
        pda_ri[1] != PDA_REPORT.ri_config || pda_ri[3] != PDA_REPORT.ri_select) {
        PDA_REPORT.flags |= PDA_RESTORE;
    }
    if (!(PDA_REPORT.restored_si & SI_BUSY)) {
        for (unsigned i = 0; i < WORDS; ++i) {
            PDA_REPORT.restored_pif[i] = pif_ram[i];
            if (PDA_REPORT.restored_pif[i] != PDA_REPORT.saved_pif[i])
                PDA_REPORT.flags |= PDA_RESTORE;
        }
    }
    if (PDA_REPORT.flags)
        accu_exact(result, PDA_REPORT.flags, 0);
    accu_probe_capture(PDA_REPORT.magic == PTR_MAGIC ? PTR_ID : PDA_ID,
                       &PDA_REPORT, offsetof(struct pda_packet, rows) +
                       PDA_REPORT.count * sizeof(struct pda_row));
}

static PDA_TEXT void pda_run(struct accu_result *result, bool turnaround)
{
    if (get_tv_type() != TV_NTSC || get_memory_size() != 0x800000) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const uint32_t entry = count_now();
    const unsigned profile = accu_test_argument();
    volatile struct si_scratch *const work = uncached_scratch();
    accu_probe_save_video();
    if (!claim_si_at(result, work, release_si_and_restore_video))
        return;
    C0_WRITE_STATUS(C0_STATUS() & ~1u);

    struct pda_plan plan[PDA_LIMIT];
    const uint32_t initial_si = si[SI_STATUS];
    const unsigned n = turnaround ? ptr_plan(plan, !profile, initial_si & SI_ERROR) :
                                    pda_plan(plan, !profile);
    PDA_REPORT = (struct pda_packet){.magic = turnaround ? PTR_MAGIC : PDA_MAGIC, .version = 2, .profile = profile,
        .stride = sizeof(struct pda_row), .expected = n, .elapsed = entry, .code = PDA_CODE,
        .first_pc = pda_pc(pda_first), .second_pc = pda_pc(pda_second), .after_pc = pda_pc(pda_observe),
        .live = (uintptr_t)&PDA_LIVE,
        .ram_read = physical(&work->right[PDA_DEST]), .ram_write = physical(&work->left[PDA_DEST]),
        .ri = pda_ri[4], .ri_mode = pda_ri[0], .ri_select = pda_ri[3], .ri_config = pda_ri[1],
        .saved_dram = saved_dram, .saved_mask = saved_mask ? MI_SI : 0, .saved_si = initial_si};
    for (unsigned i = 0; i < WORDS; ++i)
        PDA_REPORT.saved_pif[i] = work->saved[i];
    accu_after_cleanup(pda_capture);
    const unsigned bytes = 4 * (pda_end - pda_image);
    if (n > PDA_LIMIT || !(PDA_REPORT.ri & PDA_RI_ENABLE) || bytes > ACCU_cache_pressure_code_BYTES ||
        !accu_guard_rcp_origin(&PDA_REPORT.origin) || !accu_probe_quiet_ntsc_video()) {
        PDA_REPORT.flags = PDA_SETUP;
        goto done;
    }
    PDA_REPORT.beam = pda_vi[4];
    PDA_REPORT.vi_control = pda_vi[0];
    PDA_REPORT.h_start = pda_vi[9];
    PDA_REPORT.v_start = pda_vi[10];
    PDA_REPORT.h_sync = pda_vi[7];
    PDA_REPORT.leap = pda_vi[8];
    if (!prepare_at(work)) {
        PDA_REPORT.flags = PDA_SETUP;
        goto done;
    }
    accu_install_code((void *)(uintptr_t)PDA_CODE, pda_image, bytes);

    for (unsigned i = 0; i < n; ++i) {
        const struct pda_plan *const a = &plan[profile == PDA_REVERSE ? n - i - 1 : i];
        struct pda_row *const r = &PDA_REPORT.rows[PDA_REPORT.count++];
        *r = (struct pda_row){.age = a->age, .first = a->first, .second = a->second,
            .geometry = a->geometry, .phase = a->phase, .after_action = a->after,
            .after_age = a->after_age, .after_geometry = a->after_geometry};
        pda_visit(r, i ? PDA_REPORT.rows[0].reference : NULL);
        PDA_REPORT.flags |= r->flags;
        if (r->flags & PDA_SETUP || (!i && r->flags & PDA_PHASE_ERROR))
            break;
    }
    pda_check_early_reads();
    if (turnaround)
        ptr_check_release();

done:
    if (PDA_REPORT.count != PDA_REPORT.expected && !PDA_REPORT.flags)
        PDA_REPORT.flags = PDA_SETUP;
    accu_exact(result, PDA_REPORT.flags, 0);
}

static PDA_TEXT void pda_test(struct accu_result *result)
{
    pda_run(result, false);
}

static PDA_TEXT void ptr_test(struct accu_result *result)
{
    pda_run(result, true);
}
