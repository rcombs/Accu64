#include "mmio_pif_sp_layout.h"

enum { PSP_MAGIC = 0x50535031, PSP_TAPS = 5 };
enum { PSP_DRY_A, PSP_PIF, PSP_MI, PSP_DRY_B, PSP_ARMS };
enum { PSP_IP2 = 0x400, PSP_BANK = 0x10000 };
enum { PSP_BAD_SETUP = 1, PSP_BAD_CPU = 2, PSP_BAD_PAYLOAD = 4, PSP_BAD_TAP = 8,
       PSP_BAD_INTERIOR = 16, PSP_BAD_SI = 32 };
enum { PSP_SI_OFFSET = 0x100, PSP_SI_WORDS = 16, PSP_SI_IRQ = 2, PSP_SI_ERROR = 8 };

struct psp_plan {
    uint32_t target, phase;
    struct aperture edge;
    uint32_t ri_lo, ri_hi;
    struct aperture release, access;
    uint32_t value, cause_before, cause_after;
    struct aperture irq, cause;
    uint32_t si_target;
    struct aperture si_offer;
};

struct psp_tap {
    uint32_t head, tail, busy;
};

struct psp_row {
    struct psp_plan cpu;
    uint32_t visit, arm, delay, flags, ri_after, status, cursor, mi, si_status;
    uint32_t si_final_status, si_final_mi;
    struct aperture si_settle;
    struct psp_tap taps[PSP_TAPS];
};

struct psp_packet {
    uint32_t magic, version, count, stride, flags, access_pc, entry, source, pif_word;
    uint32_t vi_control, vi_h_start, vi_v_start, before, after_head, after_tail;
    uint32_t si_destination, si_packet[PSP_SI_WORDS];
    struct psp_row rows[];
};

#define PIF_SP (*(struct psp_packet *)ACCU_SCRATCH(probe_packet))

static const uint16_t psp_delays[] = {55, 64, 70, 74, 78, 82, 86, 91, 104, 120, 200, 336,
                                     368, 380, 392, 404, 416, 428, 440, 452, 478};
static const uint16_t psp_si_delays[] = {900, 1600, 2300, 2700, 2850, 2925, 3000, 3075, 3150, 3300, 3550};
static const uint16_t psp_phases[] = {160, 800};
#define PSP_COUNT(array) (sizeof(array) / sizeof((array)[0]))

extern const uint32_t accu_psp_image[], accu_psp_image_end[], accu_psp_access[];
extern const uint32_t accu_psp_worker[], accu_psp_worker_delay[], accu_psp_worker_end[];

_Static_assert(sizeof(struct psp_plan) == PSP_SI_HI + 4 &&
               offsetof(struct psp_plan, access) == PSP_OPEN &&
               offsetof(struct psp_plan, cause_after) == PSP_CAUSE_AFTER,
               "PSP CPU sampler layout");
_Static_assert(PSP_RESULT + PSP_TAPS * sizeof(struct psp_tap) <= PSP_REG_SAVE &&
               PSP_REG_SAVE + 17 * 4 < PSP_LOCAL &&
               PSP_DMA_BYTES < PSP_SI_OFFSET - 4 &&
               PSP_SI_OFFSET + PSP_SI_WORDS * 4 + 4 <= ACCU_dcr_source_BYTES &&
               sizeof(struct psp_packet) + 2 * (PSP_COUNT(psp_delays) + PSP_COUNT(psp_si_delays)) * PSP_COUNT(psp_phases) *
               PSP_ARMS * sizeof(struct psp_row) <= ACCU_probe_packet_BYTES,
               "PSP result, worker save and payload storage");

static void psp_stage_worker(unsigned delay, uint32_t source)
{
    const unsigned delay_slot = accu_psp_worker_delay - accu_psp_worker;
    const unsigned words = accu_psp_worker_end - accu_psp_worker;
    for (unsigned i = 0; i < words; ++i)
        imem[RSP_ENTRY / 4 + i] = accu_psp_worker[i] | (i == delay_slot ? delay : 0);
    dmem[PSP_LOCAL / 4 - 1] = GUARD;
    for (unsigned i = 0; i < PSP_DMA_BYTES / 4; ++i)
        dmem[PSP_LOCAL / 4 + i] = NEW_TAG;
    dmem[(PSP_LOCAL + PSP_DMA_BYTES) / 4] = GUARD;
    for (unsigned i = 0; i < PSP_TAPS * 3; ++i)
        dmem[PSP_RESULT / 4 + i] = GUARD;
    *sp_pc = RSP_ENTRY;
    sp[0] = PSP_LOCAL;
    sp[1] = source;
    sp[4] = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR |
            SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_SET_INTR_BREAK;
    dma_barrier();
}

static bool psp_payload_valid(void)
{
    if (dmem[PSP_LOCAL / 4 - 1] != GUARD || dmem[(PSP_LOCAL + PSP_DMA_BYTES) / 4] != GUARD)
        return false;
    for (unsigned i = 0; i < PSP_DMA_BYTES / 4; ++i)
        if (dmem[PSP_LOCAL / 4 + i] != source_word(i))
            return false;
    return true;
}

static void psp_stage_si(void)
{
    volatile uint32_t *const dest = BUFFER + PSP_SI_OFFSET / 4;
    dest[-1] = GUARD;
    for (unsigned i = 0; i < PSP_SI_WORDS; ++i)
        dest[i] = ~PIF_SP.si_packet[i];
    dest[PSP_SI_WORDS] = GUARD;
    si[0] = PIF_SP.si_destination;
}

static bool psp_settle_si(struct psp_row *row)
{
    row->si_settle.lo = TICKS_READ();
    const bool ready = idle(si + 6, 3);
    row->si_settle.hi = TICKS_READ();
    row->si_final_status = si[6];
    row->si_final_mi = *mi_interrupt;
    if (!ready)
        return false;
    if (!(SAVED.pending & PSP_SI_IRQ))
        si[6] = 0;

    volatile const uint32_t *const dest = BUFFER + PSP_SI_OFFSET / 4;
    if (!(row->si_final_mi & PSP_SI_IRQ) || (row->si_final_status & PSP_SI_ERROR) ||
        dest[-1] != GUARD || dest[PSP_SI_WORDS] != GUARD)
        return false;
    for (unsigned i = 0; i < PSP_SI_WORDS; ++i)
        if (dest[i] != PIF_SP.si_packet[i])
            return false;
    return true;
}

static unsigned psp_trial(struct psp_row *row)
{
    typedef unsigned (*sampler)(struct psp_plan *, void *);
    void *const scratch = ACCU_SCRATCH(dcr_code);
    if (row->cpu.si_target)
        psp_stage_si();
    psp_stage_worker(row->delay, PIF_SP.source);
    if (((sampler)scratch)(&row->cpu, scratch))
        return PSP_BAD_SETUP;

    row->status = sp[4];
    row->cursor = sp[1];
    row->mi = *mi_interrupt;
    row->si_status = si[6];
    for (unsigned i = 0; i < PSP_TAPS; ++i)
        row->taps[i] = (struct psp_tap){dmem[PSP_RESULT / 4 + 3 * i],
            dmem[PSP_RESULT / 4 + 3 * i + 1], dmem[PSP_RESULT / 4 + 3 * i + 2]};
    unsigned flags = 0;
    if (row->cpu.si_target && !psp_settle_si(row))
        flags |= PSP_BAD_SI;
    if (!(row->status & SP_STATUS_DMA_BUSY) && !((row->cpu.si_target ? row->si_final_status : row->si_status) & 3))
        row->ri_after = ri[4];
    if ((row->cpu.ri_lo & PSP_BANK) || !(row->cpu.ri_hi & PSP_BANK) ||
        (row->status & (SP_STATUS_HALTED | SP_STATUS_BROKE | SP_STATUS_DMA_BUSY)) !=
            (SP_STATUS_HALTED | SP_STATUS_BROKE) || !(row->mi & 1) || (!row->cpu.si_target && (row->si_status & 3)))
        flags |= PSP_BAD_SETUP;
    if (row->arm == PSP_MI) {
        /* SP and SI may change between the sham and the settled MI read. */
        if ((row->cpu.value ^ row->mi) & ~(1u | PSP_SI_IRQ))
            flags |= PSP_BAD_CPU;
    } else if (row->arm == PSP_PIF) {
        if (row->cpu.value != PIF_SP.pif_word)
            flags |= PSP_BAD_CPU;
    } else if (row->cpu.value || row->cpu.access.hi - row->cpu.access.lo != 2) {
        flags |= PSP_BAD_CPU;
    }
    if (row->cursor != PIF_SP.source + PSP_DMA_BYTES || !psp_payload_valid())
        flags |= PSP_BAD_PAYLOAD;
    for (unsigned i = 0; i < PSP_TAPS; ++i) {
        const struct psp_tap *const tap = &row->taps[i];
        if ((tap->head != NEW_TAG && tap->head != PIF_SP.after_head) ||
            (tap->tail != NEW_TAG && tap->tail != PIF_SP.after_tail) || tap->busy > 1)
            flags |= PSP_BAD_TAP;
    }

    /* SGI RSP Programmer's Guide §2 (Clock Speed, Vector Processor).
       Three scalar slots per delay iteration at 3/4 Count per slot.
       Round the lower bound down and omit the setup slots. Count's
       opening stamp precedes LW by a branch and its delay slot.
       The worker needs at least 32 more scalar slots after the
       last BUSY sample before BREAK can assert, which exceeds
       the allowed 16 Count from close to the positive Cause stamp. */
    if (row->arm == PSP_PIF && (row->delay == 200 || row->delay == 336)) {
        const uint32_t open = row->cpu.access.lo - row->cpu.release.lo;
        const struct psp_tap *const last = &row->taps[PSP_TAPS - 1];
        if (row->delay * 9u / 4u <= open + 4 || row->cpu.cause.hi - row->cpu.access.hi > 16 ||
            (row->cpu.cause_before & PSP_IP2) ||
            !(row->cpu.cause_after & PSP_IP2) || last->head != PIF_SP.after_head ||
            last->tail != PIF_SP.after_tail || last->busy)
            flags |= PSP_BAD_INTERIOR;
    }
    return flags;
}

static void pif_sp(struct accu_result *result, uint32_t pif_word, uint32_t source, bool rd64b)
{
    PIF_SP = (struct psp_packet){.magic = PSP_MAGIC, .version = 1, .stride = sizeof(struct psp_row),
        .entry = RSP_ENTRY, .source = source, .pif_word = pif_word, .before = NEW_TAG,
        .after_head = source_word(0), .after_tail = source_word(PSP_DMA_BYTES / 4 - 1),
        .access_pc = (uintptr_t)ACCU_SCRATCH(dcr_code) + (accu_psp_access - accu_psp_image) * 4};
    if (!accu_probe_quiet_ntsc_video() ||
        (accu_psp_image_end - accu_psp_image) * 4 > ACCU_dcr_code_BYTES ||
        (accu_psp_worker_end - accu_psp_worker) * 4 > 4096 - RSP_ENTRY) {
        PIF_SP.flags = PSP_BAD_SETUP;
        goto export;
    }
    PIF_SP.vi_control = vi[0];
    PIF_SP.vi_h_start = vi[9];
    PIF_SP.vi_v_start = vi[10];
    if (rd64b) {
        PIF_SP.si_destination = source + PSP_SI_OFFSET;
        for (unsigned i = 0; i < PSP_SI_WORDS; ++i)
            PIF_SP.si_packet[i] = pif[i];
    }
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dcr_source), ACCU_dcr_source_BYTES);
    for (unsigned i = 0; i < PSP_DMA_BYTES / 4; ++i)
        BUFFER[i] = source_word(i);
    *(volatile uint32_t *)0xa430000cu = 0x556; /* Mask all MI IRQs except SP. */
    accu_install_code(ACCU_SCRATCH(dcr_code), accu_psp_image, (accu_psp_image_end - accu_psp_image) * 4);

    const unsigned delays = PSP_COUNT(psp_delays) + (rd64b ? PSP_COUNT(psp_si_delays) : 0);
    for (unsigned visit = 0; visit < 2; ++visit)
        for (unsigned p = 0; p < PSP_COUNT(psp_phases); ++p)
            for (unsigned i = 0; i < delays; ++i)
                for (unsigned j = 0; j < PSP_ARMS; ++j) {
                    const unsigned index = visit ? delays - 1 - i : i;
                    const unsigned arm = visit ? PSP_ARMS - 1 - j : j;
                    struct psp_row *const row = &PIF_SP.rows[PIF_SP.count++];
                    *row = (struct psp_row){.visit = visit, .arm = arm,
                        .delay = index < PSP_COUNT(psp_delays) ? psp_delays[index] :
                            psp_si_delays[index - PSP_COUNT(psp_delays)],
                        .cpu.si_target = rd64b ? 0xa4800004u : 0,
                        .cpu.phase = psp_phases[visit ? PSP_COUNT(psp_phases) - 1 - p : p],
                        .cpu.target = arm == PSP_PIF ? addresses[PIF] : arm == PSP_MI ? addresses[MI] : 0};
                    row->flags = psp_trial(row);
                    PIF_SP.flags |= row->flags;
                    if (row->flags & (PSP_BAD_SETUP | PSP_BAD_SI))
                        goto export;
                }
export:
    const size_t bytes = sizeof PIF_SP + PIF_SP.count * sizeof(struct psp_row);
    data_cache_hit_writeback(&PIF_SP, bytes);
    accu_probe_capture(ID, &PIF_SP, bytes);
    accu_exact(result, PIF_SP.flags, 0);
}
