#include "pif_sp_store_layout.h"
#include "cpu/count_phase.h"
#include "rdp/rdp_end_ram_layout.h"

#define PWS_TEXT __attribute__((noipa, section(".text.accu64.after_scopes.final.182.pif_sp_store")))
#define PWS_DATA __attribute__((section(".rodata.accu64.after_scopes.final.182.pif_sp_store")))

enum {
    PWS_MAGIC = 0x50575331, /* PWS1 */
    PWS_DEFAULT_ID = 4010, PWS_DEFAULT_VERSION = 6,
    PWS_FORWARD = 5, PWS_REVERSE = 6, PWS_POSITION_FORWARD = 0x0b, PWS_POSITION_REVERSE = 0x0c,
    PWS_RESIDUE_FORWARD = 9, PWS_RESIDUE_REVERSE = 10,
    PWS_CUT_FORWARD = 0x0d, PWS_CUT_REVERSE = 0x0e, PWS_CUT_VERSION = 7,
    PWS_REGISTER_FORWARD = 0x15, PWS_REGISTER_REVERSE = 0x16, PWS_REGISTER_VERSION = 8,
    PWS_PHASES = 6,
};
enum { PWS_NONE, PWS_IMEM, PWS_DMEM, PWS_AFTER_IMEM, PWS_AFTER_DMEM, PWS_ARMS };
enum { PWS_BANK_DMEM, PWS_BANK_IMEM, PWS_BANK_RDRAM, PWS_NO_STORE };
enum { PWS_BEFORE_FIRST = -1, PWS_AFTER_SECOND = PWS_GAP_SLOTS, PWS_POSITIONS = PWS_GAP_SLOTS + 2 };
static const int8_t pws_rdram_slots[] PWS_DATA = {PWS_BEFORE_FIRST, 0, 3, 4, 5, PWS_AFTER_SECOND};
#define PWS_SP_ARM(bank, slot) (1 + (bank) * PWS_POSITIONS + (slot) + 1)
static const uint8_t pws_residue_arms[] PWS_DATA = {
    0,
    PWS_SP_ARM(PWS_BANK_DMEM, 1), PWS_SP_ARM(PWS_BANK_DMEM, 2), PWS_SP_ARM(PWS_BANK_DMEM, 3),
    PWS_SP_ARM(PWS_BANK_IMEM, 1), PWS_SP_ARM(PWS_BANK_IMEM, 2), PWS_SP_ARM(PWS_BANK_IMEM, 3),
    2 + 2 * PWS_POSITIONS, 3 + 2 * PWS_POSITIONS, /* RDRAM slots 0 and 3 */
};
static const uint8_t pws_rehearse_arms[] PWS_DATA = {
    PWS_SP_ARM(PWS_BANK_DMEM, -1), PWS_SP_ARM(PWS_BANK_DMEM, 2), PWS_SP_ARM(PWS_BANK_DMEM, 3),
    PWS_SP_ARM(PWS_BANK_IMEM, -1), PWS_SP_ARM(PWS_BANK_IMEM, 2), PWS_SP_ARM(PWS_BANK_IMEM, 3),
};
static const uint8_t pws_default_arms[] PWS_DATA = {
    0,
    PWS_SP_ARM(PWS_BANK_DMEM, 1), PWS_SP_ARM(PWS_BANK_DMEM, 3),
    PWS_SP_ARM(PWS_BANK_IMEM, 1), PWS_SP_ARM(PWS_BANK_IMEM, 3),
    2 + 2 * PWS_POSITIONS, 3 + 2 * PWS_POSITIONS, /* RDRAM slots 0 and 3 */
};
struct pws_cut { uint8_t bank; int8_t slot; uint8_t nop; };
static const struct pws_cut pws_cuts[] PWS_DATA = {
    {PWS_NO_STORE, 1, 0}, {PWS_NO_STORE, 2, 1}, {PWS_NO_STORE, 3, 2},
    {PWS_BANK_DMEM, 1, 0}, {PWS_BANK_DMEM, 2, 1}, {PWS_BANK_DMEM, 3, 2},
    {PWS_BANK_IMEM, 1, 0}, {PWS_BANK_IMEM, 2, 1}, {PWS_BANK_IMEM, 3, 2},
    {PWS_BANK_RDRAM, 0, 2}, {PWS_BANK_RDRAM, 1, 0}, {PWS_BANK_RDRAM, 2, 1}, {PWS_BANK_RDRAM, 3, 2},
};
static const struct pws_cut pws_pre_cuts[] PWS_DATA = {
    {PWS_NO_STORE, -2, 0}, {PWS_NO_STORE, -1, 1},
    {PWS_BANK_DMEM, -2, 0}, {PWS_BANK_DMEM, -1, 1},
    {PWS_BANK_IMEM, -2, 0}, {PWS_BANK_IMEM, -1, 1},
};
enum { PWS_REG_DMEM, PWS_REG_VI_INTR, PWS_REG_SP_PC, PWS_REG_ARMS };
static const int8_t pws_reg_slots[] PWS_DATA = {PWS_BEFORE_FIRST, 1, 2, 3, 4, 5, PWS_AFTER_SECOND};
enum { PWS_REG_SLOT_COUNT = sizeof pws_reg_slots / sizeof *pws_reg_slots };
static const struct pws_reg_target {
    uint32_t address, marker_bit;
} pws_reg_targets[] PWS_DATA = {
    [PWS_REG_VI_INTR] = {0xa440000cu, 2},
    [PWS_REG_SP_PC] = {0xa4080000u, 4},
};
enum {
    PWS_ROWS = PWS_ARMS * PWS_GAP_SLOTS * PWS_PHASES,
    PWS_POSITION_ROWS = (1 + 2 * PWS_POSITIONS + sizeof pws_rdram_slots) * PWS_PHASES,
    PWS_RESIDUE_BLOCK = sizeof pws_residue_arms * PWS_PHASES + 2,
    PWS_REHEARSE_BLOCK = PWS_PHASES + sizeof pws_rehearse_arms,
    PWS_RESIDUE_ROWS = 2 * PWS_RESIDUE_BLOCK + PWS_REHEARSAL_SLOTS * PWS_REHEARSE_BLOCK,
    PWS_DEFAULT_ROWS = sizeof pws_default_arms * PWS_PHASES,
    PWS_CUT_BLOCK = sizeof pws_cuts / sizeof *pws_cuts * PWS_PHASES,
    PWS_CUT_ROWS = PWS_CUT_BLOCK + sizeof pws_pre_cuts / sizeof *pws_pre_cuts,
    PWS_REG_MARKERS = (PWS_REG_ARMS - 1) * PWS_REG_SLOT_COUNT,
    PWS_REG_SWEEP = (1 + PWS_REG_ARMS * PWS_REG_SLOT_COUNT) * PWS_PHASES,
    PWS_REG_ROWS = PWS_REG_SWEEP + PWS_REG_MARKERS,
    PWS_REG_VI_LINE = 0x3fe,
    PWS_BANKS = 2, PWS_WORDS = 3, PWS_WORD = 1,
    PWS_DEPTH_GUARD = 128, PWS_BANK_BIT = PRR_RI_BANK, PWS_BAD_RESTORE = 64, PWS_REG_EDGE_BRACKET = 96,
    PWS_SP_MASK = 1, PWS_VI_PENDING = 8, PWS_MI_MASK = PWS_SP_MASK | PRR_MI_SI,
};

struct pws_trace {
    struct prr_trace taps;
    struct accu_refresh_edge line;
    uint32_t ri_before, ri_start, ri_after, ri_end, odd;
};
struct pws_row {
    uint32_t cell, flags;
    int32_t clocks, contrast;
    uint32_t banks[PWS_BANKS][PWS_WORDS];
    struct pws_trace trace;
};
struct pws_device {
    uint32_t si, mi, dram, mask, sp, pc, full, busy;
};
struct pws_rehearsal {
    uint32_t stamp[3];
};
/* The fixed-pair packet appends this trailer after the last exported row. */
struct pws_position_packet {
    uint32_t before_pc, second_pc, rdram_address;
    uint32_t original[PWS_WORDS], restored[PWS_WORDS];
    uint32_t rcp_origin;
    uint32_t words[PWS_ROWS][PWS_WORDS];
};
struct pws_residue_packet {
    uint32_t rcp_origin_after;
    struct pws_rehearsal visit[PWS_RESIDUE_ROWS];
};
struct pws_pi_phase {
    uint32_t status;
    struct era_sample sample[PWS_PHASES];
};
struct pws_reg_state {
    uint32_t control, intr, horizontal, sp_pc, mi, busy;
};
struct pws_reg_sample {
    struct pws_reg_state before, after;
};
struct pws_reg_packet {
    struct pws_reg_state original, restored;
    struct pws_reg_sample sample[PWS_REG_ROWS];
};
struct pws_packet {
    uint32_t magic, version, profile, complete, flags, elapsed, code, first_pc, store_pc, slots_pc, drain_pc;
    uint32_t window[3], ram_before, ram_after;
    struct pws_device before, after;
    uint32_t original[PWS_BANKS][PWS_WORDS], restored[PWS_BANKS][PWS_WORDS];
    struct pws_row rows[PWS_ROWS];
    struct pws_position_packet position;
    struct pws_residue_packet residue;
    struct pws_pi_phase pi[2];
    struct pws_reg_packet reg;
};
struct pws_cell { unsigned arm, gap, phase; };
struct pws_treatment { unsigned bank; int slot; };
struct pws_visit { unsigned cell, delay, baseline; bool late; const struct pws_cut *cut; };
struct pws_reg_visit { unsigned arm, phase; int slot; bool marker; };

#define PWS_WORK (*(struct pws_trace *)(void *)ACCU_SCRATCH(cop1_zero_live))
#define PWS_REHEARSAL (*(struct pws_rehearsal *)(void *)(ACCU_SCRATCH(cop1_zero_live) + PWS_REHEARSAL_OPEN))
#define PWS_REG_VALUE (*(uint32_t *)(void *)(ACCU_SCRATCH(cop1_zero_live) + PWS_REG_STORE_VALUE))
#define PWS_PACKET (*(struct pws_packet *)(void *)ACCU_SCRATCH(probe_packet))
extern const uint32_t pws_image[], pws_end[], pws_first[], pws_store[], pws_slots[], pws_drain[], pws_ops[];
extern const uint32_t pws_open_pad[], pws_position_open[], pws_position_open_end[];
extern const uint32_t pws_warm_limit[], pws_line_age[], pws_ri_log[];
extern const uint32_t pws_rehearse[], pws_delay_jump[], pws_delay[], pws_rehearse_end[], pws_rehearse_ops[];
extern const uint32_t pws_si_mask[], pws_default_si_mask[];
extern const uint32_t pws_gap_select[], pws_pre_store[], pws_pre_store_end[], pws_cut_ops[];
extern const uint32_t pws_store_value[], pws_reg_ops[];
extern const uint32_t pws_line_start[], pws_reg_edge[], pws_reg_edge_end[], pws_reg_warm[];
static const uint32_t pws_values[PWS_BANKS][PWS_WORDS] = {
    {0x37eab552, 0x79318f26, 0xc94a174e}, {0xa9c54163, 0xd60259c8, 0x27b193de},
};
static const uint32_t pws_rdram_values[PWS_WORDS] PWS_DATA = {0xb8f0db13, 0x426f5e9b, 0xf9436005};

_Static_assert(offsetof(struct pws_trace, line) == PWS_LINE &&
               offsetof(struct pws_trace, ri_before) == PWS_RI_BEFORE &&
               offsetof(struct pws_trace, ri_end) == PWS_RI_END &&
               offsetof(struct pws_trace, odd) == PWS_ODD && sizeof PWS_WORK == PWS_TRACE_BYTES &&
               PWS_RESIDUE_ROWS <= PWS_ROWS && PWS_CUT_ROWS <= PWS_RESIDUE_ROWS &&
               PWS_REHEARSAL_OPEN + sizeof PWS_REHEARSAL <= ACCU_cop1_zero_live_BYTES &&
               PWS_REG_STORE_VALUE == PWS_REHEARSAL_OPEN + sizeof PWS_REHEARSAL &&
               PWS_REG_STORE_VALUE + sizeof PWS_REG_VALUE <= ACCU_cop1_zero_live_BYTES &&
               PWS_REG_ROWS <= PWS_RESIDUE_ROWS &&
               offsetof(struct pws_packet, rows) == 176 && sizeof(struct pws_row) == 160 &&
               PWS_POSITION_ROWS <= PWS_ROWS && ACCU_si_scratch_BYTES >= 16 &&
               offsetof(struct pws_position_packet, words) == 40 &&
               sizeof PWS_PACKET <= ACCU_probe_packet_BYTES, "PWS1 capture layout");

static struct pws_cell pws_describe(unsigned cell)
{
    return (struct pws_cell){cell / PWS_PHASES % PWS_ARMS, cell / (PWS_PHASES * PWS_ARMS), cell % PWS_PHASES};
}

static volatile uint32_t *pws_bank(unsigned i)
{
    return (void *)(0xa40009fcu + i * 0x1000);
}

static volatile uint32_t *pws_rdram(void)
{
    return UncachedAddr(ACCU_SCRATCH(si_scratch));
}

static struct pws_treatment pws_position(unsigned cell)
{
    const unsigned arm = cell / PWS_PHASES;
    if (arm == 0)
        return (struct pws_treatment){PWS_NO_STORE, 0};
    const unsigned placement = arm - 1;
    if (placement < 2 * PWS_POSITIONS)
        return (struct pws_treatment){placement / PWS_POSITIONS, (int)(placement % PWS_POSITIONS) - 1};
    return (struct pws_treatment){PWS_BANK_RDRAM, pws_rdram_slots[placement - 2 * PWS_POSITIONS]};
}

static struct pws_visit pws_residue_visit(unsigned ordinal)
{
    if (ordinal < 2 * PWS_RESIDUE_BLOCK) {
        const unsigned within = ordinal % PWS_RESIDUE_BLOCK;
        const unsigned group = within / PWS_PHASES;
        const bool early_store = group == sizeof pws_residue_arms;
        const unsigned arm = early_store ? PWS_SP_ARM(within % PWS_PHASES, -1) : pws_residue_arms[group];
        const unsigned phase = early_store ? 0 : within % PWS_PHASES;
        return (struct pws_visit){.cell = arm * PWS_PHASES + phase, .baseline = ordinal - within + phase,
                                  .late = ordinal >= PWS_RESIDUE_BLOCK};
    }
    const unsigned index = ordinal - 2 * PWS_RESIDUE_BLOCK;
    const unsigned within = index % PWS_REHEARSE_BLOCK;
    const unsigned delay = index / PWS_REHEARSE_BLOCK + 1;
    if (within < PWS_PHASES)
        return (struct pws_visit){.cell = within, .delay = delay, .baseline = ordinal};
    return (struct pws_visit){.cell = pws_rehearse_arms[within - PWS_PHASES] * PWS_PHASES,
                              .delay = delay, .baseline = ordinal - within};
}

static struct pws_visit pws_default_visit(unsigned ordinal)
{
    const unsigned phase = ordinal % PWS_PHASES;
    return (struct pws_visit){.cell = pws_default_arms[ordinal / PWS_PHASES] * PWS_PHASES + phase,
                              .baseline = phase};
}

static struct pws_visit pws_cut_visit(unsigned ordinal)
{
    if (ordinal >= PWS_CUT_BLOCK) {
        const struct pws_cut *const cut = &pws_pre_cuts[ordinal - PWS_CUT_BLOCK];
        return (struct pws_visit){.baseline = PWS_CUT_BLOCK + cut->nop, .cut = cut};
    }
    const struct pws_cut *const cut = &pws_cuts[ordinal / PWS_PHASES];
    const unsigned phase = ordinal % PWS_PHASES;
    return (struct pws_visit){.cell = phase, .baseline = cut->nop * PWS_PHASES + phase, .cut = cut};
}

static struct pws_reg_visit pws_register_visit(unsigned cell)
{
    if (cell < PWS_PHASES)
        return (struct pws_reg_visit){.arm = PWS_REG_ARMS, .phase = cell};
    const bool marker = cell >= PWS_REG_SWEEP;
    const unsigned placement = marker ? cell - PWS_REG_SWEEP : cell / PWS_PHASES - 1;
    return (struct pws_reg_visit){
        .arm = placement / PWS_REG_SLOT_COUNT + (marker ? 1 : 0),
        .phase = marker ? 0 : cell % PWS_PHASES,
        .slot = pws_reg_slots[placement % PWS_REG_SLOT_COUNT], .marker = marker,
    };
}

static bool pws_reverse(unsigned profile, bool compact)
{
    return compact ? profile == ACCU_RECIPROCAL_REVERSE :
        profile == PWS_REVERSE || profile == PWS_POSITION_REVERSE || profile == PWS_RESIDUE_REVERSE ||
        profile == PWS_CUT_REVERSE || profile == PWS_REGISTER_REVERSE;
}

static struct pws_reg_state pws_register_state(void)
{
    const volatile uint32_t *const vi = (void *)0xa4400000u;
    return (struct pws_reg_state){
        vi[0], vi[3], vi[9], *(volatile uint32_t *)0xa4080000u, pzf_mi[2], accu_refresh_devices_busy(),
    };
}

static struct pws_device pws_devices(void)
{
    const volatile uint32_t *const sp = (void *)0xa4040000u;
    return (struct pws_device){pzf_si[6], pzf_mi[2] & PWS_MI_MASK, pzf_si[0], pzf_mi[3], sp[4],
                               *(volatile uint32_t *)0xa4080000u, sp[5], sp[6]};
}

static bool pws_idle(struct pws_device d)
{
    return prr_idle(d.si, d.mi) && !(d.mi & PWS_SP_MASK) &&
           (d.sp & 0xd) == 1 && !d.full && !d.busy && !accu_refresh_devices_busy();
}

PWS_TEXT static bool pws_sample_pi(struct pws_pi_phase *pi, uint32_t dpc_origin)
{
    const volatile uint32_t *const status = (void *)0xa4600010u;
    pi->status = *status;
    if (pi->status & 3)
        return false;

    /* PI_STATUS uses the phase-swept single-load sampler before the
       PIF/VI aperture. The Count gate has no input from the DPC fit. */
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    volatile uint32_t *const prime = UncachedAddr(ACCU_SCRATCH(dcr_source) + ERA_PRIMER_OFFSET);
    *prime = ERA_PRIMER_WORD;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_work), sizeof(struct era_sample));
    volatile struct era_sample *const sample = UncachedAddr(ACCU_SCRATCH(dcr_work));
    accu_install_code(ACCU_SCRATCH(dcr_code), accu_era_image,
                      sizeof(uint32_t) * (accu_era_end - accu_era_image));
    while (C0_COUNT() >= UINT32_MAX - 0x20000u) {}
    bool aligned = true;
    for (unsigned phase = 0; phase < PWS_PHASES; ++phase) {
        sample->edge[1] = 0;
        ((era_sampler *)(uintptr_t)ERA_CODE)((uintptr_t)status, (uintptr_t)prime,
                                            (struct era_sample *)sample, phase);
        pi->sample[phase] = *sample;
        uint32_t clocks;
        if (!sample->edge[1] || sample->edge[1] - sample->edge[0] > 96 ||
            (sample->ri[0] ^ sample->ri[1]) != PWS_BANK_BIT || !(sample->ri[0] & PRR_RI_ENABLE) ||
            sample->prime_value != ERA_PRIMER_WORD || sample->value != pi->status ||
            sample->used != pi->status || !accu_count_phase_cycles(sample->stamp, &clocks) ||
            2u * (sample->stamp[2] % 3u) + sample->stamp[1] - sample->stamp[0] - 1u != phase)
            return false;
        /* A distinct PI return picks out one of the three CPU/RCP
           residues. Compare it with the independently sampled DPC. */
        const unsigned relative = 2 * ((sample->stamp[2] - dpc_origin) % 3) +
            (sample->stamp[1] - sample->stamp[0] - 1u);
        aligned &= clocks == 27u + (relative % 3 == 0);
    }
    return aligned;
}

PWS_TEXT static void pws_capture(struct accu_result *result)
{
    struct pws_packet *const p = &PWS_PACKET;
    size_t bytes = offsetof(struct pws_packet, rows) + p->complete * sizeof p->rows[0];
    /* The shared SP/video cleanup has restored both complete banks.
       Confirm the words around each posted-store target. */
    if (!(p->flags & PRR_SETUP)) {
        for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
            for (unsigned word = 0; word < PWS_WORDS; ++word) {
                p->restored[bank][word] = pws_bank(bank)[word];
                if (p->restored[bank][word] != p->original[bank][word])
                    p->flags |= PWS_BAD_RESTORE;
            }
    }
    if (result->kind == ACCU_FAULT)
        p->flags |= PRR_SETUP;
    if (p->version >= 4) {
        struct pws_position_packet *const pos = &p->position;
        if (pos->rdram_address) {
            volatile uint32_t *const rdram = pws_rdram();
            for (unsigned word = 0; word < PWS_WORDS; ++word)
                rdram[word] = pos->original[word];
            __asm__ volatile("sync" ::: "memory");
            for (unsigned word = 0; word < PWS_WORDS; ++word) {
                pos->restored[word] = rdram[word];
                if (pos->restored[word] != pos->original[word])
                    p->flags |= PWS_BAD_RESTORE;
            }
        }
        const size_t more = offsetof(struct pws_position_packet, words) + p->complete * sizeof pos->words[0];
        memmove((char *)p + bytes, pos, more);
        bytes += more;
    }
    if (p->version >= 5) {
        const size_t more = offsetof(struct pws_residue_packet, visit) + p->complete * sizeof p->residue.visit[0];
        memmove((char *)p + bytes, &p->residue, more);
        bytes += more;
    }
    if (p->version >= PWS_CUT_VERSION) {
        memmove((char *)p + bytes, p->pi, sizeof p->pi);
        bytes += sizeof p->pi;
    }
    if (p->version == PWS_REGISTER_VERSION) {
        struct pws_reg_packet *const reg = &p->reg;
        reg->restored = pws_register_state();
        if (memcmp(&reg->restored, &reg->original, sizeof reg->original))
            p->flags |= PWS_BAD_RESTORE;
        const size_t more = offsetof(struct pws_reg_packet, sample) + p->complete * sizeof reg->sample[0];
        memmove((char *)p + bytes, reg, more);
        bytes += more;
    }
    if (result->kind != ACCU_FAULT)
        accu_exact_scored(result, p->flags, PRR_TIMING);
    p->elapsed = C0_COUNT() - p->elapsed;
    accu_probe_capture(p->version == PWS_DEFAULT_VERSION ? PWS_DEFAULT_ID : MAP_PIF_BOOT_ROM, p, bytes);
}

static uint32_t pws_jump(const uint32_t *target)
{
    return 0x08000000u | (((PRR_CODE + 4 * (target - pws_image)) >> 2) & 0x03ffffffu);
}

PWS_TEXT static void pws_install(struct pws_visit visit, unsigned version, size_t bytes)
{
    const unsigned cell = visit.cell;
    uint32_t image[PRR_CODE_BYTES / sizeof(uint32_t)];
    const size_t linked = version == PWS_REGISTER_VERSION ?
        sizeof(uint32_t) * (pws_rehearse_end - pws_image) : bytes;
    memcpy(image, pws_image, linked);
    if (version >= 4) {
        const bool registers = version == PWS_REGISTER_VERSION;
        const struct pws_reg_visit reg = registers ? pws_register_visit(cell) : (struct pws_reg_visit){0};
        const struct pws_treatment treatment = registers ?
            (struct pws_treatment){reg.arm == PWS_REG_ARMS ? PWS_NO_STORE : PWS_BANK_DMEM, reg.slot} : visit.cut ?
            (struct pws_treatment){visit.cut->bank, visit.cut->slot} : pws_position(cell);
        const int slot = treatment.slot;
        memcpy(image + (pws_open_pad - pws_image), pws_position_open,
               sizeof(uint32_t) * (pws_position_open_end - pws_position_open));
        image[pws_slots - pws_image + PWS_GAP_SLOTS - 1] = pws_ops[0];
        if (visit.cut && slot < 0) {
            /* Move one ALU instruction across the store before the LW. */
            memcpy(image + (pws_gap_select - pws_image), pws_pre_store,
                   sizeof(uint32_t) * (pws_pre_store_end - pws_pre_store));
            image[pws_first - pws_image - 3 - slot] = pws_cut_ops[0];
        } else if (visit.cut) {
            /* Two ALU instructions occupy the same three-slot span
               as the store. Slot zero shares the slot-three dry arm. */
            const int opening = slot == 0 ? 3 : slot;
            unsigned op = 0;
            for (int at = 1; at <= 3; ++at)
                if (at != opening)
                    image[pws_store - pws_image + at] = pws_cut_ops[op++];
        }
        if (treatment.bank != PWS_NO_STORE) {
            const uint32_t *const pc = slot < 0 ? pws_first + slot :
                slot == PWS_AFTER_SECOND ? pws_drain : pws_store + slot;
            image[pc - pws_image] = pws_ops[1];
        }
    } else {
        const struct pws_cell short_pair = pws_describe(cell);
        image[pws_slots - pws_image + short_pair.gap] = pws_ops[0];
        if (short_pair.arm)
            image[(short_pair.arm >= PWS_AFTER_IMEM ? pws_drain : pws_store) - pws_image] = pws_ops[1];
    }
    if (version >= 5) {
        image[pws_warm_limit - pws_image] = pws_rehearse_ops[0];
        if (visit.late)
            image[pws_line_age - pws_image] = pws_rehearse_ops[1];
        image[pws_ri_log - pws_image] = pws_jump(pws_rehearse);
        image[pws_ri_log - pws_image + 1] = 0;
        image[pws_delay_jump - pws_image] = pws_jump(pws_delay + PWS_REHEARSAL_SLOTS - visit.delay);
    }
    if (version == PWS_REGISTER_VERSION) {
        memcpy(image + (pws_store_value - pws_image), pws_reg_ops, 2 * sizeof *pws_reg_ops);
        const size_t edge = sizeof(uint32_t) * (pws_reg_edge_end - pws_reg_edge);
        memcpy((char *)image + linked, pws_reg_edge, edge);
        memset((char *)image + linked + edge, 0, bytes - linked - edge);
        image[pws_line_start - pws_image] = pws_jump(pws_rehearse_end);
        image[pws_line_start - pws_image + 1] = 0;
        image[pws_warm_limit - pws_image] = *pws_reg_warm;
    }
    if (version == PWS_DEFAULT_VERSION || version >= PWS_CUT_VERSION)
        image[pws_si_mask - pws_image] = pws_default_si_mask[0];
    accu_install_code(ACCU_SCRATCH(si_stream_code), image, bytes);
}

PWS_TEXT static unsigned pws_check(const struct pws_packet *p, struct pws_row *r, struct pws_visit visit)
{
    const struct pws_trace *const s = &r->trace;
    const struct prr_trace *const t = &s->taps;
    const bool registers = p->version == PWS_REGISTER_VERSION;
    const unsigned phase = registers ? pws_register_visit(visit.cell).phase : visit.cell % PWS_PHASES;
    const unsigned line_age = visit.late ? PWS_LATE_LINE_AGE : PWS_LINE_AGE;
    unsigned flags = 0;
    if (t->pre_status != p->before.si || t->post_status != p->before.si ||
        (t->pre_mi & PWS_MI_MASK) != p->before.mi || (t->post_mi & PWS_MI_MASK) != p->before.mi)
        flags |= PRR_STATE;
    if (!prr_taps(t->anchor_open) || !prr_taps(t->anchor_close) ||
        !prr_taps(t->open) || !prr_taps(t->close) ||
        t->anchor_open[2] - t->quiet < PRR_QUIET ||
        prr_clocks(t->anchor_open, 2, t->anchor_close, 0) < PRR_PIF_MIN ||
        t->anchor_close[0] - t->anchor_open[2] > 2048 ||
        t->close[0] - t->open[2] > 1024 || t->post_count - t->close[2] > 512 ||
        prr_clocks(t->anchor_close, 0, t->open, 2) != PWS_BASE_GAP + (int)phase - (p->version >= 4))
        flags |= PRR_STAMPS;
    /* The entire bracket fits one blank scan line with clearance
       at both ends. Equal BANK reads less than one line apart
       exclude a transition during the measured work. */
    if (s->line.upper - s->line.lower > (registers ? PWS_REG_EDGE_BRACKET : PWS_LINE_BRACKET) ||
        s->line.upper == s->line.lower || (registers && !(s->ri_before & PWS_BANK_BIT)) ||
        s->ri_start - s->line.upper < line_age ||
        s->ri_end - s->line.lower > PRR_LINE_COUNT - PWS_DEPTH_GUARD ||
        !(s->ri_before & PRR_RI_ENABLE) || s->ri_before != s->ri_after ||
        s->ri_end - t->close[2] > PWS_DEPTH_GUARD)
        flags |= PRR_REFRESH;
    if (p->version >= 5) {
        const uint32_t *const stamp = p->residue.visit[r - p->rows].stamp;
        if (!prr_taps(stamp) || prr_clocks(stamp, 2, t->anchor_open, 0) != PWS_REHEARSAL_CLOCKS + (int)visit.delay ||
            (registers ? t->second_use != PWS_BANK_BIT : t->second_use < 64 || t->second_use > 480))
            flags |= PRR_STAMPS;
        if (s->ri_start - s->line.upper > line_age + 16)
            flags |= PRR_REFRESH;
    }
    if (t->first_value || t->second_value || t->first_use || t->anchor_value != p->ram_before)
        flags |= PRR_VALUE;
    if (!(flags & PRR_STAMPS))
        r->clocks = prr_clocks(t->open, 2, t->close, 0);
    return flags;
}

PWS_TEXT static void pws_measure(struct pws_packet *p, struct pws_row *r, unsigned i, struct pws_visit visit)
{
    const bool position = p->version >= 4;
    const bool registers = p->version == PWS_REGISTER_VERSION;
    const struct pws_reg_visit reg = registers ? pws_register_visit(i) : (struct pws_reg_visit){0};
    const unsigned phase = registers ? reg.phase : visit.cell % PWS_PHASES;
    const unsigned arm = pws_describe(visit.cell).arm;
    const unsigned target = registers ? (reg.arm == PWS_REG_DMEM ? PWS_BANK_DMEM : PWS_NO_STORE) :
        visit.cut ? visit.cut->bank : position ? pws_position(visit.cell).bank :
        arm == PWS_NONE ? PWS_NO_STORE : arm == PWS_IMEM || arm == PWS_AFTER_IMEM;
    volatile uint32_t *const rdram = pws_rdram();
    for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            pws_bank(bank)[word] = pws_values[bank][word];
    if (position)
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            rdram[word] = pws_rdram_values[word];
    __asm__ volatile("sync" ::: "memory");
    PWS_WORK = (struct pws_trace){.odd = phase % 2};
    if (p->version >= 5)
        PWS_REHEARSAL = (struct pws_rehearsal){0};
    r->cell = i;
    volatile uint32_t *address = &(target == PWS_BANK_RDRAM ? rdram : pws_bank(target == PWS_BANK_IMEM))[PWS_WORD];
    const struct pws_reg_target *const device = registers && reg.arm > PWS_REG_DMEM && reg.arm < PWS_REG_ARMS ?
        &pws_reg_targets[reg.arm] : NULL;
    struct pws_reg_sample *const sample = registers ? &p->reg.sample[r - p->rows] : NULL;
    const uint32_t idle = reg.arm == PWS_REG_SP_PC ? p->before.pc : PWS_REG_VI_LINE;
    const uint32_t marker = device ? idle ^ device->marker_bit : 0;
    if (registers) {
        if (device)
            address = (void *)(uintptr_t)device->address;
        PWS_REG_VALUE = device ? (reg.marker ? marker : idle) : PWS_STORE_VALUE;
        sample->before = pws_register_state();
    }
    ((prr_runner *)ACCU_SCRATCH(si_stream_code))(&PWS_WORK.taps, PRR_ROM_LAST, (uintptr_t)address,
        PWS_BASE_GAP / 2 + phase / 2 - PZF_GAP_OVERHEAD);
    if (registers) {
        sample->after = pws_register_state();
        if (reg.marker) {
            *address = idle;
            __asm__ volatile("sync" ::: "memory");
        }
    }
    r->trace = PWS_WORK;
    if (p->version >= 5)
        p->residue.visit[r - p->rows] = PWS_REHEARSAL;
    r->flags = pws_check(p, r, visit);
    if (registers) {
        const struct pws_reg_state *const before = &sample->before, *const after = &sample->after;
        const uint32_t intr = PWS_REG_VI_LINE;
        if (before->control || after->control ||
            before->mi != after->mi || before->mi != r->trace.taps.pre_mi || before->mi != r->trace.taps.post_mi ||
            before->busy || after->busy)
            r->flags |= PRR_STATE;
        if (before->horizontal || after->horizontal || before->intr != intr || before->sp_pc != p->before.pc ||
            after->intr != (reg.marker && reg.arm == PWS_REG_VI_INTR ? marker : intr) ||
            after->sp_pc != (reg.marker && reg.arm == PWS_REG_SP_PC ? marker : p->before.pc))
            r->flags |= PRR_VALUE;
    }
    for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
        for (unsigned word = 0; word < PWS_WORDS; ++word) {
            const uint32_t expected = bank == target && word == PWS_WORD ? PWS_STORE_VALUE : pws_values[bank][word];
            r->banks[bank][word] = pws_bank(bank)[word];
            if (r->banks[bank][word] != expected)
                r->flags |= PRR_VALUE;
        }
    if (position)
        for (unsigned word = 0; word < PWS_WORDS; ++word) {
            const uint32_t expected = target == PWS_BANK_RDRAM && word == PWS_WORD ? PWS_STORE_VALUE :
                pws_rdram_values[word];
            const uint32_t value = rdram[word];
            p->position.words[r - p->rows][word] = value;
            if (value != expected)
                r->flags |= PRR_VALUE;
        }
    p->flags |= r->flags;
}

static int pws_cut_contrast(const struct pws_cut *cut, unsigned residue)
{
    if (cut->bank == PWS_NO_STORE)
        return 0;
    if (cut->slot == 3)
        return cut->bank == PWS_BANK_RDRAM ? 18 : 6;
    if (cut->bank == PWS_BANK_RDRAM && cut->slot == 0)
        return 12;
    if (cut->bank != PWS_BANK_RDRAM && cut->slot == 1)
        return 0;

    /* The PI and DPC fits agree on the Count residue. The new cuts
       have measured predictions for SI closes in classes zero and
       two. A close in class one still supplies all the observations. */
    if (residue == 1)
        return -1;
    if (cut->bank == PWS_BANK_RDRAM)
        return 18;
    return cut->slot == -1 || residue == 2 ? 6 : 0;
}

static int pws_register_contrast(struct pws_reg_visit reg, unsigned residue)
{
    if (reg.arm == PWS_REG_ARMS || reg.slot == 1 || reg.slot == PWS_AFTER_SECOND)
        return 0;
    if (reg.slot == 2 || (reg.slot == PWS_BEFORE_FIRST && reg.phase == 0)) {
        /* The SI close can select either side of the issue boundary.
           The independent PI and DPC references identify that phase.
           Retain class 1 at the unresolved edges without a timing grade. */
        return residue == 1 ? -1 : residue == 2 ? 6 : 0;
    }
    return 6;
}

PWS_TEXT static void pws_grade(struct pws_packet *p)
{
    static const uint16_t nop[PWS_GAP_SLOTS] = {719, 718, 723, 722, 721, 721};
    const uint32_t *const anchor = p->rows[0].trace.taps.anchor_close;
    const bool compact = p->version == PWS_DEFAULT_VERSION;
    const bool reverse = pws_reverse(p->profile, compact);
    for (unsigned i = 0; i < p->complete; ++i) {
        struct pws_row *const r = &p->rows[i];
        if (p->version == PWS_REGISTER_VERSION) {
            const struct pws_reg_visit reg = pws_register_visit(r->cell);
            const unsigned index = reverse ? p->complete - 1 - reg.phase : reg.phase;
            const uint32_t *const close = r->trace.taps.anchor_close;
            const unsigned residue = (2 * ((close[0] - p->position.rcp_origin) % 3) + prr_half(close)) % 3;
            const int expected = pws_register_contrast(reg, residue);
            r->contrast = r->clocks - p->rows[index].clocks;
            if ((expected >= 0 && (r->clocks != 722 - (int)reg.phase + expected || r->contrast != expected)) ||
                prr_clocks(anchor, 0, close, 0) % PRR_PIF_CLOCKS)
                r->flags |= PRR_TIMING;
            p->flags |= r->flags;
            continue;
        }
        if (p->version == PWS_CUT_VERSION) {
            const struct pws_visit visit = pws_cut_visit(r->cell);
            const struct pws_cut *const cut = visit.cut;
            const unsigned index = reverse ? p->complete - 1 - visit.baseline : visit.baseline;
            const int base = 722 - (int)visit.cell;
            const uint32_t *const close = r->trace.taps.anchor_close;
            const unsigned residue = (2 * ((close[0] - p->position.rcp_origin) % 3) + prr_half(close)) % 3;
            const int expected = pws_cut_contrast(cut, residue);
            r->contrast = r->clocks - p->rows[index].clocks;
            if ((expected >= 0 && (r->clocks != base + expected || r->contrast != expected)) ||
                prr_clocks(anchor, 0, close, 0) % PRR_PIF_CLOCKS)
                r->flags |= PRR_TIMING;
            p->flags |= r->flags;
            continue;
        }
        if (p->version >= 4) {
            const struct pws_visit visit = compact ? pws_default_visit(r->cell) :
                p->version == 5 ? pws_residue_visit(r->cell) :
                (struct pws_visit){.cell = r->cell, .baseline = r->cell % PWS_PHASES};
            const struct pws_treatment treatment = pws_position(visit.cell);
            const unsigned phase = visit.cell % PWS_PHASES;
            const unsigned index = reverse ? p->complete - 1 - visit.baseline : visit.baseline;
            int expected = 0;
            if (treatment.bank == PWS_BANK_RDRAM && treatment.slot != PWS_AFTER_SECOND) {
                /* Before either return, the earlier KSEG1 store costs
                   a further turn only on the last SI opening. */
                expected = treatment.slot == 0 ? 12 : 18;
                if (treatment.slot == PWS_BEFORE_FIRST && phase == 5)
                    expected += 6;
            } else if (treatment.bank < PWS_BANKS) {
                /* Either SP bank loses one turn with at most two
                   independent slots left before the second demand.
                   The pre-first store has its own phase transition. */
                if ((treatment.slot >= 3 && treatment.slot < PWS_AFTER_SECOND) ||
                    (treatment.slot == PWS_BEFORE_FIRST && phase != 0))
                    expected = 6;
            }
            r->contrast = r->clocks - p->rows[index].clocks;
            /* The pre-first phase-zero and middle-slot edges vary
               across cold boots even with the same SI opening.
               Keep their exact clocks and the independent RCP
               reference while leaving those edges observational. */
            const bool timing = compact || treatment.bank >= PWS_BANKS ||
                (treatment.slot != 2 && (treatment.slot != PWS_BEFORE_FIRST || phase != 0));
            if ((timing && (r->clocks != 722 - (int)phase + expected || r->contrast != expected)) ||
                ((compact || p->version == 4) &&
                 prr_clocks(anchor, 0, r->trace.taps.anchor_close, 0) % PRR_PIF_CLOCKS))
                r->flags |= PRR_TIMING;
            p->flags |= r->flags;
            continue;
        }
        const struct pws_cell c = pws_describe(r->cell);
        const unsigned control = r->cell - c.arm * PWS_PHASES;
        const unsigned index = p->profile == PWS_REVERSE ? PWS_ROWS - 1 - control : control;
        /* The store between demands loses one six-clock turn
           with zero or one independent slot before the next LW.
           Either bank recovers that turn at two slots. The store
           after both LWs gives the drain control. */
        const int expected = c.gap < 2 && (c.arm == PWS_IMEM || c.arm == PWS_DMEM) ? 6 : 0;
        r->contrast = r->clocks - p->rows[index].clocks;
        if (r->clocks != (int)nop[c.gap] - (int)c.phase + expected || r->contrast != expected ||
            prr_clocks(anchor, 0, r->trace.taps.anchor_close, 0) % PRR_PIF_CLOCKS)
            r->flags |= PRR_TIMING;
        p->flags |= r->flags;
    }
}

PWS_TEXT static void pws_run(struct accu_result *result, unsigned profile, bool compact)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TV_REGION);
        return;
    }
    if (!accu_probe_claim_sp_video(result))
        return;
    struct pws_packet *const p = &PWS_PACKET;
    const bool residue = !compact && (profile == PWS_RESIDUE_FORWARD || profile == PWS_RESIDUE_REVERSE);
    const bool cuts = !compact && (profile == PWS_CUT_FORWARD || profile == PWS_CUT_REVERSE);
    const bool registers = !compact && (profile == PWS_REGISTER_FORWARD || profile == PWS_REGISTER_REVERSE);
    const bool position = compact || residue || cuts || registers ||
        profile == PWS_POSITION_FORWARD || profile == PWS_POSITION_REVERSE;
    const bool rehearse = compact || residue || cuts || registers;
    const bool reverse = pws_reverse(profile, compact);
    size_t bytes = sizeof(uint32_t) * ((rehearse ? pws_rehearse_end : pws_end) - pws_image);
    if (registers)
        bytes = (bytes + sizeof(uint32_t) * (pws_reg_edge_end - pws_reg_edge) + 31) & ~(size_t)31;
    const unsigned rows = registers ? PWS_REG_ROWS : compact ? PWS_DEFAULT_ROWS :
        cuts ? PWS_CUT_ROWS : residue ? PWS_RESIDUE_ROWS :
        position ? PWS_POSITION_ROWS : PWS_ROWS;
    *p = (struct pws_packet){
        .magic = PWS_MAGIC, .version = registers ? PWS_REGISTER_VERSION : compact ? PWS_DEFAULT_VERSION : cuts ? PWS_CUT_VERSION :
            residue ? 5 : position ? 4 : 2,
        .profile = profile, .elapsed = C0_COUNT(),
        .code = PRR_CODE, .first_pc = PRR_CODE + 4 * (pws_first - pws_image),
        .store_pc = PRR_CODE + 4 * (pws_store - pws_image),
        .slots_pc = PRR_CODE + 4 * (pws_slots - pws_image), .drain_pc = PRR_CODE + 4 * (pws_drain - pws_image),
    };
    C0_WRITE_STATUS(C0_STATUS() & ~1u);
    if (registers) {
        p->reg.original = pws_register_state();
        /* VI_CURRENT acknowledges pending VI. The parked compare
           leaves an inherited request intact for the owner. */
        if (p->reg.original.mi & PWS_VI_PENDING)
            accu_on_cleanup(accu_probe_restore_sp_video_preserve_vi_irq);
        /* Park the compare outside the NTSC field before crossing the
           empty field. Stopping scanout also halts CURRENT. The
           register visits qualify their aperture against RI BANK. */
        *(volatile uint32_t *)0xa440000cu = PWS_REG_VI_LINE;
    }
    accu_after_cleanup(pws_capture);
    /* Acquire the independent DPC read-return phase with settled
       video and enabled refresh before staging the live sampler. */
    if (bytes > PRR_CODE_BYTES || !accu_probe_quiet_ntsc_video() ||
        (position && !accu_rdp_entry_phase(&p->position.rcp_origin)) ||
        ((cuts || registers) && !pws_sample_pi(&p->pi[0], p->position.rcp_origin)) ||
        (!registers && !accu_vi_start_scanout(0x13016, 0, 0x03ff0000))) {
        p->flags |= PRR_SETUP;
        return;
    }
    const volatile uint32_t *const video = (void *)0xa4400000u;
    p->window[0] = video[7];
    p->window[1] = video[9];
    p->window[2] = video[10];
    p->before = pws_devices();
    /* Earlier SI tests can leave DMA_ERROR latched. Default checks that
       each visit and the final snapshot preserve the inherited status. */
    if (p->window[0] != 3093 || p->window[1] != 0 || p->window[2] != 0x03ff0000 ||
        !pws_idle(p->before) || (!compact && !cuts && !registers && (p->before.si & PRR_SI_ERROR))) {
        p->flags |= PRR_SETUP;
        return;
    }
    p->ram_before = pzf_ram[PZF_RAM_WORDS - 1];
    for (unsigned bank = 0; bank < PWS_BANKS; ++bank)
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            p->original[bank][word] = pws_bank(bank)[word];
    if (position) {
        volatile const uint32_t *const rdram = pws_rdram();
        data_cache_hit_writeback_invalidate(ACCU_SCRATCH(si_scratch), 16);
        p->position.before_pc = p->first_pc - 4;
        p->position.second_pc = p->slots_pc + 4 * (PWS_GAP_SLOTS - 1);
        for (unsigned word = 0; word < PWS_WORDS; ++word)
            p->position.original[word] = rdram[word];
        p->position.rdram_address = (uintptr_t)&rdram[PWS_WORD];
    }
    for (unsigned i = 0; i < rows; ++i) {
        const unsigned cell = reverse ? rows - 1 - i : i;
        const struct pws_visit visit = compact ? pws_default_visit(cell) : cuts ? pws_cut_visit(cell) :
            residue ? pws_residue_visit(cell) : (struct pws_visit){.cell = cell};
        const bool new_image = registers ?
            cell >= PWS_REG_SWEEP || cell % PWS_PHASES == (reverse ? PWS_PHASES - 1u : 0u) :
            residue || (cuts && cell >= PWS_CUT_BLOCK) || i % PWS_PHASES == 0;
        if (new_image)
            pws_install(visit, p->version, bytes);
        pws_measure(p, &p->rows[p->complete++], cell, visit);
        if (p->flags & (PRR_STATE | PRR_VALUE))
            break;
    }
    p->after = pws_devices();
    if (!pws_idle(p->after) || memcmp(&p->before, &p->after, sizeof p->before))
        p->flags |= PRR_STATE;
    if (!(p->flags & PRR_STATE))
        p->ram_after = pzf_ram[PZF_RAM_WORDS - 1];
    if (p->ram_after != p->ram_before)
        p->flags |= PRR_VALUE;
    if (rehearse && (!accu_probe_quiet_ntsc_video() || !accu_rdp_entry_phase(&p->residue.rcp_origin_after) ||
        (p->residue.rcp_origin_after - p->position.rcp_origin) % 3 != 0 ||
        ((cuts || registers) && !pws_sample_pi(&p->pi[1], p->residue.rcp_origin_after))))
        p->flags |= PRR_SETUP;
    if (!p->flags)
        pws_grade(p);
}

PWS_TEXT static void pws_default(struct accu_result *result)
{
    pws_run(result, accu_test_argument(), true);
}

static const struct accu_parameter_range pws_default_range = {
    ACCU_RECIPROCAL_FORWARD, ACCU_RECIPROCAL_REVERSE, 1, "PIF posted-store controls in forward or reverse order",
};
static const struct accu_parameters pws_default_parameters = {.ranges = &pws_default_range, .range_count = 1};
const struct accu_test_meta accu_pif_posted_store_meta = {.parameters = &pws_default_parameters};

ACCU_TEST_TABLE(accu_pif_posted_store_tests) = {
    {PWS_DEFAULT_ID, "si.pif-posted-store-turn", pws_default, .flags = ACCU_TEST_QUIET, .meta = &accu_pif_posted_store_meta},
    {0},
};
